#include "power.h"

#include <Arduino.h>
#include <Wire.h>

#define XPOWERS_CHIP_AXP2101
#include "XPowersLib.h"

#include "pin_config.h"

namespace {
XPowersPMU pmu;
}

Power power_mgr;

bool Power::begin() {
  if (!pmu.begin(Wire, AXP2101_SLAVE_ADDRESS, IIC_SDA, IIC_SCL)) {
    Serial.println("[power] AXP2101 niet gevonden");
    return false;
  }
  // ADC's aan zodat we batterij-voltage + percentage kunnen uitlezen.
  pmu.enableBattDetection();
  pmu.enableBattVoltageMeasure();
  pmu.enableVbusVoltageMeasure();
  pmu.enableSystemVoltageMeasure();
  pmu.enableTemperatureMeasure();
  // Zacht laden: 200 mA en tot 4,1 V. Minder warmte in de gesloten behuizing
  // (de accu zit tegen de print) en een langere levensduur van de accu.
  pmu.setChargerConstantCurr(XPOWERS_AXP2101_CHG_CUR_200MA);
  pmu.setChargeTargetVoltage(XPOWERS_AXP2101_CHG_VOL_4V1);
  // Laden kan door de thermische bescherming uitgezet zijn (blijft zo in de
  // AXP, ook na een diepe slaap): bij het opstarten weer aan.
  pmu.enableCellbatteryCharge();
  // PWR-knop (#22): kort en lang drukken als interrupt-status (we pollen).
  // Lang = 1,5 s (herstarten); de AXP schakelt pas na 6 s hardwarematig
  // uit: die noodstop blijft dus werken.
  pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
  pmu.clearIrqStatus();
  pmu.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ);
  pmu.setIrqLevel(XPOWERS_AXP2101_IRQ_TIME_1S5);
  pmu.setPowerKeyPressOffTime(XPOWERS_POWEROFF_6S);

  _ready = true;
  Serial.println("[power] OK");
  return true;
}

float Power::temperature() {
  if (!_ready) return NAN;
  const float t = pmu.getTemperature();
  // De eerste meting na het inschakelen is onzin (~385 C).
  return (t < -40.0f || t > 150.0f) ? NAN : t;
}

void Power::setCharging(bool on) {
  if (!_ready) return;
  if (on) pmu.enableCellbatteryCharge();
  else    pmu.disableCellbatteryCharge();
}

void Power::printDiag() {
  // (De interne sensor van de ESP32-S3 gaf hier steeds 109,2 C: niet bruikbaar.)
  if (!_ready) {
    Serial.println("[temp] AXP2101 niet beschikbaar");
    return;
  }
  static const char* const ST[] = {"tri", "pre", "CC", "CV", "klaar", "stop"};
  const uint8_t st = (uint8_t)pmu.getChargerStatus();
  // ICC-register -> mA (AXP2101 datasheet): 0..8 = stappen van 25 mA,
  // daarboven stappen van 100 mA vanaf 300.
  const uint8_t icc = pmu.getChargerConstantCurr();
  const int ma = icc <= 8 ? icc * 25 : 300 + (icc - 9) * 100;
  Serial.printf("[temp] AXP2101 %.1f C | laden %s (%s) max %d mA | "
                "accu %u mV %d%% | usb %u mV | sys %u mV\n",
                pmu.getTemperature(), pmu.isCharging() ? "ja" : "nee",
                st < 6 ? ST[st] : "?", ma, (unsigned)pmu.getBattVoltage(),
                pmu.getBatteryPercent(), (unsigned)pmu.getVbusVoltage(),
                (unsigned)pmu.getSystemVoltage());
}

PowerKey Power::takeKey() {
  if (!_ready) return PowerKey::NONE;
  pmu.getIrqStatus();
  const bool lng = pmu.isPekeyLongPressIrq();
  const bool sht = pmu.isPekeyShortPressIrq();
  if (!lng && !sht) return PowerKey::NONE;
  pmu.clearIrqStatus();
  return lng ? PowerKey::LONG : PowerKey::SHORT;
}

PowerStatus Power::read() {
  PowerStatus s{};
  if (!_ready) return s;
  s.percent      = pmu.getBatteryPercent();
  s.voltage_mv   = pmu.getBattVoltage();
  s.is_charging  = pmu.isCharging();
  s.vbus_present = pmu.isVbusIn();
  s.valid        = true;
  return s;
}
