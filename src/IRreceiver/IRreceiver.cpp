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
constexpr uint8_t FRAME_POOL_SIZE = 4;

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
bool pulseWidthSony(const uint16_t *d, uint16_t n, uint16_t &p,
                    uint16_t &bits, uint64_t &v) {
  if (p + 2 >= n || !mark(d[p++], 2400) || !space(d[p++], 600))
    return false;
  v = 0; bits = 0;
  while (p < n && bits < 20) {
    uint32_t m = d[p++];
    if (mark(m, 1200)) v |= (1ULL << bits);
    else if (!mark(m, 600)) return false;
    ++bits;
    // The final Sony mark may be the last captured duration; there is
    // not necessarily a trailing space in the RMT buffer.
    if (p >= n || d[p] > 10000) break;
    ++p;
  }
  return bits == 12 || bits == 15 || bits == 20;
}
bool manchester(const uint16_t *d, uint16_t n, uint16_t p,
                uint32_t half_us, uint8_t maxbits, uint64_t &v,
                uint16_t &bits, bool doubleBit4 = false) {
  uint8_t levels[160]; uint16_t used = 0;
  for (; p < n && used < sizeof(levels); ++p) {
    bool isMark = (p & 1) == 0;
    uint32_t dur = d[p];
    uint16_t units = (dur + half_us / 2) / half_us;
    if (units < 1 || units > 3) break;
    for (uint16_t j = 0; j < units && used < sizeof(levels); ++j)
      levels[used++] = isMark ? 1 : 0;
  }
  uint16_t pos = 0; bits = 0; v = 0;
  while (pos + 1 < used && bits < maxbits) {
    bool a = levels[pos++], b = levels[pos++];
    if (a == b) return false;
    v = (v << 1) | (!a && b);
    ++bits;
  }
  return bits >= 12;
}

