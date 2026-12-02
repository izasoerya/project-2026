#if !defined(DB_H)
#define DB_H

#include <Arduino.h>
#include <Preferences.h>
#include "../consts/global_config.h"
#include "../models/task_context.h" // ModbusRegister::baudToCode, TipSnapshot

/**
 * Persistent settings in NVS (Preferences), same API as slave-arr (LittleFS on the ESP8266)
 * minus the MQTT / OTA keys. NVS does its own wear levelling, which matters for the tip
 * counts that are rewritten every TIP_SAVE_PERIOD while it rains.
 */
class DB
{
private:
    static constexpr const char *NAMESPACE = "app_config";
    static constexpr const char *KEY_SLAVE_ID = "slave_id";
    static constexpr const char *KEY_BAUD_RATE = "baud_rate";
    static constexpr const char *KEY_TIPS = "tips"; // TipSnapshot

    static bool open(Preferences &prefs, bool readOnly)
    {
        if (!prefs.begin(NAMESPACE, readOnly))
        {
            // Read-only open fails on first boot when the namespace doesn't exist yet;
            // callers fall back to defaults, so only report write failures.
            if (!readOnly)
                LogSerial.println("[ERROR] DB: failed to open NVS namespace");
            return false;
        }
        return true;
    }

    static bool writeBytes(const char *key, const void *data, size_t len)
    {
        Preferences prefs;
        if (!open(prefs, false))
            return false;
        const bool ok = prefs.putBytes(key, data, len) == len;
        prefs.end();
        return ok;
    }

    // false = missing, or stored with another size (layout changed)
    static bool readBytes(const char *key, void *data, size_t len)
    {
        Preferences prefs;
        if (!open(prefs, true))
            return false;
        const bool ok = prefs.isKey(key) && prefs.getBytesLength(key) == len &&
                        prefs.getBytes(key, data, len) == len;
        prefs.end();
        return ok;
    }

public:
    // NVS is initialised by the core, nothing to mount. Kept for the same setup() as slave-arr.
    static bool begin() { return true; }

    // ---------- Modbus slave id (1..247) ----------
    static bool saveSlaveId(uint8_t slaveId) { return writeBytes(KEY_SLAVE_ID, &slaveId, sizeof(slaveId)); }

    // Returns the stored id, or defaultId if missing or out of range
    static uint8_t getSlaveId(uint8_t defaultId = GlobalConfig::SLAVE_ID)
    {
        uint8_t id = 0;
        if (!readBytes(KEY_SLAVE_ID, &id, sizeof(id)))
            return defaultId;
        return (id >= 1 && id <= 247) ? id : defaultId;
    }

    // ---------- Modbus baud rate ----------
    static bool saveBaudRate(uint32_t baudRate) { return writeBytes(KEY_BAUD_RATE, &baudRate, sizeof(baudRate)); }

    // Returns the stored baud, or defaultBaud if missing or not in BAUD_TABLE
    static uint32_t getBaudRate(uint32_t defaultBaud = GlobalConfig::MODBUS_BAUD_RATE)
    {
        uint32_t baud = 0;
        if (!readBytes(KEY_BAUD_RATE, &baud, sizeof(baud)))
            return defaultBaud;
        return ModbusRegister::baudToCode(baud) != ModbusRegister::BAUD_INVALID ? baud : defaultBaud;
    }

    // ---------- Tip counts (survive crash / reboot) ----------
    static bool saveTips(const TipSnapshot &snapshot) { return writeBytes(KEY_TIPS, &snapshot, sizeof(snapshot)); }
    static bool getTips(TipSnapshot &snapshot) { return readBytes(KEY_TIPS, &snapshot, sizeof(snapshot)); }
};

#endif // DB_H
