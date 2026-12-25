// Build as a Unicode Windows application with MSVC C++17.
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <propkey.h>
#include <algorithm>
#include <string>
#include <vector>
#include <memory>
#include <cwctype>
#include <atomic>
#include "Media.h"
#pragma comment(lib,"user32")
#pragma comment(lib,"gdi32")
#pragma comment(lib,"shell32")
#pragma comment(lib,"ole32")
#pragma comment(lib,"uuid")
#pragma comment(lib,"shlwapi")
#pragma comment(lib,"advapi32")

using Microsoft::WRL::ComPtr;
using std::wstring;
constexpr wchar_t searchClass[] = L"AppSuche.Panel";
constexpr wchar_t hostClass[] = L"AppSuche.Hotkey";
constexpr wchar_t appId[] = L"SpotLite.Launcher";
constexpr wchar_t settingsKey[] = L"Software\\SpotLite";
constexpr UINT openEvent = WM_APP + 5;

struct Translation {
    const wchar_t *code, *name, *search, *language, *quit, *loading, *unavailable,
        *noResults, *open, *launchError, *hotkeyError;
};
constexpr Translation translations[] = {
    {L"en", L"English", L"Search apps, files and folders", L"Language", L"Quit", L"Searching…",
     L"App list unavailable", L"No results", L"Open  ↵", L"Could not open this item.",
     L"AltGr + Space is already in use."},
    {L"de", L"Deutsch", L"Apps, Dateien und Ordner suchen", L"Sprache", L"Beenden", L"Suche läuft …",
     L"App-Liste nicht verfügbar", L"Keine Treffer", L"Öffnen  ↵",
     L"Das Element konnte nicht geöffnet werden.", L"AltGr + Leertaste ist bereits belegt."},
    {L"fr", L"Français", L"Rechercher des apps et fichiers", L"Langue", L"Quitter",
     L"Chargement des applications…", L"Liste des applications indisponible",
     L"Aucun résultat", L"Ouvrir  ↵", L"Impossible d’ouvrir cet élément.",
     L"AltGr + Espace est déjà utilisé."},
    {L"es", L"Español", L"Buscar apps, archivos y carpetas", L"Idioma", L"Salir",
     L"Cargando aplicaciones…", L"Lista de aplicaciones no disponible",
     L"Sin resultados", L"Abrir  ↵", L"No se pudo abrir el elemento.",
     L"AltGr + Espacio ya está en uso."},
};
int languageIndex = 0;
const Translation& strings() { return translations[languageIndex]; }

int findLanguage(const wchar_t* code) {
    for (int i=0; i<static_cast<int>(std::size(translations)); ++i)
        if (wcscmp(code,translations[i].code)==0) return i;
    return -1;
}

int loadLanguage() {
    wchar_t code[16]{};
    DWORD size=sizeof(code);
    if (RegGetValueW(HKEY_CURRENT_USER,settingsKey,L"Language",RRF_RT_REG_SZ,nullptr,code,&size)==ERROR_SUCCESS) {
        int saved=findLanguage(code);
        if (saved>=0) return saved;
    }
    if (GetUserDefaultLocaleName(code,static_cast<int>(std::size(code)))) {
        if (auto separator=wcschr(code,L'-')) *separator=L'\0';
        int detected=findLanguage(code);
        if (detected>=0) return detected;
    }
    return 0;
}

