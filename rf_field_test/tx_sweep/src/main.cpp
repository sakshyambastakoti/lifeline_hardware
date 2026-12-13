#include <Arduino.h>
#include <SPI.h>
#include <LoRa.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <Keypad.h>
#include "common_rf_configs.h"

// TX Pro hardware pins
#define LORA_CS     18
#define LORA_RST    23
#define LORA_DIO0   19
#define SPI_SCK     5
#define SPI_MISO    17
#define SPI_MOSI    27
#define TFT_CS      16
#define TFT_DC      4
#define TFT_RST     2
#define LED_GREEN   21
#define BUZZER_PIN  22

Adafruit_ST7789 tft = Adafruit_ST7789(&SPI, TFT_CS, TFT_DC, TFT_RST);

const byte ROWS = 4;
const byte COLS = 4;
char keys[ROWS][COLS] = {
    {'1', '2', '3', 'A'},
    {'4', '5', '6', 'B'},
    {'7', '8', '9', 'C'},
    {'*', '0', '#', 'D'}
};
byte rowPins[ROWS] = {32, 33, 25, 26};
byte colPins[COLS] = {14, 12, 13, 15};
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

static const char* DIST_TAGS[] = {"100m", "250m", "500m", "1000m", "1500m", "2000m", "3000m", "NLOS"};
static uint8_t distIdx = 2; // Default 500m

static void beep(int freq, int ms) {
    tone(BUZZER_PIN, freq, ms);
    delay(ms + 15);
    noTone(BUZZER_PIN);
}

static void applyLoRaParams(uint8_t sf, long bwHz, uint8_t cr) {
    LoRa.idle();
    LoRa.setSpreadingFactor(sf);
    LoRa.setSignalBandwidth(bwHz);
    LoRa.setCodingRate4(cr);
    LoRa.setPreambleLength(RF_TEST_PREAMBLE);
    LoRa.setSyncWord(RF_TEST_SYNC_WORD);
    LoRa.setTxPower(RF_TEST_TX_POWER);
    LoRa.enableCrc();
}

static void drawHomeScreen(const char* statusLine = "READY (Antenna ON!)") {
    tft.fillScreen(ST77XX_BLACK);
    tft.fillRect(0, 0, 320, 34, 0x09AA);
    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(2);
    tft.setCursor(10, 9);
    tft.print("LIFELINE RF TEST TX");

    tft.setTextSize(2);
    tft.setTextColor(ST77XX_YELLOW);
    tft.setCursor(10, 44);
    tft.printf("Dist Tag: %s", DIST_TAGS[distIdx]);

    tft.setTextColor(ST77XX_CYAN);
    tft.setTextSize(1);
    tft.setCursor(10, 72);
    tft.printf("Freq: 433MHz | TX: +%ddBm | Pkts/Cfg: %d", RF_TEST_TX_POWER, RF_TEST_PKT_COUNT);

    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(2);
    tft.setCursor(10, 94);
    tft.println("[*] Full Sweep (1-6)");
    tft.setCursor(10, 118);
    tft.println("[1-6] Single Config");
    tft.setCursor(10, 142);
    tft.println("[0] Change Dist Tag");
    tft.setCursor(10, 166);
    tft.println("[#] ACK Latency (10x)");

    tft.fillRect(0, 204, 320, 36, 0x18E3);
    tft.setTextColor(ST77XX_GREEN);
    tft.setTextSize(2);
    tft.setCursor(10, 214);
    tft.print(statusLine);
}

static bool sendPrepHandshake(uint8_t cfgId, uint16_t count, const char* modeTag) {
    applyLoRaParams(ANCHOR_SF, ANCHOR_BW_HZ, ANCHOR_CR);

    char prep[64];
    snprintf(prep, sizeof(prep), "RFPREP,%u,%u,%s,%s", cfgId, count, DIST_TAGS[distIdx], modeTag);

    for (int attempt = 1; attempt <= 3; attempt++) {
        Serial.printf("[TX] Handshake attempt %d: %s\n", attempt, prep);
        LoRa.idle();
        LoRa.beginPacket();
        LoRa.print(prep);
        LoRa.endPacket();
        LoRa.receive();

        unsigned long start = millis();
        while (millis() - start < 4000) {
            int sz = LoRa.parsePacket();
            if (sz > 0) {
                String resp = "";
                while (LoRa.available()) resp += (char)LoRa.read();
                resp.trim();
                char expected[24];
                snprintf(expected, sizeof(expected), "RFAK,%u", cfgId);
                if (resp == expected) {
                    Serial.printf("[TX] RX ready for cfg %u (RSSI=%d)\n", cfgId, LoRa.packetRssi());
                    return true;
                }
            }
            delay(10);
        }
    }
    return false;
}

