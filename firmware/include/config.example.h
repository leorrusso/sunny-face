#pragma once
// Example of the values the captive portal (WiFiManager) stores in the board NVS.
// The firmware does NOT include this file: SSID, password, URL, and token are NOT
// compiled into the code. Configure everything from the "Wi-Fi: conecte em Sunny-XXXX" screen.
//
// To experiment with a local config.h, copy this file to
// firmware/include/config.h (listed in .gitignore) and do NOT commit it.

#define WIFI_SSID          "<WIFI_SSID>"
#define WIFI_PASSWORD      "<WIFI_PASSWORD>"
#define SERVER_URL         "<SERVER_URL>"
#define SUNNY_FACE_TOKEN   "<SUNNY_FACE_TOKEN>"
