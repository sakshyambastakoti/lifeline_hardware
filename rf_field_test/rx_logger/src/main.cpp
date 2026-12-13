#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <LoRa.h>
#include <LiquidCrystal_I2C.h>
#include "common_rf_configs.h"

// RX Pro hardware pins
#define LORA_CS     18
#define LORA_RST    23
#define LORA_DIO0   19
#define SPI_SCK     5
#define SPI_MISO    17
#define SPI_MOSI    27
#define LCD_SDA     4
#define LCD_SCL     16
#define LCD_ADDR    0x27
#define LED_WIFI    21
#define LED_DATA    13
#define BUZZER_PIN  12

LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);

static void applyLoRaParams(uint8_t sf, long bwHz, uint8_t cr) {
    LoRa.idle();
    LoRa.setSpreadingFactor(sf);
    LoRa.setSignalBandwidth(bwHz);
    LoRa.setCodingRate4(cr);
    LoRa.setPreambleLength(RF_TEST_PREAMBLE);
    LoRa.setSyncWord(RF_TEST_SYNC_WORD);
    LoRa.setTxPower(RF_TEST_TX_POWER);
    LoRa.enableCrc();
    LoRa.receive();
}

static void showLCD(const char* l0, const char* l1) {
    char b0[17], b1[17];
    snprintf(b0, sizeof(b0), "%-16.16s", l0);
    snprintf(b1, sizeof(b1), "%-16.16s", l1);
    lcd.setCursor(0, 0);
    lcd.print(b0);
    lcd.setCursor(0, 1);
    lcd.print(b1);
}

static void runBurstSession(uint8_t cfgId, uint16_t expectedPkts, const String& distTag) {
    const RfTestConfig& cfg = RF_CONFIGS[cfgId - 1];
    applyLoRaParams(cfg.sf, cfg.bwHz, cfg.cr);

    uint16_t rxCount = 0;
    double sumRssi = 0, sumSnr = 0, sumAbsFei = 0, sumFei = 0;
    int minRssi = 999, maxRssi = -999;
    float minSnr = 999.0f, maxSnr = -999.0f;
    unsigned long startMs = millis();

    char l0[17], l1[17];
    snprintf(l0, sizeof(l0), "C%u SF%u BW%s", cfg.id, cfg.sf, cfg.bwLabel);
    snprintf(l1, sizeof(l1), "%s Rx:0/%u", distTag.c_str(), expectedPkts);
    showLCD(l0, l1);

    while (millis() - startMs < cfg.rxTimeoutMs) {
        int sz = LoRa.parsePacket();
        if (sz > 0) {
            String pkt = "";
            while (LoRa.available()) pkt += (char)LoRa.read();
            pkt.trim();
            int rssi = LoRa.packetRssi();
            float snr = LoRa.packetSnr();
            long feiHz = LoRa.packetFrequencyError();

            if (pkt.startsWith("RFDONE,")) {
                break;
            }
            if (pkt.startsWith("RFT,")) {
                // Parse RFT,<cfgId>,<seq>,...
                int c1 = pkt.indexOf(',');
                int c2 = pkt.indexOf(',', c1 + 1);
                int c3 = pkt.indexOf(',', c2 + 1);
                int seq = (c2 > 0 && c3 > c2) ? pkt.substring(c2 + 1, c3).toInt() : 0;

                rxCount++;
                sumRssi += rssi;
                sumSnr += snr;
                sumFei += (double)feiHz;
                sumAbsFei += fabs((double)feiHz);
                if (rssi < minRssi) minRssi = rssi;
                if (rssi > maxRssi) maxRssi = rssi;
                if (snr < minSnr) minSnr = snr;
                if (snr > maxSnr) maxSnr = snr;

                digitalWrite(LED_DATA, HIGH);
                Serial.printf("PKT,%lu,%s,%u,%u,%s,4/%u,%d,%d,%.2f,%ld\n",
                              millis(), distTag.c_str(), cfg.id, cfg.sf, cfg.bwLabel,
                              cfg.cr, seq, rssi, snr, feiHz);

                snprintf(l1, sizeof(l1), "Rx:%u/%u %ddB", rxCount, expectedPkts, rssi);
                showLCD(l0, l1);
                digitalWrite(LED_DATA, LOW);
            }
        }
        delay(2);
    }

    float lossPct = 100.0f * (1.0f - ((float)rxCount / (float)expectedPkts));
    if (lossPct < 0.0f) lossPct = 0.0f;
    double meanRssi = rxCount > 0 ? (sumRssi / rxCount) : 0.0;
    double meanSnr = rxCount > 0 ? (sumSnr / rxCount) : 0.0;
    double meanFei = rxCount > 0 ? (sumFei / rxCount) : 0.0;
    double meanAbsFei = rxCount > 0 ? (sumAbsFei / rxCount) : 0.0;

    Serial.printf("SUMMARY,%s,%u,SF%u,%s,4/%u,%u,%u,%.2f,%.2f,%d,%d,%.2f,%.2f,%.2f,%.1f,%.1f\n",
                  distTag.c_str(), cfg.id, cfg.sf, cfg.bwLabel, cfg.cr,
                  expectedPkts, rxCount, lossPct,
                  meanRssi, (rxCount > 0 ? minRssi : 0), (rxCount > 0 ? maxRssi : 0),
                  meanSnr, (rxCount > 0 ? minSnr : 0.0f), (rxCount > 0 ? maxSnr : 0.0f),
                  meanFei, meanAbsFei);

    applyLoRaParams(ANCHOR_SF, ANCHOR_BW_HZ, ANCHOR_CR);
    snprintf(l1, sizeof(l1), "Done Loss:%.0f%%", lossPct);
    showLCD("RF TEST ANCHOR", l1);
}