bool saveLanguage(int index) {
    const wchar_t* code=translations[index].code;
    return RegSetKeyValueW(HKEY_CURRENT_USER,settingsKey,L"Language",REG_SZ,code,
        static_cast<DWORD>((wcslen(code)+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}
#include "Options.h"
#include "Calculator.h"
constexpr UINT trayEvent = WM_APP + 1, readyEvent = WM_APP + 2;
constexpr UINT iconEvent = WM_APP + 3;
DWORD loaderId;
HANDLE loaderThread=nullptr;
HANDLE instanceLock=nullptr;
std::atomic<bool> closingPanel{false};
bool loading = true, pending = false;
constexpr UINT queueReady=WM_APP+4;
bool iconsReady=false;
std::atomic<unsigned> generation{0};
struct IconRequest {
    unsigned version;
    int row;
    PIDLIST_ABSOLUTE id;
    HICON icon = nullptr;
    ~IconRequest() {
        CoTaskMemFree(id);
        if (icon) DestroyIcon(icon);
    }
};
constexpr int pageSize = 7;

struct FreeShell {
    void operator()(void* p) const { CoTaskMemFree(p); }
};
struct Entry {
    wstring name, search, compact, initials, parent;
    bool directory=false;
    std::unique_ptr<ITEMIDLIST,FreeShell> id;
    int rank = 0;
    DWORD uses=0;
};

wstring normalize(wstring s) {
    CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    wstring result;
    for (wchar_t c : s) {
        if (IsCharAlphaNumericW(c)) result += c;
        else if (!result.empty() && result.back() != ' ') result += L' ';
    }
    if (!result.empty() && result.back() == ' ') result.pop_back();
    return result;
}

wstring compact(wstring s) {
    s.erase(std::remove(s.begin(),s.end(),L' '),s.end());
    return s;
}

int score(const Entry& app, const wstring& query, const wstring& key) {
    if (app.compact == key) return 0;
    if (app.compact.find(key) == 0) return 1;
    if (app.initials.find(key) == 0) return 2;
    if (app.search.find(L" " + query) != wstring::npos) return 3;
    if (app.compact.find(key) != wstring::npos) return 4;
    for (size_t i=0; i<query.size();) {
        auto end = query.find(L' ',i);
        if (app.search.find(query.substr(i,end-i)) == wstring::npos) return 100;
        if (end == wstring::npos) break;
        i = end+1;
    }
    return 5;
}

// Only plain names and absolute PIDLs cross the apartment boundary.
using Catalog = std::vector<Entry>;
#include "FileIndex.h"
// The host keeps only a handle. Only the short-lived panel maps the catalog.
HANDLE cacheHandle;
constexpr DWORD cacheCapacity = 1024*1024;
struct Cache {
    ULONGLONG updated;
    DWORD length;
    BYTE data[cacheCapacity];
};
Cache* cache;

void prepare(Entry& entry) {
    entry.search = normalize(entry.name);
    entry.compact = compact(entry.search);
    for (size_t i=0; i<entry.search.size(); ++i)
        if (i==0 || entry.search[i-1]==' ') entry.initials += entry.search[i];
}

void storeCatalog(const Catalog& list) {
    if (!cache || list.empty()) return;
    cache->updated=0;
    DWORD offset=0;
    for (const auto& entry:list) {
        DWORD sizes[]={static_cast<DWORD>(entry.name.size()*sizeof(wchar_t)),ILGetSize(entry.id.get())};
        if (sizeof(sizes)+sizes[0]+sizes[1]>cacheCapacity-offset) return;
        memcpy(cache->data+offset,sizes,sizeof(sizes));
        offset+=sizeof(sizes);
        memcpy(cache->data+offset,entry.name.data(),sizes[0]);
        offset+=sizes[0];
        memcpy(cache->data+offset,entry.id.get(),sizes[1]);
        offset+=sizes[1];
    }
    cache->length=offset;
    cache->updated=GetTickCount64();
}

Catalog readCatalog() {
    Catalog list;
    if (!cache || !cache->updated || cache->length>cacheCapacity) return list;
    DWORD offset=0;
    while (offset<cache->length) {
        DWORD sizes[2];
        if (cache->length-offset<sizeof(sizes)) return {};
        memcpy(sizes,cache->data+offset,sizeof(sizes));
        offset+=sizeof(sizes);
        if (sizes[0]%2 || sizes[0]>cache->length-offset) return {};
        Entry entry;
        entry.name.resize(sizes[0]/sizeof(wchar_t));
        memcpy(entry.name.data(),cache->data+offset,sizes[0]);
        offset+=sizes[0];
        if (sizes[1]<2 || sizes[1]>cache->length-offset) return {};
        entry.id.reset(static_cast<ITEMIDLIST*>(CoTaskMemAlloc(sizes[1])));
        if (!entry.id) return {};
        memcpy(entry.id.get(),cache->data+offset,sizes[1]);
        offset+=sizes[1];
        prepare(entry);
        list.push_back(std::move(entry));
    }
    return list;
}

void enumerate(Catalog& apps) {
    ComPtr<IShellItem> folder;
    ComPtr<IEnumShellItems> items;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder,KF_FLAG_DEFAULT,nullptr,IID_PPV_ARGS(&folder)))) return;
    if (FAILED(folder->BindToHandler(nullptr,BHID_EnumItems,IID_PPV_ARGS(&items)))) return;
    ComPtr<IShellItem> item;
    while (items->Next(1,item.ReleaseAndGetAddressOf(),nullptr) == S_OK) {
        PWSTR name = nullptr;
        if (FAILED(item->GetDisplayName(SIGDN_NORMALDISPLAY,&name))) continue;
        Entry entry;
        entry.name = name;
        CoTaskMemFree(name);
        prepare(entry);
        if (entry.search.empty()) continue;
        PIDLIST_ABSOLUTE id = nullptr;
        if (FAILED(SHGetIDListFromObject(item.Get(),&id))) continue;
        entry.id.reset(const_cast<ITEMIDLIST*>(id));
        apps.push_back(std::move(entry));
    }
}

DWORD WINAPI loadApps(void* parameter) {
    auto list = std::make_unique<Catalog>();
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) {
        PostMessageW(static_cast<HWND>(parameter),readyEvent,0,reinterpret_cast<LPARAM>(list.release()));
        return 0;
    }
    bool refresh=loading || !cache || GetTickCount64()-cache->updated>120000;
    MSG msg;
    PeekMessageW(&msg,nullptr,0,0,PM_NOREMOVE);
    if (closingPanel) {
        CoUninitialize();
        return 0;
    }
    PostMessageW(static_cast<HWND>(parameter),queueReady,0,0);
    if (refresh) {
        enumerate(*list);
        if (PostMessageW(static_cast<HWND>(parameter),readyEvent,0,reinterpret_cast<LPARAM>(list.get())))
            list.release();
    }
    while (!closingPanel && GetMessageW(&msg,nullptr,0,0)>0) {
        if (msg.hwnd || msg.message!=iconEvent) {
            DispatchMessageW(&msg);
            continue;
        }
        std::unique_ptr<IconRequest> request(reinterpret_cast<IconRequest*>(msg.lParam));
        if (request->version!=generation) continue;
        SHFILEINFOW info{};
        SHGetFileInfoW(reinterpret_cast<LPCWSTR>(request->id),0,&info,sizeof(info),SHGFI_PIDL|SHGFI_ICON);
        request->icon=info.hIcon;
        if (PostMessageW(static_cast<HWND>(parameter),iconEvent,0,msg.lParam)) request.release();
    }
    CoUninitialize();
    return 0;
}

