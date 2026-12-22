// Firmware ESP32

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <ArduinoJson.h>
#include <DallasTemperature.h>
#include <ESP32Servo.h>
#include <HTTPClient.h>
#include <OneWire.h>
#include <Preferences.h>
#include <RTClib.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <esp_sntp.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <sys/time.h>
#include <time.h>
#include "secrets.h" // kredensial

// ===== Pin =====

constexpr uint8_t PIN_TEMP_SENSOR_DATA = 27; // DS18B20 data
constexpr uint8_t PIN_BUZZER = 5;           // buzzer alarm
constexpr uint8_t PIN_SERVO_FEEDER = 13;    // servo pakan
constexpr uint8_t PIN_RELAY_HEATER = 18;    // relay heater
constexpr uint8_t PIN_RELAY_LAMP = 19;      // relay lampu
constexpr uint8_t PIN_I2C_SDA = 21;         // I2C SDA
constexpr uint8_t PIN_I2C_SCL = 22;         // I2C SCL

// ===== Level relay =====

constexpr bool RELAY_ACTIVE_HIGH = false;                           // aktif LOW
constexpr uint8_t RELAY_LEVEL_ON = RELAY_ACTIVE_HIGH ? HIGH : LOW;  // level ON
constexpr uint8_t RELAY_LEVEL_OFF = RELAY_ACTIVE_HIGH ? LOW : HIGH; // level OFF

// ===== OLED =====

constexpr uint8_t OLED_WIDTH = 128;                 // lebar px
constexpr uint8_t OLED_HEIGHT = 64;                 // tinggi px
constexpr uint8_t OLED_I2C_ADDRESS = 0x3C;          // alamat I2C
constexpr uint32_t OLED_REFRESH_INTERVAL_MS = 1000; // ms

// ===== Servo pakan =====

constexpr int FEEDER_SLOT_COUNT = 18;            // jumlah slot
constexpr int FEEDER_SERVO_MIN_US = 500;         // batas bawah
constexpr int FEEDER_SERVO_MAX_US = 2500;        // batas atas
constexpr int FEEDER_DEFAULT_HOME_US = 600;      // posisi home
constexpr float FEEDER_DEFAULT_STEP_US = 201.0f; // pulsa slot
constexpr float FEEDER_SPEED_US_PER_S = 500.0f;  // kecepatan servo
constexpr uint32_t FEEDER_SETTLE_MS = 500;       // jeda detach
constexpr int FEEDER_SAFE_MARGIN_US = 20;        // margin pulsa
constexpr uint32_t FEED_NOW_MAX_AGE_S = 300;     // umur perintah
constexpr size_t MAX_FEED_SCHEDULES = 12;        // maks jadwal

// ===== Konstanta =====

constexpr float HEATER_HYSTERESIS_C = 1.0;                                            // selisih nyala/mati
constexpr float HEATER_CUTOFF_C = 36.0;                                               // cutoff heater
constexpr float TEMP_DANGER_LOW_C = 28.0f;                                            // batas dingin
constexpr float TEMP_DANGER_HIGH_C = 30.0f;                                           // batas panas
constexpr uint32_t TEMP_READ_INTERVAL_MS = 5000;                                      // ms
constexpr uint32_t TEMP_SENSOR_CONVERSION_MS = 800;                                   // ms
constexpr uint32_t LAMP_SCHEDULE_CHECK_INTERVAL_MS = 1000;                            // ms
constexpr uint32_t CONFIG_RETRY_DELAY_MS = 3000;                                      // ms
constexpr uint32_t TELEMETRY_LOOP_INTERVAL_MS = 500;                                  // ms
constexpr uint32_t TELEMETRY_RETRY_MS = 3000;                                         // ms
constexpr size_t BACKLOG_MAX_READINGS = 120;                                          // kapasitas antrean
constexpr uint32_t BACKLOG_MIN_INTERVAL_S = 60;                                       // detik
constexpr size_t BACKLOG_BATCH_SIZE = 20;                                             // per request
constexpr uint32_t CONFIG_LONG_POLL_WAIT_S = 2;                                       // detik
constexpr uint32_t CONFIG_LONG_POLL_TIMEOUT_MS = (CONFIG_LONG_POLL_WAIT_S + 5) * 1000; // ms
constexpr uint32_t HTTP_DEFAULT_TIMEOUT_MS = 5000;                                    // ms
constexpr uint32_t NETWORK_TASK_STALL_TIMEOUT_MS = 120000;                            // ms
constexpr uint32_t BOOT_REPORT_NTP_WAIT_MS = 60000;                                   // ms
constexpr uint32_t CONFIG_APPLY_TIMEOUT_MS = 4000;                                    // ms
constexpr time_t MIN_VALID_EPOCH_S = 1700000000;                                      // waktu valid
constexpr float TEMP_VALID_MIN_C = -10;                                               // batas backend
constexpr float TEMP_VALID_MAX_C = 60;                                                // batas backend
constexpr float DS18B20_POWER_ON_VALUE_C = 85.0;                                      // nilai awal

// ===== Struct data =====

// Config dashboard
struct DashboardConfig {
    bool heaterAuto;                         // heater auto
    bool heaterManualOn;                     // heater manual
    float targetTemp;                        // C
    float minTemp;                           // C, alarm
    float maxTemp;                           // C, alarm
    bool lampAuto;                           // lampu auto
    bool lampManualOn;                       // lampu manual
    bool lampScheduleOn;                     // jadwal aktif
    int16_t lampStartMin;                    // menit mulai
    int16_t lampEndMin;                      // menit akhir
    bool feedAuto;                           // pakan auto
    uint8_t feedCount;                       // jumlah jadwal
    int16_t feedMinutes[MAX_FEED_SCHEDULES]; // menit pakan
    uint8_t pollFrequency;                   // detik
    char timezone[40];                       // nama IANA
};

// Status perangkat
struct DeviceStatus {
    float temperature; // celsius
    bool heaterOn;     // status heater
    bool lampOn;       // status lampu
    bool feederActive; // status pakan
    char event[40];    // alasan alarm
};

// antrean offline
struct BacklogReading {
    uint32_t measuredAt; // epoch detik
    float temperature;   // C
    bool heaterOn;       // status heater
    bool lampOn;         // status lampu
    bool feederActive;   // status pakan
    char event[40];      // alasan alarm
};

// fase servo
enum FeederPhase : uint8_t { FEED_IDLE, FEED_MOVING, FEED_SETTLING };

// kunci core
static portMUX_TYPE sharedDataLock = portMUX_INITIALIZER_UNLOCKED;
struct LockGuard {
    LockGuard() { portENTER_CRITICAL(&sharedDataLock); }
    ~LockGuard() { portEXIT_CRITICAL(&sharedDataLock); }
};

// ===== Objek perangkat =====

static Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1); // layar OLED
static RTC_DS3231 rtc;                                               // modul RTC
static Servo feederServo;                                            // servo pakan
static OneWire oneWireBus(PIN_TEMP_SENSOR_DATA);                     // bus DS18B20
static DallasTemperature tempSensor(&oneWireBus);                    // sensor suhu

static bool oledOk = false; // OLED siap
static bool rtcOk = false;  // RTC siap

// ===== Data bersama =====

