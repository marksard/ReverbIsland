/*!
 * SystemConfig
 * Copyright 2025 marksard
 * This software is released under the MIT license.
 * see https://opensource.org/licenses/MIT
 */

#pragma once

#include <Arduino.h>

// 基本設定
struct SystemConfig
{
    char ver[15] = "ri01conf_000\0";
    byte presetIndex;
    byte assignCVMode;
    byte assignCV2Pot;
    byte assignCVDepth;

    SystemConfig()
    {
        presetIndex = 0;
        assignCVMode = 0;
        assignCV2Pot = 2;
        assignCVDepth = 50;
    }
};
