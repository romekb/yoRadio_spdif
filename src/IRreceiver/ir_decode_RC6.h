#if defined(DECODE_RC6)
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

bool decodeRC6Frame(const uint16_t *duration, uint16_t count, decode_results *result) {
  uint16_t p=0;
  uint64_t v = 0; 
  uint16_t bits = 0;
  if (p + 2 < count && mark(duration[p++], 2664) && space(duration[p++], 888) &&
      manchester(duration, count, p, 444, 21, v, bits)) {
    result->decode_type = IRdecode_type_t::RC6; 
    result->value = v; 
    result->bits = bits; 
    return true;
  }
  return false;
}
#else
bool decodeRC6Frame(...) {return false;}
#endif
