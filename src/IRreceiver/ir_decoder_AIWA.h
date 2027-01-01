// AIWA RC-T501 and Sanyo LC7461: 42-bit NEC derivatives.
bool decodeAIWAFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0; uint64_t v = 0;
  if (!necFrame(d, n, p, 42, v)) return false;
  if ((v & 1) && ((v >> 16) & 0x3FFFFFF) == 0x1D8113F) {
    r->decode_type = IRdecode_type_t::AIWA_RC_T501;
    r->value = (v >> 1) & 0x7FFF; r->bits = 15;
    return true;
  }
  uint16_t addr = (v >> 29) & 0x1FFF;
  uint16_t invaddr = (v >> 16) & 0x1FFF;
  uint8_t cmd = (v >> 8) & 0xFF;
  if (static_cast<uint16_t>(addr ^ 0x1FFF) == invaddr &&
      static_cast<uint8_t>(cmd ^ 0xFF) == (v & 0xFF)) {
    r->decode_type = IRdecode_type_t::SANYO; r->value = v; r->bits = 42;
    r->address = addr; r->command = cmd;
    return true;
  }
  return false;
}