static void runAckSession(uint16_t expectedPkts, const String& distTag) {
    applyLoRaParams(ANCHOR_SF, ANCHOR_BW_HZ, ANCHOR_CR);
    showLCD("ACK LATENCY", distTag.c_str());
    unsigned long startMs = millis();
    uint16_t ackCount = 0;

    while (millis() - startMs < 65000) {
        int sz = LoRa.parsePacket();
        if (sz > 0) {
            String pkt = "";
            while (LoRa.available()) pkt += (char)LoRa.read();
            pkt.trim();
            int rssi = LoRa.packetRssi();
            float snr = LoRa.packetSnr();
            long feiHz = LoRa.packetFrequencyError();

            if (pkt.startsWith("RFDONE,")) {
                break;
            }
            if (pkt.startsWith("RFACKQ,")) {
                String seqStr = pkt.substring(7);
                ackCount++;
                delay(30); // Turnaround for TX to enter RX mode
                LoRa.idle();
                LoRa.beginPacket();
                LoRa.print("RFACKR," + seqStr);
                LoRa.endPacket();
                LoRa.receive();

                Serial.printf("ACK_PKT,%lu,%s,%s,%d,%.2f,%ld\n",
                              millis(), distTag.c_str(), seqStr.c_str(), rssi, snr, feiHz);
            }
        }
        delay(2);
    }
    Serial.printf("ACK_SUMMARY,%s,%u,%u\n", distTag.c_str(), expectedPkts, ackCount);
    showLCD("RF TEST ANCHOR", "ACK Test Done");
}

void setup() {
    Serial.begin(115200);
    pinMode(LORA_CS, OUTPUT);
    digitalWrite(LORA_CS, HIGH);
    pinMode(LED_WIFI, OUTPUT);
    pinMode(LED_DATA, OUTPUT);
    pinMode(BUZZER_PIN, OUTPUT);

    Wire.begin(LCD_SDA, LCD_SCL);
    lcd.init();
    lcd.backlight();
    showLCD("LIFELINE RF RX", "Booting...");

    SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI);
    pinMode(LORA_RST, OUTPUT);
    digitalWrite(LORA_RST, LOW);
    delay(10);
    digitalWrite(LORA_RST, HIGH);
    delay(20);

    LoRa.setPins(LORA_CS, LORA_RST, LORA_DIO0);
    if (!LoRa.begin(RF_TEST_FREQ_HZ)) {
        showLCD("LORA ERROR!", "Check wiring");
        while (true) delay(1000);
    }

    applyLoRaParams(ANCHOR_SF, ANCHOR_BW_HZ, ANCHOR_CR);
    digitalWrite(LED_WIFI, HIGH);

    Serial.println("CSV_HEADER_PKT: type,ms,dist,cfg_id,sf,bw_khz,cr,seq,rssi_dbm,snr_db,freq_err_hz");
    Serial.println("CSV_HEADER_SUMMARY: type,dist,cfg_id,sf,bw_khz,cr,sent,rx,loss_pct,mean_rssi,min_rssi,max_rssi,mean_snr,min_snr,max_snr,mean_fei_hz,mean_abs_fei_hz");
    showLCD("RF TEST ANCHOR", "Waiting for TX..");
}

void loop() {
    int sz = LoRa.parsePacket();
    if (sz <= 0) {
        delay(2);
        return;
    }

    String msg = "";
    while (LoRa.available()) msg += (char)LoRa.read();
    msg.trim();

    if (msg.startsWith("RFPREP,")) {
        // RFPREP,<cfgId>,<count>,<distTag>,<modeTag>
        int c1 = msg.indexOf(',');
        int c2 = msg.indexOf(',', c1 + 1);
        int c3 = msg.indexOf(',', c2 + 1);
        int c4 = msg.indexOf(',', c3 + 1);
        if (c1 > 0 && c2 > c1 && c3 > c2 && c4 > c3) {
            uint8_t cfgId = (uint8_t)msg.substring(c1 + 1, c2).toInt();
            uint16_t count = (uint16_t)msg.substring(c2 + 1, c3).toInt();
            String distTag = msg.substring(c3 + 1, c4);
            String modeTag = msg.substring(c4 + 1);

            if (cfgId >= 1 && cfgId <= RF_CONFIG_COUNT) {
                int prepRssi = LoRa.packetRssi();
                delay(40);
                LoRa.idle();
                LoRa.beginPacket();
                LoRa.print("RFAK," + String(cfgId));
                LoRa.endPacket();
                LoRa.receive();

                Serial.printf("#SESSION_START,cfg=%u,count=%u,dist=%s,mode=%s,prep_rssi=%d\n",
                              cfgId, count, distTag.c_str(), modeTag.c_str(), prepRssi);
                tone(BUZZER_PIN, 1500, 60);

                if (modeTag == "ACK") {
                    runAckSession(count, distTag);
                } else {
                    runBurstSession(cfgId, count, distTag);
                }
            }
        }
    }
}
