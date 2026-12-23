// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - user interface texts
// Copyright (c) 2026 Markus Debus
//
// The texts of each language are in lang_<code>.inc. A text that is missing in
// a language falls back to English. Format strings use %ls for strings and %d
// for numbers (portable between MSVC and MinGW), in the same order as in English.
#include "lang.h"
#include <windows.h>
#include <cwctype>

namespace {

struct Entry { StrId id; const wchar_t* text; };

const Entry kEn[] = {
#include "lang_en.inc"
};
const Entry kDe[] = {
#include "lang_de.inc"
};
const Entry kFr[] = {
#include "lang_fr.inc"
};
const Entry kEs[] = {
#include "lang_es.inc"
};
const Entry kIt[] = {
#include "lang_it.inc"
};
const Entry kNl[] = {
#include "lang_nl.inc"
};
const Entry kPt[] = {
#include "lang_pt.inc"
};
const Entry kPl[] = {
#include "lang_pl.inc"
};
const Entry kCs[] = {
#include "lang_cs.inc"
};
const Entry kSv[] = {
#include "lang_sv.inc"
};
const Entry kDa[] = {
#include "lang_da.inc"
};
const Entry kNb[] = {
#include "lang_nb.inc"
};
const Entry kFi[] = {
#include "lang_fi.inc"
};

struct LangDef {
    LangInfo info;
    WORD primary;            // PRIMARYLANGID for the automatic choice
    const Entry* texts;
    size_t count;
};

#define LANGDEF(code, name, prim, arr) { { L##code, name }, prim, arr, sizeof(arr) / sizeof(arr[0]) }

// sorted by the native name (as shown in the Language menu)
const LangDef kLangs[] = {
    LANGDEF("cs", L"\u010Ce\u0161tina", LANG_CZECH, kCs),
    LANGDEF("da", L"Dansk", LANG_DANISH, kDa),
    LANGDEF("de", L"Deutsch", LANG_GERMAN, kDe),
    LANGDEF("en", L"English", LANG_ENGLISH, kEn),
    LANGDEF("es", L"Espa\u00F1ol", LANG_SPANISH, kEs),
    LANGDEF("fr", L"Fran\u00E7ais", LANG_FRENCH, kFr),
    LANGDEF("it", L"Italiano", LANG_ITALIAN, kIt),
    LANGDEF("nl", L"Nederlands", LANG_DUTCH, kNl),
    LANGDEF("nb", L"Norsk", LANG_NORWEGIAN, kNb),
    LANGDEF("pl", L"Polski", LANG_POLISH, kPl),
    LANGDEF("pt", L"Portugu\u00EAs", LANG_PORTUGUESE, kPt),
    LANGDEF("fi", L"Suomi", LANG_FINNISH, kFi),
    LANGDEF("sv", L"Svenska", LANG_SWEDISH, kSv),
};
const size_t kLangCount = sizeof(kLangs) / sizeof(kLangs[0]);
LangInfo g_infos[sizeof(kLangs) / sizeof(kLangs[0])];

const wchar_t* g_table[S__COUNT] = {};
const LangDef* g_lang = nullptr;

const LangDef* FindLang(const std::wstring& code)
{
    for (const LangDef& l : kLangs)
        if (code == l.info.code) return &l;
    return nullptr;
}

void Fill()
{
    if (!g_lang) g_lang = FindLang(L"en");
    for (auto& p : g_table) p = nullptr;
    for (size_t i = 0; i < g_lang->count; ++i) g_table[g_lang->texts[i].id] = g_lang->texts[i].text;
    for (const Entry& e : kEn)
        if (!g_table[e.id]) g_table[e.id] = e.text;
    for (auto& p : g_table)
        if (!p) p = L"?";
}

} // namespace

const LangInfo* LangList(int* count)
{
    for (size_t i = 0; i < kLangCount; ++i) g_infos[i] = kLangs[i].info;
    if (count) *count = (int)kLangCount;
    return g_infos;
}

void LangInit(const std::wstring& setting)
{
    std::wstring s;
    for (wchar_t c : setting) s += (wchar_t)towlower(c);
    if (s == L"no" || s == L"nn") s = L"nb";
    g_lang = FindLang(s);
    if (!g_lang) {
        WORD prim = PRIMARYLANGID(GetUserDefaultUILanguage());
        for (const LangDef& l : kLangs)
            if (l.primary == prim) { g_lang = &l; break; }
    }
    Fill();
}

const wchar_t* LangCurrent()
{
    if (!g_lang) Fill();
    return g_lang->info.code;
}

const wchar_t* T(StrId id)
{
    if (id < 0 || id >= S__COUNT) return L"?";
    if (!g_table[0]) Fill();
    return g_table[id];
}
