// Plavno internet rooms. HTTPS only, no incoming port, tunnel, VPN, audio, or account credentials.
#pragma once
#include "room_sync_logic.h"
#ifndef __linux__
static const int ROOM_MAX=24000;
static const char* ROOM_RELAY="plavno-listen-relay.kirillprohorov150.workers.dev";
static bool activity_live_headers(char*,size_t);
static bool room_activity_follow;
static bool room_thread,room_ready,room_busy,room_host_busy; // room_thread retained as the UI's host marker
static int room_failures;
static u32 room_generation;
static char room_id[33],room_key[33],room_owner[33],room_error[192];
static double room_due,room_last_good,room_last_seek,room_host_due,room_last_push;
static Track* room_target; static double room_target_pos,room_received; static bool room_target_paused;
static Track* room_sent_track; static double room_sent_pos,room_sent_at; static bool room_sent_paused,room_sent_holding;
static i64 room_revision;
static Pool room_pool; static bool room_pool_ready;
struct RoomPoll : Job { char id[33],key[33],reader[33]; char* body; char* reply; int n,status,op; bool activity; i64 revision; double sent,received; bool ok; };
static bool room_valid_key(const char* key) { if(strlen(key)!=32)return false;for(int i=0;i<32;i++)if(!((key[i]>='0'&&key[i]<='9')||(key[i]>='a'&&key[i]<='f')))return false;return true; }
static bool room_random(char out[33]) { u8 bytes[16]; if(BCryptGenRandom(0,bytes,16,BCRYPT_USE_SYSTEM_PREFERRED_RNG)!=0)return false;for(int i=0;i<16;i++)sprintf(out+i*2,"%02x",bytes[i]);out[32]=0;SecureZeroMemory(bytes,sizeof bytes);return true; }
// Bind the room identifier cryptographically to its host, even after expiry/closure.
static bool room_id_for_owner(const char* owner,char id[33]) { u8 digest[32];if(!cng_hash(BCRYPT_SHA256_ALGORITHM,0,0,owner,strlen(owner),digest,32))return false;for(int i=0;i<16;i++)sprintf(id+i*2,"%02x",digest[i]);id[32]=0;SecureZeroMemory(digest,sizeof digest);return true; }
static bool room_http_sink(void* ctx,const u8* data,size_t n,i64,int) { RoomPoll* j=(RoomPoll*)ctx; if(n>(size_t)(ROOM_MAX-j->n-1))return false;memcpy(j->reply+j->n,data,n);j->n+=(int)n;j->reply[j->n]=0;return true; }
static void room_poll_run(Job* base) {
    RoomPoll* j=(RoomPoll*)base; j->sent=now_sec(); char url[256],headers[512];
    snprintf(url,sizeof url,"https://%s/v1/%s/%s?after=%lld",ROOM_RELAY,j->activity?"live":"rooms",j->id,(long long)j->revision);
    snprintf(headers,sizeof headers,"Authorization: Bearer %s\r\nContent-Type: application/json\r\nCache-Control: no-cache\r\n",j->key);
    if(j->op==1) { size_t n=strlen(headers);snprintf(headers+n,sizeof headers-n,"X-Plavno-Listener-Key: %s\r\n",j->reader); }
    if(j->activity){char identity[192];if(activity_live_headers(identity,sizeof identity)){size_t n=strlen(headers);scopy(headers+n,sizeof headers-n,identity);}}
    j->reply=(char*)xcalloc(ROOM_MAX); HttpRes res={}; t_no_redirect=true;
    bool ok=http_do(j->op==1?"PUT":j->op==2?"DELETE":"GET",url,headers,j->body,j->body?strlen(j->body):0,&res,room_http_sink,j,0,0,j->op==0?15000:5000);
    t_no_redirect=false;j->status=res.status;j->ok=ok&&res.status==200;j->received=now_sec();http_free(&res);
}
static void room_job_free(RoomPoll* j) { SecureZeroMemory(j->key,sizeof j->key);SecureZeroMemory(j->reader,sizeof j->reader);free(j->body);free(j->reply); }
static void room_dispose_done(Job* base) { room_job_free((RoomPoll*)base); }
static void room_ensure_pool() { if(!room_pool_ready){pool_init(&room_pool,3,false);room_pool_ready=true;} }
static RoomPoll* room_new_job(int op,JobFn done) {
    RoomPoll* j=job_new<RoomPoll>(room_poll_run,done);j->op=op;j->gen=room_generation;j->revision=room_revision;j->activity=op==0&&room_activity_follow;
    scopy(j->id,sizeof j->id,room_id);scopy(j->key,sizeof j->key,op==0?room_key:room_owner);scopy(j->reader,sizeof j->reader,room_key);return j;
}
static void room_stop() {
    if(room_thread && room_pool_ready && room_owner[0]) { RoomPoll* j=room_new_job(2,room_dispose_done);job_submit(j,&room_pool); }
    ++room_generation;room_activity_follow=false;room_thread=false;room_follow=false;room_ready=false;room_busy=false;room_host_busy=false;room_target=0;
    room_revision=0;room_due=0;room_last_good=0;room_failures=0;room_error[0]=0;room_last_push=0;
    SecureZeroMemory(room_key,sizeof room_key);SecureZeroMemory(room_owner,sizeof room_owner);SecureZeroMemory(room_id,sizeof room_id);
    settings_apply();request_redraw();
}
static void room_host_done(Job* base) {
    RoomPoll* j=(RoomPoll*)base;
    if(j->gen==room_generation && room_thread) {
        room_host_busy=false;
        if(j->ok) {room_ready=true;room_failures=0;room_error[0]=0;room_last_good=now_sec();}
        else {room_ready=false;room_failures++;room_host_due=now_sec()+Min(3.,.5*room_failures);room_last_push=0;scopy(room_error,sizeof room_error,j->status==429?"Лимит сервера. Подождите и попробуйте снова.":"Нет связи с сервером — повторяем подключение…");}
        request_redraw();
    }
    room_job_free(j);
}
static void room_publish() {
    if(!room_thread||room_host_busy||now_sec()<room_host_due)return;
    EngState es=eng_state();double now=now_sec();
    double predicted=room_sent_pos+((room_sent_paused||room_sent_holding)?0:now-room_sent_at);
    bool changed=es.track!=room_sent_track||es.paused!=room_sent_paused||(es.loading||es.buffering)!=room_sent_holding||fabs(es.pos-predicted)>.45;
    if(room_last_push>0 && !changed && now-room_last_push<4)return;
    Str out={};out.addf("{\"v\":1,\"pos\":%.4f,\"paused\":%s,\"holding\":%s,\"src\":%d,\"track\":",Max(0.,es.pos),es.paused?"true":"false",(es.loading||es.buffering)?"true":"false",es.track?(int)es.track->src:0);
    if(es.track){if(is_sc(es.track))sc_track_json(&out,es.track);else download_track_json(&out,es.track);}else out.add("null");out.add("}");
    if(out.n>=ROOM_MAX){out.free_();scopy(room_error,sizeof room_error,"Сведения о треке слишком велики для комнаты");return;}
    RoomPoll* j=room_new_job(1,room_host_done);j->body=(char*)xmalloc(out.n+1);memcpy(j->body,out.c(),out.n+1);out.free_();
    room_sent_track=es.track;room_sent_pos=es.pos;room_sent_at=now;room_sent_paused=es.paused;room_sent_holding=es.loading||es.buffering;room_last_push=now;room_host_busy=true;
    job_submit(j,&room_pool);
}
static bool room_start_host() {
    room_stop();room_ensure_pool();
    if(!room_random(room_key)||!room_random(room_owner)||!room_id_for_owner(room_owner,room_id)){scopy(room_error,sizeof room_error,"Не удалось создать защищённое приглашение");return false;}
    room_thread=true;room_ready=false;room_host_due=0;room_last_push=0;room_sent_track=0;room_sent_at=now_sec();
    // Avoid independently mixed tracks while the session is active; preferences themselves are not changed.
    g_aset.xf_on=false;g_aset.smart=false;g_aset.album_gapless=false;eng_set_next(0);Q.next_due=0;
    room_publish();request_redraw();return true;
}
static bool room_parse_invite(const char* input,char* id,char* key) {
    char clean[256];if(strlen(input)>=sizeof clean)return false;scopy(clean,sizeof clean,input);char* p=clean;while(*p&&isspace((u8)*p))p++;
    for(char* e=p+strlen(p);e>p&&isspace((u8)e[-1]);)*--e=0;
    const char* prefix=!strncmp(p,"plavno://live/",14)?"plavno://live/":"plavno://room/";size_t n=strlen(prefix);if(strncmp(p,prefix,n))return false;p+=n;
    if(strlen(p)!=65||p[32]!='/')return false;p[32]=0;if(!room_valid_key(p)||!room_valid_key(p+33))return false;
    scopy(id,33,p);scopy(key,33,p+33);return true;
}
static void room_poll_done(Job* base) {
    RoomPoll* j=(RoomPoll*)base;
    if(j->gen==room_generation && room_follow) {
        room_busy=false;room_due=now_sec()+.02;JDoc doc={};
        if(j->ok && jparse(&doc,j->reply,j->n) && jnum(jget(doc.root,"v"))==1) {
            room_failures=0;room_error[0]=0;room_last_good=now_sec();room_revision=(i64)jnum(jget(doc.root,"rev"));
            J* t=jget(doc.root,"track");Track* track=0;
            if(t&&t->type==J_OBJ){char id[48];if(jid(jget(t,"id"),id,sizeof id)){bool valid=strlen(id)>0&&strlen(id)<40;for(const char* p=id;*p;p++)if(!isdigit((u8)*p))valid=false;if(valid)track=jnum(jget(doc.root,"src"))==SRC_SC?sc_track_parse(t):track_parse(t);}}
            if(track){
                double pos=jnum(jget(doc.root,"pos"));if(!__builtin_isfinite(pos))pos=0;
                room_target=track;room_target_pos=Clamp(pos,0.,86400.);
                room_target_paused=jbool(jget(doc.root,"paused"))||jbool(jget(doc.root,"holding"));
                double age=jnum(jget(doc.root,"age")),wait=jnum(jget(doc.root,"wait"));
                if(!__builtin_isfinite(age))age=0;if(!__builtin_isfinite(wait))wait=0;
                if(!room_target_paused)room_target_pos+=Clamp(age,0.,14.)+Min(.4,Max(0.,j->received-j->sent-Clamp(wait,0.,10.))*.5);
                room_received=now_sec();EngState es=eng_state();
                if(es.track!=track){Q.wave=false;Q.sc_radio=false;Q.wave_gen++;Q.sc_gen++;Q.items.clear();Q.orig.clear();Q.items.push(track);Q.idx=-1;wcopy(Q.title,128,L"Слушаем вместе");q_play_at(0,room_target_pos);eng_set_next(0);Q.next_due=0;}
            }else{room_target=0;eng_pause(true);}
        } else {
            if(j->status==401||j->status==403||j->status==410){bool closed=j->status==410;bool revoked=j->status==403;room_stop();eng_pause(true);scopy(room_error,sizeof room_error,revoked?"Доступ к эфиру отозван ведущим. Вы отключены.":closed?"Комната закрыта. Попросите новое приглашение.":"Неверное приглашение. Скопируйте его целиком.");}
            else{room_failures++;scopy(room_error,sizeof room_error,"Нет связи с ведущим — переподключаемся…");room_due=now_sec()+Min(3.,.5*room_failures);}
        }
        doc.free_();request_redraw();
    }
    room_job_free(j);
}
static bool room_join(const char* invite) {
    char id[33],key[33];if(!room_parse_invite(invite,id,key)){scopy(room_error,sizeof room_error,"Нужно новое приглашение plavno://room/… из этой версии");return false;}
    bool live=strstr(invite,"plavno://live/")!=0;room_stop();room_activity_follow=live;room_ensure_pool();scopy(room_id,sizeof room_id,id);scopy(room_key,sizeof room_key,key);SecureZeroMemory(key,sizeof key);
    room_follow=true;room_busy=false;room_target=0;room_due=0;room_last_good=0;room_revision=0;
    Q.wave=false;Q.sc_radio=false;Q.wave_gen++;Q.sc_gen++;Q.next_due=0;eng_set_next(0);eng_pause(true);
    g_aset.xf_on=false;g_aset.smart=false;g_aset.album_gapless=false;request_redraw();return true;
}
static void room_tick() {
    if(room_thread){g_aset.xf_on=false;g_aset.smart=false;g_aset.album_gapless=false;room_publish();}
    if(!room_follow)return;
    g_aset.xf_on=false;g_aset.smart=false;g_aset.album_gapless=false;eng_set_next(0);Q.next_due=0;double now=now_sec();
    if(now-room_last_good>14)eng_pause(true);
    if(room_target&&now-room_last_good<=14){EngState es=eng_state();if(es.track==room_target&&!es.loading&&!es.buffering){RoomSyncAction a=room_sync_action(room_target_pos,room_received,now,room_target_paused,es.pos,es.dur,es.paused,room_last_seek);if(a.seek){eng_seek(a.position);room_last_seek=now;}if(a.change_pause)eng_pause(a.paused);}}
    if(!room_busy&&now>=room_due){RoomPoll* j=room_new_job(0,room_poll_done);room_busy=true;job_submit(j,&room_pool);}
}
#else
static void room_tick() {}
static void room_stop() {}
#endif
