# USB Configuration Host Test

Run from the repository root after PlatformIO has installed ArduinoJson:


g++ -std=c++17 -Wall -Wextra -DARDUINO_USB_CDC_ON_BOOT=1 -I test/config_native/stubs -I lib/mylib/src -I .pio/libdeps/esp32-s3-devkitc-1/ArduinoJson/src test/config_native/test.cpp -o "$env:TEMP/s3code-config-test.exe"

& "$env:TEMP/s3code-config-test.exe"

Exercises the actual device_config.cpp with fake USB, NVS and MAC APIs:
first boot, paired ID/IP persistence, deferred activation, reserved addresses,
malformed addresses and ID types, write failure, overflow recovery and invalid
stored versions. Hardware USB, NVS power-loss durability and chip MAC uniqueness
must be verified on physical boards.

## ARP provisioning state machine

```powershell
g++ -std=c++17 -Wall -Wextra -I test/config_native/stubs -I lib/mylib/src test/config_native/address.cpp -o "$env:TEMP/s3-address-test.exe"
& "$env:TEMP/s3-address-test.exe"
```

Tests actual provisioning logic against fake W5500 registers: ARP probe bytes,
three-probe timing, conflict reselection, assignment, post-assignment conflict,
link loss and TX timeout. Does not verify physical SPI, W5500 packet filtering,
multiple simultaneous boards, switch traffic or watchdog reset behavior.

The config test also covers v1/v2 to v3 migration, separate Wi-Fi settings, password preservation/redaction, failed Wi-Fi writes, and explicit delayed restart.
