#include <provision_address.h>
#include <device_config.h>
#include <Ethernet.h>
#include <SPI.h>
#include <utility/w5100.h>
#include <esp_system.h>
#include <serial_ports.h>

namespace {
uint8_t mac[6];
uint8_t candidate[4] = {192,168,1,200};
bool opened = false, assigned = false, sending = false;
uint8_t probes = 0, attempts = 0;
uint32_t deadline = 0, sentAt = 0;

// All raw operations run on the sole W5500 owner, with socket 0 reserved.
bool command(SockCMD cmd) {
  W5100.writeSnCR(0, cmd);
  const uint32_t start = millis();
  while (W5100.readSnCR(0)) {
    if (millis() - start > 20) return false;
  }
  return true;
}
void nextCandidate() {
  assigned = false;
  uint8_t zero[4] = {};
  W5100.setIPAddress(zero);
  candidate[3] = 200 + (candidate[3] - 200 + 1) % 20;
  probes = 0;
  deadline = millis() + 1000 + esp_random() % 1000;
  if (++attempts >= 20) {
    attempts = 0;
    deadline = millis() + 30000 + esp_random() % 5000;
    DEBUG_SERIAL.println("[Provision] address pool busy; retry later, USB available");
  }
}
bool sendARP(bool announce) {
  if (sending || W5100.readSnTX_FSR(0) < 60) return false;
  uint8_t frame[60] = {};
  memset(frame, 0xff, 6);
  memcpy(frame+6, mac, 6);
  frame[12]=8; frame[13]=6;
  frame[15]=1; frame[16]=8; frame[18]=6; frame[19]=4; frame[21]=1;
  memcpy(frame+22, mac, 6);
  if (announce) memcpy(frame+28, candidate, 4);
  memcpy(frame+38, candidate, 4);
  uint16_t wr = W5100.readSnTX_WR(0);
  W5100.write(W5100.SBASE(0)+(wr & W5100.SMASK), frame, sizeof(frame));
  W5100.writeSnTX_WR(0, wr+sizeof(frame));
  W5100.writeSnIR(0, SnIR::SEND_OK | SnIR::TIMEOUT);
  if (!command(Sock_SEND)) return false;
  sending = true;
  sentAt = millis();
  return true;
}
bool conflict() {
  // W5500 MACRAW prefixes each Ethernet frame with its total length (including prefix).
  for (int budget=0; budget<8; ++budget) {
    const uint16_t available = W5100.readSnRX_RSR(0);
    if (available < 2) break;
    const uint16_t rd = W5100.readSnRX_RD(0);
    uint8_t header[2];
    W5100.read(W5100.RBASE(0)+(rd & W5100.SMASK), header, 2);
    const uint16_t length = (header[0]<<8) | header[1];
    if (length < 2 || length > W5100.SSIZE) { opened=false; return true; }
    if (available < length) break;
    uint8_t frame[42] = {};
    if (length >= 44) W5100.read(W5100.RBASE(0)+((rd+2)&W5100.SMASK), frame, sizeof(frame));
    W5100.writeSnRX_RD(0, rd+length);
    if (!command(Sock_RECV)) { opened=false; return true; }
    if (length < 44 || frame[12]!=8 || frame[13]!=6 ||
        frame[14]!=0 || frame[15]!=1 || frame[16]!=8 || frame[17]!=0 ||
        frame[18]!=6 || frame[19]!=4 || frame[20]!=0 ||
        (frame[21]!=1 && frame[21]!=2) || memcmp(frame+22,mac,6)==0) continue;
    const uint8_t zero[4] = {};
    if (memcmp(frame+28,candidate,4)==0 ||
        (memcmp(frame+28,zero,4)==0 && memcmp(frame+38,candidate,4)==0)) return true;
  }
  return false;
}
}

bool provisionAddressLoop() {
  const bool linkUp = Ethernet.linkStatus() != LinkOFF;
  SPI.beginTransaction(SPI_ETHERNET_SETTINGS);
  if (W5100.getChip() != 55 || !linkUp) {
    if (opened) command(Sock_CLOSE);
    opened=false; assigned=false; sending=false;
    SPI.endTransaction();
    return false;
  }
  if (!opened) {
    deviceMac(mac);
    candidate[3] = 200 + ((mac[4]*256u+mac[5]) % 20);
    command(Sock_CLOSE);
    W5100.writeSnMR(0, SnMR::MACRAW);
    opened = command(Sock_OPEN) && W5100.readSnSR(0)==SnSR::MACRAW;
    assigned=false; sending=false; probes=0;
    deadline=millis()+esp_random()%1000;
    uint8_t zero[4]={}; W5100.setIPAddress(zero);
  }
  if (!opened) { SPI.endTransaction(); return false; }
  if (sending) {
    uint8_t ir=W5100.readSnIR(0);
    if (ir & SnIR::SEND_OK) sending=false;
    else if ((ir & SnIR::TIMEOUT) || millis()-sentAt > 300) {
      opened=false; assigned=false; sending=false;
      command(Sock_CLOSE);
      SPI.endTransaction(); return false;
    }
  }
  if (conflict()) nextCandidate();
  if (!opened) { SPI.endTransaction(); return false; }
  if (!assigned && !sending && static_cast<int32_t>(millis()-deadline)>=0) {
    if (probes < 3) {
      if (sendARP(false)) { ++probes; deadline=millis()+1000+esp_random()%1000; }
    } else {
      W5100.setIPAddress(candidate);
      assigned=true;
      deviceSetTemporaryIP(IPAddress(candidate));
      sendARP(true);
      DEBUG_SERIAL.print("[Provision] temporary IP=");
      DEBUG_SERIAL.println(IPAddress(candidate));
    }
  }
  const bool ready=assigned && !sending;
  SPI.endTransaction();
  return ready;
}
