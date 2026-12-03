# Web portal host checks

Run from the S3code project root in PowerShell:

```powershell
g++ -std=c++17 -Wall -Wextra -I test/web_native/stubs -I lib/mylib/src -I .pio/libdeps/esp32-s3-devkitc-1/ArduinoJson/src test/web_native/test.cpp -o "$env:TEMP/s3-web-test.exe"
& "$env:TEMP/s3-web-test.exe"
```

Tests the actual queue and pure command/ownership/network/HTTP policies with a fake RTOS queue. Covers input validation, legacy ownership semantics, server takeover, per-actuator loss of heartbeat, stale commands, full-queue priority stops, session replacement, sequence rollover, subnet overlap and bounded HTTP preflight. Fake locks do not validate RTOS scheduling.

Browser interaction tests use installed Microsoft Edge in headless mode and mock device APIs. No requests reach physical hardware:

```powershell
npm install --prefix "$env:TEMP/s3-web-qa" playwright --no-audit --no-fund
$env:NODE_PATH="$env:TEMP/s3-web-qa/node_modules"
node test/web_native/browser.cjs
```

The browser test renders at 390 x 844, checks horizontal overflow, press/release ordering with delayed responses, actuator commands, stop, unconfigured controls, offline behavior, configuration save, and JavaScript runtime errors. Screenshot: `$env:TEMP/s3-web-mobile.png`.

Also run the existing config, ARP, actuator driver and parser tests described in their README files, and `pio run`. Physical AP/STA concurrency, DNS/DHCP, Android/iPhone portals, motor actions and watchdog behavior remain hardware acceptance tests; see WEB_PORTAL.md.
