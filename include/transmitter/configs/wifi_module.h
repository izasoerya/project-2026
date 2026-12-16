#if !defined(WIFI_MODULE_H)
#define WIFI_MODULE_H

#include <functional>

#if defined(ESP8266)
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266mDNS.h>
#include <WiFiClientSecure.h>

#elif defined(ESP32)
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ESPmDNS.h>
#endif

#include "../base_transmitter.h"

namespace wifi_module_detail
{
    static constexpr uint16_t HTTP_TIMEOUT_MS = 10000;
    static constexpr uint16_t TLS_HANDSHAKE_TIMEOUT_S = 15;
    static constexpr uint16_t RETRY_DELAY_MS = 500;
    static constexpr int16_t ERR_CONNECTION = -1; // Same value as HTTPC_ERROR_CONNECTION_* on both cores

    inline int16_t httpPost(const char *url, const char *payload,
                            const char *supaKey, const uint8_t retries)
    {
        if (url == nullptr || payload == nullptr)
            return ERR_CONNECTION;

        const bool isHttps = strncmp(url, "https://", 8) == 0;
        const uint8_t attempts = retries == 0 ? 1 : retries;
        int16_t code = ERR_CONNECTION;

        for (uint8_t i = 0; i < attempts; i++)
        {
            if (i > 0)
                delay(RETRY_DELAY_MS);

            if (WiFi.status() != WL_CONNECTED)
            {
                code = ERR_CONNECTION;
                continue;
            }

#if defined(ESP8266)
            BearSSL::WiFiClientSecure secureClient;
#else
            WiFiClientSecure secureClient;
            secureClient.setHandshakeTimeout(TLS_HANDSHAKE_TIMEOUT_S);
#endif
            WiFiClient plainClient;
            WiFiClient *client = &plainClient;
            if (isHttps)
            {
                secureClient.setInsecure();
                client = &secureClient;
            }

            HTTPClient http;
            http.setTimeout(HTTP_TIMEOUT_MS);
#if defined(ESP32)
            http.setConnectTimeout(HTTP_TIMEOUT_MS);
#endif
            http.setReuse(false);
            if (!http.begin(*client, url))
            {
                code = ERR_CONNECTION;
                continue;
            }

            http.addHeader("Content-Type", "application/json");
            if (supaKey != nullptr)
            {
                http.addHeader("apikey", supaKey);
                http.addHeader("Authorization", String("Bearer ") + supaKey);
                http.addHeader("Prefer", "return=minimal");
            }

            code = http.POST(reinterpret_cast<uint8_t *>(const_cast<char *>(payload)), strlen(payload));
            http.end();

            if (code >= 200 && code < 300)
                return code;
            if (code >= 400 && code < 500)
                return code; // Client error: retrying the same request won't help
        }
        return code;
    }

    inline int16_t supabasePost(const char *supaUrl, const char *supaKey,
                                const char *table, const char *payload,
                                const uint8_t retries)
    {
        if (supaUrl == nullptr || supaKey == nullptr || table == nullptr)
            return ERR_CONNECTION;

        const size_t baseLen = strlen(supaUrl);
        const bool hasSlash = baseLen > 0 && supaUrl[baseLen - 1] == '/';

        char url[192];
        int written = snprintf(url, sizeof(url), "%s%srest/v1/%s",
                               supaUrl, hasSlash ? "" : "/", table);
        if (written < 0 || static_cast<size_t>(written) >= sizeof(url))
            return ERR_CONNECTION; // URL would be truncated

        return httpPost(url, payload, supaKey, retries);
    }
}

#if defined(ESP8266)
class WiFiModule8266 : public BaseTransmitter
{
private:
    const char *_ssid;
    const char *_password;
    const char *_hostname;

public:
    WiFiModule8266(
        const char *ssid, const char *password, const char *hostname)
        : _ssid(ssid), _password(password), _hostname(hostname) {}

    ~WiFiModule8266() override = default;

    const char *localIP()
    {
        static char buffer[18];
        IPAddress ip = WiFi.localIP();
        snprintf(buffer, sizeof(buffer), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
        return buffer;
    }

    bool begin(const uint16_t timeout = 30000)
    {
        if (WiFi.status() == WL_CONNECTED)
            return true;

        WiFi.mode(WIFI_STA);
        WiFi.setHostname(_hostname);
        WiFi.begin(_ssid, _password);

        const uint32_t startConnectStamp = millis();
        while (WiFi.status() != WL_CONNECTED)
        {
            if (millis() - startConnectStamp > timeout)
                return false;
            delay(50);
        }
        return true;
    }

    bool setupMDNS()
    {
        MDNS.end();
        if (!MDNS.begin(_hostname))
            return false;
        MDNS.addService("http", "tcp", 80);
        return true;
    }

    void disconnect() { WiFi.disconnect(); }

    int8_t getRssi() { return WiFi.RSSI(); }

    int16_t send(const char *url, const char *payload, const uint8_t retries = 3)
    {
        return wifi_module_detail::httpPost(url, payload, nullptr, retries);
    }

    int16_t sendSupabase(
        const char *supaUrl, const char *supaKey,
        const char *table, const char *payload,
        const uint8_t retries = 3)
    {
        return wifi_module_detail::supabasePost(supaUrl, supaKey, table, payload, retries);
    }
};

using WiFiModule = WiFiModule8266;

#elif defined(ESP32)
class WiFiModule32 : public BaseTransmitter
{
private:
    const char *_ssid;
    const char *_password;
    const char *_hostname;
    wifi_power_t _txPower;

