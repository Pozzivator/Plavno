#include "../src/main.cpp"
static void ck(bool x,const char* m){printf("%s: %s\n",x?"PASS":"FAIL",m);fflush(stdout);if(!x)exit(2);}
int main(){
 time_init();net_init();
 ck(bp_probe_due(BPS_IDLE,1,0),"fresh profile starts route selection without opening settings");
 ck(!bp_probe_due(BPS_PROBING,100,0)&&!bp_probe_due(BPS_OK,100,0),"do not duplicate probes or reset working routes");
 ck(!bp_probe_due(BPS_FAIL,109,100)&&bp_probe_due(BPS_FAIL,110,100),"bounded retry after a failed check");
 ck(g_bp_mode==0&&!g_bp_upstream[0]&&!g_sc_cid[0],"cold profile without saved key, proxy or network preferences");
 u8 d[256]={0x16,3,3};const char* hostname="soundcloud.com";int hl=(int)strlen(hostname);d[5]=1;d[43]=0;d[45]=2;d[46]=0x13;d[47]=1;d[48]=1;d[49]=0;d[51]=(u8)(hl+9);d[55]=(u8)(hl+5);d[57]=(u8)(hl+3);d[60]=(u8)hl;memcpy(d+61,hostname,hl);int n=61+hl;d[4]=(u8)(n-5);d[8]=(u8)(n-9);int length=0;int at=tls_sni_offset(d,n,&length);ck(at==61&&length==hl,"TLS parser finds SNI for fragmentation");
 u8 o[300]={},restored[300]={};int cut=at+2,rl=n-5,k=cut-5;int m=tls_rec_split(d,n,cut,o);memcpy(restored,d,5);memcpy(restored+5,o+5,k);memcpy(restored+5+k,o+10+k,rl-k);ck(m==n+5&&!memcmp(restored,d,n),"TLS fragmentation preserves exact handshake bytes");
 ck(tls_rec_split(d,0,1,o)==0&&tls_rec_split(d,4,1,o)==0,"short TLS input rejected safely");
 double t=now_sec();ScRes r={};bool ok=sc_get(&r,"/search/tracks?q=ambient&limit=2");int count=0;JFOR(item,jget(r.doc.root,"collection"))count++;printf("LIVE_COLD_START: ok=%d HTTP=%d WinHTTP=%lu tracks=%d elapsed=%.1fs state=%ld route=%ld\n",ok,r.status,(unsigned long)r.http.err,count,now_sec()-t,g_bp_state,g_bp_strategy);fflush(stdout);ck(ok&&count>0,"live search works without copying owner's cached settings");
 Track* track=sc_track_parse(jat(jget(r.doc.root,"collection"),0));ck(track!=0,"live track metadata parsed");sc_free(&r);
 ScPlay play={};ck(sc_resolve(track,2,&play)&&play.urls.n>0,"live audio URL and playlist resolved on clean profile");
 BpMeter meter={now_sec(),12.,0,65536};HttpRes audio={};http_do("GET",play.urls[play.urls.n>1?1:0],0,0,0,&audio,bp_meter_sink,&meter,0,0,12000);
 printf("LIVE_AUDIO: HTTP=%d WinHTTP=%lu bytes=%zu\n",audio.status,(unsigned long)audio.err,meter.bytes);ck(audio.status==200&&meter.bytes>4096,"actual audio CDN returns bytes through production route");http_free(&audio);scplay_free(&play);
 BpHost* api=0;for(int i=0;i<g_bp_nhosts;i++)if(!strcmp(g_bp_hosts[i].host,"api-v2.soundcloud.com"))api=&g_bp_hosts[i];ck(api!=0,"per-host session exists");
 int previous=api->L->override_strategy>=0?api->L->override_strategy:(int)g_bp_strategy;g_bp_last_adapt=0;bp_http_failed(L"api-v2.soundcloud.com",12029,0);int changed=(int)api->L->override_strategy;ck(changed==(previous+1)%BP_COUNT,"network failure chooses a fresh route for only that host");
 g_bp_mode=1;g_bp_last_adapt=0;bp_http_failed(L"api-v2.soundcloud.com",12029,0);ck(api->L->override_strategy==changed,"disabled bypass is respected");g_bp_mode=0;
 bp_http_failed(L"api-v2.soundcloud.com",0,403);ck(api->L->override_strategy==changed,"service authorization errors do not trigger route cycling");
 return 0;
}

