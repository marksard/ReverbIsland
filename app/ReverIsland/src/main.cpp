/*!
 * Reverb Island
 * Copyright 2023 marksard
 * This software is released under the MIT license.
 * see https://opensource.org/licenses/MIT
 */

#include <Arduino.h>
#include <EEPROM.h>
#include <hardware/pwm.h>
#include <hardware/gpio.h>
#include <U8g2lib.h>
#include "../lib/Button.hpp"
#include "../lib/SmoothAnalogRead.hpp"
#include "../lib/EEPROMConfigIO.hpp"
#include "../lib/pwm_wrapper.h"
#include "basicconfig.h"
#include "SystemConfig.hpp"

#include "Presets.hpp"
#include "Settings.hpp"
#include "EzOscilloscope.hpp"
#include "i2c24LC32Emu.hpp"

EEPROMConfigIO<SystemConfig> systemConfig(0);

// 操作関係
static Button sw0;
static Button sw1;
static SmoothAnalogRead pots[POTS_MAX];
static uint pwmPotGpios[POTS_MAX] = {PWM_POT0, PWM_POT1, PWM_POT2};

static SmoothAnalogRead cv;
static EzOscilloscope ezOscillo;

// 表示関係
static U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R2, /* reset=*/U8X8_PIN_NONE);
// static int8_t presetIndex = 0;
static uint16_t potValues[POTS_MAX] = {0};
static uint16_t potSettingValues[POTS_MAX] = {0};
static bool isInitOLED = false;
static uint8_t dispMode = 0;
static uint8_t unlock[3] = {0};

const int _outMask = (1u << T0) | (1u << ROM1) | (1u << ROM2) | (1u << S0) | (1u << S1) | (1u << S2);
uint32_t _pinMask = 0;

void set_masked_gpio(uint8_t pin, int status)
{
    if (status != 0)
    {
        _pinMask |= 1u << pin;
    }
    else
    {
        _pinMask = _pinMask & ~(1u << pin);
    }
}

void process_masked_gpio()
{
    gpio_put_masked(_outMask, _pinMask);
}

void initOLED()
{
    u8g2.begin();
    u8g2.setContrast(40);
    u8g2.setFontPosTop();
    u8g2.setDrawColor(2);
#ifndef PROTO
    u8g2.setFlipMode(1);
#endif
    initPresets(&u8g2);
    initSettings(&u8g2);
}

// プリセットの現在値から現在のROM/EEPROM切り替え設定を行う
void setRomBit(uint8_t index)
{
#ifdef USE_EEPROM_EMULATION
    gpio_put(T0, HIGH); // external
    gpio_put(ROM1, LOW);
    gpio_put(ROM2, LOW);
    return;
#endif

    static uint8_t mapIndexOld = 255;
    uint8_t mapIndex = index / PRESET_SELECT_MAX;
    if (mapIndexOld == mapIndex)
    {
        return;
    }

    mapIndexOld = mapIndex;
    uint8_t t0 = LOW;
    uint8_t rom1 = LOW;
    uint8_t rom2 = LOW;
    switch (mapIndex)
    {
    case 0:
        t0 = LOW;
        rom1 = HIGH;
        rom2 = HIGH;
        break;
    case 1:
        t0 = HIGH;
        rom1 = LOW;
        rom2 = HIGH;
        break;
    case 2:
        t0 = HIGH;
        rom1 = HIGH;
        rom2 = LOW;
        break;
    default:
        t0 = LOW;
        rom1 = HIGH;
        rom2 = HIGH;
        break;
    }

    gpio_put(T0, t0);
    gpio_put(ROM1, rom1);
    gpio_put(ROM2, rom2);
}

// プリセットの現在値からプリセット設定を行う
void setPresetBit(uint8_t index)
{
    static uint8_t indexOld = 255;
    if (indexOld == index)
    {
        return;
    }

    indexOld = index;
    // presetIndexは8以上入るがretReadで3bitしか読んでないので問題なし
    gpio_put(S0, bitRead(index, 0));
    gpio_put(S1, bitRead(index, 1));
    gpio_put(S2, bitRead(index, 2));
}

template <typename su = uint8_t>
su constrainCyclic(su value, su min, su max)
{
    if (value > max)
        return min;
    if (value < min)
        return max;
    return value;
}

void resetUnlock()
{
    systemConfig.saveUserConfig();
    for (uint8_t i = 0; i < 3; ++i)
    {
        unlock[i] = 0;
    }
}

