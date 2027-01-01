#if defined(DECODE_SAMSUNG)
bool decodeSAMSUNGFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0; uint64_t v = 0;
  if (pulseDistance(d, n, p, 32, 4480, 4480, 560, 1680, 560, v)) {
    uint8_t customer = v >> 24, customer2 = v >> 16;
    uint8_t cmd = v >> 8, cmdInv = v;
    if (customer == customer2 && static_cast<uint8_t>(cmd ^ 0xFF) == cmdInv) {
      r->decode_type = "SAMSUNG"; r->value = v; r->bits = 32;
      r->address = reverseBits64(customer, 8); r->command = reverseBits64(cmd, 8);
      return true;
    }
  }
  // Samsung36: 16-bit header followed by 20 bits.
  p = 0; uint64_t hi = 0, lo = 0;
  if (pulseDistance(d, n, p, 16, 4515, 4438, 512, 1468, 490, hi, false) &&
      p < n && mark(d[p++], 512) && p < n && space(d[p++], 4438) &&
      pulseDistance(d, n, p, 20, 0, 0, 512, 1468, 490, lo)) {
    r->decode_type = "SAMSUNG36"; r->value = (hi << 20) | lo;
    r->bits = 36; r->address = hi; r->command = lo;
    return true;
  }
  return false;
}

#endif
