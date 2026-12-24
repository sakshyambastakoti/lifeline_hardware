#include "LoRaComm.h"
#include "BLEManager.h"
#include "DisplayUI.h"
#include "LifelineCrypto.h"

bool lastAckReceived = false;
String lastAckStatus = "";
String lastAckBaseId = "";
String lastAckMessage = "";
int lastAckRssi = 0;
int lastAckSnr = 0;

void initLoRa() {
    pinMode(LORA_CS, OUTPUT);
    digitalWrite(LORA_CS, HIGH);
    
    if (LORA_RST >= 0) {
        pinMode(LORA_RST, OUTPUT);
        digitalWrite(LORA_RST, HIGH);
        delay(10);
        digitalWrite(LORA_RST, LOW);
        delay(10);
        digitalWrite(LORA_RST, HIGH);
        delay(20);
    }
    
    LoRa.setPins(LORA_CS, LORA_RST, LORA_DIO0);
    if (LoRa.begin(LORA_FREQUENCY)) {
        LoRa.setSpreadingFactor(LORA_SF);
        LoRa.setSignalBandwidth(LORA_BW);
        LoRa.setCodingRate4(LORA_CR);
        LoRa.setPreambleLength(LORA_PREAMBLE);
        LoRa.setSyncWord(LORA_SYNC_WORD);
        LoRa.setTxPower(LORA_TX_POWER);
        LoRa.enableCrc();
        LoRa.receive(); // Enter continuous receive mode
        loraInitialized = true;
        #if LORA_ENCRYPTION_ENABLED
        initCrypto(DEVICE_ID);
        #endif
        Serial.printf("[INIT] LoRa OK @ %.1f MHz, SF%d, BW125kHz, CR4/%d, CRC enabled, AES-256-GCM=%s\n",
                      LORA_FREQUENCY / 1E6, LORA_SF, LORA_CR, LORA_ENCRYPTION_ENABLED ? "ON" : "OFF");
    } else {
        loraInitialized = false;
        Serial.println(F("[INIT] LoRa FAILED!"));
    }
}

