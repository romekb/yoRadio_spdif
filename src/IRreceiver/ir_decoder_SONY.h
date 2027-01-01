bool decodeSONYFrame(const uint16_t *d, uint16_t n, decode_results *r) {
  uint16_t p = 0, bits = 0; uint64_t v = 0;
  if (!pulseWidthSony(d, n, p, bits, v)) return false;
  r->decode_type = IRdecode_type_t::SONY; r->value = v; r->bits = bits;
  uint64_t normal = reverseBits64(v, bits);
  r->command = normal & 0x7F;
  r->address = (normal >> 7) & (bits == 15 ? 0xFF : 0x1F);
  return true;
}
