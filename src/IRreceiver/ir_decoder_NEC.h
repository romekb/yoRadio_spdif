#if defined(DECODE_NEC)
bool decodeNECFrame(const uint16_t *d, uint16_t n, decode_results *r,
                   uint64_t &lastNecValue) {
  uint16_t p = 0; uint64_t v = 0;
  if (!necFrame(d, n, p, 32, v, true)) return false;
  if (v == UINT64_MAX) {
    r->decode_type = "NEC";
    r->value = 0x1000000000000000ULL;
    r->bits = 0; r->repeat = true;
    return lastNecValue != 0;
  }
  if (!validNec32(v)) return false;
  r->decode_type = "NEC"; r->value = v; r->bits = 32;
  lastNecValue = v;
uint8_t a = v >> 24, ai = v >> 16;
return true;
}

#endif