    static constexpr uint32_t CONNECT_TIMEOUT_MS = 20000;

    void _startConnect()
    {
        WiFi.mode(WIFI_STA);
        WiFi.setHostname(_hostname);
        WiFi.begin(_ssid, _password);
        WiFi.setTxPower(_txPower);
    }

    bool _setupMDNS()
    {
        MDNS.end(); // Safe if not started; allows re-init after a reconnect
        if (!MDNS.begin(_hostname))
            return false;
        MDNS.addService("http", "tcp", 80);
        return true;
    }

public:
    WiFiModule32(
        const char *ssid, const char *password, const char *hostname,
        wifi_power_t txPower = WIFI_POWER_19_5dBm)
        : _ssid(ssid), _password(password), _hostname(hostname), _txPower(txPower) {}

    ~WiFiModule32() override = default;

    const char *localIP()
    {
        static char buffer[18];
        IPAddress ip = WiFi.localIP();
        snprintf(buffer, sizeof(buffer), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
        return buffer;
    }

    /**
     * @brief Blocking connect.
     * @param mdns Start mDNS with the hostname once connected.
     * @return true when connected (and mDNS started, if requested).
     */
    bool begin(bool mdns = false, uint32_t timeoutMs = CONNECT_TIMEOUT_MS)
    {
        _startConnect();
        const uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED)
        {
            if (millis() - start > timeoutMs)
                return false;
            delay(500);
        }
        Serial.printf("Connected with IP: %s\n", localIP());
        return mdns ? _setupMDNS() : true;
    }

    /**
     * @brief Blocking connect with progress callbacks; also starts mDNS.
     * @param onProgress Called every 500 ms while connecting.
     * @param onTimeout Called once if not connected within timeoutMs.
     */
    bool begin(const std::function<void()> &onProgress,
               const std::function<void()> &onTimeout,
               uint32_t timeoutMs = CONNECT_TIMEOUT_MS)
    {
        _startConnect();
        const uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED)
        {
            if (millis() - start > timeoutMs)
            {
                if (onTimeout)
                    onTimeout();
                return false;
            }
            delay(500);
            if (onProgress)
                onProgress();
        }
        _setupMDNS();
        return true;
    }

    /**
     * @brief Non-blocking connect in a background task; also starts mDNS.
     * @param onResult Called from the background task with the connect result.
     */
    void beginNB(std::function<void(bool)> onResult = nullptr)
    {
        auto *callback = new std::function<void(bool)>(onResult);
        _startConnect();

        struct Params
        {
            WiFiModule32 *self;
            std::function<void(bool)> *callback;
        };

        xTaskCreate([](void *pvParam)
                    {
                        Params *p = static_cast<Params *>(pvParam);

                        const uint32_t start = millis();
                        while (WiFi.status() != WL_CONNECTED && millis() - start < CONNECT_TIMEOUT_MS)
                            vTaskDelay(pdMS_TO_TICKS(500));

                        const bool success = WiFi.status() == WL_CONNECTED;
                        if (success)
                        {
                            Serial.printf("Connected with IP: %s\n", p->self->localIP());
                            p->self->_setupMDNS();
                        }
                        if (*p->callback)
                            (*p->callback)(success);

                        delete p->callback;
                        delete p;
                        vTaskDelete(NULL); },
                    "Connect WiFi", 4096, new Params{this, callback}, 1, nullptr);
    }

    /**
     * @brief Reconnect if not connected.
     * @param blocking true: wait up to the connect timeout. false: run beginNB().
     * @return Connection state (always true for non-blocking; use onResult).
     */
    bool reconnect(bool blocking = true, std::function<void(bool)> *onResult = nullptr)
    {
        if (WiFi.status() == WL_CONNECTED)
            return true;

        WiFi.disconnect();
        if (!blocking)
        {
            beginNB(onResult ? *onResult : nullptr);
            return true;
        }

        const bool connected = begin(true);
        if (onResult && *onResult)
            (*onResult)(connected);
        return connected;
    }

    void disconnect() { WiFi.disconnect(); }

    void disableWiFi()
    {
        disconnect();
        WiFi.mode(WIFI_OFF);
        MDNS.end();
    }

    IPAddress resolveMDNS(const char *hostname)
    {
        for (uint8_t attempts = 0; attempts < 10; attempts++)
        {
            IPAddress query = MDNS.queryHost(hostname);
            if (query != IPADDR_NONE && query != IPAddress(0, 0, 0, 0))
                return query;
            delay(1000);
        }
        return IPAddress(0, 0, 0, 0); // Explicit failure
    }

    int8_t getRssi() { return WiFi.RSSI(); }

    /**
     * @brief POST a JSON payload to any http:// or https:// URL.
     * @param retries Total attempts (minimum 1).
     * @return HTTP status code, or a negative HTTPC_ERROR_* code.
     */
    int16_t send(const char *url, const char *payload, const uint8_t retries = 3)
    {
        return wifi_module_detail::httpPost(url, payload, nullptr, retries);
    }

    /**
     * @brief Insert a JSON row (or array of rows) into a Supabase table.
     * @return HTTP status code (201 on success), or a negative HTTPC_ERROR_* code.
     */
    int16_t sendSupabase(
        const char *supaUrl, const char *supaKey,
        const char *table, const char *payload,
        const uint8_t retries = 3)
    {
        return wifi_module_detail::supabasePost(supaUrl, supaKey, table, payload, retries);
    }
};

using WiFiModule = WiFiModule32;

#endif

#endif // WIFI_MODULE_H
