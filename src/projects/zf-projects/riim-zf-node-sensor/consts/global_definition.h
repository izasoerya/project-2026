#if !defined(GLOBAL_DEFINITION_H)
#define GLOBAL_DEFINITION_H

#include <Arduino.h>

namespace GlobalConfig
{
    constexpr const char *ssid = "Subhanallah";
    constexpr const char *password = "muhammadnabiyullah";
    constexpr const char *hostname = "riim-node-sensor";

    constexpr const char *supaUrl = "https://yvqzkowljacyvdfljrkv.supabase.co";
    constexpr const char *supaPubKey = "sb_publishable__1e_PshV6qtZOCC_do5Jtg_1D_FvHxV";
    constexpr const char *deviceKey = "cf3d050928534567a0eaa085abced828f783dc33c01f4cc1b5f1e61c9e4c2bb2";
    constexpr const char *tableSensor = "rpc/publish_reading";
    constexpr const char *tableSystemLog = "rpc/publish_device_log";

    constexpr uint8_t PIN_DHT = 2;
};

#endif // GLOBAL_DEFINITION_H
