#pragma once
#include <cmath>
#include <array>
#include <stdexcept>

namespace calc {
// Exponents of volts, amperes, seconds, metres and kilograms.
using Dimension=std::array<int,5>;
struct Unit { const wchar_t* name; double scale; Dimension dim; };
constexpr Unit units[]={
    {L"V",1,{1}}, {L"A",1,{0,1}}, {L"Ω",1,{1,-1}}, {L"Ohm",1,{1,-1}},
    {L"W",1,{1,1}}, {L"F",1,{-1,1,1}}, {L"H",1,{1,-1,1}},
    {L"Hz",1,{0,0,-1}}, {L"s",1,{0,0,1}}, {L"min",60,{0,0,1}}, {L"h",3600,{0,0,1}},
    {L"J",1,{1,1,1}}, {L"Wh",3600,{1,1,1}}, {L"C",1,{0,1,1}}, {L"Ah",3600,{0,1,1}},
    {L"m",1,{0,0,0,1}}, {L"in",0.0254,{0,0,0,1}}, {L"ft",0.3048,{0,0,0,1}},
    {L"mi",1609.344,{0,0,0,1}}, {L"g",.001,{0,0,0,0,1}}, {L"lb",.45359237,{0,0,0,0,1}}
};
struct Value { double number; Dimension dim{}; };
inline Value unit(const wstring& name) {
    for (auto& u:units) if (name==u.name) return {u.scale,u.dim};
    static constexpr struct { wchar_t symbol; double scale; } prefixes[]={
        {L'p',1e-12},{L'n',1e-9},{L'u',1e-6},{L'µ',1e-6},{L'μ',1e-6},{L'm',.001},
        {L'c',.01},{L'k',1000},{L'M',1e6},{L'G',1e9}
    };
    for (auto p:prefixes) if (name.front()==p.symbol)
        for (auto& u:units) if (name.substr(1)==u.name) return {p.scale*u.scale,u.dim};
    throw std::invalid_argument("unit");
}

struct Parser {
    const wchar_t* cursor;
    bool operation=false;
    void spaces() { while (iswspace(*cursor)) ++cursor; }
    bool take(wchar_t c) {
        spaces();
        if (*cursor!=c) return false;
        ++cursor;
        return true;
    }
    Value factor() {
        if (take(L'-')) {
            auto value=factor();
            value.number=-value.number;
            return value;
        }
        if (take(L'(')) {
            auto value=sum();
            if (!take(L')')) throw std::invalid_argument("parenthesis");
            return value;
        }
        wchar_t* end=nullptr;
        double number=wcstod(cursor,&end);
        if (end==cursor || !std::isfinite(number)) throw std::invalid_argument("number");
        cursor=end;
        spaces();
        auto start=cursor;
        while (*cursor && !iswspace(*cursor) && !wcschr(L"+-*/^()%=",*cursor)) ++cursor;
        Value value{number};
        if (cursor!=start) {
            value=unit(wstring(start,cursor));
            value.number*=number;
            operation=true;
        }
        if (take(L'%')) { value.number/=100; operation=true; }
        return value;
    }
    Value power() {
        Value left=factor();
        if (take(L'^')) {
            auto exponent=power();
            if (left.dim!=Dimension{} || exponent.dim!=Dimension{}) throw std::invalid_argument("power");
            left.number=std::pow(left.number,exponent.number);
            operation=true;
        }
        return left;
    }
    Value product() {
        auto left=power();
        while (true) {
            bool multiply=take(L'*');
            if (!multiply && !take(L'/')) return left;
            auto right=power();
            operation=true;
            if (!multiply && right.number==0) throw std::invalid_argument("zero");
            left.number=multiply ? left.number*right.number : left.number/right.number;
            for (size_t i=0;i<left.dim.size();++i)
                left.dim[i]+=multiply ? right.dim[i] : -right.dim[i];
        }
    }
    Value sum() {
        auto left=product();
        while (true) {
            bool add=take(L'+');
            if (!add && !take(L'-')) return left;
            auto right=product();
            if (left.dim!=right.dim) throw std::invalid_argument("dimension");
            left.number+=add ? right.number : -right.number;
            operation=true;
        }
    }
};

inline wstring evaluate(wstring text) {
    if (text.empty() || !wcschr(L"0123456789(-.,=",text.front())) return {};
    try {
        std::replace(text.begin(),text.end(),L',',L'.');
        std::replace(text.begin(),text.end(),L'×',L'*');
        std::replace(text.begin(),text.end(),L'÷',L'/');
        auto sep=text.find(L" to ");
        if (sep==wstring::npos) sep=text.find(L" in ");
        wstring target;
        if (sep!=wstring::npos) { target=text.substr(sep+4); text.resize(sep); }
        Parser parser{text.c_str()};
        bool forced=parser.take(L'=');
        Value value=parser.sum();
        parser.spaces();
        if (*parser.cursor || (!forced && !parser.operation) || !std::isfinite(value.number)) return {};
        if (!target.empty()) {
            auto desired=unit(target);
            if (desired.dim!=value.dim) return {};
            value.number/=desired.number;
        } else if (value.dim!=Dimension{}) {
            for (const auto& u:units) if (u.dim==value.dim) {
                target=u.name;
                value.number/=u.scale;
                break;
            }
            if (target.empty()) return {};
        }
        wchar_t result[64];
        swprintf_s(result,L"%.10g",value.number);
        return wstring(result)+(target.empty()?L"":L" "+target);
    } catch (const std::invalid_argument&) { return {}; }
}
}
