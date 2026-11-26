#include "BuzzerLED.h"
#include "DisplayUI.h"
#include <WiFi.h>

extern bool wifiConnected;
extern bool portalActive;
extern ScreenState currentScreen;

static unsigned long rxBlinkStartTime = 0;
static bool rxBlinkActive = false;
static unsigned long lastWiFiBlinkTime = 0;
static bool wifiBlinkState = false;

// Forward-declared web buzzer state so RX alert cadence restores continuous buzzer if active
static bool buzzerActive = false;
static bool buzzerTimed = false;
static unsigned long buzzerOffTime = 0;
static uint16_t currentBuzzerFreq = 2000;

// Universal Beep Driver: Compatible with both Active and Passive Buzzers
static void executeBeep(uint16_t freq, uint16_t durationMs) {
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
    digitalWrite(BUZZER_PIN, HIGH);
    delay(durationMs);
    digitalWrite(BUZZER_PIN, LOW);
#else
    tone(BUZZER_PIN, freq);
    delay(durationMs);
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
#endif
}

void initBuzzerLED() {
    pinMode(BUZZER_PIN, OUTPUT);
    pinMode(LED_WIFI, OUTPUT);
    pinMode(LED_DATA, OUTPUT);
    
    digitalWrite(BUZZER_PIN, LOW);
    digitalWrite(LED_WIFI, LOW);
    digitalWrite(LED_DATA, LOW);
}

void playBootTone() {
    executeBeep(1500, 80);
}

void playWiFiSuccessTone() {
    executeBeep(1000, 80);
    delay(80);
    executeBeep(1500, 80);
}

void playWiFiFailTone() {
    executeBeep(1500, 80);
    delay(80);
    executeBeep(1000, 80);
}

void playCountdownTickTone() {
    executeBeep(2000, 50);
}

void playPortalOpenTone() {
    executeBeep(1800, 150);
}

void playSkipConfirmTone() {
    executeBeep(1500, 50);
}

void playReturnIdleTone() {
    executeBeep(1200, 80);
}

void playAlertTone(int priority) {
    // Loud, high-visibility 2500 Hz triple alarm beep sequence for all incoming emergency packets
    executeBeep(2500, 120);
    delay(100);
    executeBeep(2500, 120);
    delay(100);
    executeBeep(2500, 140);
}

void playRxBeep() {
    triggerRxBlink();
}

void triggerRxBlink() {
    uint8_t dataOnState = LED_DATA_ACTIVE_HIGH ? HIGH : LOW;
    digitalWrite(LED_DATA, dataOnState);
    rxBlinkStartTime = millis();
    rxBlinkActive = true;
    
    // Immediately sound first chime of tactical alert sequence synchronously with LED glow
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
    digitalWrite(BUZZER_PIN, HIGH);
#else
    tone(BUZZER_PIN, 2200);
#endif
}

