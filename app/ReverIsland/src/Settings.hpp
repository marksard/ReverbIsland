/*!
 * Setting
 * Copyright 2023 marksard
 * This software is released under the MIT license.
 * see https://opensource.org/licenses/MIT
 */ 

#pragma once

#include <Arduino.h>
#include <U8g2lib.h>
#include "basicconfig.h"
#include "ParamGroup.hpp"
#include "SystemConfig.hpp"

#define EXSETMENU_MAX 1

// プリセット名やパラメタ名などは、EEPROMには入ってないしEEPROMを直接読まないのでここで都度定義する必要がある
const static char *settingNames[EXSETMENU_MAX][4] = {
    // INTERNAL PRESETS
    {"CV Assig Setting", "Mode       ", "Dest Pot No", "Depth      "},
};

extern byte mode0;
extern byte mode1;
extern byte mode2;
extern EEPROMConfigIO<SystemConfig> systemConfig;

extern byte minValue;
static byte maxCVMode = 2;
static byte maxCV2Pot = POTS_MAX - 1;
static byte maxCVDepth = 100;
static ParamGroup settingGroup[EXSETMENU_MAX];

static byte *settingValues[EXSETMENU_MAX][POTS_MAX][4] =
{
    {
        {&systemConfig.Config.assignCVMode, &minValue, &maxCVMode, &mode2},
        {&systemConfig.Config.assignCV2Pot, &minValue, &maxCV2Pot, &mode1},
        {&systemConfig.Config.assignCVDepth, &minValue, &maxCVDepth, &mode1}, 
    },
};

void initSettings(U8G2 *pU8g2)
{
    for (byte i = 0; i < EXSETMENU_MAX; ++i)
    {
        settingGroup[i].init(pU8g2);
        settingGroup[i].attachNames(settingNames[i]);
        settingGroup[i].attachValues(settingValues[i]);
    }
}

void dispSettings(U8G2 *pU8g2, uint16_t values[POTS_MAX])
{
    pU8g2->clearBuffer();

    settingGroup[0].dispParamGroup(values);
    settingGroup[0].dispTitle();

    pU8g2->sendBuffer();
}