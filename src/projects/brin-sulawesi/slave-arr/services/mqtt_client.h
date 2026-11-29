#if !defined(SLAVE_MQTT_CLIENT_H)
#define SLAVE_MQTT_CLIENT_H

#include <ESP8266WiFi.h>
#include <WebSocketsClient.h>
#include <MQTTPubSubClient.h>

/**
 * MQTT over secure WebSocket for the ESP8266, same calls as the shared MQTTWebsocketSecure
 * (include/transmitter/configs/mqtt_module.h). That one is ESP32 oriented and prints to
 * Serial, which here is the Modbus bus, so this one never prints.
 */
class MqttClient
{
private:
    static constexpr uint32_t CONNECT_TIMEOUT = 5000; // in ms

    const char *_broker;
    const uint16_t _port;
    WebSocketsClient _ws;
    MQTTPubSub::PubSubClient<768> _mqtt;

public:
    MqttClient(const char *broker, uint16_t port) : _broker(broker), _port(port) {}

    bool connect(const char *username, const char *password, const char *id)
    {
        if (WiFi.status() != WL_CONNECTED)
            return false;

        _ws.disconnect();
        _ws.beginSSL(_broker, _port, "/mqtt", static_cast<const uint8_t *>(nullptr), "mqtt"); // no fingerprint = insecure TLS
        _ws.setReconnectInterval(2000);
        _mqtt.begin(_ws);

        const uint32_t start = millis();
        while (!_mqtt.connect(id, username, password))
        {
            if (millis() - start > CONNECT_TIMEOUT)
                return false;
            yield();
        }
        return true;
    }

    bool isConnected() { return _mqtt.isConnected(); }

    bool poll()
    {
        _ws.loop();
        return _mqtt.update();
    }

    bool subscribe(const char *topic, uint8_t qos, std::function<void(const char *, const size_t)> cb)
    {
        return _mqtt.subscribe(topic, qos, cb);
    }

    bool publish(const char *topic, const char *msg, bool retain = false, uint8_t qos = 0)
    {
        return _mqtt.publish(topic, msg, retain, qos);
    }

    void close()
    {
        if (_mqtt.isConnected())
            _mqtt.disconnect();
        if (_ws.isConnected())
            _ws.disconnect();
    }
};

#endif // SLAVE_MQTT_CLIENT_H