int dpi = 96, width, selected, hover = -1;
int px(int n) { return MulDiv(n,dpi,96); }
HWND edit;
WNDPROC editProc;
HFONT largeFont, normalFont, smallFont;
HBRUSH background;
constexpr COLORREF gray = RGB(51,51,51);
Catalog apps;
Catalog history;
bool showingHistory=false;
constexpr size_t historyLimit=10;
struct HistoryText { const wchar_t *title, *empty, *repeat; };
constexpr HistoryText historyText[] = {
    {L"Recent searches",L"No recent searches yet",L"Search  ↵"},
    {L"Letzte Suchen",L"Noch keine Suchen gespeichert",L"Suchen  ↵"},
    {L"Recherches récentes",L"Aucune recherche récente",L"Rechercher  ↵"},
    {L"Búsquedas recientes",L"No hay búsquedas recientes",L"Buscar  ↵"}
};

void readHistory() {
    history.clear();
    wchar_t buffer[historyLimit*129+2]{};
    DWORD bytes=sizeof(buffer);
    if (RegGetValueW(HKEY_CURRENT_USER,settingsKey,L"RecentSearches",RRF_RT_REG_MULTI_SZ,
                     nullptr,buffer,&bytes)!=ERROR_SUCCESS) return;
    for (auto item=buffer; *item && history.size()<historyLimit; item+=wcslen(item)+1) {
        Entry entry;
        entry.name=item;
        history.push_back(std::move(entry));
    }
}

void saveHistory() {
    if (history.empty()) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER,settingsKey,L"RecentSearches");
        return;
    }
    wstring data;
    for (const auto& entry:history) {
        data+=entry.name;
        data.push_back(L'\0');
    }
    RegSetKeyValueW(HKEY_CURRENT_USER,settingsKey,L"RecentSearches",REG_MULTI_SZ,
                    data.c_str(),static_cast<DWORD>((data.size()+1)*sizeof(wchar_t)));
}

void rememberSearch(const wstring& text) {
    if (text.empty() || text.size()>128) return;
    readHistory();
    history.erase(std::remove_if(history.begin(),history.end(),[&](const Entry& entry) {
        return _wcsicmp(entry.name.c_str(),text.c_str())==0;
    }),history.end());
    Entry latest;
    latest.name=text;
    history.insert(history.begin(),std::move(latest));
    if (history.size()>historyLimit) history.pop_back();
    saveHistory();
}

std::vector<Entry*> matches;
wstring query,aliasTarget,webTerm;
bool launcher=false,preview=false,clipMode=false;
unsigned mediaVersion=0;
std::unique_ptr<MediaResult> media;
Entry action;
Catalog clips;
constexpr int gridSize=12;
int firstRow() { return launcher ? selected/gridSize*gridSize : std::max(0,selected-pageSize+1); }
int rowCount() { return std::min(launcher?gridSize:pageSize,static_cast<int>(matches.size())-firstRow()); }
const wchar_t* gridTitle() {
    return personal::pins.empty() ? tr(L"Apps",L"Apps",L"Applications",L"Aplicaciones") :
        tr(L"Favorites",L"Favoriten",L"Favoris",L"Favoritos");
}
void replaceText(const wstring& value) {
    SetWindowTextW(edit,value.c_str());
    SendMessageW(edit,EM_SETSEL,value.size(),value.size());
    SetFocus(edit);
}

void launch(HWND window) {
    if (showingHistory) {
        if (!matches.empty()) {
            wstring text=matches[selected]->name;
            SetWindowTextW(edit,text.c_str());
            SendMessageW(edit,EM_SETSEL,text.size(),text.size());
            SetFocus(edit);
        }
        return;
    }
    if (!matches.empty() && (clipMode || matches[selected]==&action)) {
        if (!webTerm.empty()) {
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",googleUrl(webTerm).c_str(),nullptr,nullptr,SW_SHOW))<=32) return;
        } else if (!copyText(window,matches[selected]->name)) return;
        DestroyWindow(window);
        return;
    }
    if (matches.empty() || (loading && selected==0 && query.size()<=4 && !matches[0]->id)) {
        pending=loading && !query.empty();
        return;
    }
    auto& target=*matches[selected];
    ShowWindow(window,SW_HIDE);
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    wstring path;
    if (target.id) {
        info.fMask |= SEE_MASK_IDLIST;
        info.lpIDList=target.id.get();
    } else {
        path=target.parent+L"\\"+target.name;
        info.lpFile=path.c_str();
        info.lpVerb=L"open";
    }
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info)) {
        if (target.id) personal::used(target.name);
        rememberSearch(query);
    }
    else
        MessageBoxW(nullptr,strings().launchError,matches[selected]->name.c_str(),MB_ICONWARNING);
    DestroyWindow(window);
}

