// Plavno — saved music and the live download queue.
#pragma once
static int g_download_filter;
static Vec<Track*> g_download_ready_tracks;
static u32 g_download_ready_revision=~0u;
static void download_refresh_ready() {
    if(g_download_ready_revision==g_download_revision) return;
    g_download_ready_revision=g_download_revision; g_download_ready_tracks.clear();
    for(int i=0;i<g_downloads.n;i++) if(g_downloads[i]->state==DL_DONE) g_download_ready_tracks.push(g_downloads[i]->track);
}
static void download_size_text(wchar_t* out,int cap,u64 n) {
    if(n>=(1ull<<30)) swprintf(out,cap,L"%.2f ГБ",n/1073741824.0);
    else swprintf(out,cap,L"%.1f МБ",n/1048576.0);
}
static void download_open_folder(Download* d=0) {
    if(d && d->state==DL_DONE) {
        wchar_t p[MAX_PATH],args[MAX_PATH+32]; download_file_path(d,p); swprintf(args,COUNT(args),L"/select,\"%s\"",p);
        ShellExecuteW(g_hwnd,L"open",L"explorer.exe",args,0,SW_SHOWNORMAL);
    } else ShellExecuteW(g_hwnd,L"open",download_target_dir(),0,0,SW_SHOWNORMAL);
}
// ---------------- download folder ----------------
#ifdef __linux__
// Native folder chooser through the desktop's helper (zenity → kdialog → yad); the window keeps repainting meanwhile.
static bool g_pick_missing;
static bool pick_folder(wchar_t* out,const wchar_t* initial,const wchar_t* title) {
    char* t=pl_u8(title); char* ini=pl_path(initial?initial:L"");
    const char* home=getenv("HOME"); char start[3*MAX_PATH+4];
    snprintf(start,sizeof start,"%s/",ini[0]?ini:(home?home:"/"));
    char targ[640]; snprintf(targ,sizeof targ,"--title=%s",t);
    char farg[3*MAX_PATH+16]; snprintf(farg,sizeof farg,"--filename=%s",start);
    const char* zen[]={"zenity","--file-selection","--directory",targ,farg,0};
    const char* kd[]={"kdialog","--getexistingdirectory",start,"--title",t,0};
    const char* yad[]={"yad","--file","--directory",targ,farg,0};
    const char* const* tries[]={zen,kd,yad}; bool ok=false, ran=false;
    for(int i=0;i<3 && !ran;i++) {
        int st=-1; char* r=pl_win_run_capture(tries[i],&st);
        if(!r || st<0) { free(r); continue; }          // helper not installed: try the next one
        ran=true; size_t n=strlen(r); while(n && (r[n-1]=='\n'||r[n-1]=='\r')) r[--n]=0;
        if(st==0 && n>1 && r[0]=='/') { while(n>1 && r[n-1]=='/') r[--n]=0; ok=pl_app_path(r,out,MAX_PATH)>0; }
        free(r);
    }
    g_pick_missing=!ran; free(t); free(ini); return ok;
}
#else
static bool pick_folder(wchar_t* out,const wchar_t* initial,const wchar_t* title) {
    IFileOpenDialog* dlg=0; bool ok=false;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,0,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg))) || !dlg) return false;
    DWORD o=0; dlg->GetOptions(&o); dlg->SetOptions(o|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_NOCHANGEDIR);
    dlg->SetTitle(title); dlg->SetOkButtonLabel(L"Выбрать папку");
    if(initial && initial[0]) { IShellItem* si=0; if(SUCCEEDED(SHCreateItemFromParsingName(initial,0,IID_PPV_ARGS(&si))) && si) { dlg->SetFolder(si); si->Release(); } }
    if(SUCCEEDED(dlg->Show(g_hwnd))) {
        IShellItem* r=0;
        if(SUCCEEDED(dlg->GetResult(&r)) && r) { PWSTR p=0; if(SUCCEEDED(r->GetDisplayName(SIGDN_FILESYSPATH,&p)) && p) { wcopy(out,MAX_PATH,p); CoTaskMemFree(p); ok=true; } r->Release(); }
    }
    dlg->Release(); return ok;
}
#endif
static bool download_folder_writable(const wchar_t* dir) {
    wchar_t probe[MAX_PATH]; swprintf(probe,MAX_PATH,L"%s\\.plavno-write-test",dir);
    HANDLE h=CreateFileW(probe,GENERIC_WRITE,0,0,CREATE_ALWAYS,FILE_ATTRIBUTE_HIDDEN|FILE_FLAG_DELETE_ON_CLOSE,0);
    if(h==INVALID_HANDLE_VALUE) return false; CloseHandle(h); return true;
}
static void download_moved(int moved,int failed) {
    wchar_t m[160];
    if(failed) swprintf(m,COUNT(m),L"Перенесено %d, не удалось %d — файлы заняты или нет места",moved,failed);
    else swprintf(m,COUNT(m),L"Перенесено в новую папку: %d %s",moved,plural_ru(moved,L"трек",L"трека",L"треков"));
    toast(m,failed?I_X:I_FOLDER,failed!=0,3.4);
}
static void download_move_ask() {
    g_download_moved_hook=download_moved;
    if(download_move_start()) toast(L"Переносим скачанные треки…",I_FOLDER); else if(g_download_moving) toast(L"Перенос уже идёт",I_FOLDER);
}
static void download_set_folder(const wchar_t* p) {   // p = "" resets to the standard folder
    if(p[0] && download_same_dir(p,g_download_dir)) p=L"";
    wcopy(S.dl_dir,MAX_PATH,p); settings_changed();
    int n=download_misplaced(download_target_display());
    if(!p[0]) toast(n?L"Снова стандартная папка. Уже скачанные можно перенести обратно":L"Треки снова сохраняются в стандартную папку",I_FOLDER,false,3.2);
    else toast(n?L"Новые треки будут сохраняться сюда. Уже скачанные можно перенести":L"Новые треки будут сохраняться в эту папку",I_FOLDER,false,3.2);
}
static void download_choose_folder() {
    wchar_t p[MAX_PATH]=L"";
    if(!pick_folder(p,download_target_display(),L"Куда сохранять скачанные треки")) {
#ifdef __linux__
        if(g_pick_missing) toast(L"Для выбора папки установите zenity или kdialog",I_X,true,3.4);
#endif
        return;
    }
    if(!download_dir_valid(p)) { toast(L"Эту папку нельзя использовать — выберите папку на диске",I_X,true,3.2); return; }
    if(!download_folder_writable(p)) { toast(L"Нет прав на запись в эту папку",I_X,true,3.2); return; }
    download_set_folder(p);
}
// short form of a long path for one line: "D:\…\Music\Plavno"
static void path_short(const wchar_t* p,wchar_t* out,int cap,int keep) {
    int n=(int)wcslen(p); if(n<=keep) { wcopy(out,cap,p); return; }
    const wchar_t* tail=p+n-(keep-8); const wchar_t* sl=wcschr(tail,'\\'); if(sl) tail=sl;
    swprintf(out,cap,L"%.3s…%s",p,tail);
}
static bool download_filter_matches(Download* d) {
    if(d->state==DL_REMOVED) return false;
    return g_download_filter==0 || (g_download_filter==1&&d->state==DL_DONE) || (g_download_filter==2&&(d->state==DL_QUEUED||d->state==DL_ACTIVE)) || (g_download_filter==3&&d->state==DL_ERROR);
}
static bool g_dl_select, g_dl_confirm; static int g_dl_anchor=-1;
static int download_sel_count() { int n=0; for(int i=0;i<g_downloads.n;i++) if(g_downloads[i]->sel && g_downloads[i]->state!=DL_REMOVED) n++; return n; }
static void download_sel_clear() { for(int i=0;i<g_downloads.n;i++) g_downloads[i]->sel=false; g_dl_anchor=-1; g_dl_confirm=false; }
static void download_row(Download* d,Rect r,int vi,Vec<Download*>* vis) {
    Track* t=d->track; u64 id=IDp(d,824); int f=ui_button(id,r);
    float hv=hover_t(id,f&B_HOVER); bool ready=d->state==DL_DONE;
    float sk=anim(ID("dl_selmode"),g_dl_select?1.f:0.f,.3f,.85f);
    GlassStyle st=glass_style(GS_CHIP); st.tint=mix_col(0x26201F28u,0x443E374Fu,hv); st.shadow=0; st.rim=.65f;
    if(d->sel && g_dl_select) st.tint=mix_col(0x3A6F5FD0u,0x4C8070E0u,hv);
    glass_rrect(r,20,st);
    if(g_dl_select && (f&B_CLICK)) {   // select mode: click toggles, Shift+click selects a range
        if(ui.shift && g_dl_anchor>=0 && g_dl_anchor<vis->n) { int a=Min(g_dl_anchor,vi),b=Max(g_dl_anchor,vi); for(int k=a;k<=b;k++) (*vis)[k]->sel=true; }
        else { d->sel=!d->sel; g_dl_anchor=vi; }
        g_dl_confirm=false; request_redraw();
    }
    if(sk>.01f) {
        Rect cb={r.x+16,r.cy()-13,26,26}; float on=anim(IDp(d,825),d->sel?1.f:0.f,.25f,.8f);
        push_alpha(sk);
        fill_rrect(cb,9,mix_col(0x22FFFFFFu,C_LAV,on)); stroke_rrect(cb,9,with_a(0xFFFFFFFFu,.35f*(1-on)),1.4f);
        if(on>.05f) icon(I_CHECK,cb.cx(),cb.cy(),16,with_a(0xFF1E1A2Eu,on),false,2.6f);
        pop_alpha();
        r.x+=44*sk; r.w-=44*sk;
    }
    Rect cover={r.x+16,r.cy()-23,46,46};
    if(t->cover) draw_img(img_req(t->cover,46),cover,11);
    else { GlassStyle cs=glass_style(GS_CLEAR); cs.tint=SK(lav, 0x28); glass_rrect(cover,11,cs); icon(I_MUSIC,cover.cx(),cover.cy(),20,C_LAV2); }
    if(ready && hv>.03f && !g_dl_select) { GlassStyle play=glass_style(GS_CLEAR); play.tint=0x50302A40u; glass_rrect(cover,11,play,hv); icon(I_PLAY,cover.cx()+1,cover.cy(),19,with_a(C_TXT,hv)); }
    float tx=r.x+78, tw=Max(140.f,r.w-414);
    if(t->full) {
        wchar_t title[300]; track_subtitle(t,title,COUNT(title));
        text(F_BODYB,title,tx,r.y+14,tw,20,C_TXT); text(F_SMALL,t->artists,tx,r.y+37,tw,18,C_TXT2);
    } else { text(F_BODYB,L"Получаем название трека…",tx,r.y+14,tw,20,C_TXT2); text(F_SMALL,L"Метаданные появятся при подключении",tx,r.y+37,tw,18,C_TXT3); }
    wchar_t state[128]=L""; u32 color=C_TXT2;
    if(ready) {
        wchar_t size[32],codec[40]; download_size_text(size,COUNT(size),d->size);
        if(d->codec==CODEC_FLAC) wcopy(codec,COUNT(codec),L"FLAC"); else if(d->bitrate) swprintf(codec,COUNT(codec),L"MP3 · %d",d->bitrate); else wcopy(codec,COUNT(codec),L"MP3");
        swprintf(state,COUNT(state),L"%s · %s",codec,size); color=C_LAV2;
        icon(I_CHECK,r.r()-314,r.y+25,14,C_LAV2);
    } else if(d->state==DL_ACTIVE) {
        LONG64 bytes=InterlockedCompareExchange64(&d->bytes,0,0),total=InterlockedCompareExchange64(&d->total,0,0);
        if(d->phase==1) wcopy(state,COUNT(state),L"Подготовка…");
        else if(total>0) swprintf(state,COUNT(state),L"Скачивание · %.0f %%",100.0*bytes/total);
        else { wchar_t size[32]; download_size_text(size,COUNT(size),(u64)Max<LONG64>(0,bytes)); swprintf(state,COUNT(state),L"Скачивание · %s",size); }
        float k=total>0?sat((float)((double)bytes/total)):0;
        Rect bar={tx,r.b()-10,r.w-190,3}; fill_rrect(bar,1.5f,0x20FFFFFFu);
        if(k>0) fill_rrect({bar.x,bar.y,Max(3.f,bar.w*k),bar.h},1.5f,C_LAV2);
        ui_wake_in(.2);
    } else if(d->state==DL_QUEUED) wcopy(state,COUNT(state),g_download_pause?L"На паузе":!g_has_plus?L"Требуется Яндекс Плюс":g_session_offline?L"Ждёт подключения":L"В очереди");
    else { wcopy(state,COUNT(state),L"Не скачано"); color=C_ERR; }
    text(F_SMALLB,state,r.r()-300,r.y+15,192,20,color);
    if(d->state==DL_ERROR) { wchar_t* msg=wdup_utf8(d->error); text(F_SMALL,msg,r.r()-316,r.y+37,212,18,C_TXT3); free(msg); }
    else if(ready) text(F_SMALL,L"Доступен без интернета",r.r()-300,r.y+37,192,18,C_TXT3);
    else text(F_SMALL,d->manual?L"Добавлено вами":L"Из «Мне нравится»",r.r()-300,r.y+37,192,18,C_TXT3);
    bool acted=g_dl_select;
    if(g_dl_select) { if(f&B_RCLICK) menu_open_track(t,ui.mx,ui.my); return; }
    if(ready) { if(gbtn(IDi(id,1),{r.r()-94,r.cy()-19,38,38},I_FOLDER,C_TXT2,17)) { download_open_folder(d); acted=true; } }
    else if(d->state==DL_ERROR) {
        if(gbtn(IDi(id,2),{r.r()-94,r.cy()-19,38,38},I_REFRESH,C_LAV2,18)) {
            if(downloads_allowed()) { download_add(t,S.quality,true); download_save(); } acted=true;
        }
    }
    if(gbtn(IDi(id,3),{r.r()-48,r.cy()-19,38,38},ready?I_TRASH:I_X,C_TXT3,17)) {
        download_remove(d); toast(ready?L"Удалён только скачанный файл":L"Загрузка убрана из очереди",I_DOWNLOAD); acted=true;
    }
    if(f&B_RCLICK) menu_open_track(t,ui.mx,ui.my);
    if(ready && !acted && (f&B_CLICK) && ui.hot!=IDi(id,1) && ui.hot!=IDi(id,3)) {
        EngState es=fes(); if(es.track==t) play_pause();
        else { int i=g_download_ready_tracks.find(t); if(i>=0) q_set(&g_download_ready_tracks,i,L"Скачанное",false); }
    }
}
static void page_downloads(Rect area) {
    download_refresh_ready();
    Scroll* sc; u64 sid=page_scroll_id(); float off=scroll_begin(sid,area,&sc);
    g_hdr.title=L"Загрузки"; g_hdr.scroll=off;
    float x,w; content_col(area,1120,&x,&w); float y=area.y-off+TOP_H;
    large_title(L"Загрузки",x+4,y,w-540);
    if(pill_btn(ID("dl_folder"),{x+w-174,y+4,174,42},L"Открыть папку",I_EXT)) download_open_folder();
    if(pill_btn(ID("dl_choose"),{x+w-174-12-176,y+4,176,42},L"Сменить папку",I_FOLDER)) download_choose_folder();
    if(g_session_offline && pill_btn(ID("dl_connect"),{x+w-174-12-176-12-160,y+4,160,42},L_.busy?L"Проверяем…":L"Подключиться",I_REFRESH,false,!L_.busy)) reconnect_session();
    int ready=download_count(DL_DONE),pending=download_count(DL_QUEUED)+download_count(DL_ACTIVE),errors=download_count(DL_ERROR);
    u64 bytes=0; for(int i=0;i<g_downloads.n;i++) if(g_downloads[i]->state==DL_DONE) bytes+=g_downloads[i]->size;
    wchar_t size[40],sub[200]; download_size_text(size,COUNT(size),bytes);
    swprintf(sub,COUNT(sub),L"%s%d %s на устройстве · %s · в очереди %d",g_session_offline?L"Офлайн · ":L"",ready,plural_ru(ready,L"трек",L"трека",L"треков"),size,pending);
    text(F_SMALL,sub,x+5,y+54,w,22,C_TXT2);
    {   // where files go + offer to gather files saved elsewhere
        static u32 rev=~0u; static wchar_t last[MAX_PATH]; static int misplaced;
        const wchar_t* tgt=download_target_display();
        if(rev!=g_download_revision || wcscmp(last,tgt)) { rev=g_download_revision; wcopy(last,MAX_PATH,tgt); misplaced=download_misplaced(tgt); }
        wchar_t ps[MAX_PATH],line[MAX_PATH+64]; path_short(tgt,ps,COUNT(ps),70);
        bool off=download_target_offline();
        if(off) { wchar_t ds[MAX_PATH]; path_short(g_download_dir,ds,COUNT(ds),48); swprintf(line,COUNT(line),L"Папка %s недоступна — новые треки сохраняются в %s",ps,ds); }
        else swprintf(line,COUNT(line),L"Папка: %s%s",ps,S.dl_dir[0]?L"":L" (стандартная)");
        float lw=Min(w-10,text_w(F_SMALL,line)+4);
        icon(I_FOLDER,x+12,y+87,14,off?C_ERR:C_TXT3); text(F_SMALL,line,x+26,y+76,lw,22,off?C_ERR:C_TXT3);
        if(off) ui_wake_in(4.0);
        float bx=x+26+lw+12;
        if(misplaced>0 && !g_download_moving && !off) {
            wchar_t mv[80]; swprintf(mv,COUNT(mv),L"Перенести сюда уже скачанные (%d)",misplaced);
            float bw=text_w(F_SMALLB,mv)+24; Rect br={bx,y+74,bw,26};
            int bf=ui_button(ID("dl_move"),br); float bh=hover_t(ID("dl_move"),bf&B_HOVER);
            fill_rrect(br,13,with_a(SK(lav, 0x30),.6f+.4f*bh)); text(F_SMALLB,mv,br.x,br.y,br.w,br.h,C_LAV2,AL_C);
            if(bf&B_CLICK) download_move_ask();
        } else if(g_download_moving) { spinner(bx+8,y+87,6,C_LAV2); text(F_SMALL,L"Переносим файлы…",bx+20,y+76,200,22,C_LAV2); ui_wake_in(.2); }
    }
    y+=110;
    Rect panel={x,y,w,138}; GlassStyle st=glass_style(GS_PANEL); st.tint=0x66272434u; st.frost=.60f; st.shadow=.16f; st.rim=.9f;
    glass_rrect(panel,26,st);
    text(F_H3,L"Музыка всегда с вами",x+24,y+18,w-424,26,C_TXT);
    text(F_SMALL,L"Слушайте сохранённые треки без сети",x+24,y+49,w-424,20,C_TXT2);
    text(F_BODYB,L"Автоскачивание лайков",panel.r()-356,y+18,260,24,C_TXT);
    text(F_SMALL,L"Скачанное не удаляется при снятии лайка",panel.r()-356,y+44,278,20,C_TXT2);
    bool auto_dl=g_download_auto;
    if(toggle(ID("dl_auto"),{panel.r()-84,y+22,64,36},&auto_dl)) {
        if(!auto_dl || downloads_allowed()) {
            download_set_auto(auto_dl);
            if(auto_dl) { List* likes=list_load("likes",LJ_LIKES,"","",0,true); if(likes->tracks.n) download_sync_likes(likes->tracks,S.quality); toast(L"Лайкнутые будут скачиваться автоматически",I_HEART); }
        }
    }
    if(pill_btn(ID("dl_play"),{x+24,y+84,144,40},L"Слушать",I_PLAY,true,ready>0)) q_set(&g_download_ready_tracks,0,L"Скачанное",false);
    if(pill_btn(ID("dl_pause"),{x+180,y+84,164,40},g_download_pause?L"Продолжить":L"Пауза загрузок",g_download_pause?I_PLAY:I_PAUSE,false,pending>0||g_download_pause)) download_set_pause(!g_download_pause);
    if(pill_btn(ID("dl_sync"),{x+356,y+84,184,40},L"Обновить лайки",I_REFRESH,false,!g_session_offline)) { list_load("likes",LJ_LIKES,"","",0,true); toast(L"Обновляем список лайкнутых",I_REFRESH); }
    if(w>960) text(F_SMALL,L"Файлы MP3 / FLAC · исходное качество",x+w-350,y+94,324,20,C_TXT3,AL_R);
    y+=162;
    static const wchar_t* filters[]={L"Все",L"Скачано",L"В очереди",L"Ошибки"};
    if(segmented(ID("dl_filter"),{x,y,Min(500.f,w-340),42},filters,4,&g_download_filter)) g_dl_anchor=-1;
    // Completed and queued tracks retain insertion order, including album order.
    Vec<Download*> vis={}; for(int i=0;i<g_downloads.n;i++) if(download_filter_matches(g_downloads[i])) vis.push(g_downloads[i]);
    if(!g_dl_select) {
        if(errors>0 && w>860) { wchar_t e[64]; swprintf(e,COUNT(e),L"Ошибок: %d",errors); text(F_SMALL,e,x+w-330,y,174,42,C_ERR,AL_R); }
        if(pill_btn(ID("dl_select"),{x+w-140,y,140,42},L"Выбрать",I_CHECK,false,vis.n>0)) { g_dl_select=true; download_sel_clear(); }
    }
    y+=62;
    if(g_dl_select) {   // selection bar: count, select all / none, delete with an inline confirmation
        int nsel=download_sel_count();
        for(int k=0;k<ui.nkeys;k++) { if(ui.keys[k]==VK_ESCAPE && !ui.focus) { if(g_dl_confirm) g_dl_confirm=false; else { g_dl_select=false; download_sel_clear(); } } else if(ui.ctrl && ui.keys[k]=='A' && !ui.focus) { for(int i=0;i<vis.n;i++) vis[i]->sel=true; } else if(ui.keys[k]==VK_DELETE && !ui.focus && !g_dl_confirm && download_sel_count()>0) g_dl_confirm=true; }
        Rect bar={x,y,w,58}; GlassStyle bs=glass_style(GS_PANEL); bs.tint=g_dl_confirm?0x70402434u:0x66302A44u; bs.shadow=.14f; glass_rrect(bar,22,bs);
        float bx=bar.r()-12;
        if(g_dl_confirm) {
            wchar_t q[200]; int files=0; for(int i=0;i<g_downloads.n;i++) if(g_downloads[i]->sel && g_downloads[i]->state==DL_DONE) files++;
            swprintf(q,COUNT(q),L"Удалить %d %s?%s",nsel,plural_ru(nsel,L"трек",L"трека",L"треков"),files?L" Файлы будут стёрты с диска.":L"");
            text(F_BODYB,q,bar.x+20,bar.y,bar.w-330,bar.h,C_TXT);
            if(pill_btn(ID("dl_sel_no"),{bx-120,bar.y+9,120,40},L"Отмена")) g_dl_confirm=false;
            if(pill_btn(ID("dl_sel_yes"),{bx-120-12-150,bar.y+9,150,40},L"Удалить",I_TRASH,true)) {
                int f=0,n=download_remove_selected(&f); g_dl_confirm=false; wchar_t m[160];
                swprintf(m,COUNT(m),L"Удалено: %d %s%s",n,plural_ru(n,L"трек",L"трека",L"треков"),f?L" · файлы стёрты с диска":L"");
                toast(m,I_TRASH); g_dl_anchor=-1;
                if(!download_count(DL_DONE)&&!download_count(DL_QUEUED)&&!download_count(DL_ERROR)&&!download_count(DL_ACTIVE)) g_dl_select=false;
            }
        } else {
            wchar_t c[64]; if(nsel) swprintf(c,COUNT(c),L"Выбрано: %d",nsel); else wcopy(c,COUNT(c),L"Отметьте треки");
            text(F_BODYB,c,bar.x+20,bar.y,180,bar.h,nsel?C_TXT:C_TXT2);
            if(pill_btn(ID("dl_sel_done"),{bx-120,bar.y+9,120,40},L"Готово")) { g_dl_select=false; download_sel_clear(); }
            wchar_t dl[48]; if(nsel) swprintf(dl,COUNT(dl),L"Удалить (%d)",nsel); else wcopy(dl,COUNT(dl),L"Удалить");
            if(pill_btn(ID("dl_sel_del"),{bx-120-12-168,bar.y+9,168,40},dl,I_TRASH,true,nsel>0)) g_dl_confirm=true;
            bool all=nsel>0; for(int i=0;i<vis.n && all;i++) if(!vis[i]->sel) all=false;
            if(pill_btn(ID("dl_sel_all"),{bx-120-12-168-12-170,bar.y+9,170,40},all?L"Снять выбор":L"Выбрать все",all?I_X:I_CHECK,false,vis.n>0)) { for(int i=0;i<vis.n;i++) vis[i]->sel=!all; g_dl_anchor=-1; }
            if(w>900) text(F_SMALL,w>1060?L"Shift — диапазон · Ctrl+A — все · Delete — удалить":L"Shift — выбрать диапазон",bar.x+200,bar.y,bx-120-12-168-12-170-bar.x-216,bar.h,C_TXT3);
        }
        y+=74;
    }
    int visible=0;
    for(int i=0;i<vis.n;i++) {
        Rect row={x,y,w,76}; if(row.b()>=area.y && row.y<=area.b()) download_row(vis[i],row,i,&vis); y+=86; visible++;
    }
    vis.free_();
    if(!visible) {
        const wchar_t* title=L"Ваша музыка — даже без сети";
        const wchar_t* sub=L"Скачайте трек через стрелку или меню, а альбом — кнопкой «Скачать альбом»";
        int ic=I_DOWNLOAD;
        if(g_download_filter==3) { title=L"Ошибок нет"; sub=L"Здесь появятся треки, которые не удалось скачать"; ic=I_CHECK; }
        else if(g_download_filter==2) { title=L"Очередь пуста"; sub=L"Можно добавить новые треки или скачать альбом целиком"; ic=I_CHECK; }
        else if(g_download_filter==1) title=L"Пока ничего не скачано";
        empty_state({x,y+20,w,210},ic,title,sub); y+=250;
    }
    y+=CAP_H+56; scroll_end(sid,area,sc,y-(area.y-off));
}
