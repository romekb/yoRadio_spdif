#if defined(DECODE_DENON)
bool decodeDENONFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0; uint64_t v = 0;
  // Denon Kaseikyo variant.
  if (pulseDistance(d, n, p, 48, 3456, 1728, 432, 1296, 432, v) &&
      (v >> 32) == 0x2A4C) {
    r->decode_type = "DENON"; r->value = v; r->bits = 48;
    r->address = v >> 32; r->command = v & 0xFFFFFFFF;
    return true;
  }
  // Legacy Denon shares the 15-bit timing with Sharp; bit 1 is clear.
  p = 0;
  if (!pulseDistance(d, n, p, 15, 0, 0, 260, 1820, 780, v, false) || (v & 2))
    return false;
  r->decode_type = "DENON"; r->value = v; r->bits = 15;
  r->address = reverseBits64(v, 15) >> 10;
  r->command = reverseBits64((v >> 2) & 0xFF, 8);
  return true;
}

#endif
