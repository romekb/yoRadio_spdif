#if defined(DECODE_PIONEER)
// Pioneer: two complete NEC-like 32-bit sections.
bool decodePIONEERFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0; uint64_t a = 0, b = 0;
  if (necFrame(d, n, p, 32, a) &&
      (p < n && !mark(d[p], 560) ? (++p, true) : true) &&
      necFrame(d, n, p, 32, b) && validNec32(a) && validNec32(b)) {
    r->decode_type = "PIONEER";
    r->value = (a << 32) | b; r->bits = 64;
    r->address = reverseBits64((((a >> 8) & 0xFF) << 8) | ((a >> 24) & 0xFF), 16);
    r->command = reverseBits64((((b >> 8) & 0xFF) << 8) | ((b >> 24) & 0xFF), 16);
    return true;
  }
  return false;
}

#endif
