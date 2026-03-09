/*
 * Glasshouse Core Project
 * Features: RTC Day/Night Scheduling, PTC Heater Control, and Pure Data Logging
 */

#include <Wire.h>
#include <SensirionI2cScd4x.h>
#include "Unit_4RELAY.h"
#include "RTClib.h"
#include <avr/sleep.h>

/* ---------- DEFINES ---------- */
#ifdef NO_ERROR
#undef NO_ERROR
#endif
#define NO_ERROR 0

// Relay channels
const uint8_t LIGHT_CH = 0;
const uint8_t FAN_CH   = 1;
const uint8_t VALVE_CH = 2;
const uint8_t PTC_CH   = 3;

// Soil sensor pin
const uint8_t SOIL_PIN = A0;

// Calibration
const int CO2_CONC_LIM   = 1200;
const float TEMP_HIGH_LIM = 26.0;
const float TEMP_LOW_LIM  = 22.0;  // PTC hysteresis lower limit
const int MSTR_AIR_VAL   = 520;
const int MSTR_WATER_VAL = 235;
const int MSTR_DRY_TH    = 35; // %

/* ---------- TIMING ---------- */
const unsigned long SAMPLE_INTERVAL = 5000UL;
unsigned long lastSampleTime = 0;

// Valve timing
int8_t valveState = 0; // 0=IDLE, 1=ON, -1=LOCKOUT
unsigned long valveStartTime = 0;
const unsigned long VALVE_ON_TIME   = 5000UL; // 5 sec
const unsigned long VALVE_LOCK_TIME = 120000UL; // 120 sec

// Fan state
uint8_t fanState = 0;
int lastFanState = -1;

// Valve relay state
int lastValveRelay = -1;

// PTC relay state
bool ptcState = false;
bool lastPTCState = false;

/* ---------- LIGHT SCHEDULE ---------- */
RTC_DS3231 rtc;

const uint8_t LIGHT_ON_HOUR  = 7;   // 07:00 AM
const uint8_t LIGHT_OFF_HOUR = 19;  // 07:00 PM
bool lightState = false;
bool lastLightState = false;

/* ---------- OBJECTS ---------- */
SensirionI2cScd4x sensor;
UNIT_4RELAY relay;
static int16_t error;

/* ---------- LOW POWER SLEEP ---------- */
void lowPowerSleep() {
    set_sleep_mode(SLEEP_MODE_IDLE);  // timers + I2C still run
    sleep_enable();
    sleep_mode();
    sleep_disable();
}

/* ---------- SETUP ---------- */
void setup() {

    Serial.begin(115200);
    while (!Serial) delay(100);

    Wire.begin();

    // RTC init
    if (!rtc.begin()) {
        Serial.println("Couldn't find RTC");
        while (1);
    }

    sensor.begin(Wire, SCD41_I2C_ADDR_62);
    delay(30);

    sensor.wakeUp();
    sensor.stopPeriodicMeasurement();
    sensor.reinit();
    sensor.startPeriodicMeasurement();

    relay.begin();
    relay.Init(1);  // synchronous mode
    relay.relayAll(0);
}

/* ---------- LOOP ---------- */
void loop() {

    // --- Relative time for Arduino tasks ---
    unsigned long now = millis();

    // --- Absolute time from RTC ---
    DateTime now_rtc = rtc.now();

    /* ---------- WAIT FOR NEXT SAMPLE ---------- */
    if (now - lastSampleTime < SAMPLE_INTERVAL) {
        lowPowerSleep();   // save power while idle
        return;
    }
    lastSampleTime = now;

    /* ---------- READ SENSOR ---------- */
    bool dataReady = false;
    uint16_t co2Concentration = 0;
    float temperature = 0.0;
    float relativeHumidity = 0.0;

    error = sensor.getDataReadyStatus(dataReady);
    if (!dataReady) return;

    error = sensor.readMeasurement(co2Concentration, temperature, relativeHumidity);
    if (error != NO_ERROR) return;

    /* ---------- FAN CONTROL ---------- */
    fanState = (co2Concentration > CO2_CONC_LIM || temperature > TEMP_HIGH_LIM);

    /* ---------- SOIL MOISTURE ---------- */
    int soilMoistureValue = analogRead(SOIL_PIN);
    int soilMoisturePct = map(soilMoistureValue, MSTR_AIR_VAL, MSTR_WATER_VAL, 0, 100);
    soilMoisturePct = constrain(soilMoisturePct, 0, 100);

    /* ---------- VALVE STATE MACHINE ---------- */
    switch (valveState) {
        case 0: // IDLE
            if (soilMoisturePct < MSTR_DRY_TH) {
                valveState = 1;
                valveStartTime = now;
            }
            break;

        case 1: // VALVE OPEN
            if (now - valveStartTime >= VALVE_ON_TIME) {
                valveState = -1;
                valveStartTime = now;
            }
            break;

        case -1: // LOCKOUT
            if (now - valveStartTime >= VALVE_LOCK_TIME) {
                valveState = 0;
            }
            break;
    }

    /* ---------- RELAY UPDATES ---------- */
    if (fanState != lastFanState) {
        relay.relayWrite(FAN_CH, fanState);
        lastFanState = fanState;
    }

    int valveRelayState = (valveState == 1);
    if (valveRelayState != lastValveRelay) {
        relay.relayWrite(VALVE_CH, valveRelayState);
        lastValveRelay = valveRelayState;
    }

    /* ---------- LIGHT SCHEDULE (RTC) ---------- */
    lightState = (now_rtc.hour() >= LIGHT_ON_HOUR && now_rtc.hour() < LIGHT_OFF_HOUR);

    if (lightState != lastLightState) {
        relay.relayWrite(LIGHT_CH, lightState ? 1 : 0);
        lastLightState = lightState;
    }

    /* ---------- PTC HEATER CONTROL WITH HYSTERESIS ---------- */
    // Turn ON if temp < TEMP_LOW_LIM
    // Turn OFF if temp > TEMP_LOW_LIM + 1.0 °C (hysteresis)
    if (!ptcState && temperature < TEMP_LOW_LIM) {
        ptcState = true;
    } else if (ptcState && temperature > (TEMP_LOW_LIM + 1.0)) {
        ptcState = false;
    }

    if (ptcState != lastPTCState) {
        relay.relayWrite(PTC_CH, ptcState ? 1 : 0);
        lastPTCState = ptcState;
    }

    uint32_t ssm = now_rtc.unixtime() % 86400;  // seconds since midnight

    /* ---------- PURE DATA LOG OUTPUT ---------- */
    Serial.print(now_rtc.timestamp()); Serial.print(' ');  // timestamp YYYY-MM-DDTHH:MM:SS
    Serial.print(ssm); Serial.print(' '); // seconds since midnight
    Serial.print(temperature); Serial.print(' ');
    Serial.print(co2Concentration); Serial.print(' ');
    Serial.print(relativeHumidity); Serial.print(' ');
    Serial.println(soilMoisturePct);
}
