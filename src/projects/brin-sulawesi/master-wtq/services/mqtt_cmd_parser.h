#if !defined(MQTT_CMD_PARSER_H)
#define MQTT_CMD_PARSER_H

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPUpdate.h>
#include <esp_task_wdt.h>
#include "transmitter/configs/mqtt_module.h"
#include "../consts/global_config.h"
#include "appstate_parser.h"
#include <ota/http_ota.h>
#include "db.h"
#include "slave_client.h"

// Actions a command can trigger in the kernel
struct CommandHooks
{
    std::function<void(CalibrationMode)> setCalibration;
    std::function<bool()> syncTime; // unset on WTQ: no slave clock
};

// What to send back. reply == nullptr: nothing to publish (empty / unidentifiable message).
struct CommandResult
{
    const char *reply;
    bool restart; // restart once the reply is delivered

    CommandResult(const char *r = nullptr, bool rs = false) : reply(r), restart(rs) {}
};

/**
 * Parses /cmd, /ota and /ping as described in docs/wtq-1.md (5.3 - 5.5).
 *
 * /cmd and /ota are retained and re-delivered on every subscribe until the server gets the
 * final ack, so the last commandId / jobId and its reply are kept in NVS: a repeat is not
 * executed again, its stored reply is just resent.
 */
class MQTTCommandParser
{
private:
    static const char *buildAck(const char *commandId, bool success, const char *message)
    {
        static char response[192];
        JsonDocument ack;
        ack["commandId"] = commandId;
        ack["success"] = success;
        ack["message"] = message;
        serializeJson(ack, response, sizeof(response));
        return response;
    }

    static const char *buildOtaReport(const char *jobId, bool success, const char *message)
    {
        static char response[192];
        JsonDocument report;
        if (jobId != nullptr)
            report["jobId"] = jobId;
        report["success"] = success;
        report["message"] = message;
        serializeJson(report, response, sizeof(response));
        return response;
    }

    static const char *buildOtaProgress(const char *jobId, const char *state)
    {
        static char response[128];
        JsonDocument progress;
        if (jobId != nullptr)
            progress["jobId"] = jobId;
        progress["state"] = state;
        serializeJson(progress, response, sizeof(response));
        return response;
    }

    // Keeps the replayed NVS string alive after returning its c_str()
    static const char *replay(const String &stored)
    {
        static String buffer;
        buffer = stored;
        return buffer.c_str();
    }

    // sensorKey is top level in the envelope, falls back to the command payload; nullptr = none
    static const char *sensorKeyOf(JsonVariantConst root, JsonVariantConst command)
    {
        const char *sensorKey = root["sensorKey"].as<const char *>();
        if (sensorKey == nullptr)
            sensorKey = command["sensorKey"].as<const char *>();
        return sensorKey;
    }

