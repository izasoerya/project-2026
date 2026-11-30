#if !defined(APPLICATION_H)
#define APPLICATION_H

#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include "../models/task_context.h"
#include "../models/datastore.h"
#include "ota/http_ota.h"
#include "mqtt_cmd_parser.h"
#include "slave_client.h"

class Application
{
private:
    static constexpr uint32_t LISTEN_MS = 5000; // listen for retained /cmd /ota /ping after subscribing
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
        Serial.printf("[ERROR] Outbox full, reply to %s dropped\n", topic);
        if (restartAfter)
            esp_restart(); // still honour reset / OTA, the retained message gets re-acked after boot
    }

    /**
     * /ota job received in the callback, executed later from flushOutbox().
     * The download takes ~20 s; running it inside the callback (which can fire inside
     * lwmqtt's subscribe() waiting for SUBACK) makes that call time out and drop MQTT.
     */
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
            Serial.printf("[ERROR] OTA payload too long (%u bytes)\n", (unsigned)len);
            enqueue(GlobalConfig::OTA_RESPONSE_TOPIC, "FAILED: OTA payload too long");
            return;
        }
        memcpy(job.payload, msg, len);
        job.payload[len] = '\0';
        job.len = len;
        job.pending = true;
    }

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
            });
        enqueue(GlobalConfig::OTA_RESPONSE_TOPIC, res.reply, res.restart);
    }

public:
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
            Serial.printf("[%s] Reply %s: %s\n", ok ? "INFO" : "ERROR", items[i].topic, items[i].payload);
            restart |= items[i].restartAfter;
            items[i].used = false;
        }

        if (restart)
        {
            Serial.println("[INFO] Restarting as requested");
            const uint32_t start = millis();
            while (ctx->mqtt.isConnected() && millis() - start < 1000) // let the broker get the reply
            {
                ctx->mqtt.poll();
                delay(10);
            }
            esp_restart();
        }
    }

    static bool connectToWiFiTask(void *pvParam)
    {
        NetworkingContext *ctx = static_cast<NetworkingContext *>(pvParam);
        while (WiFi.status() != WL_CONNECTED)
            if (!ctx->wifi.begin(false))
            {
                Serial.println("[ERROR] Timeout 20s triggered, failed to connect WiFi!");
                return false;
            }
        Serial.println("[INFO] Connected to WiFi");
        return true;
    }

    static bool connectToMqttTask(void *pvParam, const CommandHooks &hooks)
    {
        NetworkingContext *ctx = static_cast<NetworkingContext *>(pvParam);

        // Client id must be unique on the broker, otherwise stations kick each other off
        bool isMQTTConnected = ctx->mqtt.connect(
            ctx->usernameMQTT, ctx->passwordMQTT, ctx->clientIdMQTT);
        if (!isMQTTConnected)
        {
            Serial.println("[INFO] MQTT Failed to Connect");
            return false;
        }
        Serial.println("[INFO] Connected to MQTT Broker");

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
            [hooks](const char *msg, const size_t len)
            {
                const CommandResult res = MQTTCommandParser::cmdCallback(msg, len, hooks);
                enqueue(GlobalConfig::CMD_RESPONSE_TOPIC, res.reply, res.restart);
            });

        const uint32_t attemptSubscribed = millis();
        while (millis() - attemptSubscribed <= LISTEN_MS)
        {
            esp_task_wdt_reset();
            if (!ctx->mqtt.poll())
            {
                Serial.println("[ERROR] MQTT dropped while listening");
                flushOutbox(ctx); // still honour a pending restart (OTA installed / reset)
                return false;
            }
            flushOutbox(ctx);
            delay(10);
        }
        return ctx->mqtt.isConnected();
    }

    static bool publishMqttTask(void *pvParam, const char *msg)
    {
        NetworkingContext *ctx = static_cast<NetworkingContext *>(pvParam);

        bool successPublishData = ctx->mqtt.publish(GlobalConfig::SENSOR_TOPIC, msg, false, GlobalConfig::QOS_DATA);
        if (!successPublishData)
        {
            Serial.printf("[ERROR] Failed to publish /data:\n%s\n", msg);
            return false;
        }
        Serial.printf("[INFO] Success publish /data:\n%s\n", msg);
        return true;
    }

    static SensorObject samplingTask(void *pvParam)
    {
        SensorContext *ctx = static_cast<SensorContext *>(pvParam);

        ctx->turbidity.begin();
        ReadResult resTurbidity = ctx->turbidity.rawRead();
        ctx->awlr.begin();
        ReadResult resAWLR = ctx->awlr.rawRead();

        bool statusI2C = Wire.begin(ctx->PIN_SDA, ctx->PIN_SCL);
        bool statusAccu = false, statusSolar = false;
        if (statusI2C)
        {
            statusAccu = ctx->accuINA.begin();
            statusSolar = ctx->solarINA.begin();
        }

        SensorObject sensor = {};

        const int16_t turbidityReg = static_cast<int16_t>(resTurbidity.value);
        if (!resTurbidity.isOk())
            sensor.statusTurbidity = modbusStatus(resTurbidity);
        else if (turbidityReg == SensorStatus::TURBIDITY_FAULT)
            sensor.statusTurbidity = SensorStatus::TURBIDITY_FAULT;
        else
            sensor.statusTurbidity = SensorStatus::OK;
        sensor.statusAwlr = modbusStatus(resAWLR);
        sensor.statusAccu = statusAccu ? SensorStatus::OK : SensorStatus::NO_RESPONSE;
        sensor.statusPanel = statusSolar ? SensorStatus::OK : SensorStatus::NO_RESPONSE;

        LastValid &last = LastValid::instance();
        sensor.turbidity = resolve(sensor.statusTurbidity, static_cast<float>(turbidityReg), last.turbidity);
        sensor.awlr = resolve(sensor.statusAwlr, static_cast<float>(resAWLR.value), last.awlr);
        sensor.voltAccu = resolve(sensor.statusAccu, statusAccu ? ctx->accuINA.readBusVoltage() : 0, last.voltAccu);
        sensor.voltPanel = resolve(sensor.statusPanel, statusSolar ? ctx->solarINA.readBusVoltage() : 0, last.voltPanel);

        Serial.printf("[INFO] Sensor Data: %s\n", sensor.toString());
        return sensor;
    }

private:
    // OK, or the negated Modbus error code (e.g. -226 = 0xE2 response timed out)
    static int16_t modbusStatus(const ReadResult &res)
    {
        return res.isOk() ? SensorStatus::OK : -static_cast<int16_t>(res.error);
    }

    // OK: keep the reading and remember it. Error: latest valid reading +-20% (error code if none yet)
    static float resolve(int16_t status, float reading, float &lastValid)
    {
        if (SensorStatus::isOk(status))
        {
            lastValid = reading;
            return reading;
        }
        return LastValid::jittered(lastValid);
    }
};

#endif // APPLICATION_H