static volatile bool configApplyPending = false; // config pending
static volatile bool feedNowRequested = false;   // Feed Now
static volatile bool backendOnline = false;      // backend OK
static volatile bool ntpSyncedFlag = false;      // NTP sinkron

static volatile uint32_t networkTaskHeartbeatAt = 0; // heartbeat telemetry
static volatile uint32_t configTaskHeartbeatAt = 0;  // heartbeat config

static const char* pendingBootReason = nullptr; // alasan restart
static volatile bool bootReportPending = false; // laporan pending
static uint32_t bootEpochS = 0;                 // waktu boot

constexpr uint32_t STALL_RESTART_MARKER = 0xA5C3A5C3; // penanda macet
static RTC_NOINIT_ATTR uint32_t stallRestartMarker;   // tahan restart

// config awal
DashboardConfig makeDefaultConfig() {
    DashboardConfig c;
    memset(&c, 0, sizeof(c));
    c.targetTemp = 29.0;
    c.minTemp = 28.0;
    c.maxTemp = 30.0;
    c.lampStartMin = -1;
    c.lampEndMin = -1;
    c.pollFrequency = 5;
    strlcpy(c.timezone, "Asia/Jakarta", sizeof(c.timezone));
    return c;
}

static DashboardConfig currentConfig = makeDefaultConfig();         // semua mati
static DeviceStatus currentStatus = {NAN, false, false, false, ""}; // status sekarang

// Salinan config
DashboardConfig getConfigSnapshot() {
    DashboardConfig copy;
    {
        LockGuard guard;
        copy = currentConfig;
    }
    return copy;
}

// Salinan status
DeviceStatus getStatusSnapshot() {
    DeviceStatus copy;
    {
        LockGuard guard;
        copy = currentStatus;
    }
    return copy;
}

// simpan config
bool storeConfigAndSaveToFlash(const DashboardConfig& newConfig) {
    bool changed = memcmp(&currentConfig, &newConfig, sizeof(newConfig)) != 0; // memset memcmp
    {
        LockGuard guard;
        currentConfig = newConfig;
    }
    configApplyPending = true;
    if (!changed) return false;
    Preferences prefs;
    prefs.begin("aquarium", false);
    prefs.putBytes("config", &newConfig, sizeof(newConfig));
    prefs.end();
    return true;
}

// muat config
void loadConfigFromFlash() {
    Preferences prefs;
    prefs.begin("aquarium", false);
    DashboardConfig saved;
    bool found = prefs.getBytesLength("config") == sizeof(saved) && prefs.getBytes("config", &saved, sizeof(saved));
    prefs.end();

    if (found) saved.timezone[sizeof(saved.timezone) - 1] = '\0';
    if (!found || saved.pollFrequency < 1 || saved.pollFrequency > 60 || saved.feedCount > MAX_FEED_SCHEDULES) {
        Serial.println("[CFG] No saved config, all outputs stay OFF until the backend answers.");
        return;
    }
    currentConfig = saved;
    Serial.println("[CFG] Restored the last config from flash.");
}

// ===== Relay alarm =====

// kendali relay
void relayDrive(uint8_t pin, bool on) {
    if (RELAY_ACTIVE_HIGH) {
        digitalWrite(pin, on ? HIGH : LOW);
        pinMode(pin, OUTPUT);
        return;
    }
    if (on) {
        digitalWrite(pin, LOW); // cegah glitch
        pinMode(pin, OUTPUT);
    } else {
        pinMode(pin, INPUT); // lepas pin
    }
}

// init relay
void initRelayPin(uint8_t pin) {
    relayDrive(pin, false);
}

static bool alarmIsActive = false; // alarm aktif

// set alarm
void setAlarmEvent(const char* eventText) {
    bool active = eventText[0] != '\0';
    if (active != alarmIsActive) Serial.printf("[ALARM] %s\n", active ? eventText : "Back to normal.");
    alarmIsActive = active;
    LockGuard guard;
    strlcpy(currentStatus.event, eventText, sizeof(currentStatus.event));
}

// Bunyi buzzer
void updateBuzzer() {
    float t = getStatusSnapshot().temperature;
    bool isCold = !isnan(t) && t < TEMP_DANGER_LOW_C;
    digitalWrite(PIN_BUZZER, isCold && (millis() % 1000) < 150 ? HIGH : LOW);
}

// ===== Waktu RTC/NTP =====

static char appliedTimezoneName[40] = ""; // zona aktif

