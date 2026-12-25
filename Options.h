#pragma once
#include <map>
#include <string_view>

inline const wchar_t* tr(const wchar_t* en,const wchar_t* de,const wchar_t* fr,const wchar_t* es) {
    const wchar_t* values[]={en,de,fr,es};
    return values[languageIndex];
}
namespace options {
DWORD get(const wchar_t* key,DWORD fallback=0) {
    DWORD value=0,size=sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,settingsKey,key,RRF_RT_REG_DWORD,nullptr,&value,&size)==ERROR_SUCCESS
        ? value : fallback;
}
void set(const wchar_t* key,DWORD value) {
    RegSetKeyValueW(HKEY_CURRENT_USER,settingsKey,key,REG_DWORD,&value,sizeof(value));
}
struct Shortcut { const wchar_t* name; UINT modifiers,key; };
constexpr Shortcut shortcuts[]={
    {L"AltGr + Space",MOD_CONTROL|MOD_ALT,VK_SPACE},
    {L"Alt + Space",MOD_ALT,VK_SPACE},
    {L"Ctrl + Space",MOD_CONTROL,VK_SPACE},
    {L"Ctrl + Shift + Space",MOD_CONTROL|MOD_SHIFT,VK_SPACE},
    {L"Alt + Q",MOD_ALT,'Q'}
};
int active=0,hotkeyId=1;
bool bind(HWND window,int index) {
    auto shortcut=shortcuts[index];
    int next=3-hotkeyId;
    if (!RegisterHotKey(window,next,MOD_NOREPEAT|shortcut.modifiers,shortcut.key)) return false;
    UnregisterHotKey(window,hotkeyId);
    active=index;
    hotkeyId=next;
    return true;
}
constexpr int widths[]={520,614,740,880};
constexpr int opacity[]={75,82,91,96,100};
int panelWidth() { return widths[std::min(get(L"Width",1),3UL)]; }
int alpha() { return MulDiv(opacity[std::min(get(L"Opacity",2),4UL)],255,100); }
void addMenu(HMENU root) {
    HMENU prefs=CreatePopupMenu(),keys=CreatePopupMenu(),sizes=CreatePopupMenu(),levels=CreatePopupMenu();
    auto add=[](HMENU menu,int id,bool checked,const wstring& text) {
        AppendMenuW(menu,MF_STRING|(checked?MF_CHECKED:0),id,text.c_str());
    };
    for (int i=0;i<int(std::size(shortcuts));++i) add(keys,20+i,i==active,shortcuts[i].name);
    for (int i=0;i<int(std::size(widths));++i) add(sizes,30+i,widths[i]==panelWidth(),std::to_wstring(widths[i]));
    for (int i=0;i<int(std::size(opacity));++i) add(levels,40+i,DWORD(i)==get(L"Opacity",2),std::to_wstring(opacity[i])+L"%");
    auto submenu=[](HMENU parent,HMENU child,const wchar_t* name) {
        AppendMenuW(parent,MF_POPUP,reinterpret_cast<UINT_PTR>(child),name);
    };
    submenu(prefs,keys,tr(L"Shortcut",L"Tastenkürzel",L"Raccourci",L"Atajo"));
    submenu(prefs,sizes,tr(L"Window width",L"Fensterbreite",L"Largeur",L"Ancho"));
    submenu(prefs,levels,tr(L"Opacity",L"Deckkraft",L"Opacité",L"Opacidad"));
    submenu(root,prefs,tr(L"Settings",L"Einstellungen",L"Paramètres",L"Ajustes"));
}
void choose(HWND window,int action) {
    if (action>=20 && action<25 && action-20!=active) {
        if (bind(window,action-20)) set(L"Shortcut",active);
        else MessageBoxW(window,tr(L"Shortcut unavailable",L"Tastenkürzel belegt",L"Raccourci indisponible",L"Atajo no disponible"),L"SpotLite",MB_ICONWARNING);
    }
    if (action>=30 && action<34) set(L"Width",action-30);
    if (action>=40 && action<45) set(L"Opacity",action-40);
}
}

