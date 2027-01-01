#if defined(DECODE_MITSUBISHI)
bool decodeMITSUBISHIFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0; uint64_t v = 0;
  if (!pulseDistance(d, n, p, 16, 0, 0, 300, 2100, 900, v)) return false;
  r->decode_type = "MITSUBISHI"; r->value = v; r->bits = 16;
  return true;
}

#endif
