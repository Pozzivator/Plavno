// Portable profile recovery snapshot. Secret bearer key: never send it as a friend code.
#pragma once
struct ActivityProfile { char key[33]; wchar_t name[64]; char friends[64][33]; int nf; u32 rev; };
static bool activity_profile_decode(const char* input,ActivityProfile* out){
    memset(out,0,sizeof *out);if(!input)return false;
    while(*input&&isspace((u8)*input))input++;
    const char* prefix="plavno-profile-v1:";size_t pn=strlen(prefix);if(strncmp(input,prefix,pn))return false;input+=pn;
    size_t n=strlen(input);while(n&&isspace((u8)input[n-1]))n--;if(n<4||n>8192||n%4)return false;
    for(size_t i=0;i<n;i++)if(!isalnum((u8)input[i])&&input[i]!='+'&&input[i]!='/'&&input[i]!='=')return false;
    char encoded[8193];memcpy(encoded,input,n);encoded[n]=0;DWORD size=0;
    if(!CryptStringToBinaryA(encoded,(DWORD)n,CRYPT_STRING_BASE64,0,&size,0,0)||size>6144)return false;
    char* raw=(char*)xcalloc(size+1);bool ok=CryptStringToBinaryA(encoded,(DWORD)n,CRYPT_STRING_BASE64,(BYTE*)raw,&size,0,0)!=0;
    JDoc d={};
    if(ok)ok=jparse(&d,raw,size)&&jnum(jget(d.root,"v"))==1;
    if(ok){
        const char* key=jstr(jget(d.root,"key"));const char* name=jstr(jget(d.root,"name"));J* friends=jget(d.root,"friends");
        double rev=jnum(jget(d.root,"rev"),1);ok=room_valid_key(key)&&friends&&friends->type==J_ARR&&friends->n<=64&&__builtin_isfinite(rev)&&floor(rev)==rev&&rev>=1&&rev<2000000000.0;
        wchar_t* w=wdup_utf8(name);int len=(int)wcslen(w);if(len<1||len>48)ok=false;for(int i=0;i<len;i++)if(w[i]<32)ok=false;
        if(ok){scopy(out->key,33,key);wcopy(out->name,64,w);out->rev=(u32)rev;char own[33];ok=room_id_for_owner(key,own);
            JFOR(f,friends){const char* id=jstr(f);if(!room_valid_key(id)||!strcmp(id,own)){ok=false;break;}bool duplicate=false;for(int k=0;k<out->nf;k++)if(!strcmp(id,out->friends[k]))duplicate=true;if(!duplicate)scopy(out->friends[out->nf++],33,id);}
        }free(w);
    }
    d.free_();SecureZeroMemory(raw,size+1);free(raw);SecureZeroMemory(encoded,sizeof encoded);if(!ok)SecureZeroMemory(out,sizeof *out);return ok;
}
static char* activity_profile_export(){
    if(!act_created||!act_saved||!room_valid_key(act_key))return 0;
    Str b={};b.add("{\"v\":1,\"key\":");json_esc(&b,act_key);b.add(",\"name\":");char* name=utf8_dup_w(act_name);json_esc(&b,name);free(name);b.addf(",\"rev\":%u,\"friends\":[",act_rev);
    for(int i=0;i<act_nf;i++){if(i)b.add(",");json_esc(&b,act_friends[i]);}b.add("]}");
    char* code=(char*)xcalloc(32+(b.n+2)/3*4);scopy(code,32,"plavno-profile-v1:");b64_enc((u8*)b.d,b.n,code+strlen(code));SecureZeroMemory(b.d,b.n);b.free_();return code;
}
static bool activity_create_profile(const wchar_t* name){
    int n=(int)wcslen(name);if(n<1||n>48)return false;for(int i=0;i<n;i++)if(name[i]<32)return false;
    wcopy(act_name,64,name);if(!act_created){act_visibility=0;act_allow=false;}act_created=true;activity_changed();return act_saved;
}
static void activity_leave(){
    ++act_join_epoch;act_join_busy=false;room_stop();act_follow_name[0]=0;act_auto_host=false;act_auto_room[0]=0;
    if(act_allow){act_allow=false;activity_changed();}
    q_update_next();request_redraw();
}
static bool activity_profile_restore(const char* code){
    ActivityProfile p={};if(!activity_profile_decode(code,&p))return false;
    // Persist first. A disk/DPAPI failure must not destroy the current profile.
    Str b={};b.add("{\"key\":");json_esc(&b,p.key);b.add(",\"name\":");char* name=utf8_dup_w(p.name);json_esc(&b,name);free(name);
    u32 revision=Max(Max(p.rev,act_rev)+1,(u32)unix_now());b.addf(",\"created\":true,\"visibility\":0,\"allowJoin\":false,\"rev\":%u,\"friends\":[",revision);
    for(int i=0;i<p.nf;i++){if(i)b.add(",");json_esc(&b,p.friends[i]);}b.add("]}");
    wchar_t path[MAX_PATH],tmp[MAX_PATH];activity_path(path);swprintf(tmp,MAX_PATH,L"%s.restore.tmp",path);
    bool ok=dpapi_save(tmp,b.c())&&MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);if(!ok)DeleteFileW(tmp);SecureZeroMemory(b.d,b.n);b.free_();
    if(ok){
        // Retire the old identity before changing keys; it contains no music-account credentials.
        if(act_registered)activity_shutdown();
        ++act_join_epoch;act_join_busy=false;room_stop();act_auto_host=false;act_auto_room[0]=0;act_follow_name[0]=0;
        SecureZeroMemory(act_key,sizeof act_key);scopy(act_key,33,p.key);room_id_for_owner(act_key,act_id);wcopy(act_name,64,p.name);
        SecureZeroMemory(act_friends,sizeof act_friends);act_nf=p.nf;memcpy(act_friends,p.friends,sizeof act_friends);
        act_created=act_saved=act_loaded=true;act_visibility=0;act_allow=false;act_rev=revision;act_registered=false;act_dirty=true;act_pub_due=act_feed_due=0;act_entries.clear();act_cursor=0;act_total=0;act_next=-1;act_error[0]=0;request_redraw();
    }
    SecureZeroMemory(&p,sizeof p);return ok;
}