void announceSelection(HWND window) {
    wstring title = L"SpotLite";
    if (showingHistory) title += L" – " + wstring(historyText[languageIndex].title);
    if (launcher) title += L" – " + wstring(gridTitle());
    if (preview) title += L" – Preview";
    if (!matches.empty() && !clipMode) title += L" – " + matches[selected]->name;
    SetWindowTextW(window,title.c_str());
}

void refreshIcons();
#include "SearchModes.h"
void update(HWND window, bool preserveSelection=false) {
    if (preview && preserveSelection) return;
    wstring previousName,previousParent;
    if (preserveSelection && selected>0 && !matches.empty()) {
        previousName=matches[selected]->name;
        previousParent=matches[selected]->parent;
    }
    wchar_t text[130]{};
    GetWindowTextW(edit,text,130);
    query = text;
    if (showingHistory && !history.empty()) selected=std::min(selected,static_cast<int>(history.size())-1);
    else if (!launcher || !preserveSelection) selected=0;
    hover = -1;
    matches.clear();
    int height = px(74);
    webTerm.clear();
    if (!aliasTarget.empty()) {
        height+=px(52);
    } else if (launcher) {
        gridEntries();
        selected=std::min(selected,std::max(0,int(matches.size())-1));
        height+=px(92)*std::max(1,(rowCount()+3)/4)+px(44);
    } else if (showingHistory) {
        for (auto& item:history) matches.push_back(&item);
        height+=px(49)*std::max(1,rowCount())+px(10);
    } else if (!query.empty()) {
        findEntries(window);
        if (!previousName.empty()) {
            for (size_t i=0; i<matches.size(); ++i)
                if (matches[i]->name==previousName && matches[i]->parent==previousParent) {
                    selected=static_cast<int>(i);
                    break;
                }
        }
        height += px(49)*std::max(1,rowCount()) + px(10);
    }
    if (preview) height=px(420);
    announceSelection(window);
    refreshIcons();
    SetWindowPos(window,nullptr,0,0,width,height,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    SetWindowRgn(window,CreateRoundRectRgn(0,0,width+1,height+1,px(40),px(40)),TRUE);
    InvalidateRect(window,nullptr,FALSE);
}

LRESULT CALLBACK inputProc(HWND h,UINT msg,WPARAM key,LPARAM data) {
    HWND window = GetParent(h);
    if (msg==WM_PAINT && !GetWindowTextLengthW(h)) {
        CallWindowProcW(editProc,h,msg,key,data);
        HideCaret(h);
        HDC dc=GetDC(h);
        auto old=SelectObject(dc,largeFont);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,RGB(222,222,222));
        RECT area;
        SendMessageW(h,EM_GETRECT,0,reinterpret_cast<LPARAM>(&area));
        auto prompt=showingHistory ? historyText[languageIndex].title : strings().search;
        if (launcher) prompt=gridTitle();
        if (!aliasTarget.empty()) prompt=tr(L"Shortcut",L"Kürzel",L"Alias",L"Alias");
        TextOutW(dc,area.left+px(2),area.top,prompt,static_cast<int>(wcslen(prompt)));
        SelectObject(dc,old);
        ReleaseDC(h,dc);
        ShowCaret(h);
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        if (modeKey(window,key,data)) return 0;
        if (key==VK_UP && !showingHistory && !GetWindowTextLengthW(h)) {
            readHistory();
            showingHistory=true;
            selected=0;
            InvalidateRect(h,nullptr,TRUE);
            update(window);
            return 0;
        }
        if (showingHistory && key==VK_DELETE && !history.empty()) {
            matches.clear();
            history.erase(history.begin()+selected);
            saveHistory();
            update(window);
            return 0;
        }
        if (key == VK_ESCAPE) { DestroyWindow(window); return 0; }
        if (key == VK_RETURN) { launch(window); return 0; }
        if ((key == VK_UP || key == VK_DOWN) && !matches.empty()) {
            int count = static_cast<int>(matches.size());
            int previous = firstRow();
            selected = (selected + (key==VK_UP ? count-1 : 1)) % count;
            if (firstRow()!=previous) refreshIcons();
            announceSelection(window);
            hover = -1;
            InvalidateRect(window,nullptr,FALSE);
            return 0;
        }
    }
    if (msg==WM_CHAR && key==VK_SPACE && suppressSpace) { suppressSpace=false; return 0; }
    if (msg==WM_CHAR && (key==VK_RETURN || key==VK_ESCAPE || key==4 || key==11 || (key==22 && clipShortcut))) {
        clipShortcut=false;
        return 0;
    }
    return CallWindowProcW(editProc,h,msg,key,data);
}