void updatePresetsValues(bool forceUpdate = false)
{
    // ポット処理更新
    for (uint8_t i = 0; i < POTS_MAX; ++i)
    {
        uint16_t readValue = pots[i].analogRead();
        uint8_t value = (*(uint8_t *)(values[systemConfig.Config.presetIndex][i][0]));
        uint8_t min = (*(uint8_t *)values[systemConfig.Config.presetIndex][i][1]);
        uint8_t max = (*(uint8_t *)values[systemConfig.Config.presetIndex][i][2]);
        uint8_t pot8bit = constrain(map(readValue, 0, POTS_MAX_VALUE, min, max), min, max);
        if (pot8bit == value || forceUpdate)
        {
            unlock[i] = 1;
        }

        uint16_t potPulseValue = 0;
        // CV入力の加算処理
        if (systemConfig.Config.assignCV2Pot == i && systemConfig.Config.assignCVDepth > 0)
        {
            uint16_t cvValue = cv.analogReadDirectFast() * (0.01 * systemConfig.Config.assignCVDepth);
            uint16_t uniHalfPoint = (uint16_t)(POTS_MAX_VALUE * (0.01 * systemConfig.Config.assignCVDepth)) >> 1;

            uint8_t cv8bit = constrain(map(cvValue, 0, POTS_MAX_VALUE, min, max), min, max);
            uint8_t uniHalfPoint8bit = constrain(map(uniHalfPoint, 0, POTS_MAX_VALUE, min, max), min, max);

            uint16_t addCv = 0;
            uint8_t addCv8bit = 0;

            if (systemConfig.Config.assignCVMode == 0)
            {
                addCv = readValue;
                addCv8bit = pot8bit;
            }
            else if (systemConfig.Config.assignCVMode == 1)
            {
                addCv = constrain(readValue + cvValue, 0, POTS_MAX_VALUE);
                addCv8bit = constrain(pot8bit + cv8bit, min, max);
            }
            else if (systemConfig.Config.assignCVMode == 2)
            {
                long cvUni = constrain((long)(cvValue - uniHalfPoint), -POTS_MAX_VALUE, POTS_MAX_VALUE);
                addCv = constrain(readValue + cvUni, 0, POTS_MAX_VALUE);

                int16_t cv8bitUni = constrain((int16_t)(cv8bit - uniHalfPoint8bit), -max, max);
                addCv8bit = constrain(pot8bit + cv8bitUni, min, max);
            }

            potPulseValue = addCv;
            (*(uint8_t *)(values[systemConfig.Config.presetIndex][i][0])) = addCv8bit;
            pwm_set_gpio_level(pwmPotGpios[i], potPulseValue);
        }
        else if (unlock[i])
        {
            potPulseValue = readValue;
            (*(uint8_t *)(values[systemConfig.Config.presetIndex][i][0])) = pot8bit;
            pwm_set_gpio_level(pwmPotGpios[i], potPulseValue);
        }
        else
        {
            potPulseValue = map(value, min, max, 0, POTS_MAX_VALUE);
            pwm_set_gpio_level(pwmPotGpios[i], potPulseValue);
        }
        potValues[i] = readValue;
    }
}

void updateSettings()
{
    uint8_t settingIndex = 0;
    // ポット処理更新
    for (uint8_t i = 0; i < POTS_MAX; ++i)
    {
        uint16_t readValue = pots[i].analogRead();
        uint8_t value = (*(uint8_t *)(settingValues[settingIndex][i][0]));
        uint8_t min = (*(uint8_t *)settingValues[settingIndex][i][1]);
        uint8_t max = (*(uint8_t *)settingValues[settingIndex][i][2]);
        uint8_t pot8bit = constrain(map(readValue, 0, POTS_MAX_VALUE, min, max), min, max);
        if (pot8bit == value)
        {
            unlock[i] = 1;
        }

        if (unlock[i])
        {
            (*(uint8_t *)(settingValues[settingIndex][i][0])) = pot8bit;
        }

        potSettingValues[i] = readValue;
    }
}

void updatePresetMenu(uint8_t stateSw0, uint8_t stateSw1)
{
    updatePresetsValues();
    // ボタン処理：プリセット変更
    if (stateSw0 == 2)
    {
        systemConfig.Config.presetIndex = constrainCyclic(systemConfig.Config.presetIndex + 1, 0, PRESET_TOTAL - 1);
        setRomBit(systemConfig.Config.presetIndex);
        setPresetBit(systemConfig.Config.presetIndex);
    }
    else if (stateSw0 == 4)
    {
        dispMode = 1;
        resetUnlock();
    }
    else if (stateSw1 == 2)
    {
        systemConfig.Config.presetIndex = constrainCyclic(systemConfig.Config.presetIndex - 1, 0, PRESET_TOTAL - 1);
        setRomBit(systemConfig.Config.presetIndex);
        setPresetBit(systemConfig.Config.presetIndex);
    }
    else if (stateSw1 == 4)
    {
        dispMode = 2;
        resetUnlock();
    }
}

void updateOscillo(uint8_t stateSw0, uint8_t stateSw1)
{
    updatePresetsValues();
    if (stateSw0 == 2)
    {
        ezOscillo.incDelay();
    }
    else if (stateSw0 == 4)
    {
        dispMode = 0;
        resetUnlock();
    }
    else if (stateSw1 == 2)
    {
        ezOscillo.decDelay();
    }
    else if (stateSw1 == 4)
    {
        dispMode = 2;
        resetUnlock();
    }
}

