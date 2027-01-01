#include "IRreceiver.h"
#include <driver/rmt_rx.h>
#include <soc/soc_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <algorithm>
#include <esp_heap_caps.h>
#include <string.h>

namespace {
constexpr uint32_t RX_HZ = 320000;  // 3.125 us/tick; compatible RMT divider.
uint8_t activeTolerance = 28;
constexpr uint16_t MARK_EXCESS = 50;
constexpr uint16_t MAX_DUR = 32767;
constexpr uint16_t MAX_FRAME_DURATIONS = 512;
constexpr uint8_t FRAME_POOL_SIZE = 2;

bool match(uint32_t got, uint32_t want, uint8_t tol = 0) {
  if (!got || !want) return false;
  if (!tol) tol = activeTolerance;
  uint32_t delta = got > want ? got - want : want - got;
  return delta * 100 <= want * tol;
}
bool mark(uint32_t got, uint32_t want, uint8_t tol = 0) {
  return match(got + MARK_EXCESS, want, tol);
}
bool space(uint32_t got, uint32_t want, uint8_t tol = 0) {
  return match(got > MARK_EXCESS ? got - MARK_EXCESS : got, want, tol);
}
// RC5/RC6 tolerance is the total window width: 50 means +/-25%.
bool matchWindow(uint32_t got, uint32_t want) {
  if (!got || !want) return false;
  const uint32_t delta = got > want ? got - want : want - got;
  return delta * 200 <= want * activeTolerance;
}
bool markWindow(uint32_t got, uint32_t want) {
  return matchWindow(got + MARK_EXCESS, want);
}
bool spaceWindow(uint32_t got, uint32_t want) {
  return matchWindow(got > MARK_EXCESS ? got - MARK_EXCESS : got, want);
}
uint8_t matchRun(uint32_t got, uint32_t halfBitUs, bool isMark) {
  const uint32_t adjusted = isMark ? got + MARK_EXCESS :
      (got > MARK_EXCESS ? got - MARK_EXCESS : got);
  for (uint8_t units = 1; units <= 3; ++units) {
    if (matchWindow(adjusted, halfBitUs * units)) return units;
  }
  return 0;
}
uint64_t maskBits(uint16_t n) {
  return n >= 64 ? UINT64_MAX : ((1ULL << n) - 1);
}
bool pulseDistance(const uint16_t *d, uint16_t n, uint16_t &p,
                   uint16_t bits, uint32_t hm, uint32_t hs,
                   uint32_t bm, uint32_t one, uint32_t zero,
                   uint64_t &value, bool footer = true) {
  uint16_t required = (hm ? 1 : 0) + (hs ? 1 : 0) + bits * 2;
  if (p + required > n) return false;
  if (hm && !mark(d[p++], hm)) return false;
  if (hs && !space(d[p++], hs)) return false;
  value = 0;
  for (uint16_t i = 0; i < bits; ++i) {
    if (!mark(d[p++], bm)) return false;
    value <<= 1;
    if (space(d[p], one)) value |= 1;
    else if (!space(d[p], zero)) return false;
    ++p;
  }
  if (footer) {
    if (p < n && !mark(d[p], bm)) return false;
    if (p < n) ++p;
  }
  return true;
}
bool necFrame(const uint16_t *d, uint16_t n, uint16_t &p,
              uint16_t bits, uint64_t &v, bool repeatOK = false) {
  if (p + 2 <= n && mark(d[p], 9000) && space(d[p + 1], 4500)) {
    p += 2;
    return pulseDistance(d, n, p, bits, 0, 0, 560, 1690, 560, v);
  }
  if (repeatOK && p + 3 <= n && mark(d[p], 9000) &&
      space(d[p + 1], 2250) && mark(d[p + 2], 560)) {
    p += 3;
    v = UINT64_MAX;
    return true;
  }
  return false;
}
bool validNec32(uint64_t v) {
  uint8_t cmd = (v >> 8) & 0xFF;
  return static_cast<uint8_t>(cmd ^ 0xFF) == (v & 0xFF);
}
uint64_t reverseBits64(uint64_t v, uint16_t bits) {
  uint64_t out = 0;
  while (bits--) { out = (out << 1) | (v & 1); v >>= 1; }
  return out;
}
}  // namespace