void label(HDC dc,HFONT font,const wchar_t* text,RECT area,UINT align=DT_LEFT) {
    SelectObject(dc,font);
    DrawTextW(dc,text,-1,&area,align|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
}

void magnifier(HDC dc,int x,int y,int size) {
    auto pen = CreatePen(PS_SOLID,std::max(2,size/10),RGB(245,245,245));
    auto previous = SelectObject(dc,pen);
    auto brush = SelectObject(dc,GetStockObject(NULL_BRUSH));
    int circle = size*3/4;
    Ellipse(dc,x,y,x+circle,y+circle);
    MoveToEx(dc,x+size*5/8,y+size*5/8,nullptr);
    LineTo(dc,x+size,y+size);
    SelectObject(dc,brush);
    SelectObject(dc,previous);
    DeleteObject(pen);
}

struct VisibleIcon {
    HICON icon = nullptr;
    void draw(HDC dc,int y) {
        if (icon) DrawIconEx(dc,px(24),y,icon,px(32),px(32),0,nullptr,DI_NORMAL);
    }
    ~VisibleIcon() { if (icon) DestroyIcon(icon); }
};
VisibleIcon icons[gridSize];

void refreshIcons() {
    if (!iconsReady) return;
    unsigned version=++generation;
    if (showingHistory || clipMode || preview || (!matches.empty() && matches[0]==&action)) return;
    for (int i=0; i<rowCount(); ++i) {
        if (icons[i].icon) DestroyIcon(icons[i].icon);
        icons[i].icon=nullptr;
        auto entry=matches[firstRow()+i];
        if (!entry->id) {
            SHFILEINFOW info{};
            SHGetFileInfoW(entry->name.c_str(),entry->directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL,
                           &info,sizeof(info),SHGFI_ICON|SHGFI_USEFILEATTRIBUTES);
            icons[i].icon=info.hIcon;
            continue;
        }
        auto id=ILCloneFull(entry->id.get());
        if (!id) continue;
        auto request=new IconRequest{version,i,id};
        if (!PostThreadMessageW(loaderId,iconEvent,0,reinterpret_cast<LPARAM>(request))) delete request;
    }
}

#include "PanelViews.h"
void paint(HWND window) {
    PAINTSTRUCT ps;
    HDC target = BeginPaint(window,&ps);
    RECT client;
    GetClientRect(window,&client);
    HDC dc = CreateCompatibleDC(target);
    auto bitmap = CreateCompatibleBitmap(target,width,client.bottom);
    auto previous = SelectObject(dc,bitmap);
    FillRect(dc,&client,background);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,RGB(242,242,242));
    magnifier(dc,px(23),px(25),px(23));
    label(dc,smallFont,L"Esc",{width-px(65),0,width-px(15),px(74)},DT_CENTER);
    if (!aliasTarget.empty()) {
        wstring caption=aliasTarget+L"  ·  Enter ↵";
        label(dc,normalFont,caption.c_str(),{px(24),px(74),width-px(24),px(115)});
    } else if (clipMode && matches.empty()) {
        auto hint=!media ? L"…" : media->historyEnabled ? strings().noResults :
            tr(L"Enable clipboard history with Win+V",L"Zwischenablageverlauf mit Win+V aktivieren",L"Activer l’historique avec Win+V",L"Activa el historial con Win+V");
        label(dc,normalFont,hint,{px(24),px(74),width-px(24),px(120)});
    } else if (showingHistory && matches.empty()) {
        label(dc,normalFont,historyText[languageIndex].empty,{px(24),px(74),width-px(24),px(120)});
    } else if (!query.empty() && matches.empty()) {
        auto status = loading ? strings().loading : apps.empty() ? strings().unavailable : strings().noResults;
        label(dc,normalFont,status,{px(24),px(74),width-px(24),px(120)});
    }
    SelectObject(dc,GetStockObject(NULL_PEN));
    SelectObject(dc,GetStockObject(DC_BRUSH));
    if (preview) drawPreview(dc);
    else if (launcher) drawGrid(dc);
    else for (int i=0; i<rowCount(); ++i) {
        int index = firstRow()+i;
        int y = px(74)+i*px(49);
        auto app = matches[index];
        if (index==selected || index==hover) {
            SetDCBrushColor(dc,index==selected ? RGB(95,95,95) : RGB(72,72,72));
            RoundRect(dc,px(10),y,width-px(10),y+px(49),px(22),px(22));
        }
        if (showingHistory) {
            label(dc,normalFont,L"↶",{px(24),y,px(56),y+px(49)},DT_CENTER);
            label(dc,normalFont,app->name.c_str(),{px(70),y,width-px(135),y+px(49)});
            if (index==selected)
                label(dc,smallFont,historyText[languageIndex].repeat,{width-px(132),y,width-px(24),y+px(49)},DT_RIGHT);
            continue;
        }
        if (clipMode || app==&action) {
            auto verb=webTerm.empty() ? tr(L"Copy  ↵",L"Kopieren  ↵",L"Copier  ↵",L"Copiar  ↵") : strings().open;
            label(dc,normalFont,app->name.c_str(),{px(24),y,width-px(130),y+px(49)});
            if (index==selected) label(dc,smallFont,verb,{width-px(130),y,width-px(24),y+px(49)},DT_RIGHT);
            continue;
        }
        if (index==selected)
            label(dc,smallFont,strings().open,{width-px(110),y,width-px(24),y+px(49)},DT_RIGHT);
        icons[i].draw(dc,y+(px(49)-px(32))/2);
        int right=width-px(index==selected?120:24);
        auto caption=app->id && personal::pinned(app->name) ? L"★  "+app->name : app->name;
        label(dc,normalFont,caption.c_str(),{px(70),y,right,y+px(app->id?49:28)});
        if (!app->id) {
            RECT line{px(70),y+px(25),right,y+px(46)};
            SetTextColor(dc,RGB(211,211,211));
            SelectObject(dc,smallFont);
            DrawTextW(dc,app->parent.c_str(),-1,&line,DT_SINGLELINE|DT_VCENTER|DT_PATH_ELLIPSIS|DT_NOPREFIX);
            SetTextColor(dc,RGB(242,242,242));
        }
    }
    BitBlt(target,0,0,width,client.bottom,dc,0,0,SRCCOPY);
    SelectObject(dc,previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(window,&ps);
}

int hit(LPARAM data) {
    int y = GET_Y_LPARAM(data)-px(74);
    int x = GET_X_LPARAM(data);
    if (preview) return -1;
    if (launcher) {
        if (x<px(10) || x>=px(10)+4*gridCell() || y<0) return -1;
        int cell=4*(y/px(92))+(x-px(10))/gridCell();
        return cell<rowCount()?firstRow()+cell:-1;
    }
    if (x<px(10) || x>=width-px(10) || y<0 || y>=rowCount()*px(49)) return -1;
    return firstRow()+y/px(49);
}

LRESULT CALLBACK panelProc(HWND window,UINT msg,WPARAM w,LPARAM l) {
    switch (msg) {
    case WM_ACTIVATE:
        // A temporary focus change during activation can resolve before the next message.
        if (LOWORD(w)==WA_INACTIVE && IsWindowVisible(window))
            SetTimer(window,1,120,nullptr);
        else
            KillTimer(window,1);
        return 0;
    case WM_TIMER:
        if (w!=1) break;
        KillTimer(window,1);
        if (IsWindowVisible(window) && GetForegroundWindow()!=window)
            DestroyWindow(window);
        return 0;
    case WM_SETFOCUS:
        if (edit) SetFocus(edit);
        return 0;
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(w);
        SetTextColor(dc,RGB(255,255,255));
        SetBkColor(dc,gray);
        return reinterpret_cast<LRESULT>(background);
    }
    case WM_COMMAND:
        if (HIWORD(w)==EN_CHANGE) {
            launcher=false;
            preview=false;
            wchar_t prefix[6]{};
            GetWindowTextW(edit,prefix,6);
            if (_wcsicmp(prefix,L"clip:")!=0 || !aliasTarget.empty()) {
                clipMode=false;
                media.reset();
                ++mediaVersion;
                matches.clear();
                clips.clear();
            }
            showingHistory=false;
            pending=false;
            InvalidateRect(edit,nullptr,TRUE);
            update(window);
        }
        return 0;
    case mediaReady: {
        std::unique_ptr<MediaResult> result(reinterpret_cast<MediaResult*>(l));
        if (result->version!=mediaVersion) return 0;
        media=std::move(result);
        if (media->clipboard) {
            matches.clear();
            clips.clear();
            for (auto& text:media->texts) {
                Entry item;
                item.name=std::move(text);
                clips.push_back(std::move(item));
            }
            update(window,false);
        }
        InvalidateRect(window,nullptr,FALSE);
        return 0;
    }
    case queueReady:
        iconsReady=true;
        refreshIcons();
        InvalidateRect(window,nullptr,FALSE);
        return 0;
    case iconEvent: {
        std::unique_ptr<IconRequest> request(reinterpret_cast<IconRequest*>(l));
        if (request->version==generation) {
            icons[request->row].icon=request->icon;
            request->icon=nullptr;
            InvalidateRect(window,nullptr,FALSE);
        }
        return 0;
    }
    case files::refreshed:
        files::reload();
        update(window,true);
        if (pending) launch(window);
        return 0;
    case readyEvent: {
        std::unique_ptr<Catalog> list(reinterpret_cast<Catalog*>(l));
        if (!list->empty()) {
            storeCatalog(*list);
            apps.swap(*list);
        }
        loading = false;
        update(window,true);
        if (pending) launch(window);
        return 0;
    }
    case WM_MOUSEMOVE: {
        int next = hit(l);
        if (next != hover) {
            hover = next;
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,window,0};
            TrackMouseEvent(&track);
            InvalidateRect(window,nullptr,FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        hover = -1;
        InvalidateRect(window,nullptr,FALSE);
        return 0;
    case WM_LBUTTONUP:
        if (hit(l)>=0) { selected=hit(l); launch(window); }
        else SetFocus(edit);
        return 0;
    case WM_PAINT: paint(window); return 0;
    case WM_DESTROY:
        // A slow shell extension must not keep the next panel locked out.
        closingPanel=true;
        if (instanceLock) {
            CloseHandle(instanceLock);
            instanceLock=nullptr;
        }
        if (loaderThread) PostThreadMessageW(loaderId,WM_QUIT,0,0);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window,msg,w,l);
}

HFONT font(int size) {
    return CreateFontW(-px(size),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
}

void showPanel(HWND window) {
    personal::read();
    files::reload();
    if (cacheHandle) cache=static_cast<Cache*>(MapViewOfFile(cacheHandle,FILE_MAP_WRITE,0,0,sizeof(Cache)));
    apps=readCatalog();
    loading=apps.empty();
    POINT point;
    GetCursorPos(&point);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&monitor);
    RECT area = monitor.rcWork;
    SetWindowPos(window,nullptr,point.x,point.y,1,1,SWP_NOZORDER|SWP_NOACTIVATE);
    dpi = GetDpiForWindow(window);
    width = std::min<int>(px(options::panelWidth()),area.right-area.left);
    int height = area.bottom-area.top;
    int top = area.top+std::max(0,std::min(height*26/100,height-px(430)));
    SetWindowPos(window,HWND_TOPMOST,(area.left+area.right-width)/2,top,width,px(74),SWP_NOACTIVATE);
    background = CreateSolidBrush(gray);
    largeFont=font(24);
    smallFont=font(14);
    normalFont=font(16);
    edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,
        px(64),px(21),width-px(138),px(34),window,nullptr,GetModuleHandleW(nullptr),nullptr);
    SendMessageW(edit,WM_SETFONT,reinterpret_cast<WPARAM>(largeFont),TRUE);
    SendMessageW(edit,EM_SETLIMITTEXT,128,0);
    editProc=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(inputProc)));
    update(window);
    SetLayeredWindowAttributes(window,0,static_cast<BYTE>(options::alpha()),LWA_ALPHA);
    ShowWindow(window,SW_SHOW);
    SetForegroundWindow(window);
    SetFocus(edit);
    loaderThread=CreateThread(nullptr,0,loadApps,window,0,&loaderId);
    if (!loaderThread) loading=false;
}

