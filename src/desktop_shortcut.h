// Desktop shortcut: first normal launch; no autostart, admin rights or global changes.
#pragma once
#ifndef __linux__
#include <shobjidl.h>
static bool plavno_shortcut_at(const wchar_t* exe,const wchar_t* desktop){
    if(!exe||!desktop||wcslen(exe)>=MAX_PATH||wcslen(desktop)>900)return false;
    wchar_t link[1024],dir[MAX_PATH];swprintf(link,1024,L"%s\\Plavno.lnk",desktop);wcscpy(dir,exe);
    wchar_t* slash=wcsrchr(dir,L'\\');if(!slash)return false;if(slash==dir+2)slash[1]=0;else *slash=0;
    IShellLinkW* sl=0;HRESULT hr=CoCreateInstance(CLSID_ShellLink,0,CLSCTX_INPROC_SERVER,IID_IShellLinkW,(void**)&sl);if(FAILED(hr)||!sl)return false;
    IPersistFile* pf=0;hr=sl->QueryInterface(IID_IPersistFile,(void**)&pf);if(FAILED(hr)||!pf){sl->Release();return false;}
    if(GetFileAttributesW(link)!=INVALID_FILE_ATTRIBUTES){
        wchar_t old[MAX_PATH]={};hr=pf->Load(link,STGM_READ);
        if(FAILED(hr)||FAILED(sl->GetPath(old,MAX_PATH,0,SLGP_RAWPATH))){pf->Release();sl->Release();return false;}
        if(!_wcsicmp(old,exe)){pf->Release();sl->Release();return true;}
        const wchar_t* base=wcsrchr(old,L'\\');base=base?base+1:old;
        if(_wcsicmp(base,L"Plavno.exe")){pf->Release();sl->Release();return false;}
    }
    hr=sl->SetPath(exe);if(SUCCEEDED(hr))hr=sl->SetArguments(L"");if(SUCCEEDED(hr))hr=sl->SetWorkingDirectory(dir);
    if(SUCCEEDED(hr))hr=sl->SetDescription(L"Плавно — музыкальный плеер");if(SUCCEEDED(hr))hr=sl->SetIconLocation(exe,0);if(SUCCEEDED(hr))hr=sl->SetShowCmd(SW_SHOWNORMAL);
    if(SUCCEEDED(hr))hr=pf->Save(link,TRUE);pf->Release();sl->Release();return SUCCEEDED(hr);
}
static void plavno_desktop_shortcut(){
    wchar_t exe[MAX_PATH],temp[MAX_PATH];DWORD n=GetModuleFileNameW(0,exe,MAX_PATH);if(!n||n>=MAX_PATH)return;
    DWORD t=GetTempPathW(MAX_PATH,temp);if(t&&t<MAX_PATH&&!_wcsnicmp(exe,temp,t))return; // do not point at Explorer's temporary ZIP extraction
    wchar_t* desktop=0;if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop,0,0,&desktop))&&desktop){plavno_shortcut_at(exe,desktop);CoTaskMemFree(desktop);}
}
#endif