// Helper: processes a downlink frame (ACK, CMD, or EVAC)
static bool handleParsedDownlink(const String& ackData, int rssi, int snr, bool showPopup) {
    if (ackData.startsWith("ACK") || ackData.startsWith("CMD")) {
        int targetNode = -1;
        String remainder = "";
        int firstComma = ackData.indexOf(',');

        if (firstComma == 3) {
            // Format has comma right after prefix, e.g. "ACK,003,..." or "ACK,TX003,..." or "ACK,..."
            String afterPrefix = ackData.substring(4);
            int nextComma = afterPrefix.indexOf(',');
            if (nextComma > 0) {
                String nodePart = afterPrefix.substring(0, nextComma);
                if (nodePart.startsWith("TX")) nodePart = nodePart.substring(2);
                targetNode = nodePart.toInt();
                remainder = afterPrefix.substring(nextComma + 1);
            } else {
                targetNode = 0; // Broadcast or simple ACK
                remainder = afterPrefix;
            }
        } else if (firstComma > 3) {
            // Standard format: "ACK003,..." or "CMD003,..."
            targetNode = ackData.substring(3, firstComma).toInt();
            remainder = ackData.substring(firstComma + 1);
        } else if (firstComma == -1) {
            targetNode = 0;
            remainder = "ACK";
        }

        if (targetNode == DEVICE_ID || targetNode == 0 || targetNode == -1) {
            int secondComma = remainder.indexOf(',');

            if (ackData.startsWith("ACK")) {
                // Format: <CODE>,<STATUS>,<BASE_ID>,<NOTE> or simple <STATUS>
                if (secondComma > 0) {
                    String afterCode = remainder.substring(secondComma + 1);
                    int thirdComma = afterCode.indexOf(',');
                    if (thirdComma > 0) {
                        lastAckStatus = afterCode.substring(0, thirdComma);
                        String afterStatus = afterCode.substring(thirdComma + 1);
                        int fourthComma = afterStatus.indexOf(',');
                        if (fourthComma > 0) {
                            lastAckBaseId = afterStatus.substring(0, fourthComma);
                            lastAckMessage = afterStatus.substring(fourthComma + 1);
                        } else {
                            lastAckBaseId = afterStatus;
                            lastAckMessage = "Base Confirmed";
                        }
                    } else {
                        lastAckStatus = afterCode;
                        lastAckBaseId = "BASE-01";
                        lastAckMessage = "Received";
                    }
                } else {
                    lastAckStatus = remainder.length() > 0 ? remainder : "OK";
                    lastAckBaseId = "BASE-01";
                    lastAckMessage = "Acknowledged";
                }
            } else {
                // CMD: <ACTION>,<MESSAGE>
                if (secondComma > 0) {
                    lastAckStatus = remainder.substring(0, secondComma);
                    lastAckMessage = remainder.substring(secondComma + 1);
                    lastAckBaseId = "COMMAND-BASE";
                } else {
                    lastAckStatus = remainder;
                    lastAckMessage = "Command Received";
                    lastAckBaseId = "COMMAND-BASE";
                }
            }

            lastAckReceived = true;
            lastAckRssi = rssi;
            lastAckSnr = snr;

            Serial.printf("[LORA DOWNLINK MATCH] Status: %s, Base: %s, Msg: %s\n",
                          lastAckStatus.c_str(), lastAckBaseId.c_str(), lastAckMessage.c_str());

            // 1. Record into message history
            addReceivedMessageToHistory(lastAckBaseId, lastAckStatus, lastAckMessage, rssi);

            // 2. Forward to mobile phone via BLE
            notifyBLEAck(lastAckStatus.c_str(), lastAckBaseId.c_str(), lastAckMessage.c_str(), rssi, snr);

            // 3. Trigger popup if requested
            if (showPopup) {
                triggerMessagePopup("BASE STATION DISPATCH", lastAckBaseId, lastAckMessage, rssi, lastAckStatus);
            }
            return true;
        }
    } else if (ackData.startsWith("EVAC")) {
        lastAckStatus = "EVACUATE";
        lastAckBaseId = "EMERGENCY_BROADCAST";
        int c1 = ackData.indexOf(',');
        int c2 = (c1 >= 0) ? ackData.indexOf(',', c1 + 1) : -1;
        String parsedMsg = (c2 > 0) ? ackData.substring(c2 + 1) : ((c1 > 0) ? ackData.substring(c1 + 1) : "");
        parsedMsg.trim();
        lastAckMessage = parsedMsg.length() > 0 ? parsedMsg : "Evacuate to high ground immediately";
        lastAckReceived = true;
        lastAckRssi = rssi;
        lastAckSnr = snr;

        Serial.printf("[LORA EVAC MATCH] %s\n", lastAckMessage.c_str());
        addReceivedMessageToHistory(lastAckBaseId, lastAckStatus, lastAckMessage, rssi);
        notifyBLEAck(lastAckStatus.c_str(), lastAckBaseId.c_str(), lastAckMessage.c_str(), rssi, snr);

        if (showPopup) {
            triggerMessagePopup("EMERGENCY EVACUATION", lastAckBaseId, lastAckMessage, rssi, "EVACUATE");
        }
        return true;
    }
    return false;
}

// Helper: reads and (when enabled) authenticates/decrypts an incoming LoRa packet
static bool readLoRaPacketVerified(int packetSize, String& outData) {
    uint8_t rawBuf[CRYPTO_MAX_LORA_FRAME];
    size_t rawLen = 0;

    while (LoRa.available() && rawLen < sizeof(rawBuf)) {
        rawBuf[rawLen++] = (uint8_t)LoRa.read();
    }
    while (LoRa.available()) {
        (void)LoRa.read();
    }

    if (rawLen == 0) return false;

    #if LORA_ENCRYPTION_ENABLED
    if (isEncryptedLoRaFrame(rawBuf, rawLen)) {
        uint8_t plainBuf[CRYPTO_MAX_PLAINTEXT + 1];
        size_t plainLen = 0;
        uint16_t senderId = 0;
        uint32_t seq = 0;
        CryptoDecryptStatus st = decryptLoRaPayload(rawBuf, rawLen, plainBuf, sizeof(plainBuf), plainLen, &senderId, &seq);
        if (st != CRYPTO_OK) {
            Serial.printf("[CRYPTO TX] Rejected LoRa frame (%u B): %s\n", (unsigned)rawLen, cryptoStatusToStr(st));
            return false;
        }
        outData = String((const char*)plainBuf);
        outData.trim();
        Serial.printf("[CRYPTO TX] Verified AES-256-GCM downlink from #%u (seq=%lu, %u B)\n",
                      senderId, (unsigned long)seq, (unsigned)plainLen);
        return true;
    }

    #if !LORA_ALLOW_PLAINTEXT_FALLBACK
    Serial.printf("[CRYPTO TX] Rejected unencrypted LoRa packet (%u B)\n", (unsigned)rawLen);
    return false;
    #endif
    #endif

    outData = "";
    outData.reserve(rawLen);
    for (size_t i = 0; i < rawLen; i++) {
        outData += (char)rawBuf[i];
    }
    outData.trim();
    return true;
}