// tabel zona
static const char* const TIMEZONE_POSIX_TABLE[][2] = {
    {"Asia/Manila", "PST-8"},
    {"Asia/Jakarta", "WIB-7"},
    {"Asia/Makassar", "WITA-8"},
    {"Asia/Jayapura", "WIT-9"},
    {"Asia/Singapore", "<+08>-8"},
    {"Asia/Bangkok", "<+07>-7"},
    {"Asia/Kuala_Lumpur", "<+08>-8"},
    {"Asia/Ho_Chi_Minh", "<+07>-7"},
    {"Asia/Tokyo", "JST-9"},
    {"Asia/Shanghai", "CST-8"},
    {"Asia/Seoul", "KST-9"},
    {"Asia/Kolkata", "IST-5:30"},
    {"Asia/Dhaka", "<+06>-6"},
    {"Asia/Dubai", "<+04>-4"},
    {"Asia/Riyadh", "<+03>-3"},
    {"Europe/London", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Europe/Paris", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Berlin", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"America/New_York", "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Chicago", "CST6CDT,M3.2.0,M11.1.0"},
    {"America/Los_Angeles", "PST8PDT,M3.2.0,M11.1.0"},
    {"America/Sao_Paulo", "<-03>3"},
    {"UTC", "UTC0"},
    {"Pacific/Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
    {"Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
};

// callback NTP
void onNtpSynced(struct timeval*) {
    ntpSyncedFlag = true;
}

// atur zona
void applyTimezone(const char* ianaName) {
    if (strcmp(ianaName, appliedTimezoneName) == 0) return;
    strlcpy(appliedTimezoneName, ianaName, sizeof(appliedTimezoneName));

    for (auto& zone : TIMEZONE_POSIX_TABLE) {
        if (strcmp(zone[0], ianaName) != 0) continue;
        configTzTime(zone[1], "pool.ntp.org", "time.google.com");
        Serial.printf("[TIME] Timezone %s, syncing with NTP.\n", ianaName);
        return;
    }
    Serial.printf("[TIME] Timezone %s is not in the firmware list, time is unknown.\n", ianaName);
}

// waktu lokal
bool getLocalTm(tm& localTime) {
    time_t now = time(nullptr);
    if (now < MIN_VALID_EPOCH_S) return false;
    localtime_r(&now, &localTime);
    return true;
}

// menit lokal
int getLocalMinuteOfDay() {
    tm localTime;
    if (!getLocalTm(localTime)) return -1;
    return localTime.tm_hour * 60 + localTime.tm_min;
}

// epoch detik
uint32_t getEpochSeconds() {
    time_t now = time(nullptr);
    return now < MIN_VALID_EPOCH_S ? 0 : (uint32_t)now;
}

// baca RTC
void seedSystemTimeFromRtc() {
    if (!rtcOk) return;
    if (rtc.lostPower()) {
        Serial.println("[RTC] Lost power, time not trusted until NTP syncs.");
        return;
    }
    uint32_t epoch = rtc.now().unixtime();
    if (epoch < MIN_VALID_EPOCH_S) {
        Serial.println("[RTC] Time is not valid, waiting for NTP.");
        return;
    }
    struct timeval tv = {(time_t)epoch, 0};
    settimeofday(&tv, nullptr);
    Serial.printf("[RTC] System time set from RTC (UTC epoch %lu).\n", (unsigned long)epoch);
}

// sinkron RTC
void syncRtcFromNtpIfNeeded() {
    if (!ntpSyncedFlag) return;
    ntpSyncedFlag = false;
    uint32_t epoch = getEpochSeconds();
    if (!epoch) return;
    tm localTime;
    getLocalTm(localTime);
    Serial.printf("[TIME] NTP synced: %02d:%02d\n", localTime.tm_hour, localTime.tm_min);
    if (rtcOk) {
        rtc.adjust(DateTime(epoch));
        Serial.println("[RTC] RTC updated from NTP.");
    }
}

// ===== Heater =====

static bool relayTestMode = false;            // uji relay
static bool heaterRelayOn = false;            // relay heater
static bool tempConversionInProgress = false; // konversi sensor
static bool tempReadAttempted = false;        // sudah baca
static uint32_t nextTempReadAt = 0;           // millis berikutnya
static uint32_t tempConversionStartedAt = 0;  // mulai konversi

// set heater
void setHeaterRelay(bool on) {
    if (on == heaterRelayOn) return;
    relayDrive(PIN_RELAY_HEATER, on);
    heaterRelayOn = on;
    {
        LockGuard guard;
        currentStatus.heaterOn = on;
    }
    Serial.printf("[HEATER] %s\n", on ? "ON" : "OFF");
}

// kontrol heater
void applyHeaterControl() {
    if (relayTestMode) return;
    if (!tempReadAttempted) return;

    DashboardConfig config = getConfigSnapshot();
    float temperatureC = getStatusSnapshot().temperature;

    // fail-safe sensor/panas
    if (isnan(temperatureC) || temperatureC >= HEATER_CUTOFF_C) {
        setHeaterRelay(false);
        setAlarmEvent(isnan(temperatureC) ? "Sensor error" : "Temperature too high");
        return;
    }

    // manual otomatis
    if (!config.heaterAuto) setHeaterRelay(config.heaterManualOn);
    else if (temperatureC < config.targetTemp - HEATER_HYSTERESIS_C) setHeaterRelay(true);
    else if (temperatureC >= config.targetTemp + HEATER_HYSTERESIS_C) setHeaterRelay(false);

    // alarm suhu
    setAlarmEvent(temperatureC >= TEMP_DANGER_HIGH_C ? "Temperature too high"
                  : temperatureC <= TEMP_DANGER_LOW_C ? "Temperature too low"
                                                      : "");
}

// baca suhu
void updateTempSensorAndHeater() {
    uint32_t now = millis();

    if (!tempConversionInProgress) {
        if ((int32_t)(now - nextTempReadAt) < 0) return;
        tempSensor.requestTemperatures();
        tempConversionInProgress = true;
        tempConversionStartedAt = now;
        return;
    }
    if (now - tempConversionStartedAt < TEMP_SENSOR_CONVERSION_MS) return;

    tempConversionInProgress = false;
    nextTempReadAt = now + TEMP_READ_INTERVAL_MS;
    tempReadAttempted = true;

    // nilai invalid
    float temperatureC = tempSensor.getTempCByIndex(0);
    if (temperatureC == DEVICE_DISCONNECTED_C || temperatureC == DS18B20_POWER_ON_VALUE_C) temperatureC = NAN;
    if (isnan(temperatureC)) Serial.println("[TEMP] Sensor read failed.");
    else Serial.printf("[TEMP] %.2f C\n", temperatureC);
    {
        LockGuard guard;
        currentStatus.temperature = temperatureC;
    }
    applyHeaterControl();
}

// ===== Lampu =====

static bool lampRelayOn = false;             // relay lampu
static uint32_t nextLampScheduleCheckAt = 0; // millis berikutnya

// set lampu
void setLampRelay(bool on) {
    if (on == lampRelayOn) return;
    relayDrive(PIN_RELAY_LAMP, on);
    lampRelayOn = on;
    {
        LockGuard guard;
        currentStatus.lampOn = on;
    }
    Serial.printf("[LAMP] %s\n", on ? "ON" : "OFF");
}

// cek jadwal
bool isMinuteInSchedule(int nowMinute, int startMinute, int endMinute) {
    if (nowMinute < 0 || startMinute < 0 || endMinute < 0 || startMinute == endMinute) return false;
    if (startMinute < endMinute) return nowMinute >= startMinute && nowMinute < endMinute;
    return nowMinute >= startMinute || nowMinute < endMinute; // tengah malam
}

// Kontrol lampu
void applyLampControl() {
    if (relayTestMode) return;
    DashboardConfig config = getConfigSnapshot();
    setLampRelay(config.lampAuto
                     ? config.lampScheduleOn && isMinuteInSchedule(getLocalMinuteOfDay(), config.lampStartMin, config.lampEndMin)
                     : config.lampManualOn);
}

// ===== Pemberi pakan =====

static FeederPhase feederPhase = FEED_IDLE; // fase servo
static uint32_t feederPhaseStartedAt = 0;   // millis fase
static uint32_t feederLastMoveAt = 0;       // gerak terakhir
static int lastFeedScheduleKey = -1;        // cegah dobel

static int feederHomeUs = FEEDER_DEFAULT_HOME_US;      // pulsa home
static float feederStepUs = FEEDER_DEFAULT_STEP_US;    // pulsa slot
static int feederPos = 0;                              // posisi slot
static int feederDir = 1;                              // arah gerak
static float feederCurrentUs = FEEDER_DEFAULT_HOME_US; // pulsa sekarang
static float feederTargetUs = FEEDER_DEFAULT_HOME_US;  // pulsa tujuan
static bool feederAttached = false;                    // servo attach

// maks posisi
int feederMaxPos() {
    return (int)((FEEDER_SERVO_MAX_US - FEEDER_SAFE_MARGIN_US - feederHomeUs) / feederStepUs);
}

// slot ke pulsa
float feederPosToUs(int pos) {
    return feederHomeUs + pos * feederStepUs;
}

// batas pulsa
float feederClampUs(float us) {
    if (us < FEEDER_SERVO_MIN_US + FEEDER_SAFE_MARGIN_US) return FEEDER_SERVO_MIN_US + FEEDER_SAFE_MARGIN_US;
    if (us > FEEDER_SERVO_MAX_US - FEEDER_SAFE_MARGIN_US) return FEEDER_SERVO_MAX_US - FEEDER_SAFE_MARGIN_US;
    return us;
}

// simpan feeder
void saveFeederState() {
    Preferences prefs;
    prefs.begin("feeder", false);
    prefs.putInt("homeUs", feederHomeUs);
    prefs.putInt("pos", feederPos);
    prefs.end();
}

// muat feeder
void loadFeederState() {
    Preferences prefs;
    prefs.begin("feeder", false);
    feederHomeUs = prefs.getInt("homeUs", FEEDER_DEFAULT_HOME_US);
    feederPos = prefs.getInt("pos", 0);
    prefs.end();
    feederStepUs = FEEDER_DEFAULT_STEP_US; // 20 derajat
    if (feederPos < 0 || feederPos > feederMaxPos()) feederPos = 0;
    feederCurrentUs = feederTargetUs = feederClampUs(feederPosToUs(feederPos));
    Serial.printf("[FEEDER] Home %d us, step %.1f us/slot, posisi slot %d (maks %d)\n", feederHomeUs, feederStepUs,
                  feederPos, feederMaxPos());
}

// gerak servo
void feederBeginMove(float targetUs) {
    // maks 1 slot
    if (targetUs > feederCurrentUs + FEEDER_DEFAULT_STEP_US) targetUs = feederCurrentUs + FEEDER_DEFAULT_STEP_US;
    if (targetUs < feederCurrentUs - FEEDER_DEFAULT_STEP_US) targetUs = feederCurrentUs - FEEDER_DEFAULT_STEP_US;
    feederTargetUs = feederClampUs(targetUs);
    if (!feederAttached) {
        feederServo.attach(PIN_SERVO_FEEDER, FEEDER_SERVO_MIN_US, FEEDER_SERVO_MAX_US);
        feederServo.writeMicroseconds((int)lroundf(feederCurrentUs)); // tanpa lompat
        feederAttached = true;
    }
    feederLastMoveAt = millis();
    feederPhase = FEED_MOVING;
    LockGuard guard;
    currentStatus.feederActive = true;
}

// mulai pakan
void startFeeding(const char* reason) {
    if (feederPhase != FEED_IDLE) return;

    // balik arah
    if (feederPos >= feederMaxPos()) feederDir = -1;
    else if (feederPos <= 0) feederDir = 1;

    int nextPos = feederPos + feederDir;
    Serial.printf("[FEEDER] Feeding (%s): slot %d -> %d (%.0f us)\n", reason, feederPos, nextPos,
                  feederPosToUs(nextPos));
    feederPos = nextPos;
    saveFeederState();
    feederBeginMove(feederPosToUs(nextPos));
}

// update servo
void updateFeeder() {
    uint32_t now = millis();
    if (feederPhase == FEED_MOVING) {
        float maxStep = FEEDER_SPEED_US_PER_S * (now - feederLastMoveAt) / 1000.0f;
        feederLastMoveAt = now;
        float diff = feederTargetUs - feederCurrentUs;
        if (fabsf(diff) <= maxStep) {
            feederCurrentUs = feederTargetUs;
            feederPhase = FEED_SETTLING;
            feederPhaseStartedAt = now;
        } else {
            feederCurrentUs += diff > 0 ? maxStep : -maxStep;
        }
        feederServo.writeMicroseconds((int)lroundf(feederCurrentUs));
    } else if (feederPhase == FEED_SETTLING && now - feederPhaseStartedAt >= FEEDER_SETTLE_MS) {
        feederServo.detach(); // hemat arus
        feederAttached = false;
        feederPhase = FEED_IDLE;
        {
            LockGuard guard;
            currentStatus.feederActive = false;
        }
        Serial.printf("[FEEDER] Selesai di slot %d (%.0f us).\n", feederPos, feederCurrentUs);
    }
}

// ===== Kalibrasi serial =====

// bantuan serial
void printFeederHelp() {
    Serial.println("[CAL] Perintah kalibrasi pemberi pakan:");
    Serial.println("[CAL]   +  / -     geser servo +5 / -5 us (kasar)");
    Serial.println("[CAL]   ]  / [     geser servo +1 / -1 us (halus)");
    Serial.println("[CAL]   h          jadikan posisi sekarang sebagai HOME (slot pas di lubang keluar), posisi = 0");
    Serial.println("[CAL]   n  / b     maju / mundur 1 slot (20 derajat)");
    Serial.println("[CAL]   r          mundur 1 slot menuju HOME");
    Serial.println("[CAL]   g <us>     menuju pulsa tertentu, maksimal 20 derajat per perintah");
    Serial.println("[CAL]   f          uji beri pakan 1 slot (sama dengan Feed Now)");
    Serial.println("[CAL]   ?          tampilkan bantuan dan status");
    Serial.println("[TEST] Uji relay: t18on t18off t19on t19off, mentah t18l t18h t19l t19h, keluar: tstop");
    Serial.printf("[CAL] Status: home %d us, step %.1f us/slot, posisi %d (maks %d), servo %.0f us\n", feederHomeUs,
                  feederStepUs, feederPos, feederMaxPos(), feederCurrentUs);
}

static char calLine[24]; // buffer baris
static uint8_t calLen = 0;

// perintah kalibrasi
void runFeederCalCommand(const char* cmd) {
    if (feederPhase != FEED_IDLE) {
        Serial.println("[CAL] Servo masih bergerak, coba lagi.");
        return;
    }
    char c = cmd[0];
    if (c == '+') feederBeginMove(feederCurrentUs + 5);
    else if (c == '-') feederBeginMove(feederCurrentUs - 5);
    else if (c == ']') feederBeginMove(feederCurrentUs + 1);
    else if (c == '[') feederBeginMove(feederCurrentUs - 1);
    else if (c == 'g') {
        int us = atoi(cmd + 1);
        if (us < FEEDER_SERVO_MIN_US || us > FEEDER_SERVO_MAX_US) {
            Serial.printf("[CAL] Pulsa harus %d-%d us.\n", FEEDER_SERVO_MIN_US, FEEDER_SERVO_MAX_US);
        } else {
            feederBeginMove(us);
        }
    } else if (c == 'h') {
        feederHomeUs = (int)lroundf(feederCurrentUs);
        feederPos = 0;
        saveFeederState();
        Serial.printf("[CAL] HOME = %d us, posisi = 0 (maks %d). Tersimpan.\n", feederHomeUs, feederMaxPos());
    } else if (c == 'n') {
        if (feederPos + 1 > feederMaxPos()) Serial.println("[CAL] Sudah di ujung jangkauan servo.");
        else {
            feederPos++;
            feederBeginMove(feederPosToUs(feederPos));
        }
    } else if (c == 'b' || c == 'r') {
        if (feederPos <= 0) Serial.println("[CAL] Sudah di HOME.");
        else {
            feederPos--;
            feederBeginMove(feederPosToUs(feederPos));
        }
    } else if (c == 'f') {
        startFeeding("serial test");
    } else if (c == '?') {
        printFeederHelp();
    } else {
        Serial.println("[CAL] Perintah tidak dikenal. Ketik ? untuk bantuan.");
    }
    if (c == '+' || c == '-' || c == ']' || c == '[') Serial.printf("[CAL] Servo -> %.0f us\n", feederTargetUs);
}

// ===== Uji relay =====

constexpr uint32_t RELAY_TEST_ON_MAX_MS = 10000; // batas ON
constexpr uint32_t RELAY_TEST_IDLE_MS = 60000;   // batas idle
static uint32_t relayTestOnDeadline = 0;         // tenggat ON
static uint32_t relayTestExpireAt = 0;           // tenggat uji

// tulis relay
void relayTestWrite(uint8_t pin, uint8_t level, bool raw) {
    bool on = level == RELAY_LEVEL_ON;
    if (raw) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, level); // tulis mentah
    } else {
        relayDrive(pin, on);
    }
    if (pin == PIN_RELAY_HEATER) {
        heaterRelayOn = on;
        LockGuard guard;
        currentStatus.heaterOn = on;
    } else {
        lampRelayOn = on;
        LockGuard guard;
        currentStatus.lampOn = on;
    }
    const char* levelLabel =
        raw ? (level == HIGH ? "HIGH mentah" : "LOW mentah")
            : (RELAY_ACTIVE_HIGH ? (on ? "HIGH" : "LOW") : (on ? "LOW" : "DILEPAS (float)"));
    Serial.printf("[TEST] GPIO%u -> %s (relay %s menurut firmware)\n", pin, levelLabel, on ? "ON" : "OFF");
    if (!heaterRelayOn && !lampRelayOn) relayTestOnDeadline = 0;
    else if (on && !relayTestOnDeadline) relayTestOnDeadline = millis() + RELAY_TEST_ON_MAX_MS; // batas 10s
}

