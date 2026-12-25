#include "../src/main.cpp"
static void ck(bool x,const char* s){printf("%s: %s\n",x?"PASS":"FAIL",s);fflush(stdout);if(!x)exit(2);}
static void raw_profile_delete(const char* id,const char* key){char u[256],h[192];snprintf(u,sizeof u,"https://%s/v1/activity/me",ROOM_RELAY);snprintf(h,sizeof h,"X-Plavno-Profile: %s\r\nX-Plavno-Key: %s\r\n",id,key);HttpRes r={};http_do("DELETE",u,h,0,0,&r,0,0,0,0,8000);http_free(&r);}
static void setup(ActivityJob* j,int op,const char* path,const char* id,const char* key,const char* body=0){*j=ActivityJob{};j->op=op;scopy(j->path,sizeof j->path,path);scopy(j->id,33,id);scopy(j->key,33,key);j->body=body?xstrdup(body):0;activity_run(j);}
static void dispose(ActivityJob* j){free(j->body);free(j->reply);SecureZeroMemory(j->key,33);}
int main(){
 time_init();net_init();ck(act_visibility==0&&!act_allow,"publication and joining disabled by default");char hkey[33],hid[33],owner[33],reader[33],rid[33];room_random(hkey);room_id_for_owner(hkey,hid);room_random(act_key);room_id_for_owner(act_key,act_id);act_loaded=true;
 char decoded[33];ck(activity_friend_code(hid,decoded)&&!strcmp(decoded,hid),"friend code validation");ck(!activity_friend_code(act_id,decoded)&&!activity_friend_code("plavno://user/not-an-id",decoded),"own and malformed friend codes rejected");
 room_random(owner);room_id_for_owner(owner,rid);room_random(reader);RoomPoll host={};host.op=1;scopy(host.id,33,rid);scopy(host.key,33,owner);scopy(host.reader,33,reader);host.body=xstrdup("{\"v\":1,\"pos\":1,\"paused\":false,\"holding\":false,\"src\":0,\"track\":{\"id\":\"111\",\"title\":\"QA test\"}}");room_poll_run(&host);ck(host.ok,"native host room transport");room_job_free(&host);
 char body[1200];snprintf(body,sizeof body,"{\"name\":\"QA Native test\",\"rev\":1,\"visibility\":2,\"allowJoin\":true,\"friends\":[],\"track\":{\"id\":\"111\",\"src\":0,\"title\":\"QA\",\"artists\":\"Test\"},\"room\":{\"id\":\"%s\",\"owner\":\"%s\",\"reader\":\"%s\"}}",rid,owner,reader);
 ActivityJob j={};setup(&j,0,"/v1/activity/me",hid,hkey,body);ck(j.ok,"native presence publication");dispose(&j);
 setup(&j,1,"/v1/activity",act_id,act_key);ck(j.ok&&strstr(j.reply,hid)&&!strstr(j.reply,reader)&&!strstr(j.reply,owner),"native feed without room secrets");dispose(&j);
 char path[160];snprintf(path,sizeof path,"/v1/activity/%s/join",hid);setup(&j,2,path,act_id,act_key);ck(j.ok,"native one-click join request");JDoc doc={};ck(jparse(&doc,j.reply,j.n),"join response JSON");char room[33],ticket[33];ck(room_parse_invite(jstr(jget(doc.root,"invite")),room,ticket),"revocable live invite parsed");doc.free_();dispose(&j);
 RoomPoll follower={};follower.op=0;follower.activity=true;scopy(follower.id,33,room);scopy(follower.key,33,ticket);room_poll_run(&follower);ck(follower.ok&&strstr(follower.reply,"111"),"native live-room proxy with viewer identity");room_job_free(&follower);
 snprintf(body,sizeof body,"{\"name\":\"QA Native test\",\"rev\":2,\"visibility\":0,\"allowJoin\":false,\"friends\":[]}");setup(&j,0,"/v1/activity/me",hid,hkey,body);ck(j.ok,"native privacy disable");dispose(&j);
 follower=RoomPoll{};follower.op=0;follower.activity=true;scopy(follower.id,33,room);scopy(follower.key,33,ticket);room_poll_run(&follower);ck(follower.status==403,"native existing listener access revoked");room_job_free(&follower);
 raw_profile_delete(hid,hkey);raw_profile_delete(act_id,act_key);host=RoomPoll{};host.op=2;scopy(host.id,33,rid);scopy(host.key,33,owner);room_poll_run(&host);room_job_free(&host);
 return 0;
}
