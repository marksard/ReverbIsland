/*!
 * i2c24LC32Emulation
 * Copyright 2025 marksard
 * This software is released under the MIT license.
 * see https://opensource.org/licenses/MIT
 */

#pragma once

#include <Arduino.h>
#include <vector>
#include <hardware/i2c.h>
#include "pico/i2c_slave.h"
#include "EepromHex.hpp"

#define ALLOW_MASTER_WRITES false
static const size_t PRESET_SIZE = 512;
static const size_t PRESET_COUNT = 8;
static const size_t MAX_EEPROM_SLAVE_SIZE = PRESET_SIZE * PRESET_COUNT;
static uint8_t *eepromImage = nullptr;

// ---------- Intel HEX parser ----------
// Minimal parser: supports Data Records (00), End Of File (01), Extended Linear Address (04).
// Does not support other record types (but could be extended).
// Fills outImage with data up to maxSize. Returns true if any data loaded.
bool parseIntelHex(const char *hexText, uint8_t *outImage, size_t maxSize)
{
    if (!hexText)
        return false;

    // We'll keep track of highest written address
    uint32_t upperAddress = 0; // from type 04 records (extended linear address)
    uint32_t highest = 0;
    const char *p = hexText;
    bool anyData = false;

    while (*p)
    {
        // Skip until ':' or EOF
        if (*p != ':')
        {
            p++;
            continue;
        }
        // Move past ':'
        p++;
        // Line format: llaaaa tt [dd...] cc
        // read byte count (2 hex)
        char buf2[5] = {0};
        // helper lambda to read hex nibble pairs
        auto readHexByte = [&](const char *&q, uint8_t &out) -> bool
        {
            if (!isxdigit(q[0]) || !isxdigit(q[1]))
                return false;
            char tmp[3] = {q[0], q[1], 0};
            out = (uint8_t)strtoul(tmp, NULL, 16);
            q += 2;
            return true;
        };

        uint8_t byteCount = 0;
        if (!readHexByte(p, byteCount))
            break;
        uint8_t addrHi, addrLo;
        if (!readHexByte(p, addrHi))
            break;
        if (!readHexByte(p, addrLo))
            break;
        uint16_t address = (uint16_t(addrHi) << 8) | addrLo;

        uint8_t recordType = 0;
        if (!readHexByte(p, recordType))
            break;

        // read data bytes
        std::vector<uint8_t> data;
        data.reserve(byteCount);
        for (uint8_t i = 0; i < byteCount; ++i)
        {
            uint8_t b;
            if (!readHexByte(p, b))
                return anyData;
            data.push_back(b);
        }
        uint8_t checksum = 0;
        if (!readHexByte(p, checksum))
            break;

        // Process record types
        if (recordType == 0x00)
        {
            // Data record
            uint32_t absAddr = (upperAddress << 16) | address;
            if (absAddr + data.size() > maxSize)
            {
                //  clamp writing to maxSize
                size_t writable = 0;
                if (absAddr < maxSize)
                    writable = maxSize - absAddr;
                for (size_t i = 0; i < writable; ++i)
                {
                    outImage[absAddr + i] = data[i];
                }
                highest = max(highest, (uint32_t)(absAddr + writable - 1));
            }
            else
            {
                for (size_t i = 0; i < data.size(); ++i)
                {
                    outImage[absAddr + i] = data[i];
                }
                highest = max(highest, (uint32_t)(absAddr + data.size() - 1));
            }
            anyData = true;
        }
        else if (recordType == 0x01)
        {
            // End Of File
            break;
        }
        else if (recordType == 0x04)
        {
            // Extended Linear Address record: two bytes MSB
            if (data.size() >= 2)
            {
                upperAddress = (uint32_t(data[0]) << 8) | data[1];
            }
            else
            {
                upperAddress = 0;
            }
        }
        else
        {
            // ignore other record types for now
        }

        // Skip to next line (if not already at newline)
        while (*p && *p != '\n' && *p != '\r')
            p++;
    }

    return anyData;
}

// ---------- I2C Slave Event Callback ----------
static void onI2cSlaveEvent(i2c_inst_t *i2c, i2c_slave_event_t event)
{
    static uint8_t addrBuf[2];
    static int addrByteCount = 0;
    static uint16_t currentAddress = 0;

    switch (event)
    {
    case I2C_SLAVE_RECEIVE:
    {
        uint8_t data = i2c_read_byte_raw(i2c);
        if (addrByteCount < 2)
        {
            addrBuf[addrByteCount++] = data;
            if (addrByteCount == 2)
            {
                currentAddress = ((uint16_t)addrBuf[0] << 8) | addrBuf[1];
                if (currentAddress >= MAX_EEPROM_SLAVE_SIZE)
                {
                    currentAddress = 0;
                }
            }
            // No test for writes
        }
        else if (ALLOW_MASTER_WRITES)
        {
            if (currentAddress < MAX_EEPROM_SLAVE_SIZE)
            {
                eepromImage[currentAddress++] = data;
            }
            else
            {
                currentAddress = 0;
            }
        }
        break;
    }
    case I2C_SLAVE_REQUEST:
    {
        // Send PRESET_SIZE bytes for FV-1 EEPROM emulation.
        i2c_write_raw_blocking(i2c, &eepromImage[currentAddress], PRESET_SIZE);
        currentAddress += PRESET_SIZE;
        // i2c_write_byte_raw(i2c, eepromImage[currentAddress]);
        // currentAddress++;
        if (currentAddress >= MAX_EEPROM_SLAVE_SIZE)
        {
            currentAddress = 0;
        }
        addrByteCount = 0;
        break;
    }
    case I2C_SLAVE_FINISH:
        addrByteCount = 0;
        break;
    default:
        break;
    }
}

void initI2C24LC32Emu(i2c_inst_t *i2c, uint8_t sda, uint8_t scl)
{
    eepromImage = (uint8_t *)calloc(MAX_EEPROM_SLAVE_SIZE, 1);
    parseIntelHex(eeprom01Hex, eepromImage, MAX_EEPROM_SLAVE_SIZE);

    // 24LC32 typical I2C speed is 400kHz
    i2c_init(i2c, 400 * 1000);
    gpio_set_function(sda, GPIO_FUNC_I2C);
    gpio_set_function(scl, GPIO_FUNC_I2C);
    // Use FV-1 internal pull-up
    // gpio_pull_up(sda);
    // gpio_pull_up(scl);
    // 0x50 is the typical 7-bit I2C address for EEPROMs
    i2c_slave_init(i2c, 0x50, &onI2cSlaveEvent);
}
