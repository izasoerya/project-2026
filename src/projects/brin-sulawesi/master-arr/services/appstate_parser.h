#if !defined(APP_STATE_PARSER)
#define APP_STATE_PARSER

enum AppState
{
    NORMAL = 0,
    CALIBRATE_TURBIDITY,
    CALIBRATE_ARR,
    SET_FEATURE,
    APP_STATE_UNKNOWN
};

enum ApplicationState
{
    UNKNOWN_APPLICATION_STATE = 0,
    SAMPLING_STATE,
    PUBLISH_STATE,
    SUSPEND_STATE,
};

enum BatteryState
{
    UNKNOWN_BATTERY_STATE = 0,
    SAFE_STATE,
    WARNING_STATE,
    DANGER_STATE
};

enum CalibrationMode
{
    CAL_UNKNOWN = 0, // not calibrating
    CAL_RAINFALL,    // stream raw rainfall (+ voltages) to /stream
};

#endif // APP_STATE_PARSER
