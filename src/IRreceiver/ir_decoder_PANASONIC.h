#if defined(DECODE_PANASONIC)
bool decodePANASONICFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0; uint64_t v = 0;
  if (!pulseDistance(d, n, p, 48, 3456, 1728, 432, 1296, 432, v)) return false;
  if ((v >> 32) != 0x4004 ||
      static_cast<uint8_t>(v) != static_cast<uint8_t>((v >> 16) ^ (v >> 8) ^ (v >> 24)))
    return false;
  r->decode_type = "PANASONIC"; r->value = v; r->bits = 48;
  r->address = v >> 32; r->command = v & 0xFFFFFFFF;
  return true;
}

#endif
