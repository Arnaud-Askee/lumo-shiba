# PlatformIO extra script: `pio run -t uploadmodel`
# Flashes the ESP-SR speech models (WakeNet + MultiNet7, #16) shipped with the
# Arduino-ESP32 libs to the "model" partition of partitions_lumo.csv (0x610000).
# Needed once (and after erasing the flash); normal uploads leave it alone.
import os

Import("env")

platform = env.PioPlatform()
libs = platform.get_package_dir("framework-arduinoespressif32-libs")
model = os.path.join(libs, "esp32s3", "esp_sr", "srmodels.bin")

env.AddCustomTarget(
    name="uploadmodel",
    dependencies=None,
    actions=[
        '"$PYTHONEXE" -m esptool --chip esp32s3 --port $UPLOAD_PORT --baud 921600 '
        'write-flash 0x610000 "%s"' % model
    ],
    title="Upload ESP-SR model",
    description="Flash srmodels.bin to the model partition (0x610000)",
)
