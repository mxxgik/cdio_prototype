// =============================================================================
// sensors.cpp — three 10 k potentiometers stand in for the real sensors
// =============================================================================
// HARDWARE (one-time wiring, see README section 7):
//
//   Each potentiometer is used as a voltage divider:
//     outer leg 1 -> 3.3 V, outer leg 2 -> GND, middle leg (wiper) -> GPIO
//
//   pot 1 on GPIO34  -> daily minimum temperature   0 .. POT_TMIN_MAX_C  °C
//   pot 2 on GPIO35  -> daily maximum temperature   0 .. POT_TMAX_MAX_C  °C
//   pot 3 on GPIO32  -> volumetric soil humidity    0 .. 100 %
//
//   All three pins are ADC1 channels on purpose: on the classic ESP32 the
//   Wi-Fi radio owns ADC2, so ADC2 pins cannot be read while Wi-Fi is up.
//   (GPIO 34/35 are input-only pins, which is fine — a pot only drives them.)
//
// WHY NOT PENMAN-MONTEITH'S OTHER INPUTS: the knobs emulate exactly the
// quantities FAO eq. 52 needs (tmin/tmax) plus the soil moisture reading the
// Chapter 8 equations consume. Everything else (Kc, p, soil, root depth) is a
// property of the field, not of the day, and lives in config.h.
//
// THE DATE comes from NTP over Wi-Fi (the ESP32 is online anyway for ntfy),
// so the day-of-year feeding Ra (eq. 21) is always real. If Wi-Fi/NTP is
// unavailable, the compile date is used as a fallback so the math still runs.
// =============================================================================

#include "sensors.h"

#include <Arduino.h>
#include <time.h>

#include "config.h"
#include "ntfy.h"   // for connectWiFi() — reused so Wi-Fi logic has one home

namespace {

// ------------------------------- ADC helpers --------------------------------
constexpr int kAdcMax = 4095;      // 12-bit conversion result range
constexpr int kSamplesPerScan = 16;  // averaged per reading to calm ADC noise

// Averages kSamplesPerScan conversions of one pin -> 0.0 .. 1.0
float readNormalized(int pin) {
  uint32_t sum = 0;
  for (int i = 0; i < kSamplesPerScan; ++i) sum += analogRead(pin);
  return static_cast<float>(sum) / (kSamplesPerScan * kAdcMax);
}

// ------------------------------- date state ---------------------------------
// Filled once by begin(); copied into every FieldReading by read().
char gIsoDate[11] = "1970-01-01";  // overwritten in begin(); never left as-is
int  gDayOfYear   = 1;

int dayOfYearFrom(int year, int month, int day) {
  static const int kCumulativeDays[] = {
      0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
  const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
  int doy = kCumulativeDays[month - 1] + day;
  if (leap && month > 2) ++doy;
  return doy;
}

void setDate(int year, int month, int day) {
  snprintf(gIsoDate, sizeof(gIsoDate), "%04d-%02d-%02d", year, month, day);
  gDayOfYear = dayOfYearFrom(year, month, day);
}

// Fallback when NTP is unreachable: the compiler's stamp, e.g. "Nov 26 2026"
// (the day field is space-padded: "Nov  6 2026" — sscanf %d handles that).
void setDateFromCompileTime() {
  char monthName[4] = {};
  int day = 1, year = 2000;
  if (sscanf(__DATE__, "%3s %d %d", monthName, &day, &year) != 3) return;

  static const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                  "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  int month = 1;
  for (int i = 0; i < 12; ++i) {
    if (strcmp(monthName, kMonths[i]) == 0) { month = i + 1; break; }
  }
  setDate(year, month, day);
}

// ------------------------------- NTP ----------------------------------------
void syncDateFromNtp() {
  // Blocking, but only at boot: connects (prints progress), asks the time
  // servers, waits up to 10 s for an answer.
  if (!connectWiFi(15000)) {
    Serial.println("[sensors] sin Wi-Fi: se usa la fecha de compilación.");
    setDateFromCompileTime();
    return;
  }

  // Sync UTC first (the (gmtOffset, daylightOffset, servers...) overload is
  // the only configTime() this core provides), then apply the POSIX TZ string
  // from config.h so getLocalTime() reports the field's local date.
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  setenv("TZ", TZ_INFO, 1);
  tzset();

  struct tm timeinfo {};
  if (!getLocalTime(&timeinfo, 10000)) {
    Serial.println("[sensors] NTP sin respuesta: se usa la fecha de compilación.");
    setDateFromCompileTime();
    return;
  }

  setDate(timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday);
  Serial.printf("[sensors] fecha NTP: %s (día del año %d)\n",
                gIsoDate, gDayOfYear);
}

}  // namespace

namespace sensors {

void begin() {
  // Full 0..3.3 V span on the ADC pins. The ESP32 ADC is slightly non-linear
  // near the supply rails, so avoid parking a knob at the exact end stops.
  analogSetAttenuation(ADC_11db);
  analogReadResolution(12);

  syncDateFromNtp();
}

FieldReading read() {
  FieldReading r{};

  snprintf(r.fieldId, sizeof(r.fieldId), "%s", FIELD_NAME);
  snprintf(r.isoDate, sizeof(r.isoDate), "%s", gIsoDate);
  r.dayOfYear = gDayOfYear;

  // --- knob 1 + knob 2: temperatures ---------------------------------------
  r.tminC = readNormalized(POT_TMIN_PIN) * POT_TMIN_MAX_C;
  r.tmaxC = readNormalized(POT_TMAX_PIN) * POT_TMAX_MAX_C;

  // The pots are independent, so the user CAN wire/turn them "backwards"
  // (tmax below tmin). FAO eq. 52 takes sqrt(tmax - tmin), which would be
  // NaN for tmax < tmin — clamp instead of letting the math explode.
  if (r.tmaxC < r.tminC) r.tmaxC = r.tminC;

  // --- derived: daily mean, FAO eq. 9 ---------------------------------------
  r.tmeanC = 0.5f * (r.tmaxC + r.tminC);

  // --- knob 3: volumetric soil water content --------------------------------
  r.groundHumidityPct = readNormalized(POT_HUMIDITY_PIN) * 100.0f;

  return r;
}

}  // namespace sensors