void updateCVSetting(uint8_t stateSw0, uint8_t stateSw1)
{
    updateSettings();
    if (stateSw0 == 2)
    {
    }
    else if (stateSw0 == 4)
    {
        dispMode = 1;
        resetUnlock();
    }
    else if (stateSw1 == 2)
    {
    }
    else if (stateSw1 == 4)
    {
        dispMode = 0;
        resetUnlock();
    }
}

// CPU 1は操作系専用
void setup()
{
    // Serial.begin(9600);
    // while (!Serial)
    // {
    // }
    // sleep_ms(500);

    set_sys_clock_hz(CPU_CLOCK, true);
    pinMode(23, OUTPUT);
    gpio_put(23, HIGH);

#ifdef USE_EEPROM_EMULATION
    pinMode(FV1_PWR_EN, OUTPUT);
    gpio_put(FV1_PWR_EN, HIGH); // power off
#endif

    pinMode(T0, OUTPUT);
    pinMode(S0, OUTPUT);
    pinMode(S1, OUTPUT);
    pinMode(S2, OUTPUT);
    pinMode(ROM1, OUTPUT);
    pinMode(ROM2, OUTPUT);
    gpio_put(T0, HIGH); // internal
    gpio_put(S0, HIGH);
    gpio_put(S1, LOW);
    gpio_put(S2, HIGH);
    gpio_put(ROM1, LOW);
    gpio_put(ROM2, LOW);

#ifdef USE_EEPROM_EMULATION
    initFatFsLoadHex();
    initI2C24LC32Emu(i2c1, EEPROM_SLAVE_SDA, EEPROM_SLAVE_SCL);
#endif

    sw0.init(SW0);
    sw1.init(SW1);
    sw0.setHoldTime(1000);
    sw1.setHoldTime(1000);
    cv.init(CV);
    pots[0].init(POT0);
    pots[1].init(POT1);
    pots[2].init(POT2);
    initPWM(pwmPotGpios[0], PWM_RESO);
    initPWM(pwmPotGpios[1], PWM_RESO);
    initPWM(pwmPotGpios[2], PWM_RESO);

    // 空読みして内部状態を安定させる
    for (uint8_t i = 0; i < 255; ++i)
    {
        potValues[0] = pots[0].analogReadDirectFast();
        potValues[1] = pots[1].analogReadDirectFast();
        potValues[2] = pots[2].analogReadDirectFast();
    }

    systemConfig.initEEPROM();
    systemConfig.loadUserConfig();

    // setRomBit(systemConfig.Config.presetIndex);
    // setPresetBit(systemConfig.Config.presetIndex);

    updatePresetsValues(true);
    ezOscillo.init(&u8g2, &cv, POTS_ROW * 16);
    initOLED();
    isInitOLED = true;

#ifdef USE_EEPROM_EMULATION
    // FV-1 power on
    gpio_put(FV1_PWR_EN, LOW);
#endif
}

// eepromエミュレーションの場合
// FV-1パワーオン直後はi2Cがまだ不安定なのか、プリセット選択が失敗するので
// mainループで少し待ってからプリセット選択する
// eepromエミュレーションでない場合はsetup()で呼んでも問題ないが、処理を一緒にしている
ulong firstLoadPresetWaitTime = 500;
bool firstLoadPresetWaitDone = false;

void loop()
{
    ulong mills = millis();
    if (firstLoadPresetWaitDone == false && mills > firstLoadPresetWaitTime)
    {
        firstLoadPresetWaitDone = true;
        setRomBit(systemConfig.Config.presetIndex);
        setPresetBit(systemConfig.Config.presetIndex);
    }

    // static uint8_t lastPresetIndex = systemConfig.Config.presetIndex;
    uint8_t stateSw0 = sw0.getState();
    uint8_t stateSw1 = sw1.getState();

    switch (dispMode)
    {
    case 0:
        updatePresetMenu(stateSw0, stateSw1);
        break;
    case 1:
        updateOscillo(stateSw0, stateSw1);
        break;
    case 2:
        updateCVSetting(stateSw0, stateSw1);
        break;
    default:
        break;
    }

    updateFatFsLoadHex();

    sleep_ms(1);
    tight_loop_contents();
}

// CPU 2は表示専用
void setup1()
{
}

void loop1()
{
    if (isInitOLED == false)
    {
        sleep_ms(33);
        tight_loop_contents();
        return;
    }

    switch (dispMode)
    {
    case 0:
        dispPresets(&u8g2, systemConfig.Config.presetIndex, potValues);
        break;
    case 1:
        ezOscillo.play();
        break;
    case 2:
        dispSettings(&u8g2, potSettingValues);
        break;
    default:
        break;
    }

    sleep_ms(33);
    tight_loop_contents();
}