void openSearch(bool toggleExisting) {
    HWND panel = FindWindowW(searchClass,nullptr);
    if (panel) {
        if (toggleExisting) PostMessageW(panel,WM_CLOSE,0,0);
        else SetForegroundWindow(panel);
        return;
    }
    files::refreshIfNeeded();
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr,path,MAX_PATH);
    wstring command = L"\"" + wstring(path) + L"\" /search " + std::to_wstring(reinterpret_cast<UINT_PTR>(cacheHandle));
    STARTUPINFOW start{sizeof(start)};
    PROCESS_INFORMATION process{};
    if (CreateProcessW(path,command.data(),nullptr,nullptr,TRUE,0,nullptr,nullptr,&start,&process)) {
        AllowSetForegroundWindow(process.dwProcessId);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}

ComPtr<IShellLinkW> launcherLink(const wchar_t* args) {
    wchar_t path[MAX_PATH]{};
    ComPtr<IShellLinkW> link;
    DWORD length=GetModuleFileNameW(nullptr,path,MAX_PATH);
    if (!length || length>=MAX_PATH ||
        FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))))
        return {};
    if (FAILED(link->SetPath(path)) || FAILED(link->SetArguments(args)) ||
        FAILED(link->SetIconLocation(path,0))) return {};
    return link;
}

