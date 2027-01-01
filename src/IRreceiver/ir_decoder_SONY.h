#if defined(DECODE_SONY)
// Sony SIRC uses pulse-width encoding, LSB first.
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

bool decodeSONYFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0, bits = 0; uint64_t v = 0;
  if (!pulseWidthSony(d, n, p, bits, v)) return false;
  r->decode_type = "SONY"; r->value = v; r->bits = bits;
  uint64_t normal = reverseBits64(v, bits);
  r->command = normal & 0x7F;
  r->address = (normal >> 7) & (bits == 15 ? 0xFF : 0x1F);
  return true;
}

#endif
