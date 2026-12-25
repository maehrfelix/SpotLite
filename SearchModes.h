#pragma once
bool suppressSpace=false,clipShortcut=false;

void gridEntries() {
    for (auto& app:apps) {
        app.uses=personal::counts[app.name];
        if (personal::pins.empty() || personal::pinned(app.name)) matches.push_back(&app);
    }
    std::sort(matches.begin(),matches.end(),[](Entry* a,Entry* b) {
        if (personal::pins.empty()) {
            if (a->uses!=b->uses) return a->uses>b->uses;
            return a->name<b->name;
        }
        auto& pins=personal::pins;
        return std::find(pins.begin(),pins.end(),a->name)<std::find(pins.begin(),pins.end(),b->name);
    });
}

void findEntries(HWND window) {
    wstring term=query,filter;
    auto colon=term.find(L':');
    if (colon!=wstring::npos && colon>0 && colon<=12) {
        filter=normalize(term.substr(0,colon));
        term.erase(0,colon+1);
        term.erase(0,term.find_first_not_of(L' '));
    }
    if (filter==L"clip") {
        if (!clipMode) {
            clipMode=true;
            media.reset();
            loadMedia(window,++mediaVersion,L"");
        }
        for (auto& item:clips)
            if (term.empty() || StrStrIW(item.name.c_str(),term.c_str())) matches.push_back(&item);
        return;
    }
    if (filter.empty() && query.rfind(L"g ",0)==0 && query.size()>2) {
        webTerm=query.substr(2);
        action.name=L"Google · "+webTerm;
        matches.push_back(&action);
        return;
    }
    if (filter.empty()) {
        auto result=calc::evaluate(query);
        if (!result.empty()) {
            if (languageIndex!=0) std::replace(result.begin(),result.end(),L'.',L',');
            action.name=result;
            matches.push_back(&action);
            return;
        }
    }
    auto normalized=normalize(term);
    auto key=compact(normalized);
    if ((filter.empty() && !key.empty()) || filter==L"app") {
        auto alias=personal::aliases.find(key);
        for (auto& app:apps) {
            app.rank=score(app,normalized,key);
            if (alias!=personal::aliases.end() && alias->second==app.name) app.rank=-1;
            if (app.rank==100 && fuzzy(app.search,key)) app.rank=5;
            if (app.rank<100) {
                app.uses=personal::counts[app.name];
                matches.push_back(&app);
            }
        }
    }
    if (filter!=L"app") {
        files::search(term,filter);
        for (auto& file:files::results) matches.push_back(&file);
    }
    std::sort(matches.begin(),matches.end(),[](Entry* a,Entry* b) {
        if (a->rank!=b->rank) return a->rank<b->rank;
        if (bool(a->id)!=bool(b->id)) return bool(a->id);
        if (a->uses!=b->uses) return a->uses>b->uses;
        if (a->name.size()!=b->name.size()) return a->name.size()<b->name.size();
        return a->name<b->name;
    });
}

void update(HWND window,bool preserveSelection);
void resetMode(HWND window) {
    preview=false;
    launcher=false;
    showingHistory=false;
    aliasTarget.clear();
    clipMode=false;
    media.reset();
    ++mediaVersion;
    selected=0;
    replaceText(L"");
    update(window,false);
    InvalidateRect(edit,nullptr,TRUE);
}

bool canPreview(const Entry& item) {
    if (item.directory || item.id || item.parent.empty()) return false;
    auto ext=PathFindExtensionW(item.name.c_str());
    for (auto format:{L".pdf",L".jpg",L".jpeg",L".png",L".gif",L".webp",L".bmp",L".tiff"})
        if (!_wcsicmp(ext,format)) return true;
    return false;
}

bool modeKey(HWND window,WPARAM key,LPARAM data) {
    bool ctrl=GetKeyState(VK_CONTROL)<0;
    bool shift=GetKeyState(VK_SHIFT)<0;
    bool repeat=(data & (1<<30))!=0;
    Entry* current=matches.empty()?nullptr:matches[selected];
    if (!aliasTarget.empty()) {
        if (key==VK_ESCAPE) { resetMode(window); return true; }
        if (key==VK_RETURN) {
            personal::alias(aliasTarget,compact(normalize(query)));
            resetMode(window);
            return true;
        }
        return false;
    }
    if (preview && (key==VK_ESCAPE || key==VK_SPACE)) {
        suppressSpace=key==VK_SPACE;
        if (!repeat) {
            preview=false;
            media.reset();
            ++mediaVersion;
            update(window,true);
        }
        return true;
    }
    if (key==VK_ESCAPE && (launcher || clipMode)) {
        resetMode(window);
        return true;
    }
    if (ctrl && shift && key=='V') {
        clipShortcut=true;
        replaceText(L"clip: ");
        return true;
    }
    if (key==VK_RIGHT && query.empty() && !launcher && !showingHistory) {
        launcher=true;
        selected=0;
        update(window,false);
        InvalidateRect(edit,nullptr,TRUE);
        return true;
    }
    if (current && current->id && ((ctrl && key=='D') || (launcher && key==VK_DELETE))) {
        if (!repeat && (key=='D' || personal::pinned(current->name))) {
            personal::toggle(current->name);
            update(window,true);
        }
        return true;
    }
    if (current && current->id && ctrl && key=='K') {
        aliasTarget=current->name;
        launcher=false;
        wstring existing;
        for (auto& pair:personal::aliases) if (pair.second==aliasTarget) existing=pair.first;
        replaceText(existing);
        update(window,false);
        SendMessageW(edit,EM_SETSEL,0,-1);
        return true;
    }
    if (launcher && (key==VK_UP || key==VK_DOWN || key==VK_LEFT || key==VK_RIGHT)) {
        if (!current) return true;
        if (key==VK_LEFT && !selected) { resetMode(window); return true; }
        int delta=key==VK_UP?-4:key==VK_DOWN?4:key==VK_LEFT?-1:1;
        selected=std::clamp(selected+delta,0,int(matches.size())-1);
        update(window,true);
        return true;
    }
    if (current && !current->parent.empty() && ctrl && key==VK_RETURN) {
        if (auto id=ILCreateFromPathW((current->parent+L"\\"+current->name).c_str())) {
            HRESULT opened=SHOpenFolderAndSelectItems(id,0,nullptr,0);
            ILFree(id);
            if (SUCCEEDED(opened)) DestroyWindow(window);
        }
        return true;
    }
    if (current && !shift && key==VK_SPACE && canPreview(*current)) {
        suppressSpace=true;
        if (!repeat) {
            preview=true;
            media.reset();
            loadMedia(window,++mediaVersion,current->parent+L"\\"+current->name);
            announceSelection(window);
            SetWindowPos(window,nullptr,0,0,width,px(420),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            SetWindowRgn(window,CreateRoundRectRgn(0,0,width+1,px(420)+1,px(40),px(40)),TRUE);
            InvalidateRect(window,nullptr,FALSE);
        }
        return true;
    }
    return preview && (key==VK_UP || key==VK_DOWN);
}
