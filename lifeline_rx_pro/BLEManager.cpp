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

static SemaphoreHandle_t bleCmdMutex = nullptr;
static bool hasPendingReplyFlag = false;
static int pendingReplyDevId = 0;
static String pendingReplyAction = "";
static String pendingReplyMsg = "";

static bool hasPendingEvacFlag = false;
static String pendingEvacMsg = "";

static bool hasPendingChatFlag = false;
static String pendingChatMsg = "";

static void lockBleCmd() {
    if (bleCmdMutex != nullptr) xSemaphoreTake(bleCmdMutex, portMAX_DELAY);
}

static void unlockBleCmd() {
    if (bleCmdMutex != nullptr) xSemaphoreGive(bleCmdMutex);
}

void processIncomingBaseCommand(const String& cmd) {
    if (cmd.startsWith("REPLY:") || cmd.startsWith("CMD:")) {
        // Format: REPLY:<devId>,<action>,<message>
        String payload = cmd.substring(cmd.indexOf(':') + 1);
        int c1 = payload.indexOf(',');
        if (c1 > 0) {
            int devId = payload.substring(0, c1).toInt();
            String rem = payload.substring(c1 + 1);
            int c2 = rem.indexOf(',');
            String action, msg;
            if (c2 > 0) {
                action = rem.substring(0, c2);
                msg = rem.substring(c2 + 1);
            } else {
                action = "DISPATCHED";
                msg = rem;
            }
            lockBleCmd();
            pendingReplyDevId = devId;
            pendingReplyAction = action;
            pendingReplyMsg = msg;
            hasPendingReplyFlag = true;
            unlockBleCmd();
            Serial.printf("[BASE CMD] Queued Reply to Dev #%d: Action=%s, Msg=%s\n",
                          devId, action.c_str(), msg.c_str());
        }
    } else if (cmd.startsWith("EVAC:")) {
        String evac = cmd.substring(5);
        evac.trim();
        lockBleCmd();
        pendingEvacMsg = evac;
        hasPendingEvacFlag = true;
        unlockBleCmd();
        Serial.printf("[BASE CMD] Queued Broadcast EVAC: '%s'\n", evac.c_str());
    } else if (cmd.startsWith("MSG:") || cmd.startsWith("CHAT:")) {
        String chat = cmd.substring(cmd.indexOf(':') + 1);
        chat.trim();
        lockBleCmd();
        pendingChatMsg = chat;
        hasPendingChatFlag = true;
        unlockBleCmd();
        Serial.printf("[BASE CMD] Queued Custom BLE Message: '%s'\n", chat.c_str());
    } else if (cmd.equalsIgnoreCase("STATUS") || cmd.equalsIgnoreCase("PING")) {
        notifyBLEStatus();
    } else {
        Serial.printf("[BASE CMD] Unknown Base command: '%s'\n", cmd.c_str());
    }
}

class ServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* pSrv, ble_gap_conn_desc* desc) override {
        deviceConnected = true;
        #if BLE_SECURITY_ENABLED
        bleAuthenticated = (desc != nullptr && desc->sec_state.encrypted && desc->sec_state.authenticated);
        Serial.printf("[BLE BASE] Commander connected (handle=%u) -> LESC Auth (PIN: %06lu)...\n",
                      desc ? desc->conn_handle : 0, (unsigned long)BLE_PASSKEY);
        if (desc != nullptr && !bleAuthenticated) {
            NimBLEDevice::startSecurity(desc->conn_handle);
        }
        #else
        bleAuthenticated = true;
        Serial.println(F("[BLE BASE] Commander phone paired and connected!"));
        #endif
    }

    void onAuthenticationComplete(ble_gap_conn_desc* desc) override {
        #if BLE_SECURITY_ENABLED
        if (desc != nullptr && desc->sec_state.encrypted && desc->sec_state.authenticated) {
            bleAuthenticated = true;
            Serial.println(F("[BLE BASE SEC] LESC + MITM Authentication Complete! Link Encrypted."));
            notifyBLEStatus();
        } else {
            bleAuthenticated = false;
            Serial.println(F("[BLE BASE SEC] Authentication FAILED or cancelled! Disconnecting peer."));
            if (pServer != nullptr && desc != nullptr) {
                pServer->disconnect(desc->conn_handle);
            }
        }
        #else
        (void)desc;
        #endif
    }

    uint32_t onPassKeyRequest() override {
        Serial.printf("[BLE BASE SEC] Passkey requested -> %06lu\n", (unsigned long)BLE_PASSKEY);
        return (uint32_t)BLE_PASSKEY;
    }

    void onDisconnect(NimBLEServer* pSrv) override {
        (void)pSrv;
        deviceConnected = false;
        bleAuthenticated = false;
        Serial.println(F("[BLE BASE] Commander phone disconnected. Advertising active."));
        NimBLEDevice::startAdvertising();
    }
};

class RxCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* pCharacteristic) override {
        std::string rxValue = pCharacteristic->getValue();
        if (rxValue.length() > 0) {
            String val = String(rxValue.c_str());
            val.trim();
            Serial.printf("[BLE BASE RX] '%s'\n", val.c_str());
            processIncomingBaseCommand(val);
        }
    }
};

void initBLE() {
    Serial.println(F("[BLE INIT] Starting LifeLine-RX-Base..."));
    if (bleCmdMutex == nullptr) {
        bleCmdMutex = xSemaphoreCreateMutex();
    }
    NimBLEDevice::init("LifeLine-RX-Base");
    NimBLEDevice::setPower(ESP_PWR_LVL_P9);

    #if BLE_SECURITY_ENABLED
    NimBLEDevice::setSecurityAuth(true, true, true); // Bonding + MITM + LE Secure Connections (ECDH P-256)
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
    NimBLEDevice::setSecurityPasskey((uint32_t)BLE_PASSKEY);
    NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
    NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
    Serial.printf("[BLE BASE SEC] LESC + MITM Passkey Enabled (PIN: %06lu)\n", (unsigned long)BLE_PASSKEY);
    #endif

    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(new ServerCallbacks());

    NimBLEService* pService = pServer->createService(BLE_SERVICE_UUID);

    #if BLE_SECURITY_ENABLED
    pTxCharacteristic = pService->createCharacteristic(
        BLE_CHAR_TX_UUID,
        NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::READ_AUTHEN
    );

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
    pAdvertising->start();

    Serial.println(F("[BLE INIT] LifeLine-RX-Base BLE NUS advertising ready."));
}

void updateBLE() {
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
    return deviceConnected;
}

bool isBLEAuthenticated() {
    #if BLE_SECURITY_ENABLED
    return deviceConnected && bleAuthenticated;
    #else
    return deviceConnected;
    #endif
}

uint32_t getBLEPasskey() {
    return (uint32_t)BLE_PASSKEY;
}

void sendBLEString(const String& data) {
    if (deviceConnected && pTxCharacteristic != nullptr) {
        #if BLE_SECURITY_ENABLED
        if (!bleAuthenticated) {
            Serial.println(F("[BLE BASE TX] Deferred: awaiting LESC authentication"));
            return;
        }
        #endif
        pTxCharacteristic->setValue(data.c_str());
        pTxCharacteristic->notify();
        Serial.printf("[BLE BASE TX] Sent: '%s'\n", data.c_str());
    }
}

void notifyBLEStatus() {
    char buf[128];
    snprintf(buf, sizeof(buf), "STATUS:ROLE=BASE,LORA=OK,VER=%s", FIRMWARE_VERSION);
    sendBLEString(String(buf));
    Serial.println(buf);
}

void notifyBLEAlert(int devId, char code, const char* name, int rssi) {
    char buf[128];
    snprintf(buf, sizeof(buf), "ALERT:DEV=%03d,CODE=%c,NAME=%s,RSSI=%d", devId, code, name, rssi);
    sendBLEString(String(buf));
    Serial.println(buf);
}

void notifyBLEChat(int devId, const char* text, int rssi) {
    char buf[160];
    snprintf(buf, sizeof(buf), "CHAT:DEV=%03d,TEXT=%s,RSSI=%d", devId, text, rssi);
    sendBLEString(String(buf));
    Serial.println(buf);
}

void notifyBLETelemetry(int devId, float temp, float hum, double lat, double lon, int rssi) {
    char buf[160];
    snprintf(buf, sizeof(buf), "TELEMETRY:DEV=%03d,TEMP=%.1f,HUM=%.1f,LAT=%.6f,LON=%.6f,RSSI=%d",
             devId, temp, hum, lat, lon, rssi);
    sendBLEString(String(buf));
    Serial.println(buf);
}

bool hasPendingBLEReply() {
    lockBleCmd();
    bool flag = hasPendingReplyFlag;
    unlockBleCmd();
    return flag;
}

void getPendingBLEReply(int& devId, String& action, String& message) {
    lockBleCmd();
    hasPendingReplyFlag = false;
    devId = pendingReplyDevId;
    action = pendingReplyAction;
    message = pendingReplyMsg;
    unlockBleCmd();
}

bool hasPendingBLEEvac() {
    lockBleCmd();
    bool flag = hasPendingEvacFlag;
    unlockBleCmd();
    return flag;
}

String getPendingBLEEvacMessage() {
    lockBleCmd();
    hasPendingEvacFlag = false;
    String msg = pendingEvacMsg;
    unlockBleCmd();
    return msg;
}

bool hasPendingBLEChat() {
    lockBleCmd();
    bool flag = hasPendingChatFlag;
    unlockBleCmd();
    return flag;
}

String getPendingBLEChatMessage() {
    lockBleCmd();
    hasPendingChatFlag = false;
    String msg = pendingChatMsg;
    unlockBleCmd();
    return msg;
}
