#if !defined(APPLICATION_H)
#define APPLICATION_H

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include "../consts/global_config.h"
#include "../models/task_context.h"
#include "../models/datastore.h"
#include "../utils/sys_info.h"
#include "../utils/watchdog.h"
#include "mqtt_cmd_parser.h"

/**
 * Network side of the slave: every OTA_CHECK_INTERVAL connect WiFi + MQTT, listen to the
 * retained /ota /ping /cmd for LISTEN_MS, reply, publish /data, then turn WiFi off again.
 *
 * The ESP8266 has no tasks, so this runs cooperatively from loop(): every wait calls the idle
 * hook (Modbus poll), the Modbus slave keeps answering while WiFi connects and while listening.
 * Only the TLS handshake (~2-4 s) and an OTA download block it.
 * Same outbox / deferred OTA pattern as master-arr: callbacks only queue, replies and the OTA
 * download happen after poll() returned.
 */
class Application
{
public:
    using Hook = std::function<void()>;

private:
    static constexpr uint32_t LISTEN_MS = 5000; // listen for retained /ota /ping after subscribing
    static constexpr uint8_t OUTBOX_SIZE = 4;

    struct OutboxItem
    {
        const char *topic;
        char payload[200];
        bool restartAfter;
        bool used;
    };

    static OutboxItem *outbox()
    {
        static OutboxItem items[OUTBOX_SIZE] = {};
        return items;
    }

    static Hook &idleHook()
    {
        static Hook hook;
        return hook;
    }

    static Hook &beforeRestartHook()
    {
        static Hook hook;
        return hook;
    }

    static void enqueue(const char *topic, const char *payload, bool restartAfter = false)
    {
        if (payload == nullptr)
            return;
        OutboxItem *items = outbox();
        for (uint8_t i = 0; i < OUTBOX_SIZE; i++)
        {
            if (items[i].used)
                continue;
            items[i].topic = topic;
            snprintf(items[i].payload, sizeof(items[i].payload), "%s", payload);
            items[i].restartAfter = restartAfter;
            items[i].used = true;
            return;
        }
        LogSerial.printf("[ERROR] Outbox full, reply to %s dropped\n", topic);
        if (restartAfter)
            restartNow(); // still honour the OTA, the retained job gets re-reported after boot
    }

    // /ota job received in the callback, executed later from flushOutbox()
    struct PendingOta
    {
        char payload[1024];
        size_t len;
        bool pending;
    };

    static PendingOta &pendingOta()
    {
        static PendingOta job = {};
        return job;
    }

    static void storePendingOta(const char *msg, const size_t len)
    {
        if (msg == nullptr || len == 0)
            return; // server cleared the retained slot
        PendingOta &job = pendingOta();
        if (len >= sizeof(job.payload))
        {
            LogSerial.printf("[ERROR] OTA payload too long (%u bytes)\n", (unsigned)len);
            enqueue(GlobalConfig::OTA_RESPONSE_TOPIC, "FAILED: OTA payload too long");
            return;
        }
        memcpy(job.payload, msg, len);
        job.payload[len] = '\0';
        job.len = len;
        job.pending = true;
    }

    /**
     * MQTT is closed before the download (not enough heap for two TLS sessions), so the final
     * report is not published now: it is stored with the jobId, and the retained /ota that comes
     * back on the next connect (after the restart, or next minute on failure) resends it.
     */
    static void runPendingOta(NetworkingContext *ctx)
    {
        PendingOta &job = pendingOta();
        if (!job.pending)
            return;
        job.pending = false;

        const CommandResult res = MQTTCommandParser::otaCallback(
            job.payload, job.len,
            [ctx](const char *state)
            {
                if (ctx->mqtt.isConnected())
                    ctx->mqtt.publish(GlobalConfig::OTA_RESPONSE_TOPIC, state, false, GlobalConfig::QOS_DATA);
                ctx->mqtt.close();
                SysInfo::sample();
            });
        enqueue(GlobalConfig::OTA_RESPONSE_TOPIC, res.reply, res.restart);
    }

    // Wait while feeding the watchdog and keeping Modbus served
    static void waitServed(uint32_t ms)
    {
        const uint32_t start = millis();
        do
        {
            Watchdog::feed();
            if (idleHook())
                idleHook()();
            delay(1);
        } while (millis() - start < ms);
    }

public:
    // Called while waiting on the network (Modbus poll). Must not call service() itself.
    static void setIdleHook(Hook hook) { idleHook() = hook; }

    // Called right before every restart (save tip counts)
    static void setBeforeRestartHook(Hook hook) { beforeRestartHook() = hook; }

    static void restartNow()
    {
        if (beforeRestartHook())
            beforeRestartHook()();
        LogSerial.println("[INFO] Restarting");
        LogSerial.flush();
        ESP.restart();
    }

