#include "../src/main.cpp"
static void ck(bool ok,const char* msg){printf("%s: %s\n",ok?"PASS":"FAIL",msg);fflush(stdout);if(!ok)ExitProcess(2);}
int main(){
 time_init();CoInitializeEx(0,COINIT_MULTITHREADED);wchar_t tmp[MAX_PATH],dir[MAX_PATH];GetTempPathW(MAX_PATH,tmp);swprintf(dir,MAX_PATH,L"%sPlavno-profile-QA-%lu",tmp,GetCurrentProcessId());ck(CreateDirectoryW(dir,0)!=0,"isolated test directory");wcopy(g_dir_app,MAX_PATH,dir);
 activity_load();ck(act_loaded&&act_saved&&!act_created&&act_visibility==0&&!act_allow,"fresh profile stays opt-in");
 g_state=ST_READY;g_activity_open=true;ck(!activity_needed(),"drawer does not publish before profile creation");
 ck(activity_create_profile(L"QA Listener"),"profile creation with DPAPI save");ck(act_created&&act_visibility==0&&!act_allow,"creation defaults to hidden");
 char friendkey[33],fid[33];room_random(friendkey);room_id_for_owner(friendkey,fid);activity_add_friend(fid);ck(act_nf==1,"friend added");
 char key[33],id[33];scopy(key,33,act_key);scopy(id,33,act_id);act_visibility=2;act_allow=true;activity_save();char* code=activity_profile_export();ck(code!=0,"recovery snapshot exported");ActivityProfile decoded={};ck(activity_profile_decode(code,&decoded)&&!strcmp(decoded.key,key)&&decoded.nf==1&&!strcmp(decoded.friends[0],fid),"recovery roundtrip includes identity and friends");
 ck(!activity_profile_decode("plavno://user/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",&decoded),"public friend code cannot restore profile");ck(!activity_profile_decode("plavno-profile-v1:%%%",&decoded),"malformed recovery rejected");
 room_random(act_key);room_id_for_owner(act_key,act_id);act_nf=0;ck(activity_profile_restore(code),"restore snapshot to local DPAPI profile");ck(!strcmp(act_id,id)&&!strcmp(act_key,key)&&act_nf==1&&!wcscmp(act_name,L"QA Listener"),"identity name and friends restored");ck(act_visibility==0&&!act_allow,"restore never enables publication or joining");
 ck(!activity_profile_restore("invalid")&&!strcmp(act_key,key),"bad recovery keeps existing identity");
 ActivityJob stale={};stale.op=2;stale.config_rev=act_rev;stale.join_epoch=act_join_epoch;scopy(stale.id,33,act_id);stale.ok=true;stale.reply=xstrdup("{\"invite\":\"plavno://room/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\"}");stale.n=strlen(stale.reply);
 room_follow=true;act_join_busy=true;g_eng.paused=false;g_aset.xf_on=false;activity_leave();ck(!room_follow&&!room_thread&&!act_join_busy&&!g_eng.paused,"disconnect releases controls without pausing playback");ck(g_aset.xf_on==S.xf_on&&g_aset.smart==S.smart&&g_aset.album_gapless==S.gapless,"disconnect restores audio preferences");activity_done(&stale);ck(!room_follow,"late join response cannot reconnect after disconnect");
 SecureZeroMemory(code,strlen(code));free(code);wchar_t path[MAX_PATH];activity_path(path);DeleteFileW(path);RemoveDirectoryW(dir);puts("PASS: isolated profile and disconnect regression suite");return 0;
}