HRESULT setLinkProperty(IShellLinkW* link, REFPROPERTYKEY key, const wchar_t* text) {
    ComPtr<IPropertyStore> properties;
    HRESULT result=link->QueryInterface(IID_PPV_ARGS(&properties));
    if (FAILED(result)) return result;
    PROPVARIANT value{};
    value.vt=VT_LPWSTR;
    value.pwszVal=const_cast<wchar_t*>(text);
    result=properties->SetValue(key,value);
    return SUCCEEDED(result) ? properties->Commit() : result;
}

bool installStartShortcut() {
    auto link=launcherLink(L"/open");
    if (!link || FAILED(setLinkProperty(link.Get(),PKEY_AppUserModel_ID,appId))) return false;
    ComPtr<IPersistFile> file;
    if (FAILED(link.As(&file))) return false;
    PWSTR programs=nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Programs,KF_FLAG_CREATE,nullptr,&programs))) return false;
    wstring path=wstring(programs)+L"\\SpotLite.lnk";
    CoTaskMemFree(programs);
    return SUCCEEDED(file->Save(path.c_str(),TRUE));
}

HRESULT publishJumpList() {
    ComPtr<ICustomDestinationList> list;
    HRESULT result=CoCreateInstance(CLSID_DestinationList,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&list));
    if (FAILED(result)) return result;
    result=list->SetAppID(appId);
    if (FAILED(result)) return result;
    UINT slots=0;
    ComPtr<IObjectArray> removed;
    result=list->BeginList(&slots,IID_PPV_ARGS(&removed));
    if (FAILED(result)) return result;
    ComPtr<IObjectCollection> tasks;
    result=CoCreateInstance(CLSID_EnumerableObjectCollection,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&tasks));
    if (SUCCEEDED(result)) {
        for (const auto& language:translations) {
            wstring args=wstring(L"/language ")+language.code;
            auto task=launcherLink(args.c_str());
            if (!task) { result=E_FAIL; break; }
            result=setLinkProperty(task.Get(),PKEY_Title,language.name);
            if (FAILED(result)) break;
            result=tasks->AddObject(task.Get());
            if (FAILED(result)) break;
        }
    }
    if (SUCCEEDED(result)) result=list->AddUserTasks(tasks.Get());
    if (SUCCEEDED(result)) result=list->CommitList();
    else list->AbortList();
    return result;
}

void changeLanguage(int index) {
    if (!saveLanguage(index)) return;
    languageIndex=index;
    if (HWND panel=FindWindowW(searchClass,nullptr)) PostMessageW(panel,WM_CLOSE,0,0);
}

