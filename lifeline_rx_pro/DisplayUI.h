#ifndef DISPLAY_UI_H
#define DISPLAY_UI_H

#include "Config.h"
#include <LiquidCrystal_I2C.h>

// Global Display Instance
extern LiquidCrystal_I2C lcd;

// Global State Variables (declared extern, defined in DisplayUI.cpp or .ino)
extern ScreenState currentScreen;
extern ScreenState previousScreenBeforePress;
extern unsigned long bootStartTime;
extern unsigned long noWiFiStartTime;
extern unsigned long alertReceivedTime;
extern unsigned long lastPulseTime;
extern uint8_t pulseState;
extern uint8_t bootDotState;

extern int lastDeviceId;
extern int lastAlertIndex;
extern int lastRssi;
extern float lastSnr;
extern float lastDistanceKm;
extern bool lastSentToWeb;

extern AlertRecord alertHistory[HISTORY_MAX_ITEMS];
extern int historyCount;
extern int historyScrollOffset;
extern int totalAlertsReceived;

// Functions
void initDisplay();
void printLCDLine(uint8_t row, const String& text);
void printLCDCenter(uint8_t row, const String& text);

// Boot Screen
void drawBootScreen();
bool updateBootAnimation();

// Idle Screen
void drawIdleScreen();
void updateIdleAnimation();

// Alert Screen
void drawAlertScreen(int alertIndex, int rssi, float snr = 0.0f, float distanceKm = 0.0f, bool sentToWeb = false, bool playSound = true);
void drawAlertScreen(int deviceId, int alertIndex, int rssi);
void redrawCurrentAlertScreen();
void updateAlertWebStatus(bool sentToWeb);
bool shouldReturnToIdle();

// Distance & SNR formatting helpers
float calculateDistanceKm(int rssi, double lat = 0.0, double lon = 0.0);
void formatDistance(float distKm, char* buffer, size_t maxLen);
void formatSNR(float snr, char* buffer, size_t maxLen);

// Custom Received Message Screen (Scrollable with Wi-Fi button)
extern bool hasActiveChatMessage;
extern String currentChatMessage;
extern int currentChatDeviceId;
extern int currentChatRssi;
extern int currentChatScrollOffset;
void drawCustomMessageScreen(int deviceId, const String& message, int rssi, int scrollOffset = 0, bool resetTimer = true);
void scrollCurrentMessage(bool resetTimer = true);

// WiFi Screens
void drawNoWiFiScreen();
void drawWiFiConnectingScreen(const String& ssid, int currentIdx, int totalCount);
void drawWiFiConnectedScreen(const String& ip);
void drawWiFiFailedScreen();
void drawCountdownScreen(int remainingSec);
void drawProgressCountdownScreen(unsigned long elapsedMs, unsigned long totalMs);
void drawWiFiPortalScreen();

// OTA Update Screens
void drawOTACheckingScreen();
void drawOTAFoundScreen(const String& newVer);
void drawOTAProgressScreen(int percent);
void drawOTAFailedScreen(const String& reason);
void drawOTASuccessScreen();
void drawLocalOTAScreen();

// History
void addToHistory(int deviceId, int alertIndex, int rssi);

// Helper functions
char getAlertCode(int index);
void initNTPTime();
bool getFormattedTimeStr(char* buffer, size_t maxLen);

#endif // DISPLAY_UI_H
