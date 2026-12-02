// Network check on serial, for networks where the clock connects but time or uploads
// fail: after WiFi connects, each NTP server is looked up and asked, and an HTTP
// connection is opened to NET_DIAG_HOST, printing how far each step gets.
#pragma once

void netdiagBegin();
void netdiagLoop();  // call often: runs the check after connecting, and again while NTP is silent
