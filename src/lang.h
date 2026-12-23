// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - user interface texts (13 European languages, see lang_*.inc)
// Copyright (c) 2026 Markus Debus
#pragma once
#include <string>

enum StrId {
    S_MENU, S_M_REPORT, S_M_COPY, S_M_LANG, S_M_LANG_AUTO, S_M_THEME, S_M_THEME_AUTO, S_M_LIGHT, S_M_DARK,
    S_M_CMDLINE, S_M_PROJECT, S_M_ABOUT, S_M_EXIT, S_B_REPORT, S_B_START, S_B_STOP, S_B_CANCEL, S_TAB_HISTORY,
    S_TAB_TEST, S_MINUTES, S_BATTERY_N, S_DEMO, S_HEALTH, S_V_GOOD, S_V_WORN, S_V_BAD, S_V_UNKNOWN, S_V_NOBAT,
    S_VT_GOOD, S_VT_WORN, S_VT_BAD, S_VT_UNKNOWN, S_VT_IMPLAUSIBLE, S_VT_NOBAT, S_LOADING, S_R_DESIGN,
    S_R_FULL, S_R_CYCLES, S_R_LEVEL, S_R_STATE, S_R_POWER, S_R_VOLTAGE, S_R_TEMP, S_R_REMAIN, S_R_CHEM,
    S_R_MANUF, S_R_MODEL, S_R_SERIAL, S_R_DATE, S_NA, S_ST_CHARGING, S_ST_DISCHARGING, S_ST_IDLE, S_HM,
    S_H_LOADING, S_H_NONE, S_H_SINCE, S_H_ALL, S_T_INTRO, S_T_SAVEWORK, S_T_UNPLUG, S_T_LOWCHARGE, S_T_IDLE,
    S_T_LOAD, S_T_LEFT, S_T_OK, S_T_WARN, S_T_BAD, S_T_NODATA, S_T_AC, S_T_USER, S_T_AVG, S_T_SAG,
    S_T_RUNTIME, S_T_EXCESS, S_T_X_OK, S_T_X_SAG, S_T_X_EXCESS, S_T_CRASH, S_D_TITLE, S_D_CUSTOMER,
    S_D_CHECKEDBY, S_D_NOTE, S_D_FILTER, S_P_TITLE, S_P_DATE, S_P_DEVICE, S_P_COMPUTER, S_P_OS, S_P_BATTERY,
    S_P_NOTTESTED, S_P_LEGEND, S_P_SOURCE, S_P_CREATED, S_E_SAVE, S_E_ARG, S_E_FILE, S_A_TITLE, S_A_DESC,
    S_A_LICENSE, S_A_PROJECT, S_A_WEBSITE, S_A_CONTACT, S_C_TITLE, S_C_TEXT,
    S__COUNT
};

struct LangInfo {
    const wchar_t* code;   // "en", "de", ... (setting value and /lang:xx)
    const wchar_t* name;   // name of the language in that language
};

const LangInfo* LangList(int* count);                // all languages, sorted by name
void           LangInit(const std::wstring& setting); // "auto" or a code from LangList()
const wchar_t* LangCurrent();                         // code of the active language
const wchar_t* T(StrId id);