// Helper: transmits plaintext or AES-256-GCM encrypted payload over LoRa
static bool sendLoRaFrame(const uint8_t* payload, size_t len) {
    LoRa.idle();
    delay(10);

    #if LORA_ENCRYPTION_ENABLED
    uint8_t encFrame[CRYPTO_MAX_LORA_FRAME];
    size_t encLen = 0;
    if (!encryptLoRaPayload(payload, len, encFrame, sizeof(encFrame), encLen)) {
        Serial.println(F("[CRYPTO TX] Encryption failed; aborting TX"));
        return false;
    }
    LoRa.beginPacket();
    LoRa.write(encFrame, encLen);
    bool txOk = LoRa.endPacket();
    Serial.printf("[CRYPTO TX] Sent AES-256-GCM frame (%u B plain -> %u B wire, seq=%lu)\n",
                  (unsigned)len, (unsigned)encLen, (unsigned long)(getCryptoTxSeq() - 1));
    return txOk;
    #else
    LoRa.beginPacket();
    LoRa.write(payload, len);
    return LoRa.endPacket();
    #endif
}

// Background LoRa downlink listener (monitors channel continuously)
bool checkIncomingDownlinkLoRa() {
    if (!loraInitialized) return false;

    int packetSize = LoRa.parsePacket();
    if (packetSize == 0) return false;

    int rssi = LoRa.packetRssi();
    int snr = LoRa.packetSnr();
    String ackData = "";
    if (!readLoRaPacketVerified(packetSize, ackData)) {
        LoRa.receive();
        return false;
    }

    Serial.printf("[LORA BG RECV] (%d bytes): '%s', RSSI: %d, SNR: %d\n", packetSize, ackData.c_str(), rssi, snr);
    bool matched = handleParsedDownlink(ackData, rssi, snr, true);
    LoRa.receive();
    return matched;
}

// Internal helper: listens for ACK packet on LoRa for up to timeoutMs
static bool waitForDownlinkACK(unsigned long timeoutMs) {
    LoRa.receive();
    unsigned long startTime = millis();
    Serial.printf("[LORA ACK] Listening for downlink ACK window (%lu ms)...\n", timeoutMs);

    while (millis() - startTime < timeoutMs) {
        updateSendingAnimation();
        updateLEDs();
        int packetSize = LoRa.parsePacket();
        if (packetSize > 0) {
            int rssi = LoRa.packetRssi();
            int snr = LoRa.packetSnr();
            String ackData = "";
            if (!readLoRaPacketVerified(packetSize, ackData)) {
                LoRa.receive();
                delay(10);
                continue;
            }

            Serial.printf("[LORA ACK RECV] (%d bytes): '%s', RSSI: %d, SNR: %d\n", packetSize, ackData.c_str(), rssi, snr);
            bool matched = handleParsedDownlink(ackData, rssi, snr, false);
            if (matched) {
                LoRa.receive();
                return true;
            }
            LoRa.receive();
        }
        delay(10);
    }

    lastAckReceived = false;
    Serial.println(F("[LORA ACK] Timeout - no ACK frame received from base station."));
    notifyBLEAckTimeout();
    LoRa.receive();
    return false;
}

