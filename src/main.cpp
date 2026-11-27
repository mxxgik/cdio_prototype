// =============================================================================
// main.cpp — the whole pipeline, start to finish
// =============================================================================
//   1. read the potentiometers + NTP date                -> sensors.cpp
//   2. compute how fast water evaporates (ETo)           -> fao_et.cpp   (eq. 21, 52)
//   3. compute the soil water balance + forecasts        -> soil_water.cpp (Ch. 8)
//   4. compose the message                               -> alert.cpp
//   5. print it on serial + push it to the phone         -> ntfy.cpp
//
// The loop re-reads the pots once per second. The report (and the push
// notification) is only regenerated when the VERDICT changes — OK -> plan
// irrigation -> irrigate now — so turning a knob updates the serial monitor
// live without buzzing the farmer's phone on every ADC twitch.
// =============================================================================

#include <Arduino.h>

#include "alert.h"
#include "config.h"
#include "fao_et.h"
#include "sensors.h"
#include "soil_water.h"
#include "ntfy.h"

namespace {

constexpr unsigned long kScanIntervalMs = 1000;  // scan the pots every second

Verdict lastPushedVerdict = Verdict::Ok;   // verdict of the last pushed report

// Steps 4 + 5: message wording and delivery (unchanged modules).
void report(const FieldReading& reading, const WaterStatus& water, float eto) {
  const String message = buildAlertMessage(reading, water, eto);

  Serial.println("============= informe del campo =============");
  Serial.println(message);
  Serial.println("========================================");

  const String title = String("Alerta de campo - ") + reading.fieldId;
  sendNtfyMessage(title, message);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("Prototipo de alerta de campo — arrancando");

  sensors::begin();   // ADC pins + NTP date (connects to Wi-Fi once)

  // Always report once at boot so the phone shows the initial state.
  const FieldReading reading = sensors::read();
  const float eto = fao::hargreavesETo(reading.dayOfYear, FIELD_LAT_DEG,
                                       reading.tminC, reading.tmaxC,
                                       reading.tmeanC);
  const WaterStatus water = evaluateWaterStatus(reading, eto);
  Serial.printf("[calc] ETo por Ra=%.2f mm/día | TAW=%.0f RAW=%.0f "
                "Dr=%.0f Ks=%.2f ETc=%.2f\n",
                eto, water.tawMm, water.rawMm, water.depletionMm, water.ks,
                water.etcAdjMmDay);
  report(reading, water, eto);
  lastPushedVerdict = verdictOf(water);
}

void loop() {
  static unsigned long lastScan = 0;
  const unsigned long now = millis();
  if (now - lastScan >= kScanIntervalMs) {
    lastScan = now;

    // --- 1-3: fresh numbers every second ------------------------------------
    const FieldReading reading = sensors::read();
    const float eto = fao::hargreavesETo(reading.dayOfYear, FIELD_LAT_DEG,
                                         reading.tminC, reading.tmaxC,
                                         reading.tmeanC);
    const WaterStatus water = evaluateWaterStatus(reading, eto);
    const Verdict current = verdictOf(water);

    if (current != lastPushedVerdict) {
      // The verdict flipped: print the full report and buzz the phone.
      Serial.printf("[calc] ETo por Ra=%.2f mm/día | TAW=%.0f RAW=%.0f "
                    "Dr=%.0f Ks=%.2f ETc=%.2f\n",
                    eto, water.tawMm, water.rawMm, water.depletionMm, water.ks,
                    water.etcAdjMmDay);
      report(reading, water, eto);
      lastPushedVerdict = current;
    } else {
      // Same verdict: keep the serial monitor fresh without spamming ntfy.
      Serial.printf("[scan] %s | T %.1f/%.1f/%.1f °C | suelo %.1f%% | "
                    "Dr %.0f mm | %s\n",
                    reading.isoDate, reading.tminC, reading.tmaxC,
                    reading.tmeanC, reading.groundHumidityPct,
                    water.depletionMm,
                    current == Verdict::Stress   ? "ESTRÉS HÍDRICO"
                    : current == Verdict::Warn   ? "riego pronto"
                                                 : "OK");
    }
  }
  delay(10);
}
