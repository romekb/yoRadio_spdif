#if defined(DECODE_JVC)
bool decodeJVCFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0; uint64_t v = 0;
  if (!pulseDistance(d, n, p, 16, 8400, 4200, 525, 1725, 525, v)) return false;
  r->decode_type = "JVC"; r->value = v; r->bits = 16;
  r->address = reverseBits64(v >> 8, 8); r->command = reverseBits64(v & 0xFF, 8);
  return true;
}

#endif
