#ifndef W5500_H
#include <Ethernet.h>
#include <TCP.h>
#include "esp_task_wdt.h"
extern EthernetClient client;
void W5500_setup();
void W5500_loop();

#define W5500_H

#endif