void updateLEDs() {
    unsigned long now = millis();

    // Strictly sync wifiConnected variable with actual hardware WiFi status
    bool isConnected = (WiFi.status() == WL_CONNECTED);
    wifiConnected = isConnected;

    uint8_t wifiOnState  = LED_WIFI_ACTIVE_HIGH ? HIGH : LOW;
    uint8_t wifiOffState = LED_WIFI_ACTIVE_HIGH ? LOW  : HIGH;
    uint8_t dataOnState  = LED_DATA_ACTIVE_HIGH ? HIGH : LOW;
    uint8_t dataOffState = LED_DATA_ACTIVE_HIGH ? LOW  : HIGH;

    // 1. WiFi LED status update
    if (portalActive || currentScreen == SCREEN_PORTAL) {
        // Fast blink (100 ms interval)
        if (now - lastWiFiBlinkTime >= 100) {
            lastWiFiBlinkTime = now;
            wifiBlinkState = !wifiBlinkState;
            digitalWrite(LED_WIFI, wifiBlinkState ? wifiOnState : wifiOffState);
        }
    } else if (currentScreen == SCREEN_COUNTDOWN) {
        // Slow blink (500 ms interval)
        if (now - lastWiFiBlinkTime >= 500) {
            lastWiFiBlinkTime = now;
            wifiBlinkState = !wifiBlinkState;
            digitalWrite(LED_WIFI, wifiBlinkState ? wifiOnState : wifiOffState);
        }
    } else if (isConnected) {
        digitalWrite(LED_WIFI, wifiOnState);
    } else {
        digitalWrite(LED_WIFI, wifiOffState);
    }

    // 2. Data RX LED & Professional Tactical Alert Cadence (overflow-safe millis check)
    if (rxBlinkActive) {
        unsigned long elapsed = now - rxBlinkStartTime;
        if (elapsed < RX_BLINK_DURATION_MS) {
            digitalWrite(LED_DATA, dataOnState);
            
            // Professional 3-tone ascending tactical dispatch cadence (600 ms repeating cycle)
            uint32_t cyclePos = elapsed % 600;
            
            if (cyclePos < 90) {
                // Tone 1: 2200 Hz
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
                digitalWrite(BUZZER_PIN, HIGH);
#else
                tone(BUZZER_PIN, 2200);
#endif
            } else if (cyclePos < 130) {
                // Inter-tone gap (40 ms)
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
                digitalWrite(BUZZER_PIN, LOW);
#else
                noTone(BUZZER_PIN);
                digitalWrite(BUZZER_PIN, LOW);
#endif
            } else if (cyclePos < 220) {
                // Tone 2: 2500 Hz
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
                digitalWrite(BUZZER_PIN, HIGH);
#else
                tone(BUZZER_PIN, 2500);
#endif
            } else if (cyclePos < 260) {
                // Inter-tone gap (40 ms)
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
                digitalWrite(BUZZER_PIN, LOW);
#else
                noTone(BUZZER_PIN);
                digitalWrite(BUZZER_PIN, LOW);
#endif
            } else if (cyclePos < 380) {
                // Tone 3: 2800 Hz (emphasis chime)
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
                digitalWrite(BUZZER_PIN, HIGH);
#else
                tone(BUZZER_PIN, 2800);
#endif
            } else {
                // Cadence rest pause (380 ms to 600 ms = 220 ms clean pause)
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
                digitalWrite(BUZZER_PIN, LOW);
#else
                noTone(BUZZER_PIN);
                digitalWrite(BUZZER_PIN, LOW);
#endif
            }
        } else {
            digitalWrite(LED_DATA, dataOffState);
            rxBlinkActive = false;
            rxBlinkStartTime = 0;
            if (buzzerActive) {
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
                digitalWrite(BUZZER_PIN, HIGH);
#else
                tone(BUZZER_PIN, currentBuzzerFreq);
#endif
            } else {
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
                digitalWrite(BUZZER_PIN, LOW);
#else
                noTone(BUZZER_PIN);
                digitalWrite(BUZZER_PIN, LOW);
#endif
            }
        }
    } else {
        digitalWrite(LED_DATA, dataOffState);
    }
}

void setBuzzerState(bool active, uint16_t freq) {
    if (active) {
        if (freq < 100) freq = 2000;
        buzzerActive = true;
        buzzerTimed = false;
        currentBuzzerFreq = freq;
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
        digitalWrite(BUZZER_PIN, HIGH);
#else
        tone(BUZZER_PIN, freq);
#endif
        Serial.printf("[RX BUZZER] State -> ON (Freq: %d Hz)\n", freq);
    } else {
        buzzerActive = false;
        buzzerTimed = false;
#if defined(BUZZER_IS_PASSIVE) && !BUZZER_IS_PASSIVE
        digitalWrite(BUZZER_PIN, LOW);
#else
        noTone(BUZZER_PIN);
        digitalWrite(BUZZER_PIN, LOW);
#endif
        Serial.println(F("[RX BUZZER] State -> OFF"));
    }
}

void triggerBuzzer(uint16_t freq, uint32_t durationMs) {
    if (durationMs == 0) {
        stopBuzzer();
        return;
    }
    setBuzzerState(true, freq);
    buzzerTimed = true;
    buzzerOffTime = millis() + durationMs;
    Serial.printf("[RX BUZZER] Triggered -> %d Hz for %u ms\n", freq, (unsigned int)durationMs);
}

void stopBuzzer() {
    setBuzzerState(false, currentBuzzerFreq);
}

bool isBuzzerActive() {
    return buzzerActive;
}

uint16_t getCurrentBuzzerFreq() {
    return currentBuzzerFreq;
}

void updateBuzzer() {
    if (buzzerActive && buzzerTimed) {
        if ((long)(millis() - buzzerOffTime) >= 0) {
            stopBuzzer();
        }
    }
}

void playSirenTone() {
    for (int cycle = 0; cycle < 3; cycle++) {
        for (int f = 1600; f <= 3200; f += 200) {
            executeBeep(f, 25);
        }
        for (int f = 3200; f >= 1600; f -= 200) {
            executeBeep(f, 25);
        }
    }
    stopBuzzer();
}

void playSosTone() {
    const uint16_t freq = 2400;
    for (int i = 0; i < 3; i++) { executeBeep(freq, 100); delay(80); }
    delay(150);
    for (int i = 0; i < 3; i++) { executeBeep(freq, 280); delay(80); }
    delay(150);
    for (int i = 0; i < 3; i++) { executeBeep(freq, 100); delay(80); }
    stopBuzzer();
}

void playSuccessTone() {
    executeBeep(2200, 80);
    delay(40);
    executeBeep(2700, 100);
}

void playErrorTone() {
    executeBeep(1200, 100);
    delay(40);
    executeBeep(800, 150);
}

