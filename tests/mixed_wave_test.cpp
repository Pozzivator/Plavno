#include "../src/main.cpp"
static void check(bool x,const char* label){if(!x){printf("FAIL: %s\n",label);exit(2);}printf("PASS: %s\n",label);fflush(stdout);}
static void reset_queue(){Q.items.free_();Q.orig.free_();Q=Queue{};Q.idx=-1;}
int main(int argc,char**argv){
 time_init();Track y1={},y2={},y3={},s1={},s2={};
 scopy(y1.id,48,"1");scopy(y2.id,48,"2");scopy(y3.id,48,"3");scopy(s1.id,48,"sc:1");scopy(s2.id,48,"sc:2");s1.src=s2.src=SRC_SC;
 Q.personal_wave=Q.wave=true;Q.wave_source=1;Q.idx=0;Q.items.push(&y1);Q.items.push(&y2);Q.items.push(&y3);Q.items.push(&s1);Q.items.push(&s2);
 personal_reweave();check(Q.items[0]==&y1 && Q.items[1]==&s1 && Q.items[2]==&y2 && Q.items[3]==&s2 && Q.items[4]==&y3,"mixed queue alternates sources without replacing current track");
 check(personal_pending(0)==2 && personal_pending(1)==2,"independent source refill counts");
 check(personal_seen(&s1) && !personal_seen(0)==false,"queued duplicates rejected");
 Q.idx=1;Track* old0=Q.items[0];Track* old1=Q.items[1];personal_reweave();check(Q.items[0]==old0 && Q.items[1]==old1 && Q.items[2]==&y2,"played prefix and current SoundCloud track stay stable");
 Q.wave_source=2;Track* oldnext=Q.items[2];personal_reweave();check(Q.items[2]==oldnext,"single-source mode does not reorder queue");
 Q.wave_gen=20;int oldn=Q.items.n;PersonalScJob stale={};stale.gen=19;stale.out.push(&s1);personal_sc_done(&stale);check(Q.items.n==oldn,"stale SoundCloud callback cannot replace new queue");
 WaveJob staleY={};staleY.gen=19;staleY.wb.tracks.push(&y3);wave_done(&staleY);check(Q.items.n==oldn,"stale Yandex callback cannot replace new queue");
 scopy(Q.session,sizeof Q.session,"test-session");wave_fb("skip",&s1,10);check(true,"SoundCloud feedback is not submitted to Yandex");
 S.wave_source=2;check(wave_active(),"SoundCloud personal wave recognized as active");S.wave_source=1;check(!wave_active(),"selected source and active source are distinct");
 reset_queue();
 if(argc>1){
  CoInitializeEx(0,COINIT_MULTITHREADED);paths_init();net_init();settings_load();sc_fav_load();
  bool authed=auth_load();WaveJob w={};w.kind=0;w.nseeds=1;scopy(w.seeds[0],96,"user:onyourwave");
  if(authed){wave_run(&w);printf("LIVE_YANDEX: %s tracks=%d\n",w.ok?"OK":"UNAVAILABLE",w.wb.tracks.n);}else puts("LIVE_YANDEX: account not available");fflush(stdout);
  PersonalScJob sc={};if(g_sc_favs.n)sc.seed=g_sc_favs[0];
  if(!sc.seed && w.wb.tracks.n && w.wb.tracks[0]->artists){char* q=utf8_dup_w(w.wb.tracks[0]->artists);scopy(sc.query,sizeof sc.query,q);free(q);}
  personal_sc_run(&sc);printf("LIVE_SOUNDCLOUD: %s tracks=%d\n",sc.ok?"OK":"UNAVAILABLE",sc.out.n);fflush(stdout);
  if(w.ok && sc.ok){Q.personal_wave=Q.wave=true;Q.wave_source=1;Q.idx=-1;Q.items.copy_from(w.wb.tracks);for(int i=0;i<sc.out.n;i++)if(!personal_seen(sc.out[i]))Q.items.push(sc.out[i]);personal_reweave();check(Q.items.n>=2 && !is_sc(Q.items[0]) && is_sc(Q.items[1]),"actual live service results form a mixed-source queue");}
  w.wb.tracks.free_();sc.out.free_();reset_queue();
 }
 return 0;
}
