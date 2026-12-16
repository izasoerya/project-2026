# Supabase Device API: riim-zf-node-sensor

How the sensor node sends data to the `KandangX` Supabase project.
Checked against the live project on 2026-12-16.

| Endpoint | Purpose | Current firmware interval |
|---|---|---|
| `POST /rest/v1/rpc/publish_reading` | Sensor values, device name | 2 minutes |
| `POST /rest/v1/rpc/publish_device_log` | Heap and reset reason | 60 minutes |

A device can only call these two functions. It cannot read or write the tables directly.

## Connection

Base URL: `https://yvqzkowljacyvdfljrkv.supabase.co`

| Header | Value |
|---|---|
| `Content-Type` | `application/json` |
| `apikey` | Project publishable key (`sb_publishable_...`) |

`sendSupabase()` also sends `Authorization: Bearer <publishable key>` and `Prefer: return=minimal`. Both are accepted.

### The two keys

| Key | Identifies | Where it goes | Where to get it |
|---|---|---|---|
| Publishable key | The project, same for every device | `apikey` header | Supabase dashboard, project API keys |
| Device key | One device, 64 characters | `p_key` in the body | `devices.api_key` |

Treat the device key as a secret: anyone who has it can send data as that device. Never put the `service_role` / secret key in firmware.

## Register a device

Each device needs a row in `devices`, linked to a coop. The app cannot create one, so run this in the Supabase SQL Editor:

```sql
-- Find the coop
select id, code, name from public.coops;

-- Register the device; api_key is generated automatically
insert into public.devices (coop_id, name)
values ('<coop-uuid>', 'riim-node-sensor-1')
returning id, api_key;
```

Put the returned `api_key` in the firmware. The numeric `DEVICE_ID` is not used by this API.

## POST /rest/v1/rpc/publish_reading

Saves one row in `sensor_readings` and updates `devices.last_seen_at`.

| Field | Type | Required | Unit | Saved as |
|---|---|---|---|---|
| `p_key` | text | yes | | (identifies the device) |
| `p_name` | text | no | max 80 characters | `devices.name` |
| `p_temperature` | number | no | °C | `temperature_c` |
| `p_humidity` | number | no | % | `humidity_pct` |
| `p_ammonia` | number | no | ppm | `ammonia_ppm` |
| `p_wind_speed` | number | no | m/s | `wind_speed_ms` |
| `p_lux` | number | no | lux | `light_lux` |
| `p_rssi` | number | no | dBm | `rssi_dbm` |

- Leave out sensors the device does not have; they are saved as `null`.
- `p_name` renames the device. Leave it out to keep the current name.
- With no measurement at all, only the name and `last_seen_at` are updated.
- Values are not range-checked, so reject bad sensor readings in the firmware.
- The server sets the time (`recorded_at`, UTC). The device does not need NTP.

```bash
curl -i -X POST 'https://yvqzkowljacyvdfljrkv.supabase.co/rest/v1/rpc/publish_reading' \
  -H 'Content-Type: application/json' \
  -H 'apikey: <PUBLISHABLE_KEY>' \
  -d '{"p_key":"<DEVICE_KEY>","p_temperature":28.5,"p_humidity":70.2,"p_rssi":-61}'
```

Success: `204 No Content`, empty body.

## POST /rest/v1/rpc/publish_device_log

Saves one row in `device_logs` and updates `devices.last_seen_at`.

| Field | Type | Required | ESP8266 source | Saved as |
|---|---|---|---|---|
| `p_key` | text | yes | | (identifies the device) |
| `p_free_heap` | integer | no | `ESP.getFreeHeap()` | `free_heap_bytes` |
| `p_heap_fragmentation` | number | no | `ESP.getHeapFragmentation()` | `heap_fragmentation_pct` |
| `p_largest_block` | integer | no | `ESP.getMaxFreeBlockSize()` | `largest_free_block_bytes` |
| `p_reset_reason` | text | no | `ESP.getResetReason()` | `last_reset_reason` (cut to 200 characters) |

Every call saves a row, even when only `p_key` is sent.

```bash
curl -i -X POST 'https://yvqzkowljacyvdfljrkv.supabase.co/rest/v1/rpc/publish_device_log' \
  -H 'Content-Type: application/json' \
  -H 'apikey: <PUBLISHABLE_KEY>' \
  -d '{"p_key":"<DEVICE_KEY>","p_free_heap":32120,"p_heap_fragmentation":8,"p_largest_block":29344,"p_reset_reason":"Power On"}'
```

Success: `204 No Content`, empty body.

## Responses

| HTTP | `code` in body | Cause | Fix |
|---|---|---|---|
| `204` | | Saved | |
| `400` | `PGRST102` | Invalid JSON, often cut off by a small buffer | Use a bigger buffer |
| `400` | `22P02` | Wrong value type, such as text in a number field | Send a number |
| `401` | | `apikey` missing or wrong | Check the publishable key |
| `401` | `42501` | Direct table access | Use the `rpc/` endpoints |
| `403` | `28000` | Unknown device key | Check `p_key` and the `devices` row |
| `404` | `PGRST202` | Wrong or extra field name, or `p_key` missing | Match the field names above exactly |
| negative | | No connection; the request failed on the device | Check WiFi and DNS |

Example error body:

```json
{"code":"28000","details":null,"hint":null,"message":"unknown device key"}
```

`sendSupabase()` makes up to 3 attempts after a connection error or `5xx`, and none after a `4xx`. If the server saved the data but the reply was lost, a retry saves a second row.

## Firmware changes needed

The firmware does not use this API yet. It still posts to the tables `RIIM_node_sensor` and `RIIM_device_system_log` in another Supabase project.

**1. `consts/global_definition.h`**: new project, endpoints and device key. `sendSupabase()` adds `/rest/v1/` itself, so the function path goes where the table name was.

```cpp
constexpr const char *supaUrl = "https://yvqzkowljacyvdfljrkv.supabase.co";
constexpr const char *supaPubKey = "<PUBLISHABLE_KEY>";
constexpr const char *deviceKey = "<DEVICE_KEY>";
constexpr const char *tableSensor = "rpc/publish_reading";
constexpr const char *tableSystemLog = "rpc/publish_device_log";
```

**2. `models/entity_models.h`**: new field names.

| Current field | New field |
|---|---|
| (none) | `p_key` |
| `temperature` | `p_temperature` |
| `humidity` | `p_humidity` |
| `rssi` | `p_rssi` |
| `device_id` | remove, otherwise `404` |
| `free_heap` | `p_free_heap` |
| `heap_frag` | `p_heap_fragmentation` |
| `largest_block` | `p_largest_block` |
| `last_reset_reason` | `p_reset_reason` |

**3. `models/entity_models.h`**: increase both `toJsonStr()` buffers from 128 to 384 bytes. The device key alone takes 64, so 128 cuts off the JSON and returns `400`.

**4. `main.cpp`**: accept `204` as success. It currently accepts only `200` and `201`, so saved data would be logged as an error.

```cpp
if (res >= 200 && res < 300)
```

## Check the data

Run in the Supabase SQL Editor. `device_logs` can only be read there; the app has no access to it.

```sql
select d.name, d.last_seen_at, r.*
from public.sensor_readings r
join public.devices d on d.id = r.device_id
order by r.recorded_at desc limit 20;

select d.name, l.*
from public.device_logs l
join public.devices d on d.id = l.device_id
order by l.recorded_at desc limit 20;
```
