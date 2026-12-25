// Exercise the production WinHTTP room transport without a UI, player, or user's login/settings.
#include "../src/main.cpp"
#include <stdio.h>
static void require(bool condition,const char* msg){if(!condition){fprintf(stderr,"FAIL: %s\n",msg);exit(2);}}
static void call(RoomPoll* j,int op,const char* id,const char* key,const char* reader,const char* state=0){
 memset(j,0,sizeof *j);j->op=op;scopy(j->id,sizeof j->id,id);scopy(j->key,sizeof j->key,key);if(reader)scopy(j->reader,sizeof j->reader,reader);j->body=(char*)state;room_poll_run(j);j->body=0;
}
int main(){
 time_init();net_init();char id[33],owner[33],reader[33],outid[33],outkey[33];room_random(owner);room_random(reader);require(room_id_for_owner(owner,id),"owner-bound room ID");
 char invite[256];snprintf(invite,sizeof invite,"  plavno://room/%s/%s\r\n",id,reader);
 require(room_parse_invite(invite,outid,outkey)&&!strcmp(id,outid)&&!strcmp(reader,outkey),"invitation + clipboard whitespace");
 require(!room_parse_invite("plavno://room/invalid/invalid",outid,outkey),"reject malformed invitation");
 RoomPoll j={};const char* first="{\"v\":1,\"pos\":12.5,\"paused\":false,\"holding\":false,\"src\":0,\"track\":{\"id\":\"111\"}}";
 call(&j,1,id,owner,reader,first);require(j.ok,"native host PUT over HTTPS");room_job_free(&j);
 call(&j,0,id,reader,0);require(j.ok,"native listener GET over HTTPS");JDoc d={};require(jparse(&d,j.reply,j.n)&&jnum(jget(d.root,"pos"))==12.5,"initial position");d.free_();room_job_free(&j);
 const char* next="{\"v\":1,\"pos\":42,\"paused\":true,\"holding\":false,\"src\":0,\"track\":{\"id\":\"222\"}}";
 call(&j,1,id,owner,reader,next);require(j.ok,"native host skip/pause/seek publication");room_job_free(&j);
 call(&j,0,id,reader,0);require(j.ok,"native listener update");require(jparse(&d,j.reply,j.n)&&jnum(jget(d.root,"pos"))==42&&jbool(jget(d.root,"paused")),"skip/pause/seek fields");char trackid[48];require(jid(jget(jget(d.root,"track"),"id"),trackid,sizeof trackid)&&!strcmp(trackid,"222"),"new track ID");d.free_();room_job_free(&j);
 call(&j,0,id,"00000000000000000000000000000000",0);require(j.status==401,"wrong listener key rejected");room_job_free(&j);
 call(&j,2,id,reader,0);require(j.status==401,"listener cannot close room");room_job_free(&j);
 call(&j,2,id,owner,0);require(j.ok,"native host DELETE");room_job_free(&j);
 call(&j,0,id,reader,0);require(j.status==410,"closed invitation rejected");room_job_free(&j);
 puts("PASS: production WinHTTP transport: invitation, create, join/read, skip, pause, seek, wrong key, permissions, close");return 0;
}
