/*
 * Glasshouse Core Project
 *
 * Control : Light (RTC schedule), Fan (CO2/temperature), Valve (soil),
 *           PTC heater (temperature hysteresis)
 * Override: PD sends "0c1w" → channel 0, mode OFF
 *           PD sends "0c0w" → channel 0, mode AUTO
 * Log out : "YYYY-MM-DDTHH:MM:SS ssm temp co2 hum soil"
 */

#include <Wire.h>
#include <SensirionI2cScd4x.h>
#include "Unit_4RELAY.h"
#include "RTClib.h"
#include <avr/sleep.h>

#ifdef NO_ERROR
#undef NO_ERROR
#endif
#define NO_ERROR 0

/* ---------- RELAY CHANNELS ---------- */
enum Channel : uint8_t { CH_LIGHT = 0, CH_FAN, CH_VALVE, CH_PTC, CH_COUNT };

/* ---------- PINS ---------- */
const uint8_t SOIL_PIN = A0;

/* ---------- LIMITS ---------- */
const int   CO2_LIMIT        = 1200;
const float TEMP_HIGH        = 26.0f;   // fan ON above this
const float TEMP_LOW         = 22.0f;   // PTC ON below this
const float PTC_HYSTERESIS   = 1.0f;    // PTC OFF above TEMP_LOW + this
const int   SOIL_AIR_VALUE   = 520;
const int   SOIL_WATER_VALUE = 235;
const int   SOIL_DRY_PERCENT = 35;

/* ---------- TIMING ---------- */
const unsigned long SAMPLE_MS     = 5000UL;
const unsigned long VALVE_ON_MS   = 5000UL;
const unsigned long VALVE_WAIT_MS = 120000UL;
unsigned long lastSampleMs = 0;

/* ---------- LIGHT SCHEDULE ---------- */
const uint8_t LIGHT_ON_HOUR  = 7;
const uint8_t LIGHT_OFF_HOUR = 19;

/* ---------- VALVE STATES ---------- */
enum ValveStep : int8_t { V_IDLE = 0, V_OPEN = 1, V_WAIT = -1 };
ValveStep     valveStep   = V_IDLE;
unsigned long valveMarkMs = 0;

/* ---------- DESIRED OUTPUT (one per channel) ---------- */
uint8_t desired[CH_COUNT]  = {0, 0, 0, 0};   // what control logic wants
uint8_t current[CH_COUNT]  = {0, 0, 0, 0};   // what relay is actually set to
bool    firstWrite         = true;            // force all relays on first pass

/* ---------- MANUAL OVERRIDE ---------- */
const uint8_t MODE_AUTO = 0;
const uint8_t MODE_OFF  = 1;
uint8_t mode[CH_COUNT]  = {0, 0, 0, 0};

/* ---------- SERIAL COMMAND PARSER ---------- */
uint8_t cmdValue   = 0;
uint8_t cmdChannel = 0;

/* ---------- OBJECTS ---------- */
RTC_DS3231       rtc;
SensirionI2cScd4x scd4x;
UNIT_4RELAY      relay;

/* ========== HELPERS ========== */

void lowPowerSleep() {
    set_sleep_mode(SLEEP_MODE_IDLE);
    sleep_enable();
    sleep_mode();
    sleep_disable();
}

/* --- Serial command: "0c1w" = select ch 0, set mode OFF --- */
void handleSerial() {
    while (Serial.available()) {
        char c = Serial.read();
        if (c >= '0' && c <= '9') {
            cmdValue = cmdValue * 10 + (c - '0');
        } else {
            if (c == 'c' && cmdValue < CH_COUNT) cmdChannel = cmdValue;
            if (c == 'w' && cmdChannel < CH_COUNT) {
                mode[cmdChannel] = (cmdValue != 0) ? MODE_OFF : MODE_AUTO;
                if (mode[cmdChannel] == MODE_OFF) {
                    relay.relayWrite(cmdChannel, 0);
                    current[cmdChannel] = 0;
                }
            }
            cmdValue = 0;
        }
    }
}

/* --- Control logic --- */

void updateLight(const DateTime& t) {
    desired[CH_LIGHT] = (t.hour() >= LIGHT_ON_HOUR && t.hour() < LIGHT_OFF_HOUR) ? 1 : 0;
}

void updateFan(uint16_t co2, float temp) {
    desired[CH_FAN] = (co2 > CO2_LIMIT || temp > TEMP_HIGH) ? 1 : 0;
}