#if defined(DECODE_RC5)
#include "ir_decode_RC5.h"
#endif
#if defined(DECODE_RC6)
#include "ir_decode_RC6.h"
#endif
#if defined(DECODE_AIWA)
#include "ir_decoder_AIWA.h"
#endif
#if defined(DECODE_PIONEER)
#include "ir_decoder_PIONEER.h"
#endif
#if defined(DECODE_NEC)
#include "ir_decoder_NEC.h"
#endif
#if defined(DECODE_BOSE)
#include "ir_decoder_BOSE.h"
#endif
#if defined(DECODE_PANASONIC)
#include "ir_decoder_PANASONIC.h"
#endif
#if defined(DECODE_SAMSUNG)
#include "ir_decoder_SAMSUNG.h"
#endif
#if defined(DECODE_LG)
#include "ir_decoder_LG.h"
#endif
#if defined(DECODE_JVC)
#include "ir_decoder_JVC.h"
#endif
#if defined(DECODE_SONY)
#include "ir_decoder_SONY.h"
#endif
#if defined(DECODE_MITSUBISHI)
#include "ir_decoder_MITSUBISHI.h"
#endif
#if defined(DECODE_RCMM)
#include "ir_decoder_RCMM.h"
#endif
#if defined(DECODE_DENON)
#include "ir_decoder_DENON.h"
#endif
#if defined(DECODE_SHARP)
#include "ir_decoder_SHARP.h"
#endif

IRrecv::IRrecv(uint16_t pin, uint16_t max_symbols, uint32_t timeout_us)
    : pin_(pin), max_symbols_(std::min<uint16_t>(max_symbols, 256)),
      timeout_us_(std::min<uint32_t>(timeout_us, 90000)) {}
IRrecv::~IRrecv() { disableIRIn(); }

void IRrecv::setTolerance(uint8_t percent) {
  activeTolerance = std::max<uint8_t>(1, std::min<uint8_t>(percent, 100));
}

