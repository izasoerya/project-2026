#if !defined(DB_H)
#define DB_H

#include <Arduino.h>
#include <LittleFS.h>
#include "../consts/global_config.h"
#include "../models/task_context.h" // ModbusRegister::baudToCode, TipSnapshot

/**
 * Persistent settings on LittleFS (the ESP8266 has no NVS), one small file per key.
 * LittleFS spreads writes over the whole filesystem, which matters for the tip counts
 * that are rewritten every TIP_SAVE_PERIOD while it rains.
 */
class DB
{
private:
    static constexpr const char *PATH_SLAVE_ID = "/slave_id";
    static constexpr const char *PATH_BAUD_RATE = "/baud_rate";
    static constexpr const char *PATH_VERSION = "/version";
    static constexpr const char *PATH_CMD_ID = "/last_cmd_id";   // dedupe for retained /cmd
    static constexpr const char *PATH_CMD_ACK = "/last_cmd_ack"; // ack resent when the same command comes back
    static constexpr const char *PATH_OTA_JOB = "/last_ota_job"; // dedupe for retained /ota
    static constexpr const char *PATH_OTA_REP = "/last_ota_rep"; // final report resent for the same job
    static constexpr const char *PATH_TIPS = "/tips";            // TipSnapshot

    static bool &mounted()
    {
        static bool value = false;
        return value;
    }

    static bool writeBytes(const char *path, const void *data, size_t len)
    {
        if (!mounted())
            return false;
        File f = LittleFS.open(path, "w");
        if (!f)
        {
            LogSerial.printf("[ERROR] DB: failed to open %s\n", path);
            return false;
        }
        const size_t written = f.write(static_cast<const uint8_t *>(data), len);
        f.close();
        return written == len;
    }

    // false = missing, or stored with another size (layout changed)
    static bool readBytes(const char *path, void *data, size_t len)
    {
        if (!mounted() || !LittleFS.exists(path))
            return false;
        File f = LittleFS.open(path, "r");
        if (!f)
            return false;
        const bool ok = f.size() == len && f.read(static_cast<uint8_t *>(data), len) == len;
        f.close();
        return ok;
    }

    static bool writeString(const char *path, const char *value)
    {
        return value != nullptr && writeBytes(path, value, strlen(value));
    }

    static String readString(const char *path, const char *defaultValue = "")
    {
        if (!mounted() || !LittleFS.exists(path))
            return String(defaultValue);
        File f = LittleFS.open(path, "r");
        if (!f)
            return String(defaultValue);
        const String value = f.readString();
        f.close();
        return value;
    }

public:
    // Mount once at boot, formats an empty / corrupt filesystem
    static bool begin()
    {
        mounted() = LittleFS.begin();
        if (!mounted())
            LogSerial.println("[ERROR] DB: LittleFS mount failed, settings won't persist");
        return mounted();
    }

    // ---------- Modbus slave id (1..247) ----------
    static bool saveSlaveId(uint8_t slaveId) { return writeBytes(PATH_SLAVE_ID, &slaveId, sizeof(slaveId)); }

    // Returns the stored id, or defaultId if missing or out of range
    static uint8_t getSlaveId(uint8_t defaultId = GlobalConfig::SLAVE_ID)
    {
        uint8_t id = 0;
        if (!readBytes(PATH_SLAVE_ID, &id, sizeof(id)))
            return defaultId;
        return (id >= 1 && id <= 247) ? id : defaultId;
    }

    // ---------- Modbus baud rate ----------
    static bool saveBaudRate(uint32_t baudRate) { return writeBytes(PATH_BAUD_RATE, &baudRate, sizeof(baudRate)); }

    // Returns the stored baud, or defaultBaud if missing or not in BAUD_TABLE
    static uint32_t getBaudRate(uint32_t defaultBaud = GlobalConfig::MODBUS_BAUD_RATE)
    {
        uint32_t baud = 0;
        if (!readBytes(PATH_BAUD_RATE, &baud, sizeof(baud)))
            return defaultBaud;
        return ModbusRegister::baudToCode(baud) != ModbusRegister::BAUD_INVALID ? baud : defaultBaud;
    }

    // ---------- OTA version ----------
    static bool saveVersion(const char *version) { return writeString(PATH_VERSION, version); }
    static String getVersion(const char *defaultVersion = "") { return readString(PATH_VERSION, defaultVersion); }

    // ---------- Last command (retained /cmd dedupe) ----------
    static bool saveLastCommand(const char *commandId, const char *ack)
    {
        return writeString(PATH_CMD_ID, commandId) && writeString(PATH_CMD_ACK, ack);
    }

    static String getLastCommandId() { return readString(PATH_CMD_ID); }
    static String getLastCommandAck() { return readString(PATH_CMD_ACK); }

    // ---------- Last OTA job (retained /ota dedupe) ----------
    static bool saveLastOtaJob(const char *jobId, const char *report)
    {
        return writeString(PATH_OTA_JOB, jobId) && writeString(PATH_OTA_REP, report);
    }

    static String getLastOtaJob() { return readString(PATH_OTA_JOB); }
    static String getLastOtaReport() { return readString(PATH_OTA_REP); }

    // ---------- Tip counts (survive crash / reboot) ----------
    static bool saveTips(const TipSnapshot &snapshot) { return writeBytes(PATH_TIPS, &snapshot, sizeof(snapshot)); }
    static bool getTips(TipSnapshot &snapshot) { return readBytes(PATH_TIPS, &snapshot, sizeof(snapshot)); }
};

#endif // DB_H
