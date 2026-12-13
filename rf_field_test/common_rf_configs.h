#ifndef COMMON_RF_CONFIGS_H
#define COMMON_RF_CONFIGS_H

#include <Arduino.h>

#define RF_TEST_FREQ_HZ     433E6
#define RF_TEST_SYNC_WORD   0x12
#define RF_TEST_PREAMBLE    12
#define RF_TEST_TX_POWER    17      // +17 dBm (PA_BOOST) for consistent benchmark
#define RF_TEST_PKT_COUNT   50      // Packets per config burst

// Anchor config used ONLY for TX<->RX handshake before each sweep
#define ANCHOR_SF           12
#define ANCHOR_BW_HZ        125000L
#define ANCHOR_CR           8

struct RfTestConfig {
    uint8_t id;             // 1..6
    const char* name;       // Short label for TFT/LCD
    uint8_t sf;             // Spreading Factor (7..12)
    long bwHz;              // Bandwidth in Hz
    const char* bwLabel;    // Printable BW in kHz
    uint8_t cr;             // Coding Rate denominator (5..8 -> 4/5..4/8)
    uint16_t pktGapMs;      // Delay between TX packets (ms)
    uint32_t rxTimeoutMs;   // Max RX wait window for entire burst (ms)
};

static const RfTestConfig RF_CONFIGS[] = {
    {1, "SF7 / BW10.4", 7,  10400L,  "10.4",  8, 120, 95000},
    {2, "SF7 / BW125",  7,  125000L, "125.0", 5, 80,  20000},
    {3, "SF8 / BW250",  8,  250000L, "250.0", 8, 80,  20000},
    {4, "SF9 / BW125",  9,  125000L, "125.0", 8, 100, 35000},
    {5, "SF10/ BW125",  10, 125000L, "125.0", 8, 120, 55000},
    {6, "SF12/ BW125",  12, 125000L, "125.0", 8, 150, 135000}
};

static const uint8_t RF_CONFIG_COUNT = sizeof(RF_CONFIGS) / sizeof(RF_CONFIGS[0]);

#endif
