// Plavno — durable, account-scoped download queue. UI owns records; one worker writes .part files.
#pragma once
#define WM_APP_DOWNLOAD (WM_APP + 3)
enum { DL_QUEUED, DL_ACTIVE, DL_DONE, DL_ERROR, DL_REMOVED };
struct Download {
    Track* track; int state, quality, codec, bitrate; bool manual, liked, skip_auto, sel;
    wchar_t* dir;   // folder of the saved file (0 = the account folder in app data)
    wchar_t filename[152]; char error[200]; u64 size;
    volatile LONG cancel, phase; volatile LONG64 bytes, total;
};
struct LocalMusic { wchar_t path[MAX_PATH], cover[MAX_PATH]; int codec; u64 size; };
static Vec<Download*> g_downloads;
static SMap g_download_map, g_local_music, g_local_covers;
static SRWLOCK g_local_lock = SRWLOCK_INIT;
static wchar_t g_download_dir[MAX_PATH]; static char g_download_uid[32];
static wchar_t g_download_target[MAX_PATH];   // user-chosen folder for new files ("" = g_download_dir)
static bool g_download_auto, g_download_pause, g_download_network = true;
static bool g_download_batch;
static u32 g_download_gen, g_download_revision; static Download* g_download_active;
static Pool g_pool_download;
static void download_save();
static void download_changed() { ++g_download_revision; if(!g_download_batch) PostMessageW(g_hwnd, WM_APP_DOWNLOAD, 0, 0); }
static void download_free_map(SMap* m, bool values) {
    for(int i=0;i<m->cap;i++) if(m->e[i].h) { free(m->e[i].k); if(values) free(m->e[i].v); }
    free(m->e); memset(m,0,sizeof *m);
}
static bool download_file_size(const wchar_t* path, u64* size=0) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if(!GetFileAttributesExW(path,GetFileExInfoStandard,&a) || (a.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) return false;
    u64 n=((u64)a.nFileSizeHigh<<32)|a.nFileSizeLow; if(size) *size=n; return n>0;
}
static bool download_safe_name(const wchar_t* s) {
    if(!s || !s[0] || wcslen(s)>145 || s[0]=='.') return false;
    for(const wchar_t* p=s;*p;p++) if(*p<32 || wcschr(L"<>:\"/\\|?*",*p)) return false;
    wchar_t base[16]={}; int k=0; while(s[k]&&s[k]!='.'&&k<15) { base[k]=s[k]; k++; }
    CharUpperBuffW(base,(DWORD)k);
    if(!wcscmp(base,L"CON")||!wcscmp(base,L"PRN")||!wcscmp(base,L"AUX")||!wcscmp(base,L"NUL")) return false;
    if(k==4 && (!wcsncmp(base,L"COM",3)||!wcsncmp(base,L"LPT",3)) && base[3]>='1'&&base[3]<='9') return false;
    size_t n=wcslen(s); return s[n-1]!='.' && s[n-1]!=' ';
}
static void download_path(const wchar_t* name,wchar_t* out) { swprintf(out,MAX_PATH,L"%s\\%s",g_download_dir,name); }
static const wchar_t* download_dir_of(const Download* d) { return d && d->dir && d->dir[0] ? d->dir : g_download_dir; }
static void download_file_path(const Download* d,wchar_t* out) { swprintf(out,MAX_PATH,L"%s\\%s",download_dir_of(d),d->filename); }
static bool download_dir_exists(const wchar_t* p) { DWORD a=GetFileAttributesW(p); return a!=INVALID_FILE_ATTRIBUTES && (a&FILE_ATTRIBUTE_DIRECTORY); }
// absolute local or UNC folder that leaves room for file names
static bool download_dir_valid(const wchar_t* p) {
    if(!p || !p[0]) return false; size_t n=wcslen(p); if(n<3 || n>MAX_PATH-170) return false;
    bool drive=((p[0]|32)>='a'&&(p[0]|32)<='z') && p[1]==':' && p[2]=='\\', unc=p[0]=='\\'&&p[1]=='\\';
    if(!drive && !unc) return false;
    for(const wchar_t* c=p;*c;c++) if(*c<32 || wcschr(L"<>\"|?*",*c) || (c>p+1 && *c==':')) return false;
    return !wcsstr(p,L"\\..\\") && wcscmp(p+n-3,L"\\..")!=0;
}
// absolute form without "..", forward slashes or trailing separators (a drive root keeps its separator)
static void download_norm_dir(const wchar_t* in,wchar_t* out) {
    wchar_t t[MAX_PATH]; wcopy(t,MAX_PATH,in?in:L"");
    for(wchar_t* p=t;*p;p++) if(*p=='/') *p='\\';
    DWORD n=t[0]?GetFullPathNameW(t,MAX_PATH,out,0):0;
    if(!n || n>=MAX_PATH) wcopy(out,MAX_PATH,t);
    for(wchar_t* p=out+wcslen(out);p>out+3 && p[-1]=='\\';) *--p=0;
}
static bool download_same_dir(const wchar_t* a,const wchar_t* b) {
    wchar_t x[MAX_PATH],y[MAX_PATH]; download_norm_dir(a,x); download_norm_dir(b,y);
    return !_wcsicmp(x,y);
}
// where the next file goes: the chosen folder if it is usable, otherwise the account folder
static const wchar_t* download_target_dir() {
    if(g_download_target[0] && download_dir_valid(g_download_target)) {
        if(download_dir_exists(g_download_target) || SHCreateDirectoryExW(0,g_download_target,0)==ERROR_SUCCESS || download_dir_exists(g_download_target)) return g_download_target;
    }
    return g_download_dir;
}
static bool download_target_missing() { return g_download_target[0] && download_target_dir()!=g_download_target; }
// UI hint, refreshed every few seconds without touching network shares: the chosen folder's drive is gone
// (unplugged USB disk etc.), so new files fall back to the standard folder until it returns
static bool download_target_offline() {
    static double t=-100; static bool miss; static wchar_t last[MAX_PATH];
    if(!g_download_target[0]) return false;
    double n=now_sec();
    if(n-t>4 || wcscmp(last,g_download_target)) {
        t=n; wcopy(last,MAX_PATH,g_download_target);
        if(!download_dir_valid(g_download_target)) miss=true;
        else if(g_download_target[0]=='\\') miss=false;
        else { wchar_t root[4]={g_download_target[0],':','\\',0}; UINT em=SetErrorMode(SEM_FAILCRITICALERRORS); miss=!download_dir_exists(root); SetErrorMode(em); }
    }
    return miss;
}
static void download_cover_name(const Track* t,wchar_t* out) { swprintf(out,80,L"cover_%016llx.jpg",(unsigned long long)fnv64s(t->cover?t->cover:t->id)); }
static bool download_local(const char* id,wchar_t* out,int* codec=0) {
    AcquireSRWLockShared(&g_local_lock); LocalMusic* f=(LocalMusic*)g_local_music.get(id);
    if(f) { wcopy(out,MAX_PATH,f->path); if(codec) *codec=f->codec; }
    ReleaseSRWLockShared(&g_local_lock); return f && download_file_size(out);
}
static bool download_local_cover(const char* uri,wchar_t* out) {
    AcquireSRWLockShared(&g_local_lock); wchar_t* p=(wchar_t*)g_local_covers.get(uri);
    if(p) wcopy(out,MAX_PATH,p); ReleaseSRWLockShared(&g_local_lock);
    return p && download_file_size(out);
}
static void download_publish(Download* d) {
    LocalMusic* f=(LocalMusic*)xcalloc(sizeof(LocalMusic)); download_file_path(d,f->path);
    wchar_t name[80]; download_cover_name(d->track,name); download_path(name,f->cover);
    f->codec=d->codec; f->size=d->size;
    AcquireSRWLockExclusive(&g_local_lock);
    LocalMusic* old=(LocalMusic*)g_local_music.get(d->track->id); g_local_music.put(d->track->id,f); free(old);
    if(d->track->cover && download_file_size(f->cover)) {
        void* prev=g_local_covers.get(d->track->cover); g_local_covers.put(d->track->cover,xwcsdup(f->cover)); free(prev);
    }
    ReleaseSRWLockExclusive(&g_local_lock);
}
static Download* download_find(Track* t) { return t?(Download*)g_download_map.get(t->id):0; }
static bool download_ready(Track* t) { Download* d=download_find(t); return d && d->state==DL_DONE; }
static void download_json_w(Str* s,const wchar_t* w) { char* u=utf8_dup_w(w?w:L""); json_esc(s,u); free(u); }
static void download_track_json(Str* s,Track* t) {
    s->add("{\"id\":"); json_esc(s,t->id);
    if(t->full) {
        s->add(",\"title\":"); download_json_w(s,t->title); s->add(",\"version\":"); download_json_w(s,t->version);
        s->add(",\"artists\":[{\"id\":"); json_esc(s,t->artist_id); s->add(",\"name\":"); download_json_w(s,t->artists); s->add("}]");
        s->addf(",\"durationMs\":%d,\"available\":%s,\"explicit\":%s",t->dur_ms,t->available?"true":"false",t->expl?"true":"false");
    }
    s->add(",\"albums\":[{\"id\":"); json_esc(s,t->album_id); s->add(",\"title\":"); download_json_w(s,t->album);
    s->addf(",\"trackPosition\":{\"volume\":%d,\"index\":%d}}]",t->vol_idx,t->trk_idx);
    s->add(",\"coverUri\":"); json_esc(s,t->cover?t->cover:"");
    if(t->has_r128) s->addf(",\"r128\":{\"i\":%.3f,\"tp\":%.3f}",t->r128_i,t->r128_tp);
    if(t->has_fade) s->addf(",\"mixFade\":{\"inStart\":%.3f,\"inStop\":%.3f,\"outStart\":%.3f,\"outStop\":%.3f}",t->fin0,t->fin1,t->fout0,t->fout1);
    s->add("}");
}
static void download_save() {
    if(!g_download_dir[0]) return;
    Str s={}; s.addf("{\"version\":1,\"autoLikes\":%s,\"paused\":%s,\"tracks\":[",g_download_auto?"true":"false",g_download_pause?"true":"false");
    for(int i=0;i<g_downloads.n;i++) {
        Download* d=g_downloads[i]; if(i) s.add(","); s.add("{\"track\":"); download_track_json(&s,d->track);
        s.addf(",\"state\":%d,\"quality\":%d,\"codec\":%d,\"bitrate\":%d,\"size\":%llu,\"manual\":%s,\"liked\":%s,\"skipAuto\":%s,\"file\":",d->state,d->quality,d->codec,d->bitrate,(unsigned long long)d->size,d->manual?"true":"false",d->liked?"true":"false",d->skip_auto?"true":"false");
        download_json_w(&s,d->filename);
        if(d->dir && d->dir[0]) { s.add(",\"dir\":"); download_json_w(&s,d->dir); }
        s.add(",\"error\":"); json_esc(&s,d->error); s.add("}");
    }
    s.add("]}"); wchar_t path[MAX_PATH],tmp[MAX_PATH]; download_path(L"library.json",path); download_path(L"library.json.tmp",tmp);
    if(!file_write_all(tmp,s.c(),s.n) || !MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) { LOG("download manifest write failed %lu",GetLastError()); DeleteFileW(tmp); }
    s.free_();
}
static void download_use_account(const char* uid) {
    if(!uid || !uid[0] || !strcmp(uid,g_download_uid)) return;
    // Account identifiers are never accepted as filesystem paths.
    for(const char* p=uid;*p;p++) if(*p<'0'||*p>'9') return;
    download_save(); if(g_download_active) InterlockedExchange(&g_download_active->cancel,1);
    g_download_active=0; ++g_download_gen; g_downloads.clear(); download_free_map(&g_download_map,false);
    AcquireSRWLockExclusive(&g_local_lock); download_free_map(&g_local_music,true); download_free_map(&g_local_covers,true); ReleaseSRWLockExclusive(&g_local_lock);
    scopy(g_download_uid,sizeof g_download_uid,uid); g_download_auto=g_download_pause=false;
    wchar_t rootraw[MAX_PATH],root[MAX_PATH]; swprintf(rootraw,MAX_PATH,L"%s\\..\\Downloads",g_dir_cache); download_norm_dir(rootraw,root); CreateDirectoryW(root,0);
    swprintf(g_download_dir,MAX_PATH,L"%s\\%S",root,uid); CreateDirectoryW(g_download_dir,0);
    wchar_t path[MAX_PATH]; download_path(L"library.json",path); u8* raw=0; size_t len=0;
    if(file_read_all(path,&raw,&len)) {
        JDoc doc={};
        if(jparse(&doc,(char*)raw,len) && (int)jnum(jget(doc.root,"version"),0)==1) {
            g_download_auto=jbool(jget(doc.root,"autoLikes"),false); g_download_pause=jbool(jget(doc.root,"paused"),false);
            JFOR(row,jget(doc.root,"tracks")) {
                J* meta=jget(row,"track"); Track* t=track_parse(meta); if(!t || g_download_map.get(t->id)) continue;
                if(!t->full) { char al[24]; jid(jget(jat(jget(meta,"albums"),0),"id"),al,sizeof al); if(al[0]) scopy(t->album_id,sizeof t->album_id,al); }
                Download* d=(Download*)xcalloc(sizeof(Download)); d->track=t;
                d->quality=Clamp((int)jnum(jget(row,"quality"),1),0,2); d->codec=(int)jnum(jget(row,"codec"),0); d->bitrate=(int)jnum(jget(row,"bitrate"),0);
                d->manual=jbool(jget(row,"manual"),true); d->liked=jbool(jget(row,"liked"),false); d->skip_auto=jbool(jget(row,"skipAuto"),false);
                d->state=Clamp<int>((int)jnum(jget(row,"state"),DL_ERROR),DL_QUEUED,DL_REMOVED); if(d->state==DL_ACTIVE) d->state=DL_QUEUED;
                wchar_t* fn=wdup_utf8(jstr(jget(row,"file"))); if(download_safe_name(fn)) wcopy(d->filename,COUNT(d->filename),fn); free(fn);
                const char* dj=jstr(jget(row,"dir")); if(dj[0]) { wchar_t* dw=wdup_utf8(dj); if(download_dir_valid(dw) && !download_same_dir(dw,g_download_dir)) d->dir=dw; else free(dw); }
                d->size=(u64)jnum(jget(row,"size"),0); d->total=-1; scopy(d->error,sizeof d->error,jstr(jget(row,"error")));
                if(d->state==DL_DONE) {
                    u64 actual=0; download_file_path(d,path);
                    if(!d->filename[0] || (d->codec!=CODEC_MP3 && d->codec!=CODEC_FLAC) || !download_file_size(path,&actual) || actual!=d->size) {
                        d->state=DL_ERROR; scopy(d->error,sizeof d->error,"Файл удалён или повреждён — скачайте заново");
                    } else { d->bytes=d->total=(LONG64)d->size; download_publish(d); }
                }
                g_downloads.push(d); g_download_map.put(t->id,d);
            }
        }
        doc.free_(); free(raw);
    }
    download_changed();
}
static void download_suspend() {
    download_save(); g_download_network=false; if(g_download_active) InterlockedExchange(&g_download_active->cancel,1);
}
static int download_add(Track* t,int quality,bool manual=true,bool explicit_like=false) {
    if(!t || !g_download_uid[0] || (t->full&&!t->available) || is_sc(t)) return 0;
    Download* d=download_find(t);
    if(!d) { d=(Download*)xcalloc(sizeof(Download)); d->track=t; d->total=-1; g_downloads.push(d); g_download_map.put(t->id,d); }
    else {
        if(manual) d->manual=true;
        if(explicit_like) d->skip_auto=false;
        if(d->state==DL_DONE || d->state==DL_ACTIVE || d->state==DL_QUEUED) return 0;
        if(!manual && d->skip_auto) return 0;
    }
    d->manual|=manual; d->liked|=!manual; d->quality=Clamp(quality,0,2); d->state=DL_QUEUED; d->skip_auto=false; d->error[0]=0; d->cancel=0; d->bytes=0; d->total=-1;
    download_changed(); return 1;
}
static int download_many(const Vec<Track*>& tracks,int quality,bool manual=true) {
    bool batch=g_download_batch; g_download_batch=true; int n=0; for(int i=0;i<tracks.n;i++) n+=download_add(tracks[i],quality,manual);
    g_download_batch=batch; if(n) { download_save(); download_changed(); } return n;
}
static void download_remove(Download* d,bool skip_auto=true,bool persist=true) {
    if(!d) return;
    if(d->state==DL_ACTIVE) InterlockedExchange(&d->cancel,1);
    if(d->filename[0]) {
        wchar_t p[MAX_PATH]; download_file_path(d,p);
        if(download_file_size(p) && !DeleteFileW(p)) { scopy(d->error,sizeof d->error,"Не удалось удалить файл"); download_changed(); return; }
    }
    AcquireSRWLockExclusive(&g_local_lock); LocalMusic* f=(LocalMusic*)g_local_music.get(d->track->id); g_local_music.put(d->track->id,0); free(f); ReleaseSRWLockExclusive(&g_local_lock);
    d->state=DL_REMOVED; d->skip_auto=skip_auto; if(persist) download_save(); download_changed();
}
static void download_set_auto(bool on) {
    g_download_auto=on;
    if(!on) for(int i=0;i<g_downloads.n;i++) { Download* d=g_downloads[i]; if(!d->manual && (d->state==DL_QUEUED||d->state==DL_ACTIVE)) download_remove(d,false,false); }
    download_save(); download_changed();
}
static void download_set_pause(bool pause) {
    g_download_pause=pause; if(pause && g_download_active) InterlockedExchange(&g_download_active->cancel,1);
    download_save(); download_changed();
}
static void download_sync_likes(const Vec<Track*>& tracks,int quality) {
    if(!g_download_auto) return;
    download_many(tracks,quality,false);
    for(int i=0;i<g_downloads.n;i++) {
        Download* d=g_downloads[i]; if(!d->manual && d->liked && !track_liked(d->track) && (d->state==DL_QUEUED||d->state==DL_ACTIVE)) download_remove(d,false,false);
    }
    download_save();
}
struct DownloadJob : Job {
    Download* item; u32 generation; int quality,codec,bitrate; bool ok,stopped; u64 size; DWORD io_error;
    wchar_t dir[MAX_PATH], cover_dir[MAX_PATH], filename[152], part[MAX_PATH], final[MAX_PATH], cover[MAX_PATH]; char error[200]; HANDLE file; double notified; u64 space_checked;
};
static void download_make_name(Track* t,int codec,wchar_t* out,int cap) {
    wchar_t title[100]; swprintf(title,COUNT(title),L"%.38s — %.48s",t->artists?t->artists:L"Музыка",t->title?t->title:L"Трек");
    for(wchar_t* p=title;*p;p++) if(*p<32||wcschr(L"<>:\"/\\|?*",*p)) *p='_';
    int n=(int)wcslen(title); while(n>0&&(title[n-1]==' '||title[n-1]=='.')) title[--n]=0;
    swprintf(out,cap,L"%s [%016llx].%s",title,(unsigned long long)fnv64s(t->id),codec==CODEC_FLAC?L"flac":L"mp3");
}
static bool download_sink(void* ctx,const u8* p,size_t n,i64 total,int status) {
    DownloadJob* j=(DownloadJob*)ctx; Download* d=j->item;
    if(d->cancel || status!=200) return false;
    if(total>0) InterlockedExchange64(&d->total,total);
    if(j->size+n>(768ull<<20)) { scopy(j->error,sizeof j->error,"Файл слишком большой"); return false; }
    if(j->size==0 || j->size-j->space_checked>=(8ull<<20)) {
        ULARGE_INTEGER free_bytes={};
        if(GetDiskFreeSpaceExW(j->dir,&free_bytes,0,0)) {
            u64 remaining=total>0 && (u64)total>j->size?(u64)total-j->size:n;
            if(free_bytes.QuadPart<remaining+(32ull<<20)) { j->io_error=ERROR_DISK_FULL; return false; }
        }
        j->space_checked=j->size;
    }
    DWORD wrote=0;
    if(!WriteFile(j->file,p,(DWORD)n,&wrote,0) || wrote!=n) { j->io_error=GetLastError(); return false; }
    j->size+=wrote; InterlockedExchange64(&d->bytes,(LONG64)j->size); InterlockedExchange(&d->phase,2);
    double now=now_sec(); if(now-j->notified>.12) { j->notified=now; PostMessageW(g_hwnd,WM_APP_DOWNLOAD,0,0); }
    return true;
}
static bool download_audio_header(const wchar_t* path,int codec) {
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,0,OPEN_EXISTING,0,0); if(f==INVALID_HANDLE_VALUE) return false;
    u8 b[4096]; DWORD n=0; bool ok=ReadFile(f,b,sizeof b,&n,0)!=0; CloseHandle(f); if(!ok||n<32) return false;
    if(codec==CODEC_FLAC) return !memcmp(b,"fLaC",4);
    if(codec!=CODEC_MP3) return false;
    if(!memcmp(b,"ID3",3)) return true;
    for(DWORD i=0;i+2<n;i++) if(b[i]==0xff && (b[i+1]&0xe0)==0xe0 && (b[i+1]&6)!=0 && (b[i+2]&0xf0)!=0xf0 && (b[i+2]&0x0c)!=0x0c) return true;
    return false;
}
static void download_job_run(Job* jb) {
    DownloadJob* j=(DownloadJob*)jb; Download* d=j->item; Track* t=d->track; StreamInfo info={};
    if(!g_has_plus) { scopy(j->error,sizeof j->error,"Для скачивания полных треков нужен Яндекс Плюс"); return; }
    InterlockedExchange(&d->phase,1);
    if(!t->full) { Vec<Track*> ts={}; ts.push(t); bool got=ym_tracks(&ts,0,1); ts.free_(); if(!got||!t->full) { scopy(j->error,sizeof j->error,"Не удалось получить сведения о треке"); return; } }
    if(d->cancel) { j->stopped=true; return; }
    if(!t->available) { scopy(j->error,sizeof j->error,"Трек недоступен для этого аккаунта"); return; }
    // Export only an account-authorized, non-preview raw MP3/FLAC. Never decrypt protected downloads.
    bool resolved=ym_file_info(t,j->quality,&info) && !info.enc && !info.preview;
    if(!resolved) { memset(&info,0,sizeof info); resolved=ym_download_info(t,j->quality,&info); }
    if(!resolved || info.enc || info.preview || (info.codec!=CODEC_MP3&&info.codec!=CODEC_FLAC)) { scopy(j->error,sizeof j->error,"Для трека нет доступного MP3/FLAC для скачивания"); return; }
    j->codec=info.codec; j->bitrate=info.bitrate;
    download_make_name(t,info.codec,j->filename,COUNT(j->filename));
    swprintf(j->final,MAX_PATH,L"%s\\%s",j->dir,j->filename); swprintf(j->part,MAX_PATH,L"%s.part",j->final);
    for(int attempt=0;attempt<3&&!d->cancel;attempt++) {
        j->size=0; j->io_error=0; InterlockedExchange64(&d->bytes,0); InterlockedExchange64(&d->total,-1);
        j->file=CreateFileW(j->part,GENERIC_WRITE,FILE_SHARE_READ,0,CREATE_ALWAYS,FILE_FLAG_SEQUENTIAL_SCAN,0);
        if(j->file==INVALID_HANDLE_VALUE) { j->io_error=GetLastError(); break; }
        HttpRes r={}; bool ok=http_do("GET",info.url,0,0,0,&r,download_sink,j,&d->cancel,0,5000);
        bool complete=ok && r.status==200 && j->size>=4096 && (r.total<0 || j->size==(u64)r.total);
        if(complete && !FlushFileBuffers(j->file)) { j->io_error=GetLastError(); complete=false; }
        CloseHandle(j->file); j->file=0; http_free(&r);
        if(complete && download_audio_header(j->part,info.codec)) {
            if(MoveFileExW(j->part,j->final,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) { j->ok=true; break; }
            j->io_error=GetLastError(); break;
        }
        if(r.status==401||r.status==403) scopy(j->error,sizeof j->error,"Нет доступа к файлу — проверьте аккаунт и подписку");
        else if(r.status==404) scopy(j->error,sizeof j->error,"Файл трека не найден на сервере");
        if(j->io_error || d->cancel || (r.status>=400&&r.status<500&&r.status!=408&&r.status!=429)) break;
        if(attempt<2) for(int k=0;k<10&&!d->cancel;k++) Sleep(80);
    }
    if(!j->ok) {
        if(j->part[0]) DeleteFileW(j->part); j->stopped=d->cancel!=0;
        if(!j->error[0]) scopy(j->error,sizeof j->error,j->io_error==ERROR_DISK_FULL?"Недостаточно места на диске":j->io_error?"Не удалось записать файл на диск":"Загрузка прервалась — проверьте интернет и повторите");
        return;
    }
    wchar_t cn[80]; download_cover_name(t,cn); swprintf(j->cover,MAX_PATH,L"%s\\%s",j->cover_dir[0]?j->cover_dir:g_download_dir,cn);   // covers stay with the library
    if(t->cover && !download_file_size(j->cover) && !d->cancel) {
        char url[1024]; cover_url(t->cover,400,url,sizeof url); HttpRes r={};
        if(http_do("GET",url,0,0,0,&r,0,0,&d->cancel,0,5000) && r.status==200 && r.len>64 && r.len<(8u<<20)) file_write_all(j->cover,r.body,r.len);
        http_free(&r);
    }
    LOG("saved track %s: %llu bytes codec %d",t->id,(unsigned long long)j->size,j->codec);
}
static void download_job_done(Job* jb) {
    DownloadJob* j=(DownloadJob*)jb; Download* d=j->item;
    if(j->generation!=g_download_gen) { if(j->ok) DeleteFileW(j->final); return; }
    if(g_download_active==d) g_download_active=0;
    if(d->state==DL_REMOVED) { if(j->ok) DeleteFileW(j->final); }
    else if(j->ok) {
        d->state=DL_DONE; d->size=j->size; d->codec=j->codec; d->bitrate=j->bitrate; wcopy(d->filename,COUNT(d->filename),j->filename); d->bytes=d->total=(LONG64)j->size; d->error[0]=0;
        free(d->dir); d->dir=download_same_dir(j->dir,g_download_dir)?0:xwcsdup(j->dir);
        download_publish(d);
    }
    else if(j->stopped) { d->state=DL_QUEUED; d->bytes=0; d->total=-1; }
    else { d->state=DL_ERROR; scopy(d->error,sizeof d->error,j->error); if(j->io_error==ERROR_DISK_FULL) g_download_pause=true; }
    download_save(); download_changed();
}
static void download_pump() {
    if(g_download_active || g_download_pause || !g_download_network || !g_download_uid[0] || !g_has_plus) return;
    for(int i=0;i<g_downloads.n;i++) {
        Download* d=g_downloads[i]; if(d->state!=DL_QUEUED) continue;
        d->cancel=0; d->phase=1; d->bytes=0; d->total=-1; d->state=DL_ACTIVE; g_download_active=d;
        DownloadJob* j=job_new<DownloadJob>(download_job_run,download_job_done); j->item=d; j->generation=g_download_gen; j->quality=d->quality;
        wcopy(j->dir,MAX_PATH,download_target_dir()); wcopy(j->cover_dir,MAX_PATH,g_download_dir); job_submit(j,&g_pool_download); download_save(); download_changed(); break;
    }
}
static int download_count(int state) { int n=0; for(int i=0;i<g_downloads.n;i++) if(g_downloads[i]->state==state) n++; return n; }

// ---------------- moving saved files to the chosen folder ----------------
static const wchar_t* download_target_display() { return g_download_target[0]?g_download_target:g_download_dir; }   // no disk access (UI)
static int download_misplaced(const wchar_t* target) {   // saved files that live outside `target`
    int n=0;
    for(int i=0;i<g_downloads.n;i++) { Download* d=g_downloads[i]; if(d->state==DL_DONE && !download_same_dir(download_dir_of(d),target)) n++; }
    return n;
}
struct MoveItem { Download* d; wchar_t from[MAX_PATH], to[MAX_PATH]; bool ok; };
struct DownloadMoveJob : Job { Vec<MoveItem*> items; wchar_t target[MAX_PATH]; u32 generation; int moved, failed; DWORD err; };
static bool g_download_moving; static void (*g_download_moved_hook)(int moved,int failed);
static void download_move_run(Job* jb) {
    DownloadMoveJob* j=(DownloadMoveJob*)jb;
    for(int i=0;i<j->items.n;i++) {
        MoveItem* m=j->items[i]; u64 a=0,b=0;
        if(!download_file_size(m->from,&a)) { m->ok=download_file_size(m->to,&b); if(m->ok) j->moved++; else j->failed++; continue; }   // already there / gone
        if(download_file_size(m->to,&b) && a==b) { DeleteFileW(m->from); m->ok=true; j->moved++; continue; }   // identical copy exists
        m->ok=MoveFileExW(m->from,m->to,MOVEFILE_COPY_ALLOWED|MOVEFILE_WRITE_THROUGH|MOVEFILE_REPLACE_EXISTING)!=0;
        if(m->ok) j->moved++; else { j->failed++; j->err=GetLastError(); LOG("move %ls failed %lu",m->from,j->err); }
    }
}
static void download_move_done(Job* jb) {
    DownloadMoveJob* j=(DownloadMoveJob*)jb; g_download_moving=false;
    if(j->generation==g_download_gen) {
        for(int i=0;i<j->items.n;i++) {
            MoveItem* m=j->items[i]; Download* d=m->d;
            if(m->ok && g_downloads.find(d)>=0) { free(d->dir); d->dir=download_same_dir(j->target,g_download_dir)?0:xwcsdup(j->target); if(d->state==DL_DONE) download_publish(d); }
        }
        download_save(); download_changed();
        if(g_download_moved_hook) g_download_moved_hook(j->moved,j->failed);
    }
    for(int i=0;i<j->items.n;i++) free(j->items[i]); j->items.free_();
}
static DownloadMoveJob* download_move_prepare(const wchar_t* target) {   // the files to move into `target`, or 0 when nothing to do
    DownloadMoveJob* j=job_new<DownloadMoveJob>(download_move_run,download_move_done);
    wcopy(j->target,MAX_PATH,target); j->generation=g_download_gen;
    for(int i=0;i<g_downloads.n;i++) {
        Download* d=g_downloads[i]; if(d->state!=DL_DONE || !d->filename[0] || download_same_dir(download_dir_of(d),target)) continue;
        MoveItem* m=(MoveItem*)xcalloc(sizeof(MoveItem)); m->d=d; download_file_path(d,m->from); swprintf(m->to,MAX_PATH,L"%s\\%s",target,d->filename);
        j->items.push(m);
    }
    if(!j->items.n) { j->items.free_(); free(j); return 0; }
    return j;
}
static DownloadMoveJob* download_move_start() {   // returns the job (counts arrive through the done hook) or 0
    if(g_download_moving) return 0;
    DownloadMoveJob* j=download_move_prepare(download_target_dir());
    if(j) { g_download_moving=true; job_submit(j,&g_pool_download); }
    return j;
}
// delete the selected records (files of saved tracks, queue entries otherwise); returns how many
static int download_remove_selected(int* files) {
    int n=0,f=0; bool batch=g_download_batch; g_download_batch=true;
    for(int i=0;i<g_downloads.n;i++) {
        Download* d=g_downloads[i]; if(!d->sel) continue; d->sel=false;
        if(d->state==DL_REMOVED) continue;
        bool ready=d->state==DL_DONE; download_remove(d,true,false);
        if(d->state==DL_REMOVED) { n++; if(ready) f++; }
    }
    g_download_batch=batch; download_save(); download_changed();
    if(files) *files=f; return n;
}
