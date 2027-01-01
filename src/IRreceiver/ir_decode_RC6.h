#if defined(DECODE_RC6)
bool decodeRC6Frame(const uint16_t *duration, uint16_t count, decode_results *result) {
  constexpr uint32_t TICK_US = 444;
  constexpr uint8_t DATA_BITS = 20;
  constexpr uint8_t TOGGLE_BIT = 3;

  if (count < 4) return false;

  // RC6 leader: 6T MARK followed by 2T SPACE.
  if (!mark(duration[0], 2664) || !space(duration[1], 888))
    return false;

  // Expand the remaining MARK/SPACE runs into individual 444 us levels.
  // Runs can span multiple ticks, including the double-width toggle bit.
  uint16_t pos = 2;
  uint8_t used = 0;

  auto nextLevel = [&](bool finalSpace = false) -> int8_t {
    if (pos >= count) return finalSpace ? 0 : -1;

    const int8_t level = (pos & 1) ? 0 : 1;  // MARK first, then SPACE.
    const uint32_t units =
        (static_cast<uint32_t>(duration[pos]) + TICK_US / 2) / TICK_US;
    // The final idle SPACE may be merged into the last data SPACE by RMT.
    if (units < 1 || units > 3) {
      if (finalSpace && pos == count - 1 && level == 0) {
        ++pos;
        used = 0;
        return 0;
      }
      return -1;
    }

    if (++used >= units) {
      used = 0;
      ++pos;
    }
    return level;
  };

  // Start bit is fixed: MARK -> SPACE (logical 1).
  if (nextLevel() != 1 || nextLevel() != 0) return false;

  uint64_t value = 0;
  for (uint8_t bit = 0; bit < DATA_BITS; ++bit) {
    int8_t first = nextLevel();
    if (first < 0) return false;

    // The fourth data bit is the double-width toggle bit:
    // both halves must retain their respective levels for 2T.
    if (bit == TOGGLE_BIT) {
      if (nextLevel() != first) return false;
    }

    int8_t second = nextLevel(bit == DATA_BITS - 1);
    if (second < 0) return false;

    if (bit == TOGGLE_BIT) {
      if (nextLevel() != second) return false;
    }

    if (first == second) return false;

    // RC6 polarity is opposite to RC5: MARK -> SPACE is logical 1.
    value = (value << 1) | (first == 1);
  }

  result->decode_type = "RC6";
  result->value = value;
  result->bits = DATA_BITS;
  return true;
}
#else
bool decodeRC6Frame(...) {return false;}
#endif
