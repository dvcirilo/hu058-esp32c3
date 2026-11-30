// WiFi, and the setup access point with its captive portal and settings page.
// The page is only served on the AP; nothing listens on the network the clock joins.
#pragma once
#include <Arduino.h>

void netBegin();          // connect, or open the setup AP if no network is configured
void netLoop();           // call often
void netStartPortal();
void netStopPortal();
bool netPortalActive();
bool netConnected();
