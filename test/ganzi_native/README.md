# Dual Actuator Host Test

Run from the repository root with MinGW g++ and PowerShell:

```powershell
g++ -std=c++17 -Wall -Wextra -I test/ganzi_native/stubs -I lib/mylib/src test/ganzi_native/test.cpp -o "$env:TEMP/s3code-ganzi-test.exe"
& "$env:TEMP/s3code-ganzi-test.exe"
```

Exercises the actual driver with fake UARTs and clock: pin mapping, packet
routing, fragmented receive isolation, target isolation, stop/reset, range
clamping, independent feedback and disconnect detection.

The mutex stub does not test RTOS concurrency. Physical RS485 direction control,
UART0 boot output, timing and motor behavior require hardware validation.

## Command Parser Test

Uses the actual relay command parser and ArduinoJson with fake motor outputs.
Covers combined climber/actuator commands, legacy input, explicit-field
precedence, stop commands and invalid parameter isolation.

```powershell
g++ -std=c++17 -Wall -Wextra -I test/ganzi_native/stubs -I lib/mylib/src -I .pio/libdeps/esp32-s3-devkitc-1/ArduinoJson/src test/ganzi_native/commands.cpp -o "$env:TEMP/s3code-command-test.exe"
& "$env:TEMP/s3code-command-test.exe"
```
