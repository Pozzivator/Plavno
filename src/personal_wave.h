// Personal SoundCloud recommendations and stable two-source My Wave queue.
// Included by app.h after queue helpers. Workers only consume UI-thread snapshots.
#pragma once
static int personal_pending(int source) {
    int n=0; for(int i=Max(0,Q.idx+1);i<Q.items.n;i++)if((is_sc(Q.items[i])?1:0)==source)n++; return n;
}
static bool personal_seen(Track* t) {
    if(!t)return true;
    for(int i=Max(0,Q.idx-24);i<Q.items.n;i++)if(Q.items[i]==t || !strcmp(Q.items[i]->id,t->id))return true;
    return false;
}
static void personal_reweave() {
    if(!Q.personal_wave || Q.wave_source!=1)return;
    Vec<Track*> ym={},sc={}; int from=Max(0,Q.idx+1);
    for(int i=from;i<Q.items.n;i++)(is_sc(Q.items[i])?sc:ym).push(Q.items[i]);
    Q.items.n=from;int a=0,b=0;bool want_sc=q_cur() && !is_sc(q_cur());
    while(a<ym.n || b<sc.n){
        if((want_sc && b<sc.n)||a>=ym.n)Q.items.push(sc[b++]);else Q.items.push(ym[a++]);
        want_sc=!want_sc;
    }
    ym.free_();sc.free_();
}
struct PersonalScJob:Job { Track* seed;char query[300];Vec<Track*> out;u32 gen;int source;bool start,ok; };
static void personal_sc_run(Job* jb) {
    PersonalScJob* j=(PersonalScJob*)jb;
    if(j->seed) {
        if(j->seed->available)j->out.push(j->seed);
        Vec<Track*> related={};sc_related(j->seed,&related);
        for(int i=0;i<related.n;i++)if(j->out.find(related[i])<0)j->out.push(related[i]);related.free_();
    }
    if(!j->out.n) {
        Str p={};
        if(j->query[0]){p.add("/search/tracks?q=");url_enc(&p,j->query);p.add("&limit=40&linked_partitioning=1");}
        else p.add("/charts?kind=trending&genre=soundcloud%3Agenres%3Aall-music&limit=40&linked_partitioning=1");
        ScRes r;if(sc_get(&r,p.c()))sc_parse_tracks(jget(r.doc.root,"collection"),&j->out);sc_free(&r);p.free_();
    }
    for(int i=j->out.n-1;i>=0;i--)if(!j->out[i]->available)j->out.remove(i);
    j->ok=j->out.n>0;
}
static void personal_sc_done(Job* jb) {
    PersonalScJob* j=(PersonalScJob*)jb;
    if(j->gen==Q.wave_gen && !room_follow) {
        Q.sc_wave_fetching=false;
        if(j->start) {
            Q.starting=false;
            if(j->ok){
                Q.items.clear();Q.orig.clear();Q.idx=-1;Q.wave=true;Q.personal_wave=true;Q.wave_source=j->source;
                Q.sc_radio=false;Q.sc_gen++;Q.sc_fetching=false;Q.fetching=false;Q.errors=0;Q.session[0]=Q.batch[0]=0;
                wcopy(Q.title,128,j->source==1?L"Моя волна · Микс":L"Моя волна · SoundCloud");
            }
        }
        int added=0;
        if(j->ok && Q.wave && Q.personal_wave && Q.wave_source==j->source){
            for(int i=0;i<j->out.n;i++)if(!personal_seen(j->out[i])){Q.items.push(j->out[i]);added++;}
            personal_reweave();
            if(added){
                Q.sc_wave_retry=0;Q.sc_wave_warned=false;
                EngState es=eng_state();if(j->start || !es.track)q_play_at(Max(0,Q.idx+1));else q_update_next();
            }
        }
        if(!added){
            Q.sc_wave_retry=now_sec()+15;
            if(j->start)toast(L"SoundCloud пока недоступен: проверьте соединение и попробуйте снова",I_X,true);
            else if(!j->ok && !Q.sc_wave_warned){
                Q.sc_wave_warned=true;
                toast(Q.wave_source==1?L"SoundCloud пока недоступен — продолжаем Яндекс, повторим подключение":L"SoundCloud: повторим подбор через несколько секунд",I_WAVE);
            }
        }
        request_redraw();
    }
    j->out.free_();
}
static void personal_sc_more(bool start=false,int source=-1) {
    if(room_follow || Q.sc_wave_fetching)return;
    if(!start && (!Q.wave || !Q.personal_wave || Q.wave_source==0 || Q.starting || now_sec()<Q.sc_wave_retry || personal_pending(1)>3))return;
    if(source<0)source=Q.wave_source;
    PersonalScJob* j=job_new<PersonalScJob>(personal_sc_run,personal_sc_done);
    j->gen=Q.wave_gen;j->source=source;j->start=start;
    // Snapshot favourite pointers on the UI thread. Never traverse mutable favourite vectors in workers.
    if(g_sc_favs.n){
        u32 rnd=0;BCryptGenRandom(0,(u8*)&rnd,sizeof rnd,BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        for(int k=0;k<g_sc_favs.n;k++){Track* t=g_sc_favs[(rnd+k)%g_sc_favs.n];if(t->available){j->seed=t;break;}}
    }
    if(!j->seed){
        Track* ref=q_cur();
        if(ref && is_sc(ref) && ref->available)j->seed=ref;
        if(!ref){List* l=list_get("likes");if(l->tracks.n)ref=l->tracks[0];}
        if(ref && !is_sc(ref) && ref->artists){char* q=utf8_dup_w(ref->artists);scopy(j->query,sizeof j->query,q);free(q);}
    }
    Q.sc_wave_fetching=true;job_submit(j);request_redraw();
}