namespace personal {
std::map<wstring,wstring> aliases;
std::map<wstring,DWORD> counts;
std::vector<wstring> pins;
wstring key(const wchar_t* section) { return wstring(settingsKey)+L"\\"+section; }
void read() {
    for (auto section:{L"Aliases",L"Usage"}) {
        HKEY handle;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,key(section).c_str(),0,KEY_READ,&handle)!=ERROR_SUCCESS) continue;
        for (DWORD i=0;;++i) {
            wchar_t name[512]{},value[512]{};
            DWORD length=511,bytes=sizeof(value)-2,type=0;
            auto status=RegEnumValueW(handle,i,name,&length,nullptr,&type,reinterpret_cast<BYTE*>(value),&bytes);
            if (status==ERROR_NO_MORE_ITEMS) break;
            if (status!=ERROR_SUCCESS) continue;
            if (type==REG_SZ) aliases[name]=value;
            if (type==REG_DWORD && bytes==4) memcpy(&counts[name],value,4);
        }
        RegCloseKey(handle);
    }
    wchar_t buffer[8192]{};
    DWORD size=sizeof(buffer);
    if (RegGetValueW(HKEY_CURRENT_USER,settingsKey,L"Favorites",RRF_RT_REG_MULTI_SZ,nullptr,buffer,&size)==ERROR_SUCCESS)
        for (auto p=buffer;*p;p+=wcslen(p)+1) pins.emplace_back(p);
}
void used(const wstring& name) {
    DWORD count=++counts[name];
    RegSetKeyValueW(HKEY_CURRENT_USER,key(L"Usage").c_str(),name.c_str(),REG_DWORD,&count,sizeof(count));
}
void alias(const wstring& name,const wstring& code) {
    auto section=key(L"Aliases");
    for (auto it=aliases.begin();it!=aliases.end();) {
        if (it->second==name) {
            RegDeleteKeyValueW(HKEY_CURRENT_USER,section.c_str(),it->first.c_str());
            it=aliases.erase(it);
        } else ++it;
    }
    if (!code.empty()) {
        aliases[code]=name;
        RegSetKeyValueW(HKEY_CURRENT_USER,section.c_str(),code.c_str(),REG_SZ,name.c_str(),DWORD((name.size()+1)*2));
    }
}
bool pinned(const wstring& name) { return std::find(pins.begin(),pins.end(),name)!=pins.end(); }
void toggle(const wstring& name) {
    auto it=std::find(pins.begin(),pins.end(),name);
    if (it==pins.end()) pins.push_back(name);
    else pins.erase(it);
    wstring data;
    for (const auto& pin:pins) { data+=pin; data.push_back(0); }
    if (pins.empty()) RegDeleteKeyValueW(HKEY_CURRENT_USER,settingsKey,L"Favorites");
    else RegSetKeyValueW(HKEY_CURRENT_USER,settingsKey,L"Favorites",REG_MULTI_SZ,data.c_str(),DWORD((data.size()+1)*2));
}
}

bool typo(std::wstring_view word,std::wstring_view key) {
    if (key.size()<4 || word.size()+1<key.size() || key.size()+1<word.size()) return false;
    size_t i=0;
    while (i<word.size() && i<key.size() && word[i]==key[i]) ++i;
    if (i==std::min(word.size(),key.size())) return true;
    if (word.size()!=key.size())
        return word.substr(i+(word.size()>key.size()))==key.substr(i+(key.size()>word.size()));
    return word.substr(i+1)==key.substr(i+1) ||
        (i+1<word.size() && word[i]==key[i+1] && word[i+1]==key[i] && word.substr(i+2)==key.substr(i+2));
}
bool fuzzy(const wstring& name,const wstring& key) {
    std::wstring_view rest(name);
    while (!rest.empty()) {
        auto space=rest.find(L' ');
        if (typo(rest.substr(0,space),key)) return true;
        if (space==rest.npos) break;
        rest.remove_prefix(space+1);
    }
    return false;
}
wstring googleUrl(const wstring& term) {
    char bytes[520];
    int count=WideCharToMultiByte(CP_UTF8,0,term.data(),int(term.size()),bytes,sizeof(bytes),nullptr,nullptr);
    wstring url=L"https://www.google.com/search?q=";
    for (int i=0;i<count;++i) {
        wchar_t encoded[4];
        swprintf_s(encoded,L"%%%02X",static_cast<unsigned char>(bytes[i]));
        url+=encoded;
    }
    return url;
}
bool copyText(HWND owner,const wstring& text) {
    auto size=(text.size()+1)*sizeof(wchar_t);
    HANDLE memory=GlobalAlloc(GMEM_MOVEABLE,size);
    if (!memory) return false;
    auto buffer=GlobalLock(memory);
    if (!buffer) { GlobalFree(memory); return false; }
    memcpy(buffer,text.c_str(),size);
    GlobalUnlock(memory);
    if (OpenClipboard(owner)) {
        bool copied=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,memory);
        CloseClipboard();
        if (copied) return true;
    }
    GlobalFree(memory);
    return false;
}
