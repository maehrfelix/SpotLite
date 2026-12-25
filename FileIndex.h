#pragma once
#include <string_view>
#include <cstdio>

namespace files {
constexpr UINT refreshed = WM_APP + 9;
constexpr DWORD changes = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME;
std::vector<HANDLE> watchers;
HANDLE builder = nullptr;
ULONGLONG lastBuild = 0;

wstring folder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(id,KF_FLAG_DONT_VERIFY,nullptr,&path))) return {};
    wstring result(path);
    CoTaskMemFree(path);
    return result;
}

wstring indexPath() {
    auto root = folder(FOLDERID_LocalAppData);
    if (root.empty()) return {};
    root += L"\\SpotLite";
    CreateDirectoryW(root.c_str(),nullptr);
    return root + L"\\names-v1.bin";
}

// Each directory starts with its path. File records contain a lowercase
// lookup key and the original display name, all length-prefixed UTF-16.
void writeString(FILE* out, const wstring& value) {
    auto length = static_cast<unsigned short>(value.size());
    fwrite(&length,sizeof(length),1,out);
    fwrite(value.data(),sizeof(wchar_t),length,out);
}

bool personal(const wstring& name) {
    return name==L"Desktop" || name==L"Documents" || name==L"Downloads" ||
        name==L"Pictures" || name==L"Videos" || name==L"Music" || name==L"Movies" ||
        name==L"OneDrive" || name.find(L"OneDrive - ")==0;
}

void scan(FILE* out, const wstring& path, bool profile=false) {
    WIN32_FIND_DATAW data{};
    HANDLE search = FindFirstFileExW((path+L"\\*").c_str(),FindExInfoBasic,&data,
        FindExSearchNameMatch,nullptr,FIND_FIRST_EX_LARGE_FETCH);
    if (search==INVALID_HANDLE_VALUE) return;
    std::vector<wstring> children;
    writeString(out,L"");
    writeString(out,path);
    do {
        DWORD attr=data.dwFileAttributes;
        if (attr & (FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM)) continue;
        wstring name=data.cFileName;
        if (name.front()==L'.' || name==L"AppData" ||
            name==L"node_modules" || name==L".venv") continue;
        bool directory=(attr & FILE_ATTRIBUTE_DIRECTORY)!=0;
        bool link=(attr & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(data.dwReserved0);
        if (directory && !link && (!profile || personal(name)) && path.size()+name.size()<32760)
            children.push_back(path+L"\\"+name);
        wstring key=name;
        CharLowerBuffW(key.data(),static_cast<DWORD>(key.size()));
        writeString(out,key);
        writeString(out,name);
        wchar_t kind=directory ? 1 : 0;
        fwrite(&kind,sizeof(kind),1,out);
    } while (FindNextFileW(search,&data));
    FindClose(search);
    for (const auto& child:children) scan(out,child);
}

int build() {
    auto path=indexPath();
    auto root=folder(FOLDERID_Profile);
    if (path.empty() || root.empty()) return 1;
    auto temp=path+L".tmp";
    FILE* out=nullptr;
    if (_wfopen_s(&out,temp.c_str(),L"wb")) return 1;
    setvbuf(out,nullptr,_IOFBF,65536);
    scan(out,root,true);
    bool ok=!ferror(out) && _ftelli64(out)>0;
    if (fclose(out)!=0 || !ok || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temp.c_str());
        return 1;
    }
    if (auto panel=FindWindowW(searchClass,nullptr)) PostMessageW(panel,refreshed,0,0);
    return 0;
}

void watch() {
    auto root=folder(FOLDERID_Profile);
    if (root.empty()) return;
    WIN32_FIND_DATAW entry{};
    HANDLE search=FindFirstFileW((root+L"\\*").c_str(),&entry);
    if (search==INVALID_HANDLE_VALUE) return;
    do {
        if (personal(entry.cFileName) && (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            auto path=root+L"\\"+entry.cFileName;
            auto handle=FindFirstChangeNotificationW(path.c_str(),TRUE,changes);
            if (handle!=INVALID_HANDLE_VALUE) watchers.push_back(handle);
        }
    } while (FindNextFileW(search,&entry));
    FindClose(search);
}

void refreshIfNeeded() {
    if (builder) {
        if (WaitForSingleObject(builder,0)==WAIT_TIMEOUT) return;
        CloseHandle(builder);
        builder=nullptr;
    }
    bool dirty=!lastBuild || GetTickCount64()-lastBuild>1800000;
    for (HANDLE handle:watchers) {
        if (WaitForSingleObject(handle,0)==WAIT_OBJECT_0) {
            FindNextChangeNotification(handle);
            dirty=true;
        }
    }
    if (!dirty) return;
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr,exe,MAX_PATH);
    wstring command=L"\""+wstring(exe)+L"\" /index";
    STARTUPINFOW start{sizeof(start)};
    PROCESS_INFORMATION process{};
    if (CreateProcessW(exe,command.data(),nullptr,nullptr,FALSE,BELOW_NORMAL_PRIORITY_CLASS,
                       nullptr,nullptr,&start,&process)) {
        CloseHandle(process.hThread);
        builder=process.hProcess;
        lastBuild=GetTickCount64();
    }
}

using View=std::wstring_view;
const wchar_t* data=nullptr;
size_t length=0;
void reload() {
    HANDLE file=CreateFileW(indexPath().c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{};
    GetFileSizeEx(file,&size);
    HANDLE mapping=CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr);
    CloseHandle(file);
    if (!mapping) return;
    auto next=static_cast<const wchar_t*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,0));
    CloseHandle(mapping);
    if (!next) return;
    if (data) UnmapViewOfFile(data);
    data=next;
    length=size.QuadPart/sizeof(wchar_t);
}

Catalog results;
void search(wstring term, const wstring& filter) {
    results.clear();
    if (!data || (term.empty() && filter.empty())) return;
    CharLowerBuffW(term.data(),static_cast<DWORD>(term.size()));
    struct Hit { View parent,name; bool directory; int rank; };
    std::vector<Hit> hits;
    View parent;
    for (size_t i=0; i<length;) {
        size_t n=data[i++];
        if (n>=length-i) break;
        View key(data+i,n);
        i+=n;
        size_t original=data[i++];
        if (original>length-i) break;
        View name(data+i,original);
        i+=original;
        if (!n) { parent=name; continue; }
        if (i>=length) break;
        bool directory=data[i++]!=0;
        auto pos=key.find(term);
        if (pos==View::npos) continue;
        if (filter==L"folder" && !directory) continue;
        if (filter==L"file" && directory) continue;
        if (!filter.empty() && filter!=L"folder" && filter!=L"file") {
            auto dot=key.rfind(L'.');
            if (directory || dot==View::npos || key.substr(dot+1)!=filter) continue;
        }
        // Short queries usually target app aliases such as "vsc" or "math".
        int rank=key==term ? (term.size()<=4 ? 3 : 0) : pos==0 ? 4 : 6;
        auto better=[](const Hit& a,const Hit& b) {
            if (a.rank!=b.rank) return a.rank<b.rank;
            return a.name.size()<b.name.size();
        };
        Hit hit{parent,name,directory,rank};
        if (hits.size()==48 && !better(hit,hits.back())) continue;
        hits.insert(std::upper_bound(hits.begin(),hits.end(),hit,better),hit);
        if (hits.size()>48) hits.pop_back();
    }
    for (const auto& hit:hits) {
        Entry entry;
        entry.name=hit.name;
        entry.parent=hit.parent;
        entry.directory=hit.directory;
        entry.rank=hit.rank;
        results.push_back(std::move(entry));
    }
}
}
