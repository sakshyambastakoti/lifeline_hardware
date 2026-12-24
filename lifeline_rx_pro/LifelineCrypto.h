#ifndef LIFELINE_CRYPTO_H
#define LIFELINE_CRYPTO_H

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>

// ═══════════════════════════════════════════════════════════════════════════════════
//                  LIFELINE AES-256-GCM + ANTI-REPLAY CRYPTO ENGINE
// ═══════════════════════════════════════════════════════════════════════════════════
// Wire Frame Layout:
//   [0..1]     : Magic 'L' (0x4C), 'E' (0x45) -> LifeLine Encrypted
//   [2]        : Version = 0x02 (AES-256-GCM, 12B Nonce, 16B Auth Tag)
//   [3..4]     : sender_id (uint16_t LE)
//   [5..10]    : boot_salt (6B = 2B NVS monotonic boot_epoch + 4B ESP32 TRNG)
//   [11..14]   : seq_num (uint32_t LE, strictly monotonic per packet)
//   [15..15+N) : Ciphertext (exact length N of plaintext)
//   [15+N..+16): 128-bit (16-byte) AES-256-GCM Authentication Tag
//
// Security Properties:
//   - Confidentiality : AES-256 in Galois/Counter Mode (hardware AES on ESP32)
//   - Integrity & Auth: 128-bit GHASH tag over ciphertext AND 15-byte header (AAD)
//   - Nonce Uniqueness: 96-bit IV = sender_id(2B) || boot_salt(6B) || seq_num(4B)
//   - Anti-Replay     : Per-sender monotonic seq_num + retired boot_salt ring
// ═══════════════════════════════════════════════════════════════════════════════════

#define CRYPTO_MAGIC_0          0x4C // 'L'
#define CRYPTO_MAGIC_1          0x45 // 'E'
#define CRYPTO_VERSION_GCM256   0x02

#define CRYPTO_KEY_LEN          32   // 256-bit AES key
#define CRYPTO_IV_LEN           12   // 96-bit GCM nonce
#define CRYPTO_TAG_LEN          16   // 128-bit GCM authentication tag
#define CRYPTO_HEADER_LEN       15   // 2B magic + 1B ver + 12B nonce/AAD
#define CRYPTO_OVERHEAD_LEN     (CRYPTO_HEADER_LEN + CRYPTO_TAG_LEN) // 31 bytes
#define CRYPTO_MAX_LORA_FRAME   255
#define CRYPTO_MAX_PLAINTEXT    (CRYPTO_MAX_LORA_FRAME - CRYPTO_OVERHEAD_LEN)

enum CryptoDecryptStatus {
    CRYPTO_OK = 0,
    CRYPTO_ERR_NOT_INIT,
    CRYPTO_ERR_FORMAT,
    CRYPTO_ERR_AUTH_FAILED,
    CRYPTO_ERR_REPLAY,
    CRYPTO_ERR_BUFFER_TOO_SMALL
};

// Initialize hardware TRNG, NVS boot epoch, active 256-bit PSK, and GCM context
bool initCrypto(uint16_t localNodeId);

// Check whether a received raw LoRa buffer carries the LifeLine encrypted header
bool isEncryptedLoRaFrame(const uint8_t* frame, size_t frameLen);

// Encrypt plaintext into wire frame [15B header | ciphertext | 16B tag]
bool encryptLoRaPayload(const uint8_t* plaintext, size_t plainLen,
                        uint8_t* outFrame, size_t outMaxLen, size_t& outLen);

// Authenticate & decrypt wire frame; rejects tampered or replayed frames
CryptoDecryptStatus decryptLoRaPayload(const uint8_t* frame, size_t frameLen,
                                       uint8_t* outPlain, size_t outMaxLen, size_t& outLen,
                                       uint16_t* outSenderId = nullptr, uint32_t* outSeq = nullptr);

// Key provisioning & diagnostics (never exposes raw key material)
bool setCryptoKeyHex(const String& hex64);
void resetCryptoKeyToDefault();
String getCryptoKeyFingerprint();
uint32_t getCryptoTxSeq();
uint32_t getCryptoAuthFailCount();
uint32_t getCryptoReplayDropCount();
const char* cryptoStatusToStr(CryptoDecryptStatus st);

#endif // LIFELINE_CRYPTO_H