bool decodeRC5Frame(const uint16_t *duration, uint16_t count,
                    decode_results *result) {
  constexpr uint32_t HALF_BIT_US = 889;
  constexpr uint8_t FRAME_BITS = 14;
  constexpr uint8_t FRAME_HALVES = FRAME_BITS * 2;

  if (count < 2) return false;

  // ESP32IRPulseKit's proven RC5 method: expand each alternating mark/space
  // duration into half-bit levels by rounding to the nearest 889 us.
  // RC5 has no explicit leader; the first captured run is a MARK.
  bool halves[FRAME_HALVES];
  uint8_t used = 0;
  bool level = true;  // MARK first, then alternate after every run.

  for (uint16_t i = 0; i < count && used < FRAME_HALVES; ++i) {
    const uint32_t units =
        (static_cast<uint32_t>(duration[i]) + HALF_BIT_US / 2) / HALF_BIT_US;
    if (units == 0) return false;
    for (uint32_t j = 0; j < units && used < FRAME_HALVES; ++j)
      halves[used++] = level;
    level = !level;
  }

  // The initial idle SPACE is not present in the RMT capture. Insert it to
  // restore the phase of the first Manchester pair. PulseKit trims any excess
  // tail after insertion, so retain at most the first 27 captured half-bits.
  if (used > FRAME_HALVES - 1) used = FRAME_HALVES - 1;
  if (used + 2 < FRAME_HALVES) return false;
  for (uint8_t i = used; i > 0; --i) halves[i] = halves[i - 1];
  halves[0] = false;
  ++used;

  // The receiver may finish on the final MARK and omit the last SPACE half.
  if (used == FRAME_HALVES - 1) {
    halves[used] = !halves[used - 1];
    ++used;
  }
  if (used != FRAME_HALVES) return false;

  uint16_t raw = 0;
  for (uint8_t bit = 0; bit < FRAME_BITS; ++bit) {
    const bool first = halves[bit * 2];
    const bool second = halves[bit * 2 + 1];
    if (first == second) return false;
    // In RC5, logical 1 is SPACE->MARK; logical 0 is MARK->SPACE.
    raw = static_cast<uint16_t>((raw << 1) | (!first));
  }

  // First start bit must be 1. The second (field) bit distinguishes RC5
  // from RC5X: 1 = RC5, 0 = RC5X.
  if ((raw & 0x2000U) == 0) return false;
  const bool rc5x = (raw & 0x1000U) == 0;
  result->decode_type = rc5x ? IRdecode_type_t::RC5X : IRdecode_type_t::RC5;
  result->value = raw & ~0x0800U;
  result->bits = rc5x ? 13 : 12;
  return true;
}
}  // namespace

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
    if (results->decode_type == IRdecode_type_t::NEC) {
      if (now - last_nec_repeat_ms_ > 180) nec_repeat_count_ = 0;
      last_nec_repeat_ms_ = now;
      if (nec_repeat_count_++ == 0) return false;
    }
    results->value = REPEAT_VALUE;
    results->bits = 0;
    last_frame_ms_ = now;
    return true;
  }
  if (results->decode_type == IRdecode_type_t::NEC) {
    nec_repeat_count_ = 0;
    last_nec_repeat_ms_ = 0;
  }

  // Full-frame protocols may send one extra frame after a short tap.
  // Ignore the first duplicate and confirm a hold on the second one.
  const bool repeated = last_frame_type_ == results->decode_type &&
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
  uint16_t p = 0; uint64_t v = 0; uint16_t bits = 0;
  // 42-bit NEC derivatives: AIWA RC-T501 and Sanyo LC7461.
  p = 0;
  if (necFrame(d, n, p, 42, v)) {
    if ((v & 1) && ((v >> 16) & 0x3FFFFFF) == 0x1D8113F) {
      r->decode_type = IRdecode_type_t::AIWA_RC_T501;
      r->value = (v >> 1) & 0x7FFF; r->bits = 15; return true;
    }
    uint16_t addr = (v >> 29) & 0x1FFF;
    uint16_t invaddr = (v >> 16) & 0x1FFF;
    uint8_t cmd = (v >> 8) & 0xFF;
    if (static_cast<uint16_t>(addr ^ 0x1FFF) == invaddr &&
        static_cast<uint8_t>(cmd ^ 0xFF) == (v & 0xFF)) {
      r->decode_type = IRdecode_type_t::SANYO; r->value = v; r->bits = 42;
      r->address = addr; r->command = cmd; return true;
    }
  }
  // Pioneer: two complete NEC-like 32-bit sections.
  p = 0; uint64_t a = 0, b = 0;
  if (necFrame(d, n, p, 32, a) &&
      (p < n && !mark(d[p], 560) ? (++p, true) : true) &&
      necFrame(d, n, p, 32, b) &&
      validNec32(a) && validNec32(b)) {
    r->decode_type = IRdecode_type_t::PIONEER;
    r->value = (a << 32) | b; r->bits = 64;
    r->address = reverseBits64((((a >> 8) & 0xFF) << 8) | ((a >> 24) & 0xFF), 16);
    r->command = reverseBits64((((b >> 8) & 0xFF) << 8) | ((b >> 24) & 0xFF), 16);
    return true;
  }
  // Standard NEC and short repeat frame.
  p = 0;
  if (necFrame(d, n, p, 32, v, true)) {
    if (v == UINT64_MAX) {
      r->decode_type = IRdecode_type_t::NEC;
      r->value = 0x1000000000000000ULL;
      r->bits = 0;
      r->repeat = true;
      return last_nec_value_ != 0;
    }
    if (validNec32(v)) {
      r->decode_type = IRdecode_type_t::NEC; r->value = v; r->bits = 32;
      last_nec_value_ = v;
      r->command = reverseBits64((v >> 8) & 0xFF, 8);
      uint8_t a = v >> 24, ai = v >> 16;
      r->address = a == static_cast<uint8_t>(ai ^ 0xFF)
          ? reverseBits64(a, 8) : reverseBits64((v >> 16) & 0xFFFF, 16);
      return true;
    }
  }
  // Bose pulse-distance.
  p = 0;
  if (pulseDistance(d, n, p, 16, 1100, 1350, 555, 1435, 500, v)) {
    r->decode_type = IRdecode_type_t::BOSE; r->value = v; r->bits = 16; return true;
  }
  // Panasonic/Kaseikyo.
  p = 0;
  if (pulseDistance(d, n, p, 48, 3456, 1728, 432, 1296, 432, v)) {
    if ((v >> 32) == 0x4004 &&
        static_cast<uint8_t>(v) == static_cast<uint8_t>((v >> 16) ^ (v >> 8) ^ (v >> 24))) {
      r->decode_type = IRdecode_type_t::PANASONIC; r->value = v; r->bits = 48;
      r->address = v >> 32; r->command = v & 0xFFFFFFFF; return true;
    }
  }
  // Samsung 32-bit.
  p = 0;
  if (pulseDistance(d, n, p, 32, 4480, 4480, 560, 1680, 560, v)) {
    uint8_t customer = v >> 24, customer2 = v >> 16;
    uint8_t cmd = v >> 8, cmdInv = v;
    if (customer == customer2 && static_cast<uint8_t>(cmd ^ 0xFF) == cmdInv) {
      r->decode_type = IRdecode_type_t::SAMSUNG; r->value = v; r->bits = 32;
      r->address = reverseBits64(customer, 8); r->command = reverseBits64(cmd, 8); return true;
    }
  }
  // Samsung36 (16-bit header followed by 20 bits).
  p = 0; uint64_t hi = 0, lo = 0;
  if (pulseDistance(d, n, p, 16, 4515, 4438, 512, 1468, 490, hi, false) &&
      p < n && mark(d[p++], 512) && p < n && space(d[p++], 4438) &&
      pulseDistance(d, n, p, 20, 0, 0, 512, 1468, 490, lo)) {
    r->decode_type = IRdecode_type_t::SAMSUNG36; r->value = (hi << 20) | lo;
    r->bits = 36; r->address = hi; r->command = lo; return true;
  }
  // LG (28-bit) and LG32.
  for (uint16_t nb : {uint16_t(28), uint16_t(32)}) {
    p = 0;
    if (pulseDistance(d, n, p, nb, nb == 28 ? 8500 : 4500,
                      nb == 28 ? 4250 : 4450, 550, 1600, 550, v)) {
      uint64_t checkData = v >> 4;
      uint8_t checksum = 0;
      for (uint8_t k = 0; k < 4; ++k) checksum += (checkData >> (k * 4)) & 0xF;
      if (nb == 32 || (v & 0xF) == (checksum & 0xF)) {
        r->decode_type = IRdecode_type_t::LG; r->value = v; r->bits = nb;
        r->address = v >> 20; r->command = (v >> 4) & 0xFFFF; return true;
      }
    }
  }
  // JVC.
  p = 0;
  if (pulseDistance(d, n, p, 16, 8400, 4200, 525, 1725, 525, v)) {
    r->decode_type = IRdecode_type_t::JVC; r->value = v; r->bits = 16;
    r->address = reverseBits64(v >> 8, 8); r->command = reverseBits64(v & 0xFF, 8); return true;
  }
  // Sony SIRC: pulse-width, LSB first.
  p = 0;
  if (pulseWidthSony(d, n, p, bits, v)) {
    r->decode_type = IRdecode_type_t::SONY; r->value = v; r->bits = bits;
    uint64_t normal = reverseBits64(v, bits);
    r->command = normal & 0x7F; r->address = (normal >> 7) & (bits == 15 ? 0xFF : 0x1F);
    return true;
  }
  // Mitsubishi 16-bit: no header.
  p = 0;
  if (pulseDistance(d, n, p, 16, 0, 0, 300, 2100, 900, v)) {
    r->decode_type = IRdecode_type_t::MITSUBISHI; r->value = v; r->bits = 16; return true;
  }
  // DISH 16-bit.
  p = 0;
  if (pulseDistance(d, n, p, 16, 400, 6100, 400, 1700, 2800, v, false)) {
    r->decode_type = IRdecode_type_t::DISH; r->value = v; r->bits = 16; return true;
  }
  // RCMM 24-bit, two bits encoded by space length.
  p = 0;
  if (p + 2 < n && mark(d[p++], 416) && space(d[p++], 277)) {
    v = 0; bits = 0;
    while (p + 1 < n && bits < 32) {
      if (!mark(d[p++], 166)) break;
      uint32_t s = d[p++];
      uint8_t sym = space(s, 277) ? 0 : space(s, 444) ? 1 :
                    space(s, 611, 12) ? 2 : space(s, 777, 12) ? 3 : 255;
      if (sym == 255) break;
      v = (v << 2) | sym; bits += 2;
    }
    if ((bits == 12 || bits == 24 || bits == 32) && p < n && mark(d[p], 166)) {
      r->decode_type = IRdecode_type_t::RCMM; r->value = v; r->bits = bits; return true;
    }
  }
  // Denon also uses a 48-bit Kaseikyo frame with manufacturer 0x2A4C.
  p = 0;
  if (pulseDistance(d, n, p, 48, 3456, 1728, 432, 1296, 432, v) &&
      (v >> 32) == 0x2A4C) {
    r->decode_type = IRdecode_type_t::DENON; r->value = v; r->bits = 48;
    r->address = v >> 32; r->command = v & 0xFFFFFFFF; return true;
  }
  // Sharp / Denon legacy: no header, 15-bit pulse-distance.
  p = 0;
  if (pulseDistance(d, n, p, 15, 0, 0, 260, 1820, 780, v, false)) {
    if ((v & 2) == 0) {
      r->decode_type = IRdecode_type_t::DENON; r->value = v; r->bits = 15;
    } else {
      r->decode_type = IRdecode_type_t::SHARP; r->value = v; r->bits = 15;
    }
    r->address = reverseBits64(v, 15) >> 10;
    r->command = reverseBits64((v >> 2) & 0xFF, 8); return true;
  }
  // RC6 has a 6T/2T leader and must be tested before generic RC5.
  p = 0;
  if (p + 2 < n && mark(d[p++], 2664) && space(d[p++], 888) &&
      manchester(d, n, p, 444, 21, v, bits)) {
    r->decode_type = IRdecode_type_t::RC6; r->value = v; r->bits = bits; return true;
  }
  // RC5 / RC5X.
  if (decodeRC5Frame(d, n, r)) return true;

  return false;
}