    static CommandResult execute(JsonVariantConst root, JsonVariantConst command,
                                 const char *uuid, const CommandHooks &hooks)
    {
        CommandResult res;

        const char *type = command["type"];
        if (type == nullptr)
        {
            Serial.println("[ERROR] Command payload requires a type");
            res.reply = buildAck(uuid, false, "Missing command type");
            return res;
        }

        // Dashboard: {"type":"set_interval","intervalSeconds":300}, legacy: {"set_interval": <ms>}
        if (strcmp(type, "set_interval") == 0)
        {
            uint32_t intervalMs = 0;
            bool valid = false;
            if (command["intervalSeconds"].is<uint32_t>())
            {
                intervalMs = command["intervalSeconds"].as<uint32_t>() * 1000UL;
                valid = true;
            }

            if (!valid || intervalMs < GlobalConfig::MIN_INTERVAL_TX || intervalMs > GlobalConfig::MAX_INTERVAL_TX)
            {
                static char msg[64];
                snprintf(msg, sizeof(msg), "intervalSeconds must be %lu..%lu",
                         (unsigned long)(GlobalConfig::MIN_INTERVAL_TX / 1000),
                         (unsigned long)(GlobalConfig::MAX_INTERVAL_TX / 1000));
                Serial.printf("[ERROR] set_interval: %s\n", msg);
                res.reply = buildAck(uuid, false, msg);
                return res;
            }

            const bool saved = DB::saveInterval(intervalMs);
            Serial.printf("[INFO] MQTT CMD SET INTERVAL: %lu ms (%s)\n",
                          (unsigned long)intervalMs, saved ? "saved" : "save FAILED");
            res.reply = buildAck(uuid, saved, saved ? "Interval updated" : "Failed to save interval");
            return res;
        }
        else if (strcmp(type, "reset") == 0)
        {
            Serial.println("[INFO] MQTT CMD RESET");
            res.reply = buildAck(uuid, true, "Restarting now");
            res.restart = true;
            return res;
        }
        else if (strcmp(type, "restart_slave") == 0)
        {
            Serial.println("[INFO] MQTT CMD RESTART SLAVE");
            const bool ok = SlaveClient::restart(GlobalConfig::TURBIDITY_SLAVE_ID);
            res.reply = buildAck(uuid, ok, ok ? "Turbidity slave restarting" : "Turbidity slave did not respond");
            return res;
        }
        // sensorKey "turbidity", {"type":"set_calibration_value","m":-3.125,"c":2562.5}
        //   -> turbidity slave regs 4-5 (NTU = m*raw + c)
        else if (strcmp(type, "set_calibration_value") == 0)
        {
            const char *sensorKey = sensorKeyOf(root, command);
            Serial.printf("[INFO] MQTT CMD SET CALIBRATION VALUE %s\n", sensorKey ? sensorKey : "(none)");
            if (sensorKey == nullptr)
            {
                res.reply = buildAck(uuid, false, "set_calibration_value requires a sensorKey");
                return res;
            }
            if (strcmp(sensorKey, "turbidity") != 0)
            {
                res.reply = buildAck(uuid, false, "Calibration value not supported for this sensorKey");
                return res;
            }

            if (!command["m"].is<float>() || !command["c"].is<float>())
            {
                res.reply = buildAck(uuid, false, "Requires numeric 'm' and 'c'");
                return res;
            }
            const float m = command["m"];
            const float c = command["c"];
            if (m < -32.768f || m > 32.767f || c < -3276.8f || c > 3276.7f)
            {
                res.reply = buildAck(uuid, false, "m must be -32.768..32.767, c -3276.8..3276.7");
                return res;
            }
            const bool ok = SlaveClient::writeTurbidityCalibration(GlobalConfig::TURBIDITY_SLAVE_ID, m, c);
            res.reply = buildAck(uuid, ok, ok ? "Turbidity calibration saved on slave" : "Turbidity slave did not respond");
            return res;
        }
        else if (strcmp(type, "sync_time") == 0)
        {
            Serial.println("[INFO] MQTT CMD SYNC TIME");
            const bool ok = hooks.syncTime && hooks.syncTime();
            res.reply = buildAck(uuid, ok, hooks.syncTime ? (ok ? "Clock synced" : "Clock sync failed") : "No clock on this station");
            return res;
        }
        else if (strcmp(type, "get_status") == 0)
        {
            Serial.println("[INFO] MQTT CMD GET STATUS");
            static char msg[96];
            snprintf(msg, sizeof(msg), "fw=%s uptime=%lus interval=%lus reset=%d",
                     DB::getVersion("-").c_str(), (unsigned long)(millis() / 1000),
                     (unsigned long)(DB::getInterval() / 1000), (int)esp_reset_reason());
            res.reply = buildAck(uuid, true, msg);
            return res;
        }
        else if (strcmp(type, "set_profile") == 0)
        {
            Serial.println("[INFO] MQTT CMD SET PROFILE");
            if (!command["bottom"].is<float>() || !command["top"].is<float>())
            {
                Serial.println("[ERROR] set_profile requires numeric 'bottom' and 'top'");
                res.reply = buildAck(uuid, false, "Invalid profile");
                return res;
            }

            const float bottom = command["bottom"];
            const float top = command["top"];
            if (bottom <= 0.0f || bottom >= top)
            {
                Serial.println("[ERROR] set_profile requires 0 < bottom < top");
                res.reply = buildAck(uuid, false, "Requires 0 < bottom < top");
                return res;
            }

            const bool saved = DB::saveProfile(bottom, top);
            Serial.printf("[INFO] Profile bottom=%.2f top=%.2f (%s)\n", bottom, top,
                          saved ? "saved" : "save FAILED");
            res.reply = buildAck(uuid, saved, saved ? "Profile saved" : "Failed to save profile");
            return res;
        }
        else if (strcmp(type, "calibrate") == 0)
        {
            const char *sensorKey = sensorKeyOf(root, command); // null = whole device
            CalibrationMode mode = CAL_UNKNOWN;
            if (sensorKey == nullptr)
                mode = CAL_ALL;
            else if (strcmp(sensorKey, "turbidity") == 0)
                mode = CAL_TURBIDITY;
            else if (strcmp(sensorKey, "tinggi_muka_air") == 0)
                mode = CAL_WATER_LEVEL;

            if (mode != CAL_UNKNOWN)
            {
                Serial.printf("[INFO] MQTT CMD CALIBRATE %s\n", sensorKey ? sensorKey : "ALL");
                if (hooks.setCalibration)
                    hooks.setCalibration(mode);
                res.reply = buildAck(uuid, true, "Streaming raw data to /stream");
                return res;
            }
            Serial.printf("[ERROR] Unknown sensorKey: %s\n", sensorKey);
            res.reply = buildAck(uuid, false, "Unknown sensorKey");
            return res;
        }
        else if (strcmp(type, "done-calibrate") == 0 || strcmp(type, "done_calibrate") == 0)
        {
            Serial.println("[INFO] MQTT CMD DONE CALIBRATE");
            if (hooks.setCalibration)
                hooks.setCalibration(CAL_UNKNOWN);
            res.reply = buildAck(uuid, true, "Done calibrating");
            return res;
        }

        Serial.printf("[ERROR] Unknown command type: %s\n", type);
        res.reply = buildAck(uuid, false, "Unknown command type");
        return res;
    }

public:
    static const char *pingCallback(const char *msg, const size_t len)
    {
        if (msg == nullptr || len == 0)
            return nullptr;

        JsonDocument doc;
        deserializeJson(doc, msg, len); // reply even to an unparsable ping, the server only needs a pong

        static char response[96];
        JsonDocument pong;
        pong["pong"] = true;
        if (doc["pingId"].is<const char *>())
            pong["pingId"] = doc["pingId"].as<const char *>();
        serializeJson(pong, response, sizeof(response));
        return response;
    }

