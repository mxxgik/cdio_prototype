#pragma once
// =============================================================================
// sensors.h — the "sensor" layer: three 10 k potentiometers + NTP date
// =============================================================================
// In the final product this struct would be filled by real sensors (a soil
// moisture probe + a temperature sensor). In this prototype three
// potentiometers stand in for them: turn a knob, the reading changes live,
// and the report re-runs every second. Nothing else in the program has to
// change when real sensors arrive — they would replace sensors.cpp only.
//
// The date (needed for the day of year -> solar radiation) comes from NTP
// over Wi-Fi; if the network is unavailable the compile date is used.
// =============================================================================

#include <Arduino.h>

struct FieldReading {
  char  fieldId[48];        // label from config.h, e.g. "Potrero norte"
  char  isoDate[11];        // "YYYY-MM-DD" (from NTP at boot)
  int   dayOfYear;          // 1..366 — required to compute solar radiation
  float tminC;              // daily minimum air temperature  [°C]  (pot 1)
  float tmaxC;              // daily maximum air temperature  [°C]  (pot 2)
  float tmeanC;             // daily mean air temperature     [°C]  (eq. 9)
  float groundHumidityPct;  // volumetric soil water content  [%]   (pot 3)
};

namespace sensors {

// One-time setup from setup(): configures the ADC pins and asks an NTP
// server for the current date (blocking, prints what happened).
void begin();

// Samples the three potentiometers and returns a fully filled reading.
// Call once per scan interval (every second).
FieldReading read();

}  // namespace sensors