// hentikan uji
void relayTestStop(const char* why) {
    relayTestWrite(PIN_RELAY_HEATER, RELAY_LEVEL_OFF, false);
    relayTestWrite(PIN_RELAY_LAMP, RELAY_LEVEL_OFF, false);
    relayTestOnDeadline = 0;
    relayTestMode = false;
    configApplyPending = true; // terapkan config
    Serial.printf("[TEST] Selesai (%s). Kontrol normal aktif lagi.\n", why);
}

// cek uji
void updateRelayTest() {
    if (!relayTestMode) return;
    uint32_t now = millis();
    if (heaterRelayOn && getStatusSnapshot().temperature >= HEATER_CUTOFF_C) relayTestStop("suhu terlalu tinggi");
    else if (relayTestOnDeadline && (int32_t)(now - relayTestOnDeadline) >= 0) {
        relayTestStop("relay ON 10 detik, dimatikan otomatis");
    } else if ((int32_t)(now - relayTestExpireAt) >= 0) {
        relayTestStop("tidak ada perintah 60 detik");
    }
}

// perintah uji
void runRelayTestCommand(const char* cmd) {
    if (strcmp(cmd, "tstop") == 0) {
        if (relayTestMode) relayTestStop("perintah tstop");
        else Serial.println("[TEST] Mode uji tidak aktif.");
        return;
    }
    uint8_t pin = 0;
    uint8_t level = 0;
    bool raw = false;
    if (strncmp(cmd, "t18", 3) == 0) pin = PIN_RELAY_HEATER;
    else if (strncmp(cmd, "t19", 3) == 0) pin = PIN_RELAY_LAMP;
    const char* action = cmd + 3;
    if (!pin) action = "";
    if (strcmp(action, "on") == 0) level = RELAY_LEVEL_ON;
    else if (strcmp(action, "off") == 0) level = RELAY_LEVEL_OFF;
    else if (strcmp(action, "l") == 0) {
        level = LOW;
        raw = true;
    } else if (strcmp(action, "h") == 0) {
        level = HIGH;
        raw = true;
    } else {
        Serial.println("[TEST] Perintah: t18on t18off t19on t19off t18l t18h t19l t19h tstop");
        return;
    }
    if (!relayTestMode) {
        relayTestMode = true;
        Serial.println("[TEST] Mode uji relay aktif, kontrol otomatis dijeda.");
    }
    relayTestExpireAt = millis() + RELAY_TEST_IDLE_MS;
    relayTestWrite(pin, level, raw);
}

