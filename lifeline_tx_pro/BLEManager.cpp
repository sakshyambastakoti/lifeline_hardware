#include "BLEManager.h"
#include <NimBLEDevice.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

static NimBLEServer* pServer = nullptr;
static NimBLECharacteristic* pTxCharacteristic = nullptr;
static NimBLECharacteristic* pRxCharacteristic = nullptr;

static volatile bool deviceConnected = false;
static volatile bool bleAuthenticated = false;
static bool oldDeviceConnected = false;
static String connectedClientInfo = "None";

static SemaphoreHandle_t bleStateMutex = nullptr;
static bool hasPendingChat = false;
static String pendingChatMessage = "";
static bool hasPendingAlertFlag = false;
static char pendingAlertCodeChar = 0;

static void lockBleState() {
    if (bleStateMutex != nullptr) xSemaphoreTake(bleStateMutex, portMAX_DELAY);
}

static void unlockBleState() {
    if (bleStateMutex != nullptr) xSemaphoreGive(bleStateMutex);
}

static void processIncomingBLECommand(const String& cmd) {
    if (cmd.startsWith("MSG:")) {
        String msg = cmd.substring(4);
        msg.trim();
        if (msg.length() > 0) {
            lockBleState();
            pendingChatMessage = msg;
            hasPendingChat = true;
            unlockBleState();
            Serial.printf("[BLE CMD] New Chat Message queued: '%s'\n", msg.c_str());
        }
    } else if (cmd.startsWith("ALERT:")) {
        String codeStr = cmd.substring(6);
        codeStr.trim();
        if (codeStr.length() > 0) {
            char code = codeStr[0];
            if (code >= 'a' && code <= 'o') code = code - 'a' + 'A';
            if (code >= 'A' && code <= 'O') {
                lockBleState();
                pendingAlertCodeChar = code;
                hasPendingAlertFlag = true;
                unlockBleState();
                Serial.printf("[BLE CMD] New Alert queued: '%c'\n", code);
            } else {
                Serial.printf("[BLE CMD] Ignored invalid alert code: '%c'\n", codeStr[0]);
            }
        }
    } else if (cmd.equalsIgnoreCase("STATUS") || cmd.equalsIgnoreCase("PING")) {
        notifyBLEStatus();
    } else {
        Serial.printf("[BLE CMD] Unrecognized command: '%s'\n", cmd.c_str());
    }
}

class ServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* pSrv, ble_gap_conn_desc* desc) override {
        deviceConnected = true;
        #if BLE_SECURITY_ENABLED
        bleAuthenticated = (desc != nullptr && desc->sec_state.encrypted && desc->sec_state.authenticated);
        lockBleState();
        connectedClientInfo = bleAuthenticated ? "Paired (LESC Encrypted)" : "Pairing (PIN Auth)...";
        unlockBleState();
        Serial.printf("[BLE] Client connected (handle=%u) -> Starting LESC Passkey Auth (PIN: %06lu)...\n",
                      desc ? desc->conn_handle : 0, (unsigned long)BLE_PASSKEY);
        if (desc != nullptr && !bleAuthenticated) {
            NimBLEDevice::startSecurity(desc->conn_handle);
        }
        #else
        bleAuthenticated = true;
        lockBleState();
        connectedClientInfo = "Smartphone (Paired)";
        unlockBleState();
        Serial.println(F("[BLE] Mobile client paired and connected!"));
        #endif
    }

    void onAuthenticationComplete(ble_gap_conn_desc* desc) override {
        #if BLE_SECURITY_ENABLED
        if (desc != nullptr && desc->sec_state.encrypted && desc->sec_state.authenticated) {
            bleAuthenticated = true;
            lockBleState();
            connectedClientInfo = "Paired (LESC Encrypted)";
            unlockBleState();
            Serial.println(F("[BLE SEC] LESC + MITM Authentication Complete! Link Encrypted."));
            notifyBLEStatus();
        } else {
            bleAuthenticated = false;
            Serial.println(F("[BLE SEC] Authentication FAILED or cancelled! Disconnecting peer."));
            if (pServer != nullptr && desc != nullptr) {
                pServer->disconnect(desc->conn_handle);
            }
        }
        #else
        (void)desc;
        #endif
    }

    uint32_t onPassKeyRequest() override {
        Serial.printf("[BLE SEC] Passkey requested -> %06lu\n", (unsigned long)BLE_PASSKEY);
        return (uint32_t)BLE_PASSKEY;
    }

    void onDisconnect(NimBLEServer* pSrv) override {
        (void)pSrv;
        deviceConnected = false;
        bleAuthenticated = false;
        lockBleState();
        connectedClientInfo = "None";
        unlockBleState();
        Serial.println(F("[BLE] Mobile client disconnected."));
        if (bleRadioEnabled) {
            Serial.println(F("[BLE] Restarting advertising..."));
            NimBLEDevice::startAdvertising();
        }
    }
};

class RxCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* pCharacteristic) override {
        std::string rxValue = pCharacteristic->getValue();
        if (rxValue.length() > 0) {
            String val = String(rxValue.c_str());
            val.trim();
            Serial.printf("[BLE RAW RX] '%s'\n", val.c_str());
            processIncomingBLECommand(val);
        }
    }
};

void initBLE() {
    char devName[32];
    snprintf(devName, sizeof(devName), "LifeLine-TX-%03d", DEVICE_ID);

    if (bleStateMutex == nullptr) {
        bleStateMutex = xSemaphoreCreateMutex();
    }
    Serial.printf("[BLE INIT] Initializing NimBLE: %s\n", devName);
    NimBLEDevice::init(devName);
    NimBLEDevice::setPower(ESP_PWR_LVL_P9); // High RF output power for mountain range

    #if BLE_SECURITY_ENABLED
    NimBLEDevice::setSecurityAuth(true, true, true); // Bonding + MITM + LE Secure Connections (ECDH P-256)
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
    NimBLEDevice::setSecurityPasskey((uint32_t)BLE_PASSKEY);
    NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
    NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
    Serial.printf("[BLE SEC] LESC + MITM Passkey Enabled (PIN: %06lu)\n", (unsigned long)BLE_PASSKEY);
    #endif

    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(new ServerCallbacks());

    NimBLEService* pService = pServer->createService(BLE_SERVICE_UUID);

    // TX Characteristic: LifeLine TX -> Smartphone (Notify; encrypted read protection)
    #if BLE_SECURITY_ENABLED
    pTxCharacteristic = pService->createCharacteristic(
        BLE_CHAR_TX_UUID,
        NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::READ_AUTHEN
    );

    // RX Characteristic: Smartphone -> LifeLine TX (Encrypted + Authenticated Write)
    pRxCharacteristic = pService->createCharacteristic(
        BLE_CHAR_RX_UUID,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN
    );
    #else
    pTxCharacteristic = pService->createCharacteristic(
        BLE_CHAR_TX_UUID,
        NIMBLE_PROPERTY::NOTIFY
    );

    pRxCharacteristic = pService->createCharacteristic(
        BLE_CHAR_RX_UUID,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
    );
    #endif
    pRxCharacteristic->setCallbacks(new RxCallbacks());

    pService->start();

    NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(BLE_SERVICE_UUID);
    pAdvertising->setScanResponse(true);
    
    if (bleRadioEnabled) {
        pAdvertising->start();
        Serial.println(F("[BLE INIT] BLE Nordic UART Service advertising active."));
    }
}

void updateBLE() {
    if (!bleRadioEnabled) return;

    // Handle disconnect re-advertising if needed
    if (!deviceConnected && oldDeviceConnected) {
        delay(10);
        oldDeviceConnected = deviceConnected;
    }
    if (deviceConnected && !oldDeviceConnected) {
        oldDeviceConnected = deviceConnected;
        #if !BLE_SECURITY_ENABLED
        notifyBLEStatus();
        #else
        if (bleAuthenticated) {
            notifyBLEStatus();
        }
        #endif
    }
}

