#pragma once
#include <Arduino.h>

#ifdef USE_DLNA

#include <WiFiUDP.h>

#ifndef DLNA_MAX_SERVERS
#define DLNA_MAX_SERVERS 8
#endif

struct DlnaServer {
  char location[192];
  char usn[128];
  char server[96];
  char searchTarget[96];
};

class DlnaClient {
public:
  // Sends an SSDP M-SEARCH and collects distinct MediaServer responses.
  // The caller supplies a fixed-size array; no heap allocation is needed.
  uint8_t discover(DlnaServer* servers, uint8_t capacity, uint32_t timeoutMs = 3000);

  // Resolves the ContentDirectory control URL from a device description.
  bool resolveContentDirectory(const DlnaServer& server, String& controlUrl);

private:
  bool parseResponse(char* response, DlnaServer& server);
  static bool copyHeader(const char* response, const char* name, char* out, size_t outSize);
  static String extractTag(const String& xml, const char* tag, int from = 0);
  static String resolveUrl(const String& descriptionUrl, const String& urlBase, const String& controlPath);
};

#endif // USE_DLNA
