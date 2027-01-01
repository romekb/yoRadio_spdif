#if defined(DECODE_SHARP)
bool decodeSHARPFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0; uint64_t v = 0;
  if (!pulseDistance(d, n, p, 15, 0, 0, 260, 1820, 780, v, false) || !(v & 2))
    return false;
  r->decode_type = "SHARP"; r->value = v; r->bits = 15;
  r->address = reverseBits64(v, 15) >> 10;
  r->command = reverseBits64((v >> 2) & 0xFF, 8);
  return true;
}

#endif
