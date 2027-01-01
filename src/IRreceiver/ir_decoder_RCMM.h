#if defined(DECODE_RCMM)
bool decodeRCMMFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0; uint64_t v = 0; uint16_t bits = 0;
  if (p + 2 >= n || !mark(d[p++], 416) || !space(d[p++], 277)) return false;
  while (p + 1 < n && bits < 32) {
    if (!mark(d[p++], 166)) break;
    uint32_t s = d[p++];
    uint8_t sym = space(s, 277) ? 0 : space(s, 444) ? 1 :
                  space(s, 611, 12) ? 2 : space(s, 777, 12) ? 3 : 255;
    if (sym == 255) break;
    v = (v << 2) | sym; bits += 2;
  }
  if ((bits != 12 && bits != 24 && bits != 32) || p >= n || !mark(d[p], 166))
    return false;
  r->decode_type = "RCMM"; r->value = v; r->bits = bits;
  return true;
}

#endif