// baca serial
void handleFeederCalibrationSerial() {
    while (Serial.available()) {
        char ch = (char)Serial.read();
        if (ch == '\n' || ch == '\r') {
            if (calLen > 0) {
                calLine[calLen] = '\0';
                if (calLine[0] == 't') runRelayTestCommand(calLine);
                else runFeederCalCommand(calLine);
                calLen = 0;
            }
        } else if (ch != ' ' && calLen < sizeof(calLine) - 1) {
            calLine[calLen++] = ch;
        }
    }
}

// kontrol pakan
void applyFeederControl() {
    if (feedNowRequested) {
        feedNowRequested = false;
        startFeeding("Feed Now");
    }

    DashboardConfig config = getConfigSnapshot();
    if (!config.feedAuto || config.feedCount == 0) return;

    tm localTime;
    if (!getLocalTm(localTime)) return;
    int minuteOfDay = localTime.tm_hour * 60 + localTime.tm_min;
    int key = localTime.tm_yday * 1440 + minuteOfDay;
    if (key == lastFeedScheduleKey) return;

    for (size_t i = 0; i < config.feedCount; i++) {
        if (config.feedMinutes[i] == minuteOfDay) {
            lastFeedScheduleKey = key;
            startFeeding("schedule");
            return;
        }
    }
}

// ===== Waktu offline =====

static uint32_t wifiOffSinceEpoch = 0; // waktu putus

// sinkron offline
void updateWifiTime() {
    static bool wasConnected = false;
    static uint32_t lastRtcRead = 0;

    if (WiFi.status() == WL_CONNECTED) {
        wasConnected = true;
        wifiOffSinceEpoch = 0;
        return;
    }
    if (wasConnected) {
        wasConnected = false;
        wifiOffSinceEpoch = getEpochSeconds();
        Serial.printf("[WIFI] Putus, epoch %lu\n", (unsigned long)wifiOffSinceEpoch);
    }
    if (millis() - lastRtcRead >= 60000) {
        lastRtcRead = millis();
        seedSystemTimeFromRtc();
    }
}

// ===== OLED =====

// gambar layar
void updateDisplay() {
    if (!oledOk) return;

    DashboardConfig config = getConfigSnapshot();
    DeviceStatus status = getStatusSnapshot();
    tm localTime;
    bool haveTime = getLocalTm(localTime);

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    // baris jam
    display.setTextSize(1);
    display.setCursor(0, 0);
    if (haveTime) display.printf("%02d:%02d", localTime.tm_hour, localTime.tm_min);
    else display.print("--:--");
    if (wifiOffSinceEpoch) {
        time_t t = wifiOffSinceEpoch;
        tm off;
        localtime_r(&t, &off);
        display.printf(" Off sejak %02d:%02d", off.tm_hour, off.tm_min);
    } else {
        display.printf(" WiFi:%s API:%s", WiFi.status() == WL_CONNECTED ? "OK" : "--", backendOnline ? "OK" : "--");
    }

    // suhu utama
    display.setTextSize(2);
    display.setCursor(0, 12);
    if (isnan(status.temperature)) display.print("ERR");
    else display.printf("%.1fC", status.temperature);

    // target heater
    display.setTextSize(1);
    display.setCursor(78, 12);
    display.printf("Tgt %.1f", config.targetTemp);
    display.setCursor(78, 22);
    display.print(config.heaterAuto ? "AUTO" : "MANUAL");

    // status alat
    display.setCursor(0, 34);
    display.printf("Heater:%s Lamp:%s", status.heaterOn ? "ON" : "OFF", status.lampOn ? "ON" : "OFF");
    display.setCursor(0, 44);
    display.printf("Feeder:%s (%s)", status.feederActive ? "Active" : "Idle", config.feedAuto ? "AUTO" : "MANUAL");

    // baris alarm
    if (status.event[0] != '\0') {
        display.fillRect(0, 54, OLED_WIDTH, 10, SSD1306_WHITE);
        display.setTextColor(SSD1306_BLACK, SSD1306_WHITE);
        display.setCursor(2, 55);
        display.print(status.event);
    } else {
        display.setCursor(0, 55);
        display.print("Status normal");
    }
    display.display();
}

