// Opt-in social presence. Separate DPAPI identity; no Yandex/SoundCloud login data leaves the player.
#pragma once
#ifndef __linux__
static char act_key[33],act_id[33],act_friends[64][33],act_error[192];
static wchar_t act_name[64];static int act_visibility,act_nf,act_cursor,act_next=-1,act_total;
static bool act_created,act_allow,act_loaded,act_saved,act_registered,act_dirty,act_pub_busy,act_feed_busy,act_join_busy;
static bool act_auto_host;static char act_auto_room[33];static u32 act_rev=1;
static double act_pub_due,act_feed_due,act_last_submit;static Pool act_pool;static bool act_pool_ready;
static u32 act_join_epoch;
static wchar_t act_follow_name[64];
static Track* act_sent_track;static bool act_sent_paused,act_sent_holding;static u32 act_sent_room_gen;
struct ActivityEntry {char id[33];wchar_t name[64],title[192],artists[192];int src;bool paused,holding,hosting,can_join,friend_;};
static Vec<ActivityEntry> act_entries;
struct ActivityJob:Job {int op,status,cursor;u32 config_rev,join_epoch;char path[160],key[33],id[33];char* body;char* reply;size_t n;bool ok;};
static void activity_path(wchar_t* path){swprintf(path,MAX_PATH,L"%s\\activity.bin",g_dir_app);}
static void activity_save(){
    Str b={};b.add("{\"key\":");json_esc(&b,act_key);char* name=utf8_dup_w(act_name);b.add(",\"name\":");json_esc(&b,name);free(name);
    b.addf(",\"created\":%s,\"visibility\":%d,\"allowJoin\":%s,\"rev\":%u,\"friends\":[",act_created?"true":"false",act_visibility,act_allow?"true":"false",act_rev);
    for(int i=0;i<act_nf;i++){if(i)b.add(",");json_esc(&b,act_friends[i]);}b.add("]}");wchar_t path[MAX_PATH];activity_path(path);wchar_t tmp[MAX_PATH];swprintf(tmp,MAX_PATH,L"%s.tmp",path);act_saved=dpapi_save(tmp,b.c())&&MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);if(!act_saved)DeleteFileW(tmp);SecureZeroMemory(b.d,b.n);b.free_();
}
static void activity_load(){
    act_loaded=true;wchar_t path[MAX_PATH];activity_path(path);char* raw=dpapi_load(path);
    if(raw){JDoc d={};if(jparse(&d,raw,strlen(raw))){scopy(act_key,33,jstr(jget(d.root,"key")));act_created=jbool(jget(d.root,"created"),room_valid_key(act_key));wchar_t* n=wdup_utf8(jstr(jget(d.root,"name")));wcopy(act_name,64,n);free(n);act_visibility=Clamp((int)jnum(jget(d.root,"visibility")),0,2);act_allow=jbool(jget(d.root,"allowJoin"));act_rev=Max(1,(int)jnum(jget(d.root,"rev")));JFOR(v,jget(d.root,"friends")){const char* f=jstr(v);if(act_nf<64&&room_valid_key(f))scopy(act_friends[act_nf++],33,f);}}d.free_();SecureZeroMemory(raw,strlen(raw));free(raw);}
    if(!room_valid_key(act_key)){act_created=false;act_visibility=0;act_allow=false;act_nf=0;if(!room_random(act_key)){scopy(act_error,192,"Не удалось создать локальный профиль");return;}}
    room_id_for_owner(act_key,act_id);if(!act_name[0])swprintf(act_name,64,L"Слушатель-%hs",act_id+26);activity_save();
}
static bool activity_live_headers(char* out,size_t cap){if(!act_loaded||!room_valid_key(act_key))return false;snprintf(out,cap,"X-Plavno-Profile: %s\r\nX-Plavno-Key: %s\r\n",act_id,act_key);return true;}
static bool activity_sink(void* ctx,const u8* data,size_t n,i64,int){ActivityJob* j=(ActivityJob*)ctx;if(j->n+n>=65536)return false;memcpy(j->reply+j->n,data,n);j->n+=n;j->reply[j->n]=0;return true;}
static void activity_run(Job* base){
    ActivityJob* j=(ActivityJob*)base;char url[384],h[256];snprintf(url,sizeof url,"https://%s%s",ROOM_RELAY,j->path);snprintf(h,sizeof h,"X-Plavno-Profile: %s\r\nX-Plavno-Key: %s\r\nContent-Type: application/json\r\n",j->id,j->key);
    j->reply=(char*)xcalloc(65536);HttpRes r={};bool redirect=t_no_redirect;t_no_redirect=true;
    bool ok=http_do(j->op==0?"PUT":j->op==2?"POST":"GET",url,h,j->body,j->body?strlen(j->body):0,&r,activity_sink,j,0,0,8000);t_no_redirect=redirect;j->status=r.status;j->ok=ok&&r.status==200;http_free(&r);
}
static void activity_done(Job* base){
    ActivityJob* j=(ActivityJob*)base;if(j->op==0)act_pub_busy=false;else if(j->op==1)act_feed_busy=false;else if(j->join_epoch==act_join_epoch)act_join_busy=false;
    if(j->config_rev==act_rev&&!strcmp(j->id,act_id)&&(j->op!=2||j->join_epoch==act_join_epoch)){
        JDoc d={};bool parsed=j->ok&&jparse(&d,j->reply,j->n);
        if(parsed){
            act_error[0]=0;
            if(j->op==0){act_dirty=false;act_registered=true;act_pub_due=now_sec()+10;}
            else if(j->op==1){
                act_entries.clear();act_total=(int)jnum(jget(d.root,"total"));J* next=jget(d.root,"next");act_next=next&&next->type==J_NUM?(int)jnum(next):-1;
                JFOR(v,jget(d.root,"entries")){if(act_entries.n>=50)break;ActivityEntry e={};scopy(e.id,33,jstr(jget(v,"id")));if(!room_valid_key(e.id))continue;
                    wchar_t* s=wdup_utf8(jstr(jget(v,"name")));wcopy(e.name,64,s);free(s);J* t=jget(v,"track");s=wdup_utf8(jstr(jget(t,"title")));wcopy(e.title,192,s);free(s);s=wdup_utf8(jstr(jget(t,"artists")));wcopy(e.artists,192,s);free(s);
                    e.src=(int)jnum(jget(t,"src"));e.paused=jbool(jget(v,"paused"));e.holding=jbool(jget(v,"holding"));e.hosting=jbool(jget(v,"hosting"));e.can_join=jbool(jget(v,"canJoin"));e.friend_=jbool(jget(v,"friend"));act_entries.push(e);
                }act_feed_due=now_sec()+15;
            }else{const char* invite=jstr(jget(d.root,"invite"));if(!room_join(invite))scopy(act_error,192,"Сервер вернул неверное приглашение");else {act_follow_name[0]=0;for(int i=0;i<act_entries.n;i++)if(strstr(j->path,act_entries[i].id)){wcopy(act_follow_name,64,act_entries[i].name);break;}toast(L"Подключаемся к эфиру · своя громкость и свой доступ к музыке",I_USER);}}
        }else{
            scopy(act_error,192,j->status==403?"Присоединение запрещено или видимость изменилась":j->status==410?"Ведущий уже отключился":j->status==429?"Слишком много запросов. Подождите немного.":"Нет связи с Эфиром. Повторим подключение.");
            if(j->op==0)act_pub_due=now_sec()+3;if(j->op==1){act_entries.clear();act_feed_due=now_sec()+5;}
        }
        d.free_();request_redraw();
    }
    SecureZeroMemory(j->key,sizeof j->key);if(j->body){SecureZeroMemory(j->body,strlen(j->body));free(j->body);}free(j->reply);
}
static ActivityJob* activity_job(int op,const char* path){
    if(!act_pool_ready){pool_init(&act_pool,2,false);act_pool_ready=true;}
    ActivityJob* j=job_new<ActivityJob>(activity_run,activity_done);j->op=op;j->config_rev=act_rev;j->join_epoch=act_join_epoch;scopy(j->path,sizeof j->path,path);scopy(j->key,33,act_key);scopy(j->id,33,act_id);return j;
}
static void activity_changed(){
    act_rev++;act_dirty=true;act_pub_due=act_feed_due=0;act_entries.clear();activity_save();
    if((act_visibility==0||!act_allow)&&act_auto_host){if(room_thread&&!strcmp(room_id,act_auto_room))room_stop();act_auto_host=false;}
    request_redraw();
}
static bool activity_friend_code(const char* input,char id[33]){
    char buf[128];if(strlen(input)>=sizeof buf)return false;scopy(buf,sizeof buf,input);char* p=buf;while(*p&&isspace((u8)*p))p++;char* e=p+strlen(p);while(e>p&&isspace((u8)e[-1]))*--e=0;
    if(!strncmp(p,"plavno://user/",14))p+=14;if(!room_valid_key(p)||!strcmp(p,act_id))return false;scopy(id,33,p);return true;
}
static void activity_add_friend(const char* code){char id[33];if(!activity_friend_code(code,id)){toast(L"Нужен код другого пользователя plavno://user/…",I_X,true);return;}for(int i=0;i<act_nf;i++)if(!strcmp(id,act_friends[i]))return;if(act_nf>=64){toast(L"Можно сохранить до 64 друзей",I_X,true);return;}scopy(act_friends[act_nf++],33,id);activity_changed();toast(L"Код добавлен. Для дружбы второй человек тоже должен добавить ваш код.",I_USER);}
static void activity_join(const char* id){if(act_join_busy)return;++act_join_epoch;char path[128];snprintf(path,sizeof path,"/v1/activity/%s/join",id);ActivityJob* j=activity_job(2,path);act_join_busy=true;job_submit(j,&act_pool);}
static bool activity_needed(){return act_loaded&&act_created&&g_state==ST_READY&&(act_visibility!=0||act_dirty||g_activity_open);}
static double activity_deadline(){return activity_needed()?now_sec()+1:1e30;}
static void activity_tick(){
    if(!activity_needed()||!act_saved)return;double now=now_sec();bool view=g_activity_open;
    if(act_visibility&&act_allow&&!room_thread&&!room_follow){if(room_start_host()){act_auto_host=true;scopy(act_auto_room,33,room_id);}}
    EngState es=eng_state();Track* public_track=act_visibility?es.track:0;bool changed=act_visibility&&(public_track!=act_sent_track||es.paused!=act_sent_paused||(es.loading||es.buffering)!=act_sent_holding||act_sent_room_gen!=room_generation);
    if(!act_pub_busy&&now>=act_pub_due&&(act_dirty||act_visibility||view||!act_registered) && (now-act_last_submit>.8)){
        Str b={};b.add("{\"name\":");char* n=utf8_dup_w(act_name);json_esc(&b,n);free(n);b.addf(",\"visibility\":%d,\"allowJoin\":%s,\"rev\":%u,\"paused\":%s,\"holding\":%s,\"friends\":[",act_visibility,act_allow?"true":"false",act_rev,(!act_visibility||es.paused||!es.track)?"true":"false",(act_visibility&&(es.loading||es.buffering))?"true":"false");
        for(int i=0;i<act_nf;i++){if(i)b.add(",");json_esc(&b,act_friends[i]);}b.add("],\"track\":");
        if(public_track){b.add("{\"id\":");json_esc(&b,is_sc(public_track)?sc_num(public_track):public_track->id);b.addf(",\"src\":%d,\"title\":",(int)public_track->src);n=utf8_dup_w(public_track->title?public_track->title:L"");json_esc(&b,n);free(n);b.add(",\"artists\":");n=utf8_dup_w(public_track->artists?public_track->artists:L"");json_esc(&b,n);free(n);b.add("}");}else b.add("null");
        b.add(",\"room\":");if(act_visibility&&act_allow&&room_thread&&room_ready){b.addf("{\"id\":\"%s\",\"owner\":\"%s\",\"reader\":\"%s\"}",room_id,room_owner,room_key);}else b.add("null");b.add("}");
        ActivityJob* j=activity_job(0,"/v1/activity/me");j->body=xstrdup(b.c());b.free_();act_pub_busy=true;act_last_submit=now;act_sent_track=public_track;act_sent_paused=es.paused;act_sent_holding=es.loading||es.buffering;act_sent_room_gen=room_generation;job_submit(j,&act_pool);
    }else if(changed&&!act_pub_busy&&now-act_last_submit>1)act_pub_due=Min(act_pub_due,now);
    if(view&&act_registered&&!act_pub_busy&&!act_feed_busy&&now>=act_feed_due){char path[128];snprintf(path,sizeof path,"/v1/activity?cursor=%d",act_cursor);ActivityJob* j=activity_job(1,path);act_feed_busy=true;job_submit(j,&act_pool);}
}
static void activity_shutdown();
#include "activity_profile.h"
static void activity_shutdown(){
    if(!act_registered)return;char url[256],headers[192];snprintf(url,sizeof url,"https://%s/v1/activity/me",ROOM_RELAY);activity_live_headers(headers,sizeof headers);HttpRes r={};bool old=t_no_redirect;t_no_redirect=true;http_do("DELETE",url,headers,0,0,&r,0,0,0,0,2000);t_no_redirect=old;http_free(&r);
}
#else
static void activity_load(){}static void activity_tick(){}static double activity_deadline(){return 1e30;}static void activity_shutdown(){}static void activity_leave(){}
#endif