bool IRrecv::enableIRIn(bool pullup) {
  if (enabled_) return true;
  if (pullup) pinMode(pin_, INPUT_PULLUP);
  rmt_rx_channel_config_t cfg = {};
  cfg.gpio_num = static_cast<gpio_num_t>(pin_);
  cfg.clk_src = RMT_CLK_SRC_DEFAULT;
  cfg.resolution_hz = RX_HZ;
  cfg.flags.invert_in = true;  // IR demodulator output is active-low.
  cfg.flags.with_dma = false;
  size_t blocks = (max_symbols_ + SOC_RMT_MEM_WORDS_PER_CHANNEL - 1) /
                  SOC_RMT_MEM_WORDS_PER_CHANNEL;
#if !defined(SOC_RMT_SUPPORT_RX_PINGPONG) || !SOC_RMT_SUPPORT_RX_PINGPONG
  blocks = std::min<size_t>(blocks, SOC_RMT_RX_CANDIDATES_PER_GROUP / 2);
#endif
  cfg.mem_block_symbols = blocks * SOC_RMT_MEM_WORDS_PER_CHANNEL;
  esp_err_t err = rmt_new_rx_channel(&cfg, &channel_);
  if (err != ESP_OK) return false;
  symbols_ = static_cast<rmt_symbol_word_t *>(
      heap_caps_malloc((max_symbols_ + 1) * sizeof(rmt_symbol_word_t),
                       MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (!symbols_) { rmt_del_channel(channel_); channel_ = nullptr; return false; }
  frame_pool_ = static_cast<Frame *>(
      heap_caps_malloc(sizeof(Frame) * FRAME_POOL_SIZE,
                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!frame_pool_) { disableIRIn(); return false; }

  queue_ = xQueueCreate(FRAME_POOL_SIZE, sizeof(Frame *));
  free_queue_ = xQueueCreate(FRAME_POOL_SIZE, sizeof(Frame *));
  if (!queue_ || !free_queue_) { disableIRIn(); return false; }
  for (uint8_t i = 0; i < FRAME_POOL_SIZE; ++i) {
    Frame *frame = &frame_pool_[i];
    xQueueSend(free_queue_, &frame, 0);
  }
  rmt_rx_event_callbacks_t cbs = {};
  cbs.on_recv_done = onReceiveDone;
  if (rmt_rx_register_event_callbacks(channel_, &cbs, this) != ESP_OK ||
      rmt_enable(channel_) != ESP_OK) { disableIRIn(); return false; }
  if (xTaskCreate(receiveTask, "IR-RMT-RX", 3072, this, 12, &task_) != pdPASS) {
    disableIRIn(); return false;
  }
  enabled_ = true;
  return armReceive();
}

bool IRrecv::armReceive() {
  rmt_receive_config_t rcfg = {};
  rcfg.signal_range_min_ns = 1000;
  rcfg.signal_range_max_ns = timeout_us_ * 1000;
  return rmt_receive(channel_, symbols_,
      (max_symbols_ + 1) * sizeof(rmt_symbol_word_t), &rcfg) == ESP_OK;
}
bool IRAM_ATTR IRrecv::onReceiveDone(rmt_channel_handle_t,
    const rmt_rx_done_event_data_t *edata, void *ctx) {
  IRrecv *self = static_cast<IRrecv *>(ctx);
  self->captured_ = edata->num_symbols;
  self->capture_ready_ = true;
  BaseType_t wake = pdFALSE;
  vTaskNotifyGiveFromISR(self->task_, &wake);
  return wake == pdTRUE;
}
void IRrecv::receiveTask(void *arg) {
  IRrecv *self = static_cast<IRrecv *>(arg);
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    size_t captured = self->captured_;
    Frame *frame = nullptr;
    if (xQueueReceive(self->free_queue_, &frame, 0) == pdTRUE) {
      frame->timestamp_ms = millis();
      size_t count = (captured < self->max_symbols_) ? captured : self->max_symbols_;
      frame->count = 0;
      const auto *s = self->symbols_;
      for (size_t i = 0; i < count && frame->count < MAX_FRAME_DURATIONS; ++i) {
        uint32_t a = (static_cast<uint64_t>(s[i].duration0) * 1000000 +
                      RX_HZ / 2) / RX_HZ;
        uint32_t b = (static_cast<uint64_t>(s[i].duration1) * 1000000 +
                      RX_HZ / 2) / RX_HZ;
        if (a && frame->count < MAX_FRAME_DURATIONS) {
          frame->duration[frame->count++] = std::min<uint32_t>(a, 65535);
        }
        if (b && frame->count < MAX_FRAME_DURATIONS) {
          frame->duration[frame->count++] = std::min<uint32_t>(b, 65535);
        }
      }
      if (frame->count) {
        if (xQueueSend(self->queue_, &frame, 0) != pdTRUE)
          xQueueSend(self->free_queue_, &frame, 0);
      } else {
        xQueueSend(self->free_queue_, &frame, 0);
      }
    }
    self->capture_ready_ = false;
    if (!self->armReceive()) vTaskDelay(1);
  }
}
void IRrecv::disableIRIn() {
  if (task_) { vTaskDelete(task_); task_ = nullptr; }
  if (channel_) {
    rmt_disable(channel_);
    rmt_del_channel(channel_);
    channel_ = nullptr;
  }
  if (queue_) { vQueueDelete(queue_); queue_ = nullptr; }
  if (free_queue_) { vQueueDelete(free_queue_); free_queue_ = nullptr; }
  if (frame_pool_) { heap_caps_free(frame_pool_); frame_pool_ = nullptr; }
  if (symbols_) { heap_caps_free(symbols_); symbols_ = nullptr; }
  enabled_ = false;
}
bool IRrecv::decode(decode_results *results) {
  if (!enabled_ || !results) return false;
  Frame *frame = nullptr;
  if (xQueueReceive(queue_, &frame, 0) != pdTRUE) return false;
  *results = decode_results{};
  const bool decoded = decodeFrame(*frame, results);
  const uint32_t now = frame->timestamp_ms;
  xQueueSend(free_queue_, &frame, 0);
  if (!decoded) return false;

  // A single NEC repeat frame can arrive immediately after a short tap.
  // Confirm a hold only after a second consecutive NEC repeat frame.
  constexpr uint64_t REPEAT_VALUE = 0x1000000000000000ULL;
  if (results->repeat) {
    if (strcmp(results->decode_type, "NEC") == 0) {
      if (now - last_nec_repeat_ms_ > 180) nec_repeat_count_ = 0;
      last_nec_repeat_ms_ = now;
      if (nec_repeat_count_++ == 0) return false;
    }
    results->value = REPEAT_VALUE;
    results->bits = 0;
    last_frame_ms_ = now;
    return true;
  }
  if (strcmp(results->decode_type, "NEC") == 0) {
    nec_repeat_count_ = 0;
    last_nec_repeat_ms_ = 0;
  }

  // Full-frame protocols may send one extra frame after a short tap.
  // Ignore the first duplicate and confirm a hold on the second one.
  const bool repeated = strcmp(last_frame_type_, results->decode_type) == 0 &&
      last_frame_value_ == results->value &&
      now - last_frame_ms_ <= 300;
  last_frame_type_ = results->decode_type;
  last_frame_value_ = results->value;
  last_frame_ms_ = now;
  if (!repeated) {
    frame_repeat_count_ = 0;
    last_frame_repeat_ms_ = 0;
    return true;
  }

  if (now - last_frame_repeat_ms_ > 300) frame_repeat_count_ = 0;
  last_frame_repeat_ms_ = now;
  if (frame_repeat_count_++ == 0) return false;

  results->value = REPEAT_VALUE;
  results->bits = 0;
  results->repeat = true;
  return true;
}

bool IRrecv::decodeFrame(const Frame &f, decode_results *r) {
  const uint16_t *d = f.duration;
  const uint16_t n = f.count;

  // Order matters: AIWA/Sanyo and Pioneer are NEC-derived formats.
#if defined(DECODE_AIWA)
  if (decodeAIWAFrame(d, n, r)) return true;
#endif
#if defined(DECODE_PIONEER)
  if (decodePIONEERFrame(d, n, r)) return true;
#endif
#if defined(DECODE_NEC)
  if (decodeNECFrame(d, n, r, last_nec_value_)) return true;
#endif
#if defined(DECODE_BOSE)
  if (decodeBOSEFrame(d, n, r)) return true;
#endif
#if defined(DECODE_PANASONIC)
  if (decodePANASONICFrame(d, n, r)) return true;
#endif
#if defined(DECODE_SAMSUNG)
  if (decodeSAMSUNGFrame(d, n, r)) return true;
#endif
#if defined(DECODE_LG)
  if (decodeLGFrame(d, n, r)) return true;
#endif
#if defined(DECODE_JVC)
  if (decodeJVCFrame(d, n, r)) return true;
#endif
#if defined(DECODE_SONY)
  if (decodeSONYFrame(d, n, r)) return true;
#endif
#if defined(DECODE_MITSUBISHI)
  if (decodeMITSUBISHIFrame(d, n, r)) return true;
#endif
#if defined(DECODE_RCMM)
  if (decodeRCMMFrame(d, n, r)) return true;
#endif
#if defined(DECODE_DENON)
  if (decodeDENONFrame(d, n, r)) return true;
#endif
#if defined(DECODE_SHARP)
  if (decodeSHARPFrame(d, n, r)) return true;
#endif
#if defined(DECODE_RC6)
  if (decodeRC6Frame(d, n, r)) return true;
#endif
#if defined(DECODE_RC5)
  if (decodeRC5Frame(d, n, r)) return true;
#endif
  return false;
}