// ===== HTTP backend =====

// URL endpoint
String buildApiUrl(const char* path) {
    return String(API_BASE_URL) + "/api/hardware/" + AQUARIUM_ID + path;
}

// kirim HTTP
int sendHttpRequest(const char* path, const String& body, String& response, uint32_t timeoutMs = HTTP_DEFAULT_TIMEOUT_MS) {
    HTTPClient http;
    WiFiClientSecure secureClient; // TLS
    http.setTimeout(timeoutMs);
    if (String(API_BASE_URL).startsWith("https://")) {
        secureClient.setInsecure(); // tanpa CA
        http.begin(secureClient, buildApiUrl(path));
    } else {
        http.begin(buildApiUrl(path));
    }
    http.addHeader("x-device-key", DEVICE_KEY);
    if (body.length()) http.addHeader("Content-Type", "application/json");
    int code = body.length() ? http.POST(body) : http.GET();
    response = code > 0 ? http.getString() : HTTPClient::errorToString(code);
    http.end();
    // log IP
    if (code <= 0) {
        Serial.printf("[API] %s from %s -> %s\n", path, WiFi.localIP().toString().c_str(), buildApiUrl(path).c_str());
    }
    return code;
}

// parse jam
int parseClockTimeToMinutes(const char* text) {
    int hour, minute;
    char period[3] = {0};
    if (sscanf(text, "%d:%d %2s", &hour, &minute, period) != 3) return -1;
    if (hour < 1 || hour > 12 || minute < 0 || minute > 59) return -1;

    char letter = toupper(period[0]);
    if (letter != 'A' && letter != 'P') return -1;
    return (hour % 12 + (letter == 'P' ? 12 : 0)) * 60 + minute;
}

// hari sipil
int64_t daysFromCivil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

