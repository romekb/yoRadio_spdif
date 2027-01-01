#pragma once
#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>
#include <driver/rmt_rx.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#define DECODE_AIWA
#define DECODE_PIONEER
#define DECODE_NEC
#define DECODE_BOSE
#define DECODE_PANASONIC
#define DECODE_SAMSUNG
#define DECODE_LG
#define DECODE_JVC
#define DECODE_SONY
#define DECODE_MITSUBISHI
#define DECODE_RCMM
#define DECODE_DENON
#define DECODE_SHARP
#define DECODE_RC5
#define DECODE_RC6

struct decode_results {
  const char *decode_type = "UNKNOWN";
  uint64_t value = 0;
  uint32_t address = 0;
  uint32_t command = 0;
  uint16_t bits = 0;
  bool repeat = false;
};

class IRrecv {
 public:
  explicit IRrecv(uint16_t pin, uint16_t max_symbols = 256,
                  uint32_t timeout_us = 30000);
  ~IRrecv();
  bool enableIRIn(bool pullup = false);
  void disableIRIn();
  bool decode(decode_results *results);
  void setTolerance(uint8_t percent);
  uint16_t getBufSize() const { return max_symbols_; }
  bool isEnabled() const { return enabled_; }

 private:
  struct Frame {
    uint32_t timestamp_ms;
    uint16_t count;
    uint16_t duration[512];
  };
  static bool IRAM_ATTR onReceiveDone(rmt_channel_handle_t channel,
      const rmt_rx_done_event_data_t *edata, void *user_ctx);
  static void receiveTask(void *arg);
  bool armReceive();
  bool decodeFrame(const Frame &frame, decode_results *results);
  uint16_t pin_;
  uint16_t max_symbols_;
  uint32_t timeout_us_;
  bool enabled_ = false;
  rmt_channel_handle_t channel_ = nullptr;
  TaskHandle_t task_ = nullptr;
  QueueHandle_t queue_ = nullptr;
  QueueHandle_t free_queue_ = nullptr;
  Frame *frame_pool_ = nullptr;
  rmt_symbol_word_t *symbols_ = nullptr;
  uint64_t last_nec_value_ = 0;
  uint8_t nec_repeat_count_ = 0;
  uint32_t last_nec_repeat_ms_ = 0;
  uint8_t frame_repeat_count_ = 0;
  uint32_t last_frame_repeat_ms_ = 0;
  const char *last_frame_type_ = "UNKNOWN";
  uint64_t last_frame_value_ = 0;
  uint32_t last_frame_ms_ = 0;
  volatile size_t captured_ = 0;
  volatile bool capture_ready_ = false;
};