static void runBurstConfig(uint8_t idx) {
    const RfTestConfig& cfg = RF_CONFIGS[idx];

    tft.fillRect(0, 198, 320, 42, ST77XX_BLACK);
    tft.setTextColor(ST77XX_YELLOW);
    tft.setTextSize(2);
    tft.setCursor(10, 206);
    tft.printf("Syncing Cfg %u...", cfg.id);

    if (!sendPrepHandshake(cfg.id, RF_TEST_PKT_COUNT, "BURST")) {
        Serial.printf("[TX] Handshake failed for cfg %u\n", cfg.id);
        beep(400, 250);
        drawHomeScreen("ERR: NO RX HANDSHAKE");
        return;
    }

    delay(150); // Give RX time to switch radio registers
    applyLoRaParams(cfg.sf, cfg.bwHz, cfg.cr);

    tft.fillScreen(ST77XX_BLACK);
    tft.fillRect(0, 0, 320, 34, 0x0320);
    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(2);
    tft.setCursor(10, 9);
    tft.printf("CFG %u/6: %s", cfg.id, cfg.name);

    tft.setCursor(10, 50);
    tft.setTextColor(ST77XX_CYAN);
    tft.printf("Dist: %s  CR: 4/%u", DIST_TAGS[distIdx], cfg.cr);

    for (uint16_t seq = 1; seq <= RF_TEST_PKT_COUNT; seq++) {
        digitalWrite(LED_GREEN, HIGH);
        char pkt[48];
        // Fixed-length style telemetry test payload (~30 bytes)
        snprintf(pkt, sizeof(pkt), "RFT,%u,%03u,TX03,A,27.71,85.32", cfg.id, seq);

        LoRa.beginPacket();
        LoRa.print(pkt);
        LoRa.endPacket();
        digitalWrite(LED_GREEN, LOW);

        if (seq == 1 || seq % 5 == 0 || seq == RF_TEST_PKT_COUNT) {
            tft.fillRect(10, 95, 300, 60, ST77XX_BLACK);
            tft.setTextColor(ST77XX_WHITE);
            tft.setTextSize(3);
            tft.setCursor(10, 100);
            tft.printf("PKT %u / %u", seq, RF_TEST_PKT_COUNT);
        }
        delay(cfg.pktGapMs);
    }

    // End marker so RX finishes immediately without waiting full timeout
    for (int i = 0; i < 3; i++) {
        char donePkt[24];
        snprintf(donePkt, sizeof(donePkt), "RFDONE,%u", cfg.id);
        LoRa.beginPacket();
        LoRa.print(donePkt);
        LoRa.endPacket();
        delay(60);
    }

    applyLoRaParams(ANCHOR_SF, ANCHOR_BW_HZ, ANCHOR_CR);
    LoRa.receive();
    beep(1800, 100);
    Serial.printf("[TX] Completed Cfg %u (%s)\n", cfg.id, cfg.name);
}

