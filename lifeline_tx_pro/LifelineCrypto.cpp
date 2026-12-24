#include "LifelineCrypto.h"
#include <Preferences.h>
#include <mbedtls/gcm.h>
#include <mbedtls/sha256.h>
#include <esp_system.h>
#include <string.h>

// Default 256-bit (32-byte) Network Pre-Shared Key (PSK).
// Rotate before production deployment via SETKEY:<64-hex> or NVS ("lifeline_sec"/"psk").
static const uint8_t LIFELINE_DEFAULT_PSK[CRYPTO_KEY_LEN] = {
    0x4C, 0x69, 0x66, 0x65, 0x4C, 0x69, 0x6E, 0x65,
    0x32, 0x30, 0x32, 0x36, 0x48, 0x69, 0x6D, 0x61,
    0x6C, 0x61, 0x79, 0x61, 0x41, 0x45, 0x53, 0x32,
    0x35, 0x36, 0x47, 0x43, 0x4D, 0x4B, 0x65, 0x79
};

static uint8_t activeKey[CRYPTO_KEY_LEN];
static bool cryptoInitialized = false;
static uint16_t myNodeId = 0;
static uint8_t myBootSalt[6] = {0};
static uint32_t txSeqCounter = 1;

static uint32_t authFailCount = 0;
static uint32_t replayDropCount = 0;

// Anti-replay tracking: active per-sender session + retired boot salts
#define MAX_REPLAY_SESSIONS 16
#define MAX_RETIRED_SALTS   32

struct ReplaySession {
    bool inUse;
    uint16_t senderId;
    uint8_t bootSalt[6];
    uint32_t lastSeq;
    uint32_t lastSeenMs;
};

struct RetiredSalt {
    bool inUse;
    uint16_t senderId;
    uint8_t bootSalt[6];
};

static ReplaySession replaySessions[MAX_REPLAY_SESSIONS] = {};
static RetiredSalt retiredSalts[MAX_RETIRED_SALTS] = {};
static uint8_t retiredWriteIdx = 0;

static void generateFreshBootSalt(uint16_t bootEpoch) {
    myBootSalt[0] = (uint8_t)(bootEpoch & 0xFF);
    myBootSalt[1] = (uint8_t)((bootEpoch >> 8) & 0xFF);
    uint32_t rnd = esp_random();
    memcpy(&myBootSalt[2], &rnd, 4);
}

static bool parseHexKey(const String& hexStr, uint8_t outKey[CRYPTO_KEY_LEN]) {
    String clean = hexStr;
    clean.trim();
    if (clean.length() != CRYPTO_KEY_LEN * 2) return false;

    for (size_t i = 0; i < CRYPTO_KEY_LEN; i++) {
        char hi = clean[i * 2];
        char lo = clean[i * 2 + 1];
        auto hexVal = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        int h = hexVal(hi);
        int l = hexVal(lo);
        if (h < 0 || l < 0) return false;
        outKey[i] = (uint8_t)((h << 4) | l);
    }
    return true;
}

static bool isSaltRetired(uint16_t senderId, const uint8_t salt[6]) {
    for (size_t i = 0; i < MAX_RETIRED_SALTS; i++) {
        if (retiredSalts[i].inUse &&
            retiredSalts[i].senderId == senderId &&
            memcmp(retiredSalts[i].bootSalt, salt, 6) == 0) {
            return true;
        }
    }
    return false;
}

static void retireSalt(uint16_t senderId, const uint8_t salt[6]) {
    if (isSaltRetired(senderId, salt)) return;
    retiredSalts[retiredWriteIdx].inUse = true;
    retiredSalts[retiredWriteIdx].senderId = senderId;
    memcpy(retiredSalts[retiredWriteIdx].bootSalt, salt, 6);
    retiredWriteIdx = (retiredWriteIdx + 1) % MAX_RETIRED_SALTS;
}

