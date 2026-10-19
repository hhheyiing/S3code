# USB Configuration Host Test

Run from the repository root after PlatformIO has installed ArduinoJson:


g++ -std=c++17 -Wall -Wextra -DARDUINO_USB_CDC_ON_BOOT=1 -I test/config_native/stubs -I lib/mylib/src -I .pio/libdeps/esp32-s3-devkitc-1/ArduinoJson/src test/config_native/test.cpp -o "$env:TEMP/s3code-config-test.exe"

& "$env:TEMP/s3code-config-test.exe"

Exercises the actual device_config.cpp with fake USB, NVS and MAC APIs:
first boot, paired ID/IP persistence, deferred activation, reserved addresses,
malformed addresses and ID types, write failure, overflow recovery and invalid
stored versions. Hardware USB, NVS power-loss durability and chip MAC uniqueness
must be verified on physical boards.
