#include "imu.h"

#include <Arduino.h>
#include <Wire.h>
#include <math.h>

#include "SensorQMI8658.hpp"
#include "pin_config.h"

namespace {

SensorQMI8658 qmi;

constexpr uint32_t SAMPLE_INTERVAL_MS = 20;     // 50 Hz
constexpr uint32_t EVENT_COOLDOWN_MS  = 1500;   // min tijd tussen opeenvolgende events
// Toupie (#48): zo ver draaien, met korte pauzes om de hand te verplaatsen.
constexpr float    SPIN_MIN_DPS       = 50.0f;
constexpr float    SPIN_FULL_DEG      = 330.0f;
constexpr uint32_t SPIN_PAUSE_MS      = 700;
constexpr float    EMA_ALPHA          = 0.03f;  // langzame baseline; pieken mogen er uitsteken

}  // namespace

bool Imu::begin() {
  if (!qmi.begin(Wire, QMI8658_L_SLAVE_ADDRESS, IIC_SDA, IIC_SCL) &&
      !qmi.begin(Wire, QMI8658_H_SLAVE_ADDRESS, IIC_SDA, IIC_SCL)) {
    Serial.println("[imu] QMI8658 niet gevonden");
    return false;
  }

  qmi.configAccelerometer(
      SensorQMI8658::ACC_RANGE_4G,
      SensorQMI8658::ACC_ODR_250Hz,
      SensorQMI8658::LPF_MODE_0);
  qmi.enableAccelerometer();

  _gyro = qmi.configGyroscope(SensorQMI8658::GYR_RANGE_1024DPS,
                              SensorQMI8658::GYR_ODR_224_2Hz,
                              SensorQMI8658::LPF_MODE_0) &&
          qmi.enableGyroscope();

  _ready = true;
  Serial.println("QMI8658 OK");
  return true;
}

void Imu::tick(uint32_t now_ms) {
  if (!_ready || now_ms - _last_sample_ms < SAMPLE_INTERVAL_MS) return;
  const uint32_t dt_ms = now_ms - _last_sample_ms;
  _last_sample_ms = now_ms;

  if (!qmi.getDataReady()) return;

  IMUdata acc;
  if (!qmi.getAccelerometer(acc.x, acc.y, acc.z)) return;

  const float mag = sqrtf(acc.x * acc.x + acc.y * acc.y + acc.z * acc.z);

  _last_sample = {acc.x, acc.y, acc.z, mag, now_ms};

  // Seed de running average bij de allereerste sample zodat we niet
  // direct na boot een false-positive triggeren.
  if (!_has_baseline) {
    _magnitude_ema = mag;
    _has_baseline = true;
    return;
  }

  // Draaien om de as van de zwaartekracht, hoe hij ook ligt of staat.
  IMUdata gyr;
  if (_gyro && mag > 0.5f && dt_ms < 200 && qmi.getGyroscope(gyr.x, gyr.y, gyr.z)) {
    const float dps = (gyr.x * acc.x + gyr.y * acc.y + gyr.z * acc.z) / mag;
    if (fabsf(dps) >= SPIN_MIN_DPS) {
      if (_spin_deg * dps < 0) _spin_deg = 0;   // andere kant op: opnieuw
      _spin_deg += dps * dt_ms / 1000.0f;
      _spin_ms = now_ms;
    } else if (now_ms - _spin_ms > SPIN_PAUSE_MS) {
      _spin_deg = 0;
    }
    if (fabsf(_spin_deg) >= SPIN_FULL_DEG) {
      _spin_deg      = 0;
      _pending_event = MotionEvent::SPUN;
      _last_event_ms = now_ms;   // het schudden hoort erbij
    }
  }
  const bool spinning = fabsf(_spin_deg) > 90.0f;

  const float delta = fabsf(mag - _magnitude_ema);

  // Event-detectie voordat we het EMA updaten; anders "eet" de EMA het piekje op.
  if (!spinning && now_ms - _last_event_ms >= EVENT_COOLDOWN_MS && delta >= _pickup_threshold_g) {
    _pending_event = MotionEvent::PICKED_UP;
    _last_event_ms = now_ms;
  }

  _magnitude_ema += EMA_ALPHA * (mag - _magnitude_ema);
}