static int findReplaySession(uint16_t senderId) {
    for (int i = 0; i < MAX_REPLAY_SESSIONS; i++) {
        if (replaySessions[i].inUse && replaySessions[i].senderId == senderId) {
            return i;
        }
    }
    return -1;
}

static int allocReplaySessionSlot() {
    int oldestIdx = 0;
    uint32_t oldestMs = 0xFFFFFFFF;
    for (int i = 0; i < MAX_REPLAY_SESSIONS; i++) {
        if (!replaySessions[i].inUse) return i;
        if (replaySessions[i].lastSeenMs < oldestMs) {
            oldestMs = replaySessions[i].lastSeenMs;
            oldestIdx = i;
        }
    }
    retireSalt(replaySessions[oldestIdx].senderId, replaySessions[oldestIdx].bootSalt);
    return oldestIdx;
}

static bool checkReplayPreAuth(uint16_t senderId, const uint8_t bootSalt[6], uint32_t seq) {
    if (seq == 0) return false;
    if (isSaltRetired(senderId, bootSalt)) return false;

    int idx = findReplaySession(senderId);
    if (idx >= 0 && memcmp(replaySessions[idx].bootSalt, bootSalt, 6) == 0) {
        if (seq <= replaySessions[idx].lastSeq) {
            return false; // Replay within active boot session
        }
    }
    return true;
}

static void commitReplayStatePostAuth(uint16_t senderId, const uint8_t bootSalt[6], uint32_t seq) {
    int idx = findReplaySession(senderId);
    if (idx < 0) {
        idx = allocReplaySessionSlot();
        replaySessions[idx].inUse = true;
        replaySessions[idx].senderId = senderId;
        memcpy(replaySessions[idx].bootSalt, bootSalt, 6);
        replaySessions[idx].lastSeq = seq;
        replaySessions[idx].lastSeenMs = millis();
        return;
    }

    if (memcmp(replaySessions[idx].bootSalt, bootSalt, 6) != 0) {
        // Sender legitimately rebooted with a new boot_salt; retire previous salt
        retireSalt(senderId, replaySessions[idx].bootSalt);
        memcpy(replaySessions[idx].bootSalt, bootSalt, 6);
    }
    replaySessions[idx].lastSeq = seq;
    replaySessions[idx].lastSeenMs = millis();
}

bool initCrypto(uint16_t localNodeId) {
    myNodeId = localNodeId;
    txSeqCounter = 1;

    Preferences prefs;
    prefs.begin("lifeline_sec", false);

    uint16_t bootEpoch = prefs.getUShort("boot_ep", 0);
    bootEpoch = (uint16_t)(bootEpoch + 1);
    prefs.putUShort("boot_ep", bootEpoch);

    String storedHex = prefs.getString("psk", "");
    prefs.end();

    if (storedHex.length() == CRYPTO_KEY_LEN * 2 && parseHexKey(storedHex, activeKey)) {
        Serial.println(F("[CRYPTO] Loaded custom 256-bit AES key from NVS"));
    } else {
        memcpy(activeKey, LIFELINE_DEFAULT_PSK, CRYPTO_KEY_LEN);
        Serial.println(F("[CRYPTO] Using default 256-bit AES-GCM network PSK"));
    }

    generateFreshBootSalt(bootEpoch);
    memset(replaySessions, 0, sizeof(replaySessions));
    memset(retiredSalts, 0, sizeof(retiredSalts));
    retiredWriteIdx = 0;
    cryptoInitialized = true;

    Serial.printf("[CRYPTO] AES-256-GCM Ready | Node: #%u | Key FP: %s\n",
                  myNodeId, getCryptoKeyFingerprint().c_str());
    return true;
}

bool isEncryptedLoRaFrame(const uint8_t* frame, size_t frameLen) {
    return (frame != nullptr &&
            frameLen >= CRYPTO_OVERHEAD_LEN &&
            frame[0] == CRYPTO_MAGIC_0 &&
            frame[1] == CRYPTO_MAGIC_1 &&
            frame[2] == CRYPTO_VERSION_GCM256);
}