static void runAckLatencyTest() {
    const uint8_t ackCfgIdx = 5; // Cfg 6: SF12 / BW125
    const uint16_t count = 10;

    if (!sendPrepHandshake(6, count, "ACK")) {
        beep(400, 250);
        drawHomeScreen("ERR: NO RX HANDSHAKE");
        return;
    }

    delay(150);
    applyLoRaParams(ANCHOR_SF, ANCHOR_BW_HZ, ANCHOR_CR);

    tft.fillScreen(ST77XX_BLACK);
    tft.fillRect(0, 0, 320, 34, 0x4008);
    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(2);
    tft.setCursor(10, 9);
    tft.print("CLOSED-LOOP ACK TEST");

    uint16_t ackOk = 0;
    unsigned long sumRtt = 0;

    for (uint16_t seq = 1; seq <= count; seq++) {
        char pkt[32];
        snprintf(pkt, sizeof(pkt), "RFACKQ,%03u", seq);

        unsigned long t0 = millis();
        LoRa.idle();
        LoRa.beginPacket();
        LoRa.print(pkt);
        LoRa.endPacket();
        LoRa.receive();

        bool got = false;
        unsigned long rtt = 0;
        while (millis() - t0 < 5000) {
            int sz = LoRa.parsePacket();
            if (sz > 0) {
                String resp = "";
                while (LoRa.available()) resp += (char)LoRa.read();
                resp.trim();
                char expAck[24];
                snprintf(expAck, sizeof(expAck), "RFACKR,%03u", seq);
                if (resp == expAck) {
                    rtt = millis() - t0;
                    got = true;
                    ackOk++;
                    sumRtt += rtt;
                    break;
                }
            }
            delay(5);
        }

        tft.fillRect(10, 60, 300, 120, ST77XX_BLACK);
        tft.setTextSize(2);
        tft.setTextColor(got ? ST77XX_GREEN : ST77XX_RED);
        tft.setCursor(10, 65);
        tft.printf("Ping %u/%u: %s", seq, count, got ? "ACK OK" : "TIMEOUT");
        tft.setTextColor(ST77XX_WHITE);
        tft.setCursor(10, 95);
        tft.printf("RTT: %lu ms", rtt);
        tft.setCursor(10, 125);
        tft.printf("Success: %u/%u", ackOk, seq);
        delay(250);
    }

    for (int i = 0; i < 2; i++) {
        LoRa.beginPacket();
        LoRa.print("RFDONE,6");
        LoRa.endPacket();
        delay(80);
    }

    unsigned long avgRtt = ackOk > 0 ? (sumRtt / ackOk) : 0;
    Serial.printf("[TX ACK TEST] Dist=%s, Ack=%u/%u, AvgRTT=%lu ms\n",
                  DIST_TAGS[distIdx], ackOk, count, avgRtt);
    beep(2000, 150);
    char msg[32];
    snprintf(msg, sizeof(msg), "ACK %u/%u AVG %lums", ackOk, count, avgRtt);
    drawHomeScreen(msg);
}

void setup() {
    Serial.begin(115200);
    pinMode(LORA_CS, OUTPUT);
    digitalWrite(LORA_CS, HIGH);
    pinMode(TFT_CS, OUTPUT);
    digitalWrite(TFT_CS, HIGH);
    pinMode(LED_GREEN, OUTPUT);
    pinMode(BUZZER_PIN, OUTPUT);

    SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI);

    pinMode(TFT_RST, OUTPUT);
    digitalWrite(TFT_RST, LOW);
    delay(10);
    digitalWrite(TFT_RST, HIGH);
    delay(40);
    tft.init(240, 320);
    tft.setRotation(1);

    pinMode(LORA_RST, OUTPUT);
    digitalWrite(LORA_RST, LOW);
    delay(10);
    digitalWrite(LORA_RST, HIGH);
    delay(20);

    LoRa.setPins(LORA_CS, LORA_RST, LORA_DIO0);
    if (!LoRa.begin(RF_TEST_FREQ_HZ)) {
        tft.fillScreen(ST77XX_RED);
        tft.setTextColor(ST77XX_WHITE);
        tft.setTextSize(2);
        tft.setCursor(20, 100);
        tft.print("LORA INIT FAILED!");
        while (true) delay(1000);
    }

    applyLoRaParams(ANCHOR_SF, ANCHOR_BW_HZ, ANCHOR_CR);
    LoRa.receive();
    beep(1500, 80);
    drawHomeScreen();
}

void loop() {
    char key = keypad.getKey();
    if (!key && Serial.available()) {
        key = Serial.read();
    }
    if (!key) return;

    if (key == '0') {
        distIdx = (distIdx + 1) % (sizeof(DIST_TAGS) / sizeof(DIST_TAGS[0]));
        beep(1200, 40);
        drawHomeScreen();
    } else if (key >= '1' && key <= '6') {
        runBurstConfig(key - '1');
        drawHomeScreen("DONE! Ready next");
    } else if (key == '*') {
        for (uint8_t i = 0; i < RF_CONFIG_COUNT; i++) {
            runBurstConfig(i);
            delay(1800);
        }
        beep(2200, 200);
        drawHomeScreen("ALL 6 CFGS DONE!");
    } else if (key == '#') {
        runAckLatencyTest();
    }
}
