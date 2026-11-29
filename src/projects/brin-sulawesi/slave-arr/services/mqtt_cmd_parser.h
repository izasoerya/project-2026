#if !defined(MQTT_CMD_PARSER_H)
#define MQTT_CMD_PARSER_H

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESP8266httpUpdate.h>
#include <WiFiClientSecureBearSSL.h>
#include "../utils/watchdog.h"
#include "../consts/global_config.h"
#include "db.h"

// What to send back. reply == nullptr: nothing to publish (empty / unidentifiable message).
struct CommandResult
{
    const char *reply;
    bool restart; // restart once the reply is delivered

    CommandResult(const char *r = nullptr, bool rs = false) : reply(r), restart(rs) {}
};

/**
 * Parses /cmd, /ota and /ping, same protocol as master-arr / master-wtq.
 * The only /cmd type is "reset", the slave has no settings to change over MQTT.
 *
 * /cmd and /ota are retained and re-delivered on every subscribe until the server clears them,
 * so the last commandId / jobId and its reply are kept in flash: a repeat is not executed
 * again, its stored reply is just resent.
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

    static CommandResult execute(JsonVariantConst command, const char *uuid)
    {
        const char *type = command["type"];
        if (type == nullptr)
        {
            LogSerial.println("[ERROR] Command payload requires a type");
            return {buildAck(uuid, false, "Missing command type"), false};
        }

        if (strcmp(type, "reset") == 0)
        {
            LogSerial.println("[INFO] MQTT CMD RESET");
            return {buildAck(uuid, true, "Restarting now"), true};
        }

        LogSerial.printf("[ERROR] Unknown command type: %s\n", type);
        return {buildAck(uuid, false, "Unknown command type"), false};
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

public:
    // nullptr = don't reply (empty message clears a retained ping)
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

    static CommandResult cmdCallback(const char *msg, const size_t len)
    {
        if (msg == nullptr || len == 0)
            return {}; // server cleared the retained slot, not a command

        JsonDocument doc;
        const DeserializationError parseError = deserializeJson(doc, msg, len);
        if (parseError)
        {
            LogSerial.printf("[ERROR] Invalid command payload, ignored: %s\n", parseError.c_str());
            return {};
        }

        const char *uuid = doc["commandId"];
        if (uuid == nullptr)
        {
            LogSerial.println("[ERROR] Command without commandId, ignored");
            return {};
        }

        if (DB::getLastCommandId() == uuid)
        {
            LogSerial.printf("[INFO] Command %s already executed, resending ack\n", uuid);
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
                LogSerial.printf("[ERROR] Invalid nested command payload: %s\n", commandParseError.c_str());
                CommandResult res{buildAck(uuid, false, "Invalid payload JSON"), false};
                DB::saveLastCommand(uuid, res.reply);
                return res;
            }
            command = commandDoc.as<JsonVariantConst>();
        }
        else if (doc["payload"].is<JsonObjectConst>())
            command = doc["payload"];

        // Stored before the restart, so the retained reset is only acked again after boot
        CommandResult res = execute(command, uuid);
        if (!DB::saveLastCommand(uuid, res.reply))
            LogSerial.println("[ERROR] Failed to store last command, it may run again");
        return res;
    }

    /**
     * @param progress publishes a non-final state (received) right away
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
            LogSerial.printf("[ERROR] Invalid OTA payload: %s\n", parseError.c_str());
            return {buildOtaReport(nullptr, false, "Invalid OTA payload"), false};
        }

        const char *jobId = doc["jobId"];
        if (jobId != nullptr && DB::getLastOtaJob() == jobId)
        {
            LogSerial.printf("[INFO] OTA job %s already finished, resending report\n", jobId);
            return {replay(DB::getLastOtaReport()), false};
        }

        CommandResult res;
        const char *url = doc["url"];
        const char *version = doc["version"];
        const String currentVersion = DB::getVersion();
        if (url == nullptr || version == nullptr)
        {
            LogSerial.println("[ERROR] OTA payload requires url and version");
            res.reply = buildOtaReport(jobId, false, "OTA payload requires url and version");
        }
        else if (currentVersion == version)
        {
            LogSerial.printf("[INFO] Already on version: %s\n", version);
            res.reply = buildOtaReport(jobId, true, "Already on this version");
        }
        else
        {
            // The caller closes MQTT after this: the ESP8266 heap can't hold two TLS sessions
            progress(buildOtaProgress(jobId, "received"));
            LogSerial.printf("[INFO] OTA %s -> %s (free heap %lu)\n", currentVersion.c_str(), version,
                             (unsigned long)ESP.getFreeHeap());

            BearSSL::WiFiClientSecure client;
            client.setInsecure();
            ESPhttpUpdate.rebootOnUpdate(false);
            ESPhttpUpdate.onProgress([](int, int)
                                     { Watchdog::feed(); }); // download can take longer than the watchdog
            const t_httpUpdate_return ret = ESPhttpUpdate.update(client, url, currentVersion);
            if (ret == HTTP_UPDATE_OK)
            {
                DB::saveVersion(version);
                res.reply = buildOtaReport(jobId, true, "Firmware installed, restarting");
                res.restart = true;
            }
            else
            {
                static char msgBuf[96];
                snprintf(msgBuf, sizeof(msgBuf), "OTA failed: %s",
                         ret == HTTP_UPDATE_NO_UPDATES ? "server has no update"
                                                       : ESPhttpUpdate.getLastErrorString().c_str());
                LogSerial.printf("[ERROR] %s\n", msgBuf);
                res.reply = buildOtaReport(jobId, false, msgBuf);
            }
        }

        if (jobId != nullptr)
            DB::saveLastOtaJob(jobId, res.reply);
        return res;
    }
};

#endif // MQTT_CMD_PARSER_H