bool encryptLoRaPayload(const uint8_t* plaintext, size_t plainLen,
                        uint8_t* outFrame, size_t outMaxLen, size_t& outLen) {
    if (!cryptoInitialized || plaintext == nullptr || outFrame == nullptr) {
        return false;
    }
    if (plainLen > CRYPTO_MAX_PLAINTEXT || outMaxLen < (plainLen + CRYPTO_OVERHEAD_LEN)) {
        return false;
    }

    // Rotate boot_salt before sequence counter can wrap
    if (txSeqCounter == 0xFFFFFFFFUL) {
        uint16_t fallbackEpoch = (uint16_t)((myBootSalt[0] | ((uint16_t)myBootSalt[1] << 8)) + 1);
        generateFreshBootSalt(fallbackEpoch);
        txSeqCounter = 1;
    }

    uint32_t seq = txSeqCounter++;

    // Build 15-byte authenticated header (AAD) containing 12-byte Nonce at [3..14]
    outFrame[0] = CRYPTO_MAGIC_0;
    outFrame[1] = CRYPTO_MAGIC_1;
    outFrame[2] = CRYPTO_VERSION_GCM256;
    outFrame[3] = (uint8_t)(myNodeId & 0xFF);
    outFrame[4] = (uint8_t)((myNodeId >> 8) & 0xFF);
    memcpy(&outFrame[5], myBootSalt, 6);
    outFrame[11] = (uint8_t)(seq & 0xFF);
    outFrame[12] = (uint8_t)((seq >> 8) & 0xFF);
    outFrame[13] = (uint8_t)((seq >> 16) & 0xFF);
    outFrame[14] = (uint8_t)((seq >> 24) & 0xFF);

    const uint8_t* iv = &outFrame[3];      // 12 bytes
    const uint8_t* aad = &outFrame[0];     // 15 bytes
    uint8_t* cipherOut = &outFrame[CRYPTO_HEADER_LEN];
    uint8_t* tagOut = &outFrame[CRYPTO_HEADER_LEN + plainLen];

    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    int rc = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, activeKey, 256);
    if (rc == 0) {
        rc = mbedtls_gcm_crypt_and_tag(
            &gcm,
            MBEDTLS_GCM_ENCRYPT,
            plainLen,
            iv, CRYPTO_IV_LEN,
            aad, CRYPTO_HEADER_LEN,
            plaintext,
            cipherOut,
            CRYPTO_TAG_LEN,
            tagOut
        );
    }
    mbedtls_gcm_free(&gcm);

    if (rc != 0) {
        Serial.printf("[CRYPTO] AES-256-GCM encrypt failed (rc=%d)\n", rc);
        return false;
    }

    outLen = CRYPTO_OVERHEAD_LEN + plainLen;
    return true;
}