void updateValve(unsigned long ms, int soilPct) {
    switch (valveStep) {
        case V_IDLE:
            if (soilPct < SOIL_DRY_PERCENT) { valveStep = V_OPEN; valveMarkMs = ms; }
            break;
        case V_OPEN:
            if (ms - valveMarkMs >= VALVE_ON_MS) { valveStep = V_WAIT; valveMarkMs = ms; }
            break;
        case V_WAIT:
            if (ms - valveMarkMs >= VALVE_WAIT_MS) { valveStep = V_IDLE; }
            break;
    }
    desired[CH_VALVE] = (valveStep == V_OPEN) ? 1 : 0;
}

void updatePTC(float temp) {
    if (!desired[CH_PTC] && temp < TEMP_LOW)                    desired[CH_PTC] = 1;
    else if (desired[CH_PTC] && temp > (TEMP_LOW + PTC_HYSTERESIS)) desired[CH_PTC] = 0;
}

/* --- Write relays (change-detect, respect override) --- */
void writeRelays() {
    for (uint8_t ch = 0; ch < CH_COUNT; ch++) {
        if (mode[ch] == MODE_OFF) continue;           // held OFF by PD
        if (desired[ch] != current[ch] || firstWrite) {
            relay.relayWrite(ch, desired[ch]);
            current[ch] = desired[ch];
        }
    }
    firstWrite = false;
}

/* --- Print two-digit number with leading zero --- */
/* Manual timestamp to avoid String heap allocation (fragmentation on AVR) */
void print2d(uint8_t v) {
    if (v < 10) Serial.print('0');
    Serial.print(v);
}

/* --- Log one line to PD --- */
void logToPD(const DateTime& t, float temp, uint16_t co2, float hum, int soil) {
    uint32_t ssm = t.unixtime() % 86400UL;

    Serial.print(t.year());  Serial.print('-');
    print2d(t.month());      Serial.print('-');
    print2d(t.day());        Serial.print('T');
    print2d(t.hour());       Serial.print(':');
    print2d(t.minute());     Serial.print(':');
    print2d(t.second());     Serial.print(' ');

    Serial.print(ssm);       Serial.print(' ');
    Serial.print(temp, 2);   Serial.print(' ');
    Serial.print(co2);       Serial.print(' ');
    Serial.print(hum, 2);    Serial.print(' ');
    Serial.println(soil);
}

/* ========== SETUP ========== */
void setup() {
    Serial.begin(115200);
    Wire.begin();

    if (!rtc.begin()) {
        while (1) {}
    }
    if (rtc.lostPower()) {
        rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    }

    scd4x.begin(Wire, SCD41_I2C_ADDR_62);
    delay(30);
    scd4x.wakeUp();
    scd4x.stopPeriodicMeasurement();
    scd4x.reinit();
    scd4x.startPeriodicMeasurement();

    relay.begin();
    relay.Init(1);
    relay.relayAll(0);
}

/* ========== LOOP ========== */
void loop() {

    handleSerial();

    unsigned long ms = millis();
    if (ms - lastSampleMs < SAMPLE_MS) { lowPowerSleep(); return; }
    lastSampleMs = ms;

    DateTime t = rtc.now();

    /* --- Read soil (always available) --- */
    int soil = map(analogRead(SOIL_PIN), SOIL_AIR_VALUE, SOIL_WATER_VALUE, 0, 100);
    soil = constrain(soil, 0, 100);

    /* --- Sensor-independent control --- */
    updateLight(t);
    updateValve(ms, soil);

    /* --- Read SCD41 --- */
    bool     dataReady = false;
    uint16_t co2 = 0;
    float    temp = 0.0f;
    float    hum  = 0.0f;
    bool     sensorOk = false;

    if (scd4x.getDataReadyStatus(dataReady) == NO_ERROR && dataReady) {
        if (scd4x.readMeasurement(co2, temp, hum) == NO_ERROR) {
            sensorOk = true;
        }
    }

    /* --- Sensor-dependent control --- */
    if (sensorOk) {
        updateFan(co2, temp);
        updatePTC(temp);
    } else {
        desired[CH_PTC] = 0;       // heater OFF — don't run blind
    }

    /* --- Apply to relays --- */
    writeRelays();

    /* --- Send data to Pure Data --- */
    if (sensorOk) {
        logToPD(t, temp, co2, hum, soil);
    }
}