NOTIFYICONDATAW tray{};
UINT taskbarCreated;
LRESULT CALLBACK hostProc(HWND window,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_SETTINGCHANGE) languageIndex=loadLanguage();
    if (msg==WM_HOTKEY || msg==openEvent || (msg==trayEvent && l==WM_LBUTTONUP)) {
        openSearch(msg!=openEvent);
        return 0;
    }
    if (msg==trayEvent && l==WM_RBUTTONUP) {
        POINT p;
        GetCursorPos(&p);
        HMENU menu=CreatePopupMenu();
        AppendMenuW(menu,MF_STRING,1,strings().search);
        HMENU languages=CreatePopupMenu();
        for (int i=0; i<static_cast<int>(std::size(translations)); ++i)
            AppendMenuW(languages,MF_STRING|(i==languageIndex ? MF_CHECKED : 0),10+i,translations[i].name);
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(languages),strings().language);
        options::addMenu(menu);
        AppendMenuW(menu,MF_STRING,2,strings().quit);
        SetForegroundWindow(window);
        int command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,window,nullptr);
        DestroyMenu(menu);
        if (command==1) openSearch(false);
        if (command==2) DestroyWindow(window);
        if (command>=10 && command<10+static_cast<int>(std::size(translations))) changeLanguage(command-10);
        if (command>=20) options::choose(window,command);
        return 0;
    }
    if (msg==taskbarCreated && taskbarCreated) Shell_NotifyIconW(NIM_ADD,&tray);
    if (msg==WM_DESTROY) {
        Shell_NotifyIconW(NIM_DELETE,&tray);
        DestroyIcon(tray.hIcon);
        UnregisterHotKey(window,options::hotkeyId);
        HWND panel=FindWindowW(searchClass,nullptr);
        if (panel) PostMessageW(panel,WM_CLOSE,0,0);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window,msg,w,l);
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR args,int) {
    if (wcscmp(args,L"/index")==0) {
        HANDLE lock=CreateMutexW(nullptr,FALSE,L"Local\\SpotLite.IndexBuilder");
        if (!lock || GetLastError()==ERROR_ALREADY_EXISTS) return 1;
        return files::build();
    }
    bool panel = wcsncmp(args,L"/search",7)==0;
    bool open = wcscmp(args,L"/open")==0;
    languageIndex=loadLanguage();
    if (wcsncmp(args,L"/language ",10)==0) {
        int index=findLanguage(args+10);
        if (index<0 || !saveLanguage(index)) return 1;
        if (HWND running=FindWindowW(hostClass,nullptr)) PostMessageW(running,WM_SETTINGCHANGE,0,0);
        return 0;
    }
    if (wcscmp(args,L"/install-shortcut")==0) {
        if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 1;
        bool installed=installStartShortcut();
        HRESULT tasks=installed ? publishJumpList() : E_FAIL;
        CoUninitialize();
        return installed && SUCCEEDED(tasks) ? 0 : 1;
    }
    instanceLock=CreateMutexW(nullptr,FALSE,panel?L"Local\\AppSuche.Panel":L"Local\\AppSuche.Host");
    if (!instanceLock) return 1;
    if (GetLastError()==ERROR_ALREADY_EXISTS) {
        CloseHandle(instanceLock);
        if (!panel) {
            if (HWND running=FindWindowW(hostClass,nullptr)) {
                DWORD pid=0;
                GetWindowThreadProcessId(running,&pid);
                AllowSetForegroundWindow(pid);
                PostMessageW(running,openEvent,0,0);
            }
        }
        return 0;
    }
    SetCurrentProcessExplicitAppUserModelID(appId);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW cls{};
    cls.hInstance=instance;
    cls.lpszClassName=panel?searchClass:hostClass;
    cls.lpfnWndProc=panel?panelProc:hostProc;
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
    if (!RegisterClassW(&cls)) return 1;
    HWND window=CreateWindowExW(WS_EX_TOOLWINDOW|(panel?WS_EX_LAYERED:0),cls.lpszClassName,
        L"SpotLite",WS_POPUP|WS_CLIPCHILDREN,0,0,0,0,nullptr,nullptr,instance,nullptr);
    if (!window) return 1;
    if (panel) {
        cacheHandle=reinterpret_cast<HANDLE>(_wcstoui64(args+7,nullptr,10));
        OleInitialize(nullptr);
        showPanel(window);
    } else {
        if (!options::bind(window,int(std::min(options::get(L"Shortcut"),4UL))) && !options::bind(window,0)) {
            MessageBoxW(nullptr,strings().hotkeyError,L"SpotLite",MB_ICONWARNING);
            return 1;
        }
        SECURITY_ATTRIBUTES attributes{sizeof(attributes),nullptr,TRUE};
        cacheHandle=CreateFileMappingW(INVALID_HANDLE_VALUE,&attributes,PAGE_READWRITE,0,sizeof(Cache),nullptr);
        taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
        tray.cbSize=sizeof(tray);
        tray.hWnd=window;
        tray.uID=1;
        tray.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
        tray.uCallbackMessage=trayEvent;
        tray.hIcon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),0));
        wcscpy_s(tray.szTip,L"SpotLite");
        Shell_NotifyIconW(NIM_ADD,&tray);
        files::watch();
        files::refreshIfNeeded();
        if (open) openSearch(false);
    }
    MSG msg;
    while (!closingPanel && GetMessageW(&msg,nullptr,0,0)>0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (loaderThread) {
        WaitForSingleObject(loaderThread,300);
        CloseHandle(loaderThread);
    }
    if (instanceLock) CloseHandle(instanceLock);
    if (panel) OleUninitialize();
    if (cache) UnmapViewOfFile(cache);
    if (cacheHandle) CloseHandle(cacheHandle);
    return 0;
}