CryptoDecryptStatus decryptLoRaPayload(const uint8_t* frame, size_t frameLen,
                                       uint8_t* outPlain, size_t outMaxLen, size_t& outLen,
                                       uint16_t* outSenderId, uint32_t* outSeq) {
    if (!cryptoInitialized) return CRYPTO_ERR_NOT_INIT;
    if (!isEncryptedLoRaFrame(frame, frameLen)) return CRYPTO_ERR_FORMAT;

    size_t cipherLen = frameLen - CRYPTO_OVERHEAD_LEN;
    if (outMaxLen < cipherLen + 1) return CRYPTO_ERR_BUFFER_TOO_SMALL;

    uint16_t senderId = (uint16_t)frame[3] | ((uint16_t)frame[4] << 8);
    const uint8_t* bootSalt = &frame[5];
    uint32_t seq = (uint32_t)frame[11]
                 | ((uint32_t)frame[12] << 8)
                 | ((uint32_t)frame[13] << 16)
                 | ((uint32_t)frame[14] << 24);

    // Pre-check replay before updating any state (state only updates AFTER tag verifies)
    if (!checkReplayPreAuth(senderId, bootSalt, seq)) {
        replayDropCount++;
        return CRYPTO_ERR_REPLAY;
    }

    const uint8_t* iv = &frame[3];
    const uint8_t* aad = &frame[0];
    const uint8_t* cipherIn = &frame[CRYPTO_HEADER_LEN];
    const uint8_t* tagIn = &frame[CRYPTO_HEADER_LEN + cipherLen];

    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    int rc = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, activeKey, 256);
    if (rc == 0) {
        rc = mbedtls_gcm_auth_decrypt(
            &gcm,
            cipherLen,
            iv, CRYPTO_IV_LEN,
            aad, CRYPTO_HEADER_LEN,
            tagIn, CRYPTO_TAG_LEN,
            cipherIn,
            outPlain
        );
    }
    mbedtls_gcm_free(&gcm);

    if (rc != 0) {
        authFailCount++;
        return CRYPTO_ERR_AUTH_FAILED;
    }

    // Authenticated! Commit anti-replay state now.
    commitReplayStatePostAuth(senderId, bootSalt, seq);
    outPlain[cipherLen] = '\0';
    outLen = cipherLen;
    if (outSenderId != nullptr) *outSenderId = senderId;
    if (outSeq != nullptr) *outSeq = seq;
    return CRYPTO_OK;
}

bool setCryptoKeyHex(const String& hex64) {
    uint8_t newKey[CRYPTO_KEY_LEN];
    if (!parseHexKey(hex64, newKey)) {
        return false;
    }
    memcpy(activeKey, newKey, CRYPTO_KEY_LEN);

    Preferences prefs;
    prefs.begin("lifeline_sec", false);
    String clean = hex64;
    clean.trim();
    clean.toUpperCase();
    prefs.putString("psk", clean);
    prefs.end();

    memset(replaySessions, 0, sizeof(replaySessions));
    memset(retiredSalts, 0, sizeof(retiredSalts));
    Serial.printf("[CRYPTO] Updated 256-bit AES key in NVS | FP: %s\n", getCryptoKeyFingerprint().c_str());
    return true;
}

void resetCryptoKeyToDefault() {
    Preferences prefs;
    prefs.begin("lifeline_sec", false);
    prefs.remove("psk");
    prefs.end();

    memcpy(activeKey, LIFELINE_DEFAULT_PSK, CRYPTO_KEY_LEN);
    memset(replaySessions, 0, sizeof(replaySessions));
    memset(retiredSalts, 0, sizeof(retiredSalts));
    Serial.printf("[CRYPTO] Reset AES-256 key to default | FP: %s\n", getCryptoKeyFingerprint().c_str());
}

String getCryptoKeyFingerprint() {
    uint8_t hash[32] = {0};
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    mbedtls_sha256_update(&sha, activeKey, CRYPTO_KEY_LEN);
    mbedtls_sha256_finish(&sha, hash);
    mbedtls_sha256_free(&sha);

    char fp[17];
    snprintf(fp, sizeof(fp), "%02X%02X%02X%02X", hash[0], hash[1], hash[2], hash[3]);
    return String(fp);
}

uint32_t getCryptoTxSeq() {
    return txSeqCounter;
}

uint32_t getCryptoAuthFailCount() {
    return authFailCount;
}

uint32_t getCryptoReplayDropCount() {
    return replayDropCount;
}

const char* cryptoStatusToStr(CryptoDecryptStatus st) {
    switch (st) {
        case CRYPTO_OK:                  return "OK";
        case CRYPTO_ERR_NOT_INIT:        return "NOT_INIT";
        case CRYPTO_ERR_FORMAT:          return "BAD_FORMAT";
        case CRYPTO_ERR_AUTH_FAILED:     return "AUTH_TAG_FAILED";
        case CRYPTO_ERR_REPLAY:          return "REPLAY_BLOCKED";
        case CRYPTO_ERR_BUFFER_TOO_SMALL:return "BUF_OVERFLOW";
        default:                         return "UNKNOWN";
    }
}
