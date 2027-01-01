#if defined(DECODE_RC5)
bool decodeRC5Frame(const uint16_t *duration, uint16_t count, decode_results *result) {
  constexpr uint32_t HALF_BIT_US = 889;
  constexpr uint8_t FRAME_BITS = 14;
  constexpr uint8_t FRAME_HALVES = FRAME_BITS * 2;

  if (count < 2) return false;

  // ESP32IRPulseKit's proven RC5 method: expand each alternating mark/space
  // duration into half-bit levels after validating each run against the
  // configured total-window tolerance around 1, 2, or 3 half-bits.
  // RC5 has no explicit leader; the first captured run is a MARK.
  bool halves[FRAME_HALVES];
  uint8_t used = 0;
  bool level = true;  // MARK first, then alternate after every run.

  for (uint16_t i = 0; i < count && used < FRAME_HALVES; ++i) {
    const uint8_t units = matchRun(duration[i], HALF_BIT_US, level);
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
  result->decode_type = rc5x ? "RC5X" : "RC5";
  result->value = raw & ~0x0800U;
  result->bits = rc5x ? 13 : 12;
  return true;
}
#else
bool decodeRC5Frame(...) {return false;}
#endif
