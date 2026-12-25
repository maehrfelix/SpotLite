#pragma once
int gridCell() { return (width-px(20))/4; }
void drawGrid(HDC dc) {
    for (int i=0;i<rowCount();++i) {
        int x=px(10)+(i%4)*gridCell(),y=px(74)+(i/4)*px(92);
        int index=firstRow()+i;
        auto& item=*matches[index];
        SetDCBrushColor(dc,index==selected ? RGB(95,95,95) : index==hover ? RGB(72,72,72) : RGB(58,58,58));
        RoundRect(dc,x+px(3),y+px(3),x+gridCell()-px(3),y+px(89),px(22),px(22));
        if (icons[i].icon)
            DrawIconEx(dc,x+(gridCell()-px(40))/2,y+px(12),icons[i].icon,px(40),px(40),0,nullptr,DI_NORMAL);
        label(dc,smallFont,item.name.c_str(),{x+px(9),y+px(54),x+gridCell()-px(9),y+px(83)},DT_CENTER);
    }
    int bottom=px(74)+px(92)*std::max(1,(rowCount()+3)/4);
    if (!rowCount()) label(dc,normalFont,loading?strings().loading:strings().noResults,{0,px(74),width,bottom},DT_CENTER);
    auto tip=tr(L"Ctrl+D  ·  Toggle favorite",L"Strg+D  ·  Favorit umschalten",L"Ctrl+D  ·  Modifier les favoris",L"Ctrl+D  ·  Cambiar favoritos");
    SetTextColor(dc,RGB(211,211,211));
    label(dc,smallFont,tip,{px(22),bottom,width-px(85),bottom+px(36)});
    if (matches.size()>gridSize) {
        auto page=std::to_wstring(selected/gridSize+1)+L" / "+std::to_wstring((matches.size()+gridSize-1)/gridSize);
        label(dc,smallFont,page.c_str(),{width-px(85),bottom,width-px(22),bottom+px(36)},DT_RIGHT);
    }
}

void drawPreview(HDC dc) {
    if (!media || !media->image) {
        auto status=media ? tr(L"Preview unavailable",L"Vorschau nicht verfügbar",L"Aperçu indisponible",L"Vista previa no disponible") : L"…";
        label(dc,normalFont,status,{0,px(74),width,px(405)},DT_CENTER);
        return;
    }
    BITMAP bm{};
    GetObjectW(media->image,sizeof(bm),&bm);
    double scale=std::min(double(width-px(40))/bm.bmWidth,double(px(290))/bm.bmHeight);
    int w=int(scale*bm.bmWidth),h=int(scale*bm.bmHeight);
    HDC image=CreateCompatibleDC(dc);
    auto old=SelectObject(image,media->image);
    SetStretchBltMode(dc,HALFTONE);
    SetBrushOrgEx(dc,0,0,nullptr);
    StretchBlt(dc,(width-w)/2,px(74)+(px(290)-h)/2,w,h,image,0,0,bm.bmWidth,bm.bmHeight,SRCCOPY);
    SelectObject(image,old);
    DeleteDC(image);
    if (!matches.empty()) label(dc,smallFont,matches[selected]->name.c_str(),{px(20),px(370),width-px(20),px(410)},DT_CENTER);
}