// parse ISO
bool parseIsoUtcToEpoch(const char* text, uint32_t& epochOut) {
    int year, month, day, hour, minute, second;
    if (sscanf(text, "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour, &minute, &second) != 6) return false;
    int64_t days = daysFromCivil(year, (unsigned)month, (unsigned)day);
    int64_t epoch = days * 86400 + hour * 3600 + minute * 60 + second;
    if (epoch < 0) return false;
    epochOut = (uint32_t)epoch;
    return true;
}

// pemicu pakan
void handleFeedTrigger(JsonVariant lastTriggeredAt, bool feedAuto) {
    String trigger;
    if (lastTriggeredAt.is<const char*>()) trigger = lastTriggeredAt.as<const char*>();
    else if (!lastTriggeredAt.isNull()) serializeJson(lastTriggeredAt, trigger);

    Preferences prefs;
    prefs.begin("aquarium", false);
    bool hadStored = prefs.isKey("feedTrig");
    if (trigger.length() == 0) {
        if (!hadStored) prefs.putString("feedTrig", ""); // inisialisasi awal
        prefs.end();
        return;
    }
    String stored = prefs.getString("feedTrig", "");
    if (trigger != stored) {
        prefs.putString("feedTrig", trigger);
        // abaikan boot
        if (hadStored && !feedAuto) {
            uint32_t triggerEpoch = 0;
            uint32_t nowEpoch = getEpochSeconds();
            bool tooOld = nowEpoch && parseIsoUtcToEpoch(trigger.c_str(), triggerEpoch) && nowEpoch > triggerEpoch &&
                          nowEpoch - triggerEpoch > FEED_NOW_MAX_AGE_S;
            if (tooOld) Serial.println("[FEEDER] Feed Now command is too old, ignored.");
            else feedNowRequested = true;
        }
    }
    prefs.end();
}

static String lastConfigVersion; // versi config

// GET config
bool fetchConfigFromBackend() {
    String path = "/config";
    if (lastConfigVersion.length()) path += "?wait=" + String(CONFIG_LONG_POLL_WAIT_S) + "&v=" + lastConfigVersion;

    String body;
    int code = sendHttpRequest(path.c_str(), "", body, CONFIG_LONG_POLL_TIMEOUT_MS);
    if (code != 200) {
        Serial.printf("[API] Read config failed (HTTP %d): %s\n", code, body.c_str());
        return false;
    }

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, body);
    if (error) {
        Serial.printf("[API] Config JSON is invalid: %s\n", error.c_str());
        return false;
    }

    lastConfigVersion = (const char*)(doc["configVersion"] | "");

    // memset memcmp
    DashboardConfig newConfig;
    memset(&newConfig, 0, sizeof(newConfig));

    JsonObject tempJson = doc["tempConfig"];
    newConfig.heaterAuto = strcmp(tempJson["mode"] | "MANUAL", "AUTOMATIC") == 0;
    newConfig.heaterManualOn = strcmp(tempJson["manualControlState"] | "OFF", "ON") == 0;
    newConfig.targetTemp = tempJson["targetTemp"] | 29.0f;
    newConfig.minTemp = tempJson["minTempThreshold"] | 28.0f;
    newConfig.maxTemp = tempJson["maxTempThreshold"] | 30.0f;

    JsonObject lightingJson = doc["lightingConfig"];
    newConfig.lampAuto = strcmp(lightingJson["mode"] | "MANUAL", "AUTOMATIC") == 0;
    newConfig.lampManualOn = strcmp(lightingJson["manualControlState"] | "OFF", "ON") == 0;
    newConfig.lampScheduleOn = lightingJson["schedule"]["isActive"] | false;
    newConfig.lampStartMin = parseClockTimeToMinutes(lightingJson["schedule"]["startTime"] | "");
    newConfig.lampEndMin = parseClockTimeToMinutes(lightingJson["schedule"]["endTime"] | "");

    JsonObject feederJson = doc["feederConfig"];
    newConfig.feedAuto = strcmp(feederJson["mode"] | "MANUAL", "AUTOMATIC") == 0;
    newConfig.feedCount = 0;
    for (JsonObject schedule : feederJson["schedules"].as<JsonArray>()) {
        if (!(schedule["isActive"] | true)) continue;
        int minutes = parseClockTimeToMinutes(schedule["time"] | "");
        if (minutes < 0 || newConfig.feedCount >= MAX_FEED_SCHEDULES) continue;
        newConfig.feedMinutes[newConfig.feedCount++] = (int16_t)minutes;
    }

    newConfig.pollFrequency = constrain((int)(doc["systemConfig"]["pollFrequency"] | 30), 1, 60);
    strlcpy(newConfig.timezone, doc["systemConfig"]["timezone"] | "Asia/Jakarta", sizeof(newConfig.timezone));

    handleFeedTrigger(feederJson["lastTriggeredAt"], newConfig.feedAuto);
    bool changed = storeConfigAndSaveToFlash(newConfig);
    applyTimezone(newConfig.timezone);

    // log config
    if (changed) {
        Serial.printf("[API] Config: heater %s/%s target %.1f C, lamp %s/%s schedule %s, feeder %s (%u schedules), poll %us\n",
                      newConfig.heaterAuto ? "AUTO" : "MANUAL", newConfig.heaterManualOn ? "ON" : "OFF",
                      newConfig.targetTemp, newConfig.lampAuto ? "AUTO" : "MANUAL",
                      newConfig.lampManualOn ? "ON" : "OFF", newConfig.lampScheduleOn ? "on" : "off",
                      newConfig.feedAuto ? "AUTO" : "MANUAL", (unsigned)newConfig.feedCount, newConfig.pollFrequency);
    }
    return true;
}

// POST telemetry
bool sendTelemetry(const DeviceStatus& deviceStatus, uint32_t measuredAt) {
    // sensor fault
    bool sensorFault = isnan(deviceStatus.temperature) && deviceStatus.event[0] != '\0';

    // suhu invalid
    if (!sensorFault && (isnan(deviceStatus.temperature) || deviceStatus.temperature < TEMP_VALID_MIN_C ||
                         deviceStatus.temperature > TEMP_VALID_MAX_C)) {
        Serial.println("[API] Telemetry skipped: no valid temperature reading.");
        return false;
    }

    JsonDocument doc;
    if (measuredAt) doc["measuredAt"] = measuredAt; // waktu valid

    // laporan restart
    bool includesBootReport = bootReportPending && (bootEpochS != 0 || millis() > BOOT_REPORT_NTP_WAIT_MS);
    if (includesBootReport) {
        doc["bootReason"] = pendingBootReason;
        if (bootEpochS) doc["bootedAt"] = bootEpochS;
    }
    if (!sensorFault) doc["currentTemp"] = deviceStatus.temperature;
    doc["heaterStatus"] = deviceStatus.heaterOn ? "ON" : "OFF";
    doc["ledStatus"] = deviceStatus.lampOn ? "ON" : "OFF";
    doc["feederStatus"] = deviceStatus.feederActive ? "Active" : "Idle";
    if (deviceStatus.event[0] != '\0') doc["event"] = deviceStatus.event;

    String body, response;
    serializeJson(doc, body);
    int code = sendHttpRequest("/telemetry", body, response, HTTP_DEFAULT_TIMEOUT_MS);
    if (code != 201) Serial.printf("[API] Send telemetry failed (HTTP %d): %s\n", code, response.c_str());
    else Serial.printf("[API] Telemetry sent: %s\n", body.c_str());
    if (code == 201 && includesBootReport) bootReportPending = false;
    // 4xx selesai
    return code > 0 && code < 500;
}

// ===== Antrean backlog =====

// antrean melingkar
static BacklogReading backlogQueue[BACKLOG_MAX_READINGS];
static size_t backlogHeadIndex = 0; // indeks tertua
static size_t backlogSize = 0;      // jumlah terisi

// cek suhu
bool isTemperatureValid(const DeviceStatus& deviceStatus) {
    return !isnan(deviceStatus.temperature) && deviceStatus.temperature >= TEMP_VALID_MIN_C &&
           deviceStatus.temperature <= TEMP_VALID_MAX_C;
}

// simpan antrean
void enqueueBacklogReading(const DeviceStatus& deviceStatus, uint32_t measuredAt) {
    if (measuredAt == 0 || !isTemperatureValid(deviceStatus)) return;

    if (backlogSize > 0) {
        const BacklogReading& last = backlogQueue[(backlogHeadIndex + backlogSize - 1) % BACKLOG_MAX_READINGS];
        bool sameStatus = last.heaterOn == deviceStatus.heaterOn && last.lampOn == deviceStatus.lampOn &&
                          last.feederActive == deviceStatus.feederActive && strcmp(last.event, deviceStatus.event) == 0;
        if (sameStatus && measuredAt - last.measuredAt < BACKLOG_MIN_INTERVAL_S) return;
    }
    if (backlogSize == BACKLOG_MAX_READINGS) {
        backlogHeadIndex = (backlogHeadIndex + 1) % BACKLOG_MAX_READINGS; // buang terlama
        backlogSize--;
    }

    BacklogReading& slot = backlogQueue[(backlogHeadIndex + backlogSize) % BACKLOG_MAX_READINGS];
    slot.measuredAt = measuredAt;
    slot.temperature = deviceStatus.temperature;
    slot.heaterOn = deviceStatus.heaterOn;
    slot.lampOn = deviceStatus.lampOn;
    slot.feederActive = deviceStatus.feederActive;
    strlcpy(slot.event, deviceStatus.event, sizeof(slot.event));
    backlogSize++;
}

// POST backlog
bool sendBacklogBatch() {
    size_t batchCount = backlogSize < BACKLOG_BATCH_SIZE ? backlogSize : BACKLOG_BATCH_SIZE;

    JsonDocument doc;
    JsonArray readings = doc["readings"].to<JsonArray>();
    for (size_t i = 0; i < batchCount; i++) {
        const BacklogReading& reading = backlogQueue[(backlogHeadIndex + i) % BACKLOG_MAX_READINGS];
        JsonObject item = readings.add<JsonObject>();
        item["measuredAt"] = reading.measuredAt;
        item["currentTemp"] = reading.temperature;
        item["heaterStatus"] = reading.heaterOn ? "ON" : "OFF";
        item["ledStatus"] = reading.lampOn ? "ON" : "OFF";
        item["feederStatus"] = reading.feederActive ? "Active" : "Idle";
        if (reading.event[0] != '\0') item["event"] = reading.event;
    }

    String body, response;
    serializeJson(doc, body);
    int code = sendHttpRequest("/telemetry/backlog", body, response, HTTP_DEFAULT_TIMEOUT_MS);
    if (code != 201 && code != 400) {
        Serial.printf("[API] Send backlog failed (HTTP %d): %s\n", code, response.c_str());
        return false;
    }

    if (code == 400) Serial.printf("[API] Backlog rejected, %u readings dropped: %s\n", (unsigned)batchCount, response.c_str());
    else Serial.printf("[API] Backlog sent: %u readings, %u left\n", (unsigned)batchCount, (unsigned)(backlogSize - batchCount));
    backlogHeadIndex = (backlogHeadIndex + batchCount) % BACKLOG_MAX_READINGS;
    backlogSize -= batchCount;
    return true;
}

// ===== Task jaringan =====

// Task config
void configLongPollTask(void*) {
    for (;;) {
        configTaskHeartbeatAt = millis();
        uint32_t startedAt = millis();
        bool fetchOk = false;
        if (WiFi.status() == WL_CONNECTED) {
            fetchOk = fetchConfigFromBackend();
            if (fetchOk) {
                // tunggu loop
                uint32_t applyStartedAt = millis();
                while (configApplyPending && millis() - applyStartedAt < CONFIG_APPLY_TIMEOUT_MS) {
                    vTaskDelay(pdMS_TO_TICKS(50));
                }
            }
        }
        // jeda retry
        if (!fetchOk || millis() - startedAt < 1000) vTaskDelay(pdMS_TO_TICKS(CONFIG_RETRY_DELAY_MS));
    }
}

// Task telemetry
void telemetryTask(void*) {
    DeviceStatus lastReportedStatus = {NAN, false, false, false, ""}; // status terakhir
    uint32_t nextTelemetryAt = 0;
    uint32_t nextRetryAt = 0;      // jeda retry
    bool backendReachable = false; // backend OK
    for (;;) {
        networkTaskHeartbeatAt = millis();
        if (bootReportPending && bootEpochS == 0) {
            uint32_t epochS = getEpochSeconds();
            if (epochS) bootEpochS = epochS - millis() / 1000; // sekali saja
        }
        bool wifiConnected = WiFi.status() == WL_CONNECTED;
        bool retryWaiting = (int32_t)(millis() - nextRetryAt) < 0;

        if (!configApplyPending && !retryWaiting) {
            DeviceStatus deviceStatus = getStatusSnapshot();
            bool statusChanged = deviceStatus.heaterOn != lastReportedStatus.heaterOn ||
                                 deviceStatus.lampOn != lastReportedStatus.lampOn ||
                                 deviceStatus.feederActive != lastReportedStatus.feederActive ||
                                 strcmp(deviceStatus.event, lastReportedStatus.event) != 0;
            bool telemetryDue = (int32_t)(millis() - nextTelemetryAt) >= 0;

            if (statusChanged || telemetryDue) {
                // cap waktu
                uint32_t measuredAt = getEpochSeconds();
                if (wifiConnected && sendTelemetry(deviceStatus, measuredAt)) {
                    lastReportedStatus = deviceStatus;
                    nextTelemetryAt = millis() + getConfigSnapshot().pollFrequency * 1000UL;
                    backendReachable = true;
                } else {
                    if (!wifiConnected) Serial.println("[WIFI] Not connected, waiting for auto-reconnect.");
                    enqueueBacklogReading(deviceStatus, measuredAt);
                    backendReachable = false;
                    nextRetryAt = millis() + TELEMETRY_RETRY_MS;
                }
                backendOnline = backendReachable;
            } else if (backendReachable && wifiConnected && backlogSize > 0) {
                // kirim batch
                if (!sendBacklogBatch()) {
                    backendReachable = false;
                    backendOnline = false;
                    nextRetryAt = millis() + TELEMETRY_RETRY_MS;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(TELEMETRY_LOOP_INTERVAL_MS));
    }
}

// ===== Watchdog restart =====

// teks restart
const char* getResetReasonText(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_POWERON: return "power on";
        case ESP_RST_SW: return "software restart";
        case ESP_RST_PANIC: return "crash (panic)";
        case ESP_RST_INT_WDT: return "interrupt watchdog";
        case ESP_RST_TASK_WDT: return "task watchdog";
        case ESP_RST_WDT: return "other watchdog";
        case ESP_RST_BROWNOUT: return "brownout (power dip)";
        default: return "other";
    }
}

// restart abnormal
const char* getAbnormalBootReason(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_INT_WDT: return "interrupt watchdog";
        case ESP_RST_TASK_WDT: return "task watchdog";
        case ESP_RST_WDT: return "other watchdog";
        case ESP_RST_PANIC: return "crash (panic)";
        case ESP_RST_BROWNOUT: return "brownout (power dip)";
        case ESP_RST_SW: return stallRestartMarker == STALL_RESTART_MARKER ? "network task stalled" : nullptr;
        default: return nullptr;
    }
}

// cek macet
void restartIfNetworkTasksStalled() {
    uint32_t now = millis();
    if (now - networkTaskHeartbeatAt <= NETWORK_TASK_STALL_TIMEOUT_MS &&
        now - configTaskHeartbeatAt <= NETWORK_TASK_STALL_TIMEOUT_MS) {
        return;
    }

    Serial.println("[WDT] Network task stalled, restarting.");
    Serial.flush();
    stallRestartMarker = STALL_RESTART_MARKER;
    relayDrive(PIN_RELAY_HEATER, false); // relay OFF
    relayDrive(PIN_RELAY_LAMP, false);
    ESP.restart();
}

// ===== setup loop =====

// pesan boot
void showBootMessage(const char* line) {
    if (!oledOk) return;
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.println("AquaSync Smart Aquarium");
    display.setCursor(0, 20);
    display.println(line);
    display.display();
}

// Inisialisasi
void setup() {
    Serial.begin(115200);
    esp_reset_reason_t resetReason = esp_reset_reason();
    pendingBootReason = getAbnormalBootReason(resetReason);
    bootReportPending = pendingBootReason != nullptr;
    stallRestartMarker = 0; // dipakai sekali
    Serial.printf("[BOOT] Last reset: %s\n", pendingBootReason ? pendingBootReason : getResetReasonText(resetReason));

    // output OFF
    initRelayPin(PIN_RELAY_HEATER);
    initRelayPin(PIN_RELAY_LAMP);
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);

    // init I2C
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(400000);
    oledOk = display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDRESS);
    Serial.printf("[OLED] %s\n", oledOk ? "SSD1306 ready" : "NOT FOUND (check SDA/SCL, address 0x3C)");
    showBootMessage("Booting...");

    rtcOk = rtc.begin(&Wire);
    Serial.printf("[RTC] %s\n", rtcOk ? "DS3231 ready" : "NOT FOUND (check SDA/SCL, address 0x68)");
    seedSystemTimeFromRtc();

    // init servo
    ESP32PWM::allocateTimer(0);
    feederServo.setPeriodHertz(50);
    loadFeederState();
    Serial.println("[CAL] Ketik ? di Serial Monitor untuk kalibrasi servo pakan.");

    tempSensor.begin();
    tempSensor.setWaitForConversion(false); // non-blocking
    Serial.printf("[TEMP] DS18B20 sensors found: %d\n", tempSensor.getDeviceCount());

    loadConfigFromFlash();
    sntp_set_time_sync_notification_cb(onNtpSynced);
    applyTimezone(getConfigSnapshot().timezone); // NTP awal

    Serial.printf("[WIFI] Connecting to \"%s\"\n", WIFI_SSID);
    showBootMessage("Connecting WiFi...");
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    // task jaringan
    networkTaskHeartbeatAt = configTaskHeartbeatAt = millis();
    xTaskCreatePinnedToCore(telemetryTask, "telemetry", 12288, nullptr, 1, nullptr, 0);
    xTaskCreatePinnedToCore(configLongPollTask, "configPoll", 12288, nullptr, 1, nullptr, 0);

    // watchdog loop
    enableLoopWDT();
    Serial.printf("[WDT] Loop watchdog %s\n", esp_task_wdt_status(nullptr) == ESP_OK ? "enabled" : "NOT ENABLED");
    Serial.println("=== SMART AQUARIUM READY (RTC + OLED + Servo) ===");
}

static uint32_t nextDisplayRefreshAt = 0; // millis berikutnya

// loop utama
void loop() {
    restartIfNetworkTasksStalled();
    syncRtcFromNtpIfNeeded();
    updateWifiTime();

    // config baru
    if (configApplyPending) {
        applyHeaterControl();
        applyLampControl();
        applyFeederControl();
        configApplyPending = false;
    } else if (feedNowRequested) {
        applyFeederControl();
    }

    updateTempSensorAndHeater();
    if ((int32_t)(millis() - nextLampScheduleCheckAt) >= 0) {
        nextLampScheduleCheckAt = millis() + LAMP_SCHEDULE_CHECK_INTERVAL_MS;
        applyLampControl();
        applyFeederControl();
    }
    updateFeeder();
    handleFeederCalibrationSerial();
    updateRelayTest();
    updateBuzzer();

    if ((int32_t)(millis() - nextDisplayRefreshAt) >= 0) {
        nextDisplayRefreshAt = millis() + OLED_REFRESH_INTERVAL_MS;
        updateDisplay();
    }
    delay(10);
}
