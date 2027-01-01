#if defined(DECODE_LG)
bool decodeLGFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p; uint64_t v = 0;
  for (uint16_t nb : {uint16_t(28), uint16_t(32)}) {
    p = 0;
    if (pulseDistance(d, n, p, nb, nb == 28 ? 8500 : 4500,
                      nb == 28 ? 4250 : 4450, 550, 1600, 550, v)) {
      uint64_t checkData = v >> 4;
      uint8_t checksum = 0;
      for (uint8_t k = 0; k < 4; ++k) checksum += (checkData >> (k * 4)) & 0xF;
      if (nb == 32 || (v & 0xF) == (checksum & 0xF)) {
        r->decode_type = "LG"; r->value = v; r->bits = nb;
        r->address = v >> 20; r->command = (v >> 4) & 0xFFFF;
        return true;
      }
    }
  }
  return false;
}

#endif
