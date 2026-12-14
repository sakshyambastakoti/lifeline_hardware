/*
  NEPOLO AI V1.1
  ESP32 DevKit V1 (no PSRAM needed)
  OpenAI voice assistant

  Arduino ESP32 Core: 2.0.17
  Libraries:
    - Adafruit GFX Library (tested with 1.11.9+)
    - Adafruit ST7735 and ST7789 Library (tested with 1.10.3+)
    - ArduinoJson (v7.x)

  I2S0 = INMP441 microphone (L/R pin to GND)
  I2S1 = MAX98357A speaker
  SPI  = ST7789 240x320 TFT (same driver setup as LifeLine TX)
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <driver/i2s.h>

// ========== USER SETTINGS ==========
const char* WIFI_SSID      = "YOUR_WIFI_NAME";
const char* WIFI_PASSWORD  = "YOUR_WIFI_PASSWORD";
const char* OPENAI_API_KEY = "YOUR_OPENAI_API_KEY";

// ========== MODELS ==========
const char* STT_MODEL  = "gpt-transcribe";
const char* CHAT_MODEL = "gpt-6-luna";
const char* TTS_MODEL  = "gpt-4o-mini-tts";  // shuts down 6 Jan 2027

// ========== PINS ==========
#define MIC_BCLK 26
#define MIC_WS   25
#define MIC_DATA 34

#define AMP_BCLK 14
#define AMP_LRC  21   // Moved from GPIO 27 -> 21 to avoid conflict with SPI_MOSI (27)
#define AMP_DIN  22

#define TALK_BUTTON 33

// ========== TFT DISPLAY PINS (ST7789 - LifeLine TX Config) ==========
#define SPI_SCK  5
#define SPI_MISO 17
#define SPI_MOSI 27
#define TFT_CS   16
#define TFT_DC   4
#define TFT_RST  2

#define NATIVE_WIDTH    240
#define NATIVE_HEIGHT   320
#define SCREEN_ROTATION 1

// ========== AUDIO ==========
#define MIC_RATE 16000
#define TTS_RATE 24000
#define RECORD_SECONDS 3
#define MIC_SAMPLES (MIC_RATE * RECORD_SECONDS)

// Audio is stored in small blocks: one 96 KB block often fails on ESP32
#define BLOCK_SAMPLES 2000
#define BLOCK_BYTES   (BLOCK_SAMPLES * 2)
#define BLOCK_COUNT   (MIC_SAMPLES / BLOCK_SAMPLES)

int16_t* audioBlocks[BLOCK_COUNT];

Adafruit_ST7789 tft = Adafruit_ST7789(&SPI, TFT_CS, TFT_DC, TFT_RST);

// ========== DISPLAY ==========
void initDisplay() {
  pinMode(TFT_CS, OUTPUT);
  digitalWrite(TFT_CS, HIGH);

  SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI);

  if (TFT_RST >= 0) {
    pinMode(TFT_RST, OUTPUT);
    digitalWrite(TFT_RST, HIGH);
    delay(10);
    digitalWrite(TFT_RST, LOW);
    delay(10);
    digitalWrite(TFT_RST, HIGH);
    delay(50);
  }

  tft.init(NATIVE_WIDTH, NATIVE_HEIGHT);
  tft.setRotation(SCREEN_ROTATION);
  tft.fillScreen(ST77XX_BLACK);
}

void showScreen(const String& status, const String& message = "") {
  tft.fillScreen(ST77XX_BLACK);
  tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  tft.setTextWrap(true);

  tft.setTextSize(3);
  tft.setCursor(25, 15);
  tft.println("NEPOLO AI");
  tft.drawFastHLine(15, 50, tft.width() - 30, ST77XX_WHITE);

  tft.setTextSize(2);
  tft.setCursor(20, 70);
  tft.println(status);

  tft.setTextSize(1);
  tft.setCursor(0, 110);
  tft.println(message);

  tft.fillRect(0, tft.height() - 20, tft.width(), 20, ST77XX_BLACK);
  tft.setCursor(20, tft.height() - 14);
  tft.print("CREATION OF RYZE X");
}

// ========== WIFI ==========
void connectWiFi() {
  showScreen("CONNECTING", "Connecting to WiFi...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
}

// ========== I2S SETUP ==========
bool setupI2S(i2s_port_t port, bool isMic) {
  i2s_config_t config = {};
  config.mode = (i2s_mode_t)(I2S_MODE_MASTER |
                             (isMic ? I2S_MODE_RX : I2S_MODE_TX));
  config.sample_rate = isMic ? MIC_RATE : TTS_RATE;
  config.bits_per_sample = isMic ? I2S_BITS_PER_SAMPLE_32BIT
                                 : I2S_BITS_PER_SAMPLE_16BIT;
  config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  config.dma_buf_count = 8;
  config.dma_buf_len = 256;
  config.tx_desc_auto_clear = !isMic;

  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = isMic ? MIC_BCLK : AMP_BCLK;
  pins.ws_io_num = isMic ? MIC_WS : AMP_LRC;
  pins.data_out_num = isMic ? I2S_PIN_NO_CHANGE : AMP_DIN;
  pins.data_in_num = isMic ? MIC_DATA : I2S_PIN_NO_CHANGE;

  if (i2s_driver_install(port, &config, 0, NULL) != ESP_OK) return false;
  if (i2s_set_pin(port, &pins) != ESP_OK) return false;
  i2s_zero_dma_buffer(port);
  return true;
}

// ========== RECORD ==========
bool recordAudio() {
  static int32_t raw[512];
  size_t bytesRead = 0;

  showScreen("LISTENING", "NEPOLO is listening...");

  // Throw away old sound left in the DMA buffers
  for (int i = 0; i < 4; i++) {
    i2s_read(I2S_NUM_0, raw, sizeof(raw), &bytesRead, pdMS_TO_TICKS(1000));
  }

  int total = 0;
  while (total < MIC_SAMPLES) {
    esp_err_t result = i2s_read(I2S_NUM_0, raw, sizeof(raw),
                                &bytesRead, pdMS_TO_TICKS(1000));
    if (result != ESP_OK || bytesRead == 0) return false;

    int count = bytesRead / sizeof(int32_t);
    for (int i = 0; i < count && total < MIC_SAMPLES; i++, total++) {
      int32_t sample = constrain(raw[i] >> 14, -32768, 32767);
      audioBlocks[total / BLOCK_SAMPLES][total % BLOCK_SAMPLES] = sample;
    }
  }
  return true;
}

// ========== UPLOAD STREAM (no copy of the audio) ==========
void put16(uint8_t* p, uint16_t v) { memcpy(p, &v, 2); }
void put32(uint8_t* p, uint32_t v) { memcpy(p, &v, 4); }

class UploadBody : public Stream {
public:
  UploadBody(const String& h, const String& t) : head(h), tail(t) {
    uint32_t dataSize = MIC_SAMPLES * 2;
    memcpy(wav, "RIFF", 4);
    put32(wav + 4, 36 + dataSize);
    memcpy(wav + 8, "WAVEfmt ", 8);
    put32(wav + 16, 16);
    put16(wav + 20, 1);
    put16(wav + 22, 1);
    put32(wav + 24, MIC_RATE);
    put32(wav + 28, MIC_RATE * 2);
    put16(wav + 32, 2);
    put16(wav + 34, 16);
    memcpy(wav + 36, "data", 4);
    put32(wav + 40, dataSize);
  }

  size_t size() const {
    return head.length() + 44 + MIC_SAMPLES * 2 + tail.length();
  }

  int available() override { return size() - pos; }
  int peek() override { return pos < size() ? byteRun(pos, nullptr)[0] : -1; }

  int read() override {
    int c = peek();
    if (c >= 0) pos++;
    return c;
  }

  size_t readBytes(char* out, size_t len) override {
    size_t done = 0;
    while (done < len && pos < size()) {
      size_t run = 0;
      const uint8_t* src = byteRun(pos, &run);
      size_t n = min(run, len - done);
      memcpy(out + done, src, n);
      done += n;
      pos += n;
    }
    return done;
  }

  size_t write(uint8_t) override { return 0; }
  void flush() {}

private:
  // Returns the data at position p and how many bytes follow it
  const uint8_t* byteRun(size_t p, size_t* run) {
    const uint8_t* src;
    size_t left;

    if (p < head.length()) {
      src = (const uint8_t*)head.c_str() + p;
      left = head.length() - p;
    } else if ((p -= head.length()) < 44) {
      src = wav + p;
      left = 44 - p;
    } else if ((p -= 44) < MIC_SAMPLES * 2) {
      src = (const uint8_t*)audioBlocks[p / BLOCK_BYTES] + p % BLOCK_BYTES;
      left = BLOCK_BYTES - p % BLOCK_BYTES;
    } else {
      p -= MIC_SAMPLES * 2;
      src = (const uint8_t*)tail.c_str() + p;
      left = tail.length() - p;
    }

    if (run) *run = left;
    return src;
  }

  String head, tail;
  uint8_t wav[44];
  size_t pos = 0;
};

// ========== SPEAKER STREAM ==========
class SpeakerStream : public Stream {
public:
  size_t write(uint8_t b) override { return write(&b, 1); }

  size_t write(const uint8_t* data, size_t len) override {
    size_t total = len;
    // Keep 16-bit samples aligned if a packet ends mid-sample
    if (hasOdd && len) {
      uint8_t pair[2] = {odd, data[0]};
      play(pair, 2);
      data++;
      len--;
      hasOdd = false;
    }
    if (len & 1) {
      odd = data[len - 1];
      hasOdd = true;
      len--;
    }
    if (len) play(data, len);
    return total;
  }

  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() {}

private:
  void play(const uint8_t* d, size_t n) {
    size_t written = 0;
    i2s_write(I2S_NUM_1, d, n, &written, portMAX_DELAY);
  }
  uint8_t odd = 0;
  bool hasOdd = false;
};

// ========== HTTP HELPER ==========
bool beginRequest(HTTPClient& http, WiFiClientSecure& client,
                  const char* url, const String& contentType) {
  client.setInsecure();  // Prototype only; use a root certificate later
  if (!http.begin(client, url)) return false;
  http.setTimeout(30000);
  http.addHeader("Authorization", String("Bearer ") + OPENAI_API_KEY);
  http.addHeader("Content-Type", contentType);
  return true;
}

void showApiError(const char* stage, int code, const String& body) {
  Serial.printf("%s error %d\n", stage, code);
  Serial.println(body);
  showScreen(String(stage) + " ERROR", "Code " + String(code));
}

// ========== SPEECH TO TEXT ==========
bool transcribeAudio(String& text) {
  showScreen("PROCESSING", "Converting speech to text...");

  String boundary = "----NEPOLOBoundary7MA4YWxk";
  String head =
    "--" + boundary + "\r\n"
    "Content-Disposition: form-data; name=\"model\"\r\n\r\n" +
    STT_MODEL + "\r\n"
    "--" + boundary + "\r\n"
    "Content-Disposition: form-data; name=\"file\"; filename=\"nepolo.wav\"\r\n"
    "Content-Type: audio/wav\r\n\r\n";
  String tail = "\r\n--" + boundary + "--\r\n";

  UploadBody body(head, tail);
  WiFiClientSecure client;
  HTTPClient http;

  if (!beginRequest(http, client,
                    "https://api.openai.com/v1/audio/transcriptions",
                    "multipart/form-data; boundary=" + boundary)) {
    showScreen("STT ERROR", "Cannot connect");
    return false;
  }

  int code = http.sendRequest("POST", &body, body.size());
  String response = code > 0 ? http.getString() : http.errorToString(code);
  http.end();

  JsonDocument doc;
  if (code != 200 || deserializeJson(doc, response)) {
    showApiError("STT", code, response);
    return false;
  }

  text = doc["text"] | "";
  text.trim();
  if (text.length() == 0) {
    showScreen("NO SPEECH", "Please try again");
    return false;
  }
  return true;
}

// ========== CHAT ==========
bool askOpenAI(const String& question, String& answer) {
  showScreen("THINKING", question);

  JsonDocument doc;
  doc["model"] = CHAT_MODEL;
  doc["max_completion_tokens"] = 300;
  doc["reasoning_effort"] = "none";

  JsonArray messages = doc["messages"].to<JsonArray>();

  JsonObject sys = messages.add<JsonObject>();
  sys["role"] = "system";
  sys["content"] =
    "You are NEPOLO AI, a friendly humanoid school assistant "
    "created by Ramtulsi STEM Members at Shree Ramtulasi "
    "Secondary School in Nepal. "
    "Speak naturally and clearly. "
    "You can speak English and Nepali. "
    "Keep spoken answers concise and helpful. "
    "Never pretend to know information you do not know.";

  JsonObject user = messages.add<JsonObject>();
  user["role"] = "user";
  user["content"] = question;

  String payload;
  serializeJson(doc, payload);

  WiFiClientSecure client;
  HTTPClient http;

  if (!beginRequest(http, client,
                    "https://api.openai.com/v1/chat/completions",
                    "application/json")) {
    showScreen("AI ERROR", "Cannot connect");
    return false;
  }

  int code = http.POST(payload);
  String response = code > 0 ? http.getString() : http.errorToString(code);
  http.end();

  JsonDocument result;
  if (code != 200 || deserializeJson(result, response)) {
    showApiError("AI", code, response);
    return false;
  }

  answer = result["choices"][0]["message"]["content"] | "";
  if (answer.length() == 0) {
    showApiError("AI", code, response);
    return false;
  }
  return true;
}

// ========== TEXT TO SPEECH ==========
void speakText(const String& text) {
  showScreen("SPEAKING", text);

  JsonDocument doc;
  doc["model"] = TTS_MODEL;
  doc["voice"] = "alloy";
  doc["input"] = text;
  doc["response_format"] = "pcm";
  doc["instructions"] =
    "Speak clearly, warmly and naturally. "
    "Use a friendly educational assistant voice.";

  String payload;
  serializeJson(doc, payload);

  WiFiClientSecure client;
  HTTPClient http;

  if (!beginRequest(http, client,
                    "https://api.openai.com/v1/audio/speech",
                    "application/json")) {
    showScreen("AUDIO ERROR", "Cannot connect");
    return;
  }

  int code = http.POST(payload);
  if (code != 200) {
    showApiError("TTS", code,
                 code > 0 ? http.getString() : http.errorToString(code));
    http.end();
    return;
  }

  // writeToStream removes HTTP chunk markers (they caused noise)
  SpeakerStream speaker;
  int result = http.writeToStream(&speaker);
  http.end();

  delay(200);  // let the last samples play
  i2s_zero_dma_buffer(I2S_NUM_1);

  if (result < 0) {
    showScreen("AUDIO ERROR", "Playback interrupted");
  } else {
    showScreen("READY", "Press button to talk");
  }
}

// ========== VOICE ASSISTANT ==========
void processVoice() {
  if (!recordAudio()) {
    showScreen("MIC ERROR", "Check microphone wiring");
    return;
  }

  String question, answer;

  if (!transcribeAudio(question)) return;
  Serial.println("USER: " + question);

  if (!askOpenAI(question, answer)) return;
  Serial.println("NEPOLO: " + answer);

  speakText(answer);
}

// ========== SETUP ==========
void setup() {
  Serial.begin(115200);
  pinMode(TALK_BUTTON, INPUT_PULLUP);

  initDisplay();
  showScreen("BOOTING", "NEPOLO AI V1.1");

  // Reserve audio memory before WiFi fragments the heap
  for (int i = 0; i < BLOCK_COUNT; i++) {
    audioBlocks[i] = (int16_t*)malloc(BLOCK_BYTES);
    if (!audioBlocks[i]) {
      showScreen("MEMORY ERROR", "Reduce RECORD_SECONDS");
      while (true) delay(1000);
    }
  }

  if (!setupI2S(I2S_NUM_0, true) || !setupI2S(I2S_NUM_1, false)) {
    showScreen("I2S ERROR", "Check pin settings");
    while (true) delay(1000);
  }

  connectWiFi();

  if (WiFi.status() == WL_CONNECTED) {
    showScreen("NEPOLO ONLINE", "Press button to talk");
  }
}

// ========== LOOP ==========
void loop() {
  static bool offline = false;

  if (WiFi.status() != WL_CONNECTED) {
    if (!offline) showScreen("OFFLINE", "Reconnecting WiFi...");
    offline = true;
    WiFi.reconnect();
    delay(5000);
    return;
  }

  if (offline) {
    offline = false;
    showScreen("READY", "Press button to talk");
  }

  if (digitalRead(TALK_BUTTON) == LOW) {
    delay(40);
    if (digitalRead(TALK_BUTTON) == LOW) {
      processVoice();
      while (digitalRead(TALK_BUTTON) == LOW) delay(10);
    }
  }

  delay(20);
}
