// Quiet social drawer: music remains the primary screen. No publication without consent.
#pragma once
#ifndef __linux__
static bool act_profile_ui,act_friends_ui,act_recovery_copy_confirm,act_restore_confirm;
static u32 act_ui_rev;static TextBuf act_nick_ui,act_friend_ui,act_invite_ui;
static void activity_profile_controls(float x,float* yy,float w){
    float y=*yy;
    if(act_ui_rev!=act_rev){tb_set(&act_nick_ui,act_created?act_name:L"");act_ui_rev=act_rev;}
    text(F_H3,act_created?L"Профиль Plavno":L"Создать профиль",x,y,w,28,C_TXT);y+=35;
    text(F_SMALL,L"Без почты и пароля · отдельно от аккаунта Яндекса",x,y,w,22,C_TXT2);y+=30;
    textfield(ID("act_nick"),{x,y,w,44},&act_nick_ui,L"Как тебя называть?",I_USER);y+=54;
    if(pill_btn(ID("act_save_name"),{x,y,act_created?144.f:190.f,40},act_created?L"Сохранить ник":L"Создать профиль",I_CHECK,true)){
        if(activity_create_profile(act_nick_ui.s)){ui.focus=0;toast(L"Профиль сохранён. Видимость выключена.",I_USER);}
        else toast(L"Нужен ник от 1 до 48 символов и доступ к сохранению",I_X,true);
    }y+=54;
    if(act_created){
        wchar_t code[112];swprintf(code,112,L"Код друга · %.6hs…%.6hs",act_id,act_id+26);text(F_SMALL,code,x,y,w-160,40,C_TXT2);
        if(pill_btn(ID("act_code"),{x+w-150,y,150,40},L"Мой код",I_COPY)){wchar_t v[100];swprintf(v,100,L"plavno://user/%hs",act_id);clip_set(v);toast(L"Публичный код скопирован — его можно отправить другу",I_COPY);}y+=54;
        text(F_BODYB,L"Кто видит активность",x,y,w,24,C_TXT);y+=30;
        static const wchar_t* labels[]={L"Никто",L"Друзья",L"Все"};int v=act_visibility;
        if(segmented(ID("act_visibility"),{x,y,w,42},labels,3,&v)){act_visibility=v;activity_changed();}y+=50;
        text(F_SMALL,act_visibility==0?L"Треки скрыты. Чужие открытые эфиры смотреть можно.":act_visibility==1?L"Видят только взаимно добавленные друзья.":L"Ник и текущий трек видны всем в Эфире.",x,y,w,36,C_TXT2);y+=43;
        text(F_BODYB,L"Разрешить присоединение",x,y,w-80,36,C_TXT);
        if(toggle(ID("act_allow_join"),{x+w-64,y,64,36},&act_allow))activity_changed();y+=44;
        text(F_SMALL,L"Публикация и вход в комнату — разные разрешения.",x,y,w,26,C_TXT3);y+=36;
        text(F_H3,L"Восстановление",x,y,w,28,C_TXT);y+=34;
        text(F_SMALL,L"Ключ даёт доступ к профилю. Не отправляй его другу.\nСохраняет ник и список друзей на момент копирования.",x,y,w,44,C_TXT2);y+=52;
        if(pill_btn(ID("act_backup"),{x,y,w,40},act_recovery_copy_confirm?L"Понимаю · скопировать секретный ключ":L"Скопировать ключ восстановления",I_KEY,false,act_saved)){
            if(!act_recovery_copy_confirm)act_recovery_copy_confirm=true;
            else{char* s=activity_profile_export();if(s){wchar_t* v=wdup_utf8(s);clip_set(v);SecureZeroMemory(v,wcslen(v)*sizeof(wchar_t));free(v);SecureZeroMemory(s,strlen(s));free(s);toast(L"Секретный ключ в буфере. Сохрани его в безопасном месте.",I_KEY);}act_recovery_copy_confirm=false;}
        }y+=52;
    }
    if(pill_btn(ID("act_restore"),{x,y,w,40},act_restore_confirm?L"Подтвердить замену · вставить ключ":L"Восстановить профиль из буфера",I_KEY)){
        if(!act_restore_confirm)act_restore_confirm=true;
        else{wchar_t* v=clip_get();char* u=v?utf8_dup_w(v):0;bool ok=activity_profile_restore(u);if(u){SecureZeroMemory(u,strlen(u));free(u);}if(v){SecureZeroMemory(v,wcslen(v)*sizeof(wchar_t));free(v);}act_restore_confirm=false;
            if(ok){act_ui_rev=0;act_recovery_copy_confirm=false;toast(L"Профиль восстановлен. Видимость и присоединение выключены.",I_CHECK);}
            else toast(L"Неверный ключ или не удалось сохранить профиль. Старый профиль сохранён.",I_X,true);
        }
    }y+=49;
    text(F_SMALL,act_restore_confirm?L"Заменит локальный профиль и отключит текущую комнату.\nСначала сохрани ключ своего профиля. Для отмены закрой панель.":L"Это перенос профиля, а не синхронизация нескольких ПК.\nМузыкальные аккаунты в ключ не входят.",x,y,w,44,C_TXT3);y+=56;
    *yy=y;
}
static void activity_draw_content(Rect view){
    Scroll* sc;float off=scroll_begin(ID("ether_drawer_scroll"),view,&sc);float x=view.x+18,w=view.w-42,y=view.y+12-off;
    if(room_follow||room_thread||act_join_busy){
        Rect card={x,y,w,138};glass_rrect(card,18,glass_style(GS_PANEL));
        wchar_t status[150];if(room_follow&&room_activity_follow&&act_follow_name[0])swprintf(status,150,L"Слушаешь с %s",act_follow_name);else wcopy(status,150,room_follow?L"Слушаешь вместе":room_thread?L"Ты — ведущий":L"Подключаемся…");
        text(F_BODYB,status,x+16,y+10,w-32,28,C_TXT);
        text(F_SMALL,room_failures?L"Нет связи · переподключаемся":room_follow?L"Громкость твоя · треки выбирает ведущий":L"Комната активна, пока ты онлайн",x+16,y+40,w-32,25,C_TXT2);
        if(pill_btn(ID("act_disconnect"),{x+16,y+80,w-32,40},room_thread?L"Завершить эфир":L"Отключиться",I_X,true)){
            activity_leave();toast(L"Ты отключился. Плеером снова управляешь ты.",I_USER);
        }y+=152;
    }
    float gap=8,bw=(w-gap*2)/3;
    if(pill_btn(ID("act_profile_toggle"),{x,y,bw,38},L"Профиль",I_USER,act_profile_ui)){act_profile_ui=!act_profile_ui;act_restore_confirm=act_recovery_copy_confirm=false;}
    wchar_t fl[48];swprintf(fl,48,L"Друзья · %d",act_nf);
    if(pill_btn(ID("act_friends_toggle"),{x+bw+gap,y,bw,38},fl,I_USER,act_friends_ui)){act_friends_ui=!act_friends_ui;}
    if(pill_btn(ID("act_refresh"),{x+(bw+gap)*2,y,bw,38},L"Обновить",I_REFRESH,false,!act_feed_busy)){act_feed_due=0;}
    y+=56;
    if(!act_created||act_profile_ui){activity_profile_controls(x,&y,w);}
    if(act_created&&act_friends_ui){
        text(F_SMALL,L"Для дружбы добавьте коды друг друга.",x,y,w,26,C_TXT2);y+=33;
        textfield(ID("act_friend_input"),{x,y,w,44},&act_friend_ui,L"plavno://user/…",I_KEY);y+=52;
        if(pill_btn(ID("act_add_friend"),{x,y,w,38},L"Добавить друга",I_USER)){char* u=utf8_dup_w(act_friend_ui.s);activity_add_friend(u);free(u);tb_set(&act_friend_ui,L"");ui.focus=0;}y+=49;
        for(int i=0;i<act_nf;i++){
            const wchar_t* name=0;for(int k=0;k<act_entries.n;k++)if(!strcmp(act_friends[i],act_entries[k].id))name=act_entries[k].name;
            wchar_t label[100];if(name)wcopy(label,100,name);else swprintf(label,100,L"Друг · %.6hs…%.6hs",act_friends[i],act_friends[i]+26);
            text(F_SMALL,label,x+4,y,w-110,36,C_TXT2);
            if(pill_btn(IDi(ID("act_remove_friend"),i),{x+w-104,y,104,34},L"Удалить",I_X)){memmove(act_friends+i,act_friends+i+1,(act_nf-i-1)*33);act_nf--;activity_changed();}y+=44;
        }y+=12;
    }
    if(act_created){
        if(act_error[0]){wchar_t* e=wdup_utf8(act_error);text(F_SMALL,e,x,y,w,44,C_ERR);free(e);y+=52;}
        if(!act_saved){text(F_SMALL,L"Не удалось защитить профиль. Публикация отключена.",x,y,w,44,C_ERR);y+=52;}
        text(F_H3,L"Сейчас в эфире",x,y,w,30,C_TXT);y+=40;
        if(!act_entries.n){text(F_SMALL,act_feed_busy?L"Загружаем…":L"Пока никого нет. Попроси друга включить видимость.",x,y,w,48,C_TXT2);y+=64;}
        for(int i=0;i<act_entries.n;i++){
            ActivityEntry e=act_entries[i];Rect card={x,y,w,164};
            if(card.b()>view.y&&card.y<view.b()){
                glass_rrect(card,18,glass_style(GS_PANEL));text(F_BODYB,e.name,x+14,y+10,w-28,27,C_TXT);
                text(F_TINY,e.friend_?L"ДРУГ · НИК НЕ ПОДТВЕРЖДЁН":L"НИК НЕ ПОДТВЕРЖДЁН",x+14,y+38,w-28,18,C_TXT3);
                wchar_t track[410];swprintf(track,410,L"%s%s%s",e.artists,e.artists[0]?L" — ":L"",e.title[0]?e.title:L"Пока ничего не играет");text(F_SMALL,track,x+14,y+63,w-28,28,C_TXT2);
                if(e.can_join){if(pill_btn(IDi(ID("act_join_entry"),i),{x+14,y+108,w-28,40},L"Присоединиться",I_PLAY,true,!act_join_busy))activity_join(e.id);}
                else text(F_SMALL,L"Только активность · вход закрыт",x+14,y+112,w-28,28,C_TXT3);
            }y+=178;
        }
        if(act_cursor>0&&pill_btn(ID("act_prev"),{x,y,130,36},L"Назад",I_PREV)){act_cursor=Max(0,act_cursor-50);act_feed_due=0;}
        if(act_next>=0&&pill_btn(ID("act_next"),{x+w-130,y,130,36},L"Дальше",I_NEXT)){act_cursor=act_next;act_feed_due=0;}
        if(act_cursor>0||act_next>=0)y+=48;
        y+=12;text(F_H3,L"По приглашению",x,y,w,28,C_TXT);y+=35;
        textfield(ID("act_invite"),{x,y,w,44},&act_invite_ui,L"plavno://room/…",I_KEY);y+=52;
        if(pill_btn(ID("act_invite_join"),{x,y,w,38},L"Подключиться",I_PLAY,false,!act_join_busy)){char* u=utf8_dup_w(act_invite_ui.s);if(!room_join(u))toast(L"Проверь приглашение — скопируй его целиком",I_X,true);free(u);SecureZeroMemory(&act_invite_ui,sizeof act_invite_ui);ui.focus=0;}y+=52;
        if(room_error[0]){wchar_t* e=wdup_utf8(room_error);text(F_SMALL,e,x,y,w,44,C_ERR);free(e);y+=52;}
    }
    y+=12;text(F_TINY,L"Аудио и токены музыкальных аккаунтов не передаются.",x,y,w,34,C_TXT3);y+=48;
    scroll_end(ID("ether_drawer_scroll"),view,sc,y+off-view.y);
}
static void activity_overlay(){
    float a=anim(ID("ether_drawer"),g_activity_open?1.f:0.f,.35f,1.f);if(a<.002f)return;
    Rect screen={0,0,g.w,g.h};ui_block(screen,ID("ether_backdrop"));int back=ui_button(ID("ether_backdrop"),screen,IDC_ARROW);
    fill_rect(screen,with_a(0x58000000u,a));float width=Min(548.f,g.w-32.f);
    float bottom=CAP_H+CAP_M+12.f;
    Rect panel={16-(1-a)*(width+24),76,width,Max(160.f,g.h-76-bottom)};
    ui_block(panel,ID("ether_panel"));push_alpha(a);glass_rrect(panel,24,glass_style(GS_PANEL));
    text(F_TITLE,L"Эфир",panel.x+22,panel.y+13,panel.w-90,40,C_TXT);
    if(gbtn(ID("ether_close"),{panel.r()-54,panel.y+16,34,34},I_X,C_TXT2,18,false,GS_CLEAR)){g_activity_open=false;ui.focus=0;act_restore_confirm=act_recovery_copy_confirm=false;}
    Rect view={panel.x+4,panel.y+65,panel.w-8,panel.h-73};activity_draw_content(view);pop_alpha();
    if((back&B_CLICK)&&!panel.has(ui.mx,ui.my)){g_activity_open=false;ui.focus=0;act_restore_confirm=act_recovery_copy_confirm=false;}
}
static void activity_fab(){
    PlayerBarLayout layout=player_bar_layout(g.w,g.h);
    Rect r={layout.button_x,layout.button_y,layout.button_size,layout.button_size};bool connected=room_follow||room_thread||act_join_busy;
    GlassStyle st=glass_style(GS_BUTTON);st.tint=g_activity_open?with_a(C_LAV,.42f):st.tint;
    int f=ui_button(ID("ether_fab"),r);glass_rrect(r,26,gs_glow(st,r,(f&B_HOVER)?1.f:0.f));icon(I_USER,r.cx(),r.cy(),22,g_activity_open?C_LAV2:C_TXT2);
    if(connected)fill_circle(r.r()-6,r.y+7,4,0xFF79D5AEu);
    if(f&B_HOVER){Rect tip={r.r()+10,r.cy()-16,86,32};glass_rrect(tip,16,glass_style(GS_PANEL));text(F_SMALL,L"Эфир",tip.x,tip.y,tip.w,tip.h,C_TXT,AL_C);}
    if(f&B_CLICK){g_activity_open=!g_activity_open;g_menu.open=false;ui.focus=0;act_restore_confirm=act_recovery_copy_confirm=false;if(g_activity_open){act_feed_due=0;}}
}
#else
static void activity_overlay(){}static void activity_fab(){}
#endif