    static CommandResult cmdCallback(const char *msg, const size_t len, const CommandHooks &hooks)
    {
        if (msg == nullptr || len == 0)
            return {}; // server cleared the retained slot, not a command

        JsonDocument doc;
        const DeserializationError parseError = deserializeJson(doc, msg, len);
        if (parseError)
        {
            Serial.printf("[ERROR] Invalid command payload, ignored: %s\n", parseError.c_str());
            return {};
        }

        const char *uuid = doc["commandId"];
        if (uuid == nullptr)
        {
            Serial.println("[ERROR] Command without commandId, ignored");
            return {};
        }

        if (DB::getLastCommandId() == uuid)
        {
            Serial.printf("[INFO] Command %s already executed, resending ack\n", uuid);
            return {replay(DB::getLastCommandAck()), false};
        }

        // payload is a JSON object encoded as string (dashboard), or a plain object
        JsonDocument commandDoc;
        JsonVariantConst command = doc.as<JsonVariantConst>();
        if (doc["payload"].is<const char *>())
        {
            const DeserializationError commandParseError = deserializeJson(commandDoc, doc["payload"].as<const char *>());
            if (commandParseError)
            {
                Serial.printf("[ERROR] Invalid nested command payload: %s\n", commandParseError.c_str());
                CommandResult res{buildAck(uuid, false, "Invalid payload JSON"), false};
                DB::saveLastCommand(uuid, res.reply);
                return res;
            }
            command = commandDoc.as<JsonVariantConst>();
        }
        else if (doc["payload"].is<JsonObjectConst>())
            command = doc["payload"];

        CommandResult res = execute(doc.as<JsonVariantConst>(), command, uuid, hooks);
        if (!DB::saveLastCommand(uuid, res.reply))
            Serial.println("[ERROR] Failed to store last command, it may run again");
        return res;
    }

    /**
     * @param progress publishes a non-final state (received/downloading) right away
     * @return final report for /ota/status, restart = new firmware installed
     */
    static CommandResult otaCallback(const char *msg, const size_t len,
                                     const std::function<void(const char *)> &progress)
    {
        if (msg == nullptr || len == 0)
            return {}; // server cleared the retained slot, not a job

        JsonDocument doc;
        const DeserializationError parseError = deserializeJson(doc, msg, len);
        if (parseError)
        {
            Serial.printf("[ERROR] Invalid OTA payload: %s\n", parseError.c_str());
            return {buildOtaReport(nullptr, false, "Invalid OTA payload"), false};
        }

        const char *jobId = doc["jobId"];
        if (jobId != nullptr && DB::getLastOtaJob() == jobId)
        {
            Serial.printf("[INFO] OTA job %s already finished, resending report\n", jobId);
            return {replay(DB::getLastOtaReport()), false};
        }

        CommandResult res;
        const char *url = doc["url"];
        const char *version = doc["version"];
        const String currentVersion = DB::getVersion();
        if (url == nullptr || version == nullptr)
        {
            Serial.println("[ERROR] OTA payload requires url and version");
            res.reply = buildOtaReport(jobId, false, "OTA payload requires url and version");
        }
        else if (currentVersion == version)
        {
            Serial.printf("[INFO] Already on version: %s\n", version);
            res.reply = buildOtaReport(jobId, true, "Already on this version");
        }
        else
        {
            progress(buildOtaProgress(jobId, "received"));
            Serial.printf("[INFO] OTA %s -> %s\n", currentVersion.c_str(), version);

            httpUpdate.onProgress([](int, int)
                                  { esp_task_wdt_reset(); }); // download can take longer than the WDT
            OTARequest ota(false, true);
            if (ota.beginInsecure(url, currentVersion.c_str(), version))
            {
                DB::saveVersion(version);
                res.reply = buildOtaReport(jobId, true, "Firmware installed, restarting");
                res.restart = true;
            }
            else
            {
                static char msgBuf[96];
                snprintf(msgBuf, sizeof(msgBuf), "OTA failed: %s", httpUpdate.getLastErrorString().c_str());
                Serial.printf("[ERROR] %s\n", msgBuf);
                res.reply = buildOtaReport(jobId, false, msgBuf);
            }
        }

        if (jobId != nullptr)
            DB::saveLastOtaJob(jobId, res.reply);
        return res;
    }
};

#endif // MQTT_CMD_PARSER_H