bool transmitAlertWithAck(int alertIdx) {
    if (!loraInitialized) {
        Serial.println(F("[LORA] ERROR: Radio not initialized"));
        return false;
    }

    int idx = (alertIdx >= 0) ? alertIdx : selectedAlertIndex;
    char alertCode = getAlertCode(idx);
    char packet[32];
    snprintf(packet, sizeof(packet), "TX%03d,%c", DEVICE_ID, alertCode);

    Serial.printf("[LORA TX] Uplink Alert: '%s' (%s)\n", packet, alertNames[idx]);
    notifyBLEAlertSent(alertCode, alertNames[idx]);

    lastAckReceived = false;
    lastAckStatus = "";
    lastAckMessage = "";

    bool ackSuccess = false;
    for (int attempt = 1; attempt <= MAX_RETRY_ATTEMPTS; attempt++) {
        Serial.printf("[LORA TX] Attempt %d/%d...\n", attempt, MAX_RETRY_ATTEMPTS);

        bool txOk = sendLoRaFrame((const uint8_t*)packet, strlen(packet));

        totalTransmissions++;
        if (!txOk) {
            Serial.println(F("[LORA TX] Transmission buffer flush failed!"));
            LoRa.receive();
            delay(100);
            continue;
        }

        successfulTransmissions++;
        lastTransmitTime = millis();

        // Half-duplex turnaround: wait for Downlink ACK (5,000ms window)
        ackSuccess = waitForDownlinkACK(DOWNLINK_ACK_TIMEOUT_MS);
        if (ackSuccess) {
            Serial.printf("[LORA] Closed-loop ACK confirmed on attempt %d!\n", attempt);
            break;
        }

        if (attempt < MAX_RETRY_ATTEMPTS) {
            // Collision-avoidance backoff with randomized jitter
            unsigned long backoff = 400 + (attempt * 300) + random(100, 400);
            Serial.printf("[LORA] No ACK. Retrying in %lu ms...\n", backoff);
            unsigned long bStart = millis();
            while (millis() - bStart < backoff) {
                updateSendingAnimation();
                updateLEDs();
                delay(10);
            }
        }
    }

    return ackSuccess;
}

bool transmitChatMessage(const String& message) {
    if (!loraInitialized) {
        Serial.println(F("[LORA] ERROR: Radio not initialized"));
        return false;
    }

    String cleanMsg = message;
    cleanMsg.replace(",", " "); // Avoid CSV delimiters
    if (cleanMsg.length() > 48) cleanMsg = cleanMsg.substring(0, 48);

    char packet[96];
    snprintf(packet, sizeof(packet), "TX%03d,CHAT,%s", DEVICE_ID, cleanMsg.c_str());

    Serial.printf("[LORA CHAT TX] '%s'\n", packet);

    bool txOk = sendLoRaFrame((const uint8_t*)packet, strlen(packet));

    totalTransmissions++;
    if (!txOk) {
        LoRa.receive();
        return false;
    }

    successfulTransmissions++;
    lastTransmitTime = millis();

    // Listen for ACK from base
    return waitForDownlinkACK(DOWNLINK_ACK_TIMEOUT_MS);
}

bool transmitAlert() {
    return transmitAlertWithAck(selectedAlertIndex);
}

bool transmitSPUTelemetry(const TelemetryPacket& pkt) {
    if (!loraInitialized) {
        Serial.println(F("[LORA] ERROR: Not initialized"));
        return false;
    }
    
    char payloadStr[96];
    snprintf(payloadStr, sizeof(payloadStr),
             "TX%03d,%c,%d,%u,%u,%ld,%ld,%d,%u,%u",
             pkt.node_id,
             pkt.emergency_code,
             pkt.temp_c_x10,
             pkt.humidity_x10,
             pkt.gas_ppm,
             (long)pkt.lat_deg_e7,
             (long)pkt.lon_deg_e7,
             pkt.alt_meters,
             pkt.health_score,
             pkt.risk_score);

    Serial.printf("[LORA SPU TX] Packet: '%s'\n", payloadStr);

    bool success = sendLoRaFrame((const uint8_t*)payloadStr, strlen(payloadStr));
    
    LoRa.receive();
    delay(50);
    
    totalTransmissions++;
    if (success) {
        successfulTransmissions++;
        lastTransmitTime = millis();
    }
    
    Serial.printf("[LORA SPU TX] Result: %s\n", success ? "OK" : "FAILED");
    return success;
}