const char *typeToString(IRdecode_type_t t) {
  switch (t) {
    case IRdecode_type_t::NEC: return "NEC";
    case IRdecode_type_t::RC5: return "RC5";
    case IRdecode_type_t::RC5X: return "RC5X";
    case IRdecode_type_t::RC6: return "RC6";
    case IRdecode_type_t::RCMM: return "RCMM";
    case IRdecode_type_t::SONY: return "SONY";
    case IRdecode_type_t::PANASONIC: return "PANASONIC";
    case IRdecode_type_t::JVC: return "JVC";
    case IRdecode_type_t::SAMSUNG: return "SAMSUNG";
    case IRdecode_type_t::SAMSUNG36: return "SAMSUNG36";
    case IRdecode_type_t::AIWA_RC_T501: return "AIWA";
    case IRdecode_type_t::LG: return "LG";
    case IRdecode_type_t::SANYO: return "SANYO";
    case IRdecode_type_t::MITSUBISHI: return "MITSUBISHI";
    case IRdecode_type_t::DISH: return "DISH";
    case IRdecode_type_t::SHARP: return "SHARP";
    case IRdecode_type_t::DENON: return "DENON";
    case IRdecode_type_t::PIONEER: return "PIONEER";
    case IRdecode_type_t::BOSE: return "BOSE";
    default: return "UNKNOWN";
  }
}