bool isBLEConnected() {
    return bleRadioEnabled && deviceConnected;
}

bool isBLEAuthenticated() {
    #if BLE_SECURITY_ENABLED
    return bleRadioEnabled && deviceConnected && bleAuthenticated;
    #else
    return bleRadioEnabled && deviceConnected;
    #endif
}

uint32_t getBLEPasskey() {
    return (uint32_t)BLE_PASSKEY;
}

bool isBLERadioEnabled() {
    return bleRadioEnabled;
}

void setBLERadioEnabled(bool enable) {
    if (bleRadioEnabled == enable) return;
    bleRadioEnabled = enable;

    if (bleRadioEnabled) {
        Serial.println(F("[BLE POWER] Radio turned ON -> Advertising active"));
        NimBLEDevice::startAdvertising();
    } else {
        Serial.println(F("[BLE POWER] Radio turned OFF -> Advertising stopped"));
        NimBLEDevice::stopAdvertising();
        if (pServer != nullptr) {
            std::vector<uint16_t> peers = pServer->getPeerDevices();
            for (uint16_t connId : peers) {
                pServer->disconnect(connId);
            }
            deviceConnected = false;
            bleAuthenticated = false;
            oldDeviceConnected = false;
            lockBleState();
            connectedClientInfo = "None";
            unlockBleState();
        }
    }
}

void toggleBLERadio() {
    setBLERadioEnabled(!bleRadioEnabled);
}

String getConnectedClientInfo() {
    if (!bleRadioEnabled) return "RADIO OFF";
    if (deviceConnected) {
        lockBleState();
        String info = connectedClientInfo;
        unlockBleState();
        return info;
    }
    return "ADVERTISING (Waiting)";
}

void sendBLEString(const String& data) {
    if (bleRadioEnabled && deviceConnected && pTxCharacteristic != nullptr) {
        #if BLE_SECURITY_ENABLED
        if (!bleAuthenticated) {
            Serial.println(F("[BLE TX] Deferred: awaiting LESC authentication"));
            return;
        }
        #endif
        pTxCharacteristic->setValue(data.c_str());
        pTxCharacteristic->notify();
        Serial.printf("[BLE TX] Sent: '%s'\n", data.c_str());
    }
}

void notifyBLEStatus() {
    char buf[128];
    snprintf(buf, sizeof(buf), "STATUS:DEV=%03d,BAT=%d,LORA=%s,VER=%s",
             DEVICE_ID, batteryPercent, loraInitialized ? "OK" : "ERR", FIRMWARE_VERSION);
    sendBLEString(String(buf));
}

void notifyBLEAlertSent(char code, const char* name) {
    char buf[96];
    snprintf(buf, sizeof(buf), "ALERT_SENT:CODE=%c,NAME=%s,TIME=%lu", code, name, millis());
    sendBLEString(String(buf));
}

void notifyBLEAck(const char* status, const char* baseId, const char* note, int rssi, int snr) {
    char buf[160];
    snprintf(buf, sizeof(buf), "ACK_RECV:STATUS=%s,BASE=%s,NOTE=%s,RSSI=%d,SNR=%d",
             status, baseId, note, rssi, snr);
    sendBLEString(String(buf));
}

void notifyBLEAckTimeout() {
    sendBLEString("ACK_TIMEOUT:NO_BASE_CONFIRMATION");
}

bool hasPendingBLEChatMessage() {
    lockBleState();
    bool flag = hasPendingChat;
    unlockBleState();
    return flag;
}

String getPendingBLEChatMessage() {
    lockBleState();
    hasPendingChat = false;
    String msg = pendingChatMessage;
    unlockBleState();
    return msg;
}

bool hasPendingBLEAlert() {
    lockBleState();
    bool flag = hasPendingAlertFlag;
    unlockBleState();
    return flag;
}

char getPendingBLEAlert() {
    lockBleState();
    hasPendingAlertFlag = false;
    char code = pendingAlertCodeChar;
    unlockBleState();
    return code;
}