    // Run a pending OTA, then publish queued replies, restart afterwards if one of them asked for it.
    // Safe while disconnected: replies are dropped (the retained /ota comes back after reconnect and
    // the dedupe resends the report), but a requested restart ALWAYS happens.
    static void flushOutbox(NetworkingContext *ctx)
    {
        runPendingOta(ctx);

        bool restart = false;
        OutboxItem *items = outbox();
        for (uint8_t i = 0; i < OUTBOX_SIZE; i++)
        {
            if (!items[i].used)
                continue;
            const bool ok = ctx->mqtt.isConnected() &&
                            ctx->mqtt.publish(items[i].topic, items[i].payload, false, GlobalConfig::QOS_DATA);
            LogSerial.printf("[%s] Reply %s: %s\n", ok ? "INFO" : "ERROR", items[i].topic, items[i].payload);
            restart |= items[i].restartAfter;
            items[i].used = false;
        }

        if (restart)
        {
            const uint32_t start = millis();
            while (ctx->mqtt.isConnected() && millis() - start < 1000) // let the broker get the reply
            {
                ctx->mqtt.poll();
                delay(10);
            }
            restartNow();
        }
    }

    static bool connectToWiFiTask(NetworkingContext *ctx)
    {
        WiFi.persistent(false); // don't rewrite the WiFi config in flash on every check
        WiFi.mode(WIFI_STA);
        WiFi.hostname(ctx->hostname);
        WiFi.begin(ctx->ssid, ctx->password);

        const uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED)
        {
            if (millis() - start > GlobalConfig::WIFI_TIMEOUT)
            {
                LogSerial.println("[ERROR] WiFi timeout, OTA check skipped");
                return false;
            }
            waitServed(100);
        }
        LogSerial.printf("[INFO] Connected to WiFi, IP %s\n", WiFi.localIP().toString().c_str());
        return true;
    }

    static bool connectToMqttTask(NetworkingContext *ctx)
    {
        // Client id must be unique on the broker, otherwise devices kick each other off
        if (!ctx->mqtt.connect(GlobalConfig::USERNAME_MQTT, GlobalConfig::PASSWORD_MQTT, ctx->hostname))
        {
            LogSerial.println("[INFO] MQTT Failed to Connect, OTA check skipped");
            return false;
        }
        SysInfo::sample(); // TLS session is the lowest heap point
        LogSerial.println("[INFO] Connected to MQTT Broker");

        ctx->mqtt.subscribe(
            GlobalConfig::OTA_TOPIC, GlobalConfig::QOS_SUBSCRIBE,
            [](const char *msg, const size_t len)
            { storePendingOta(msg, len); }); // executed by flushOutbox(), outside lwmqtt
        ctx->mqtt.subscribe(
            GlobalConfig::PING_TOPIC, GlobalConfig::QOS_SUBSCRIBE,
            [](const char *msg, const size_t len)
            {
                enqueue(GlobalConfig::PING_RESPONSE_TOPIC, MQTTCommandParser::pingCallback(msg, len));
            });
        ctx->mqtt.subscribe(
            GlobalConfig::CMD_TOPIC, GlobalConfig::QOS_SUBSCRIBE,
            [](const char *msg, const size_t len)
            {
                const CommandResult res = MQTTCommandParser::cmdCallback(msg, len);
                enqueue(GlobalConfig::CMD_RESPONSE_TOPIC, res.reply, res.restart);
            });

        const uint32_t attemptSubscribed = millis();
        while (millis() - attemptSubscribed <= LISTEN_MS)
        {
            if (!ctx->mqtt.poll())
            {
                LogSerial.println("[ERROR] MQTT dropped while listening");
                flushOutbox(ctx); // still honour a pending restart (OTA installed)
                return false;
            }
            flushOutbox(ctx);
            if (!ctx->mqtt.isConnected())
                return false; // closed for an OTA download that failed
            waitServed(10);
        }
        return ctx->mqtt.isConnected();
    }

    static bool publishMqttTask(NetworkingContext *ctx, const char *msg)
    {
        if (!ctx->mqtt.isConnected() ||
            !ctx->mqtt.publish(GlobalConfig::SENSOR_TOPIC, msg, false, GlobalConfig::QOS_DATA))
        {
            LogSerial.printf("[ERROR] Failed to publish /data: %s\n", msg);
            return false;
        }
        LogSerial.printf("[INFO] Success publish /data: %s\n", msg);
        return true;
    }

    // One check, every OTA_CHECK_INTERVAL: WiFi -> MQTT -> listen /ota /ping /cmd -> publish /data
    // -> WiFi off. A WiFi or MQTT failure just skips it.
    static void checkOtaTask(NetworkingContext *ctx)
    {
        Watchdog::feed();
        if (connectToWiFiTask(ctx))
        {
            ctx->lastRssi = static_cast<int8_t>(WiFi.RSSI());
            if (connectToMqttTask(ctx)) // CSV built after the TLS connect, so min_free_heap includes it
                publishMqttTask(ctx, SystemLogAggregate::toCSV(ctx->lastRssi));
        }
        else
            ctx->lastRssi = 0;

        Watchdog::feed();
        flushOutbox(ctx); // handles a disconnected client, restarts if requested
        ctx->mqtt.close();
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
    }

    // Call from loop(): runs one check right after boot, then every OTA_CHECK_INTERVAL
    static void service(NetworkingContext *ctx)
    {
        static bool first = true;
        static uint32_t lastCheck = 0;
        if (!first && millis() - lastCheck < GlobalConfig::OTA_CHECK_INTERVAL)
            return;
        first = false;
        checkOtaTask(ctx);
        lastCheck = millis();
    }
};

#endif // APPLICATION_H
