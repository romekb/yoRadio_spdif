#pragma once
#include <Arduino.h>

#ifdef USE_DLNA

#include <WiFiUdp.h>

#ifndef DLNA_MAX_SERVERS
#define DLNA_MAX_SERVERS 8
#endif
#ifndef DLNA_PAGE_SIZE
#define DLNA_PAGE_SIZE 100
#endif

struct DlnaServer {
  char location[192];
  char usn[128];
  char server[96];
  char searchTarget[96];
};

struct DlnaEntry {
  char id[128];
  char title[160];
  char url[512];
  char mime[64];
  uint32_t size;
  bool isContainer;
};

struct DlnaBrowsePage {
  uint32_t startingIndex;
  uint32_t numberReturned;
  uint32_t totalMatches;
  uint8_t count;
  DlnaEntry entries[DLNA_PAGE_SIZE];
};

class DlnaClient {
public:
  uint8_t discover(DlnaServer* servers, uint8_t capacity, uint32_t timeoutMs = 3000);
  bool resolveContentDirectory(const DlnaServer& server, String& controlUrl);

  // Allocate page storage from PSRAM. Caller must release it with freeBrowsePage().
  DlnaBrowsePage* createBrowsePage();
  void freeBrowsePage(DlnaBrowsePage* page);

  // BrowseDirectChildren. Each call fetches at most DLNA_PAGE_SIZE entries.
  bool browse(const String& controlUrl, const String& objectId,
              uint32_t startingIndex, DlnaBrowsePage* page);

private:
  bool parseResponse(char* response, DlnaServer& server);
  static bool copyHeader(const char* response, const char* name, char* out, size_t outSize);
  static String extractTag(const String& xml, const char* tag, int from = 0);
  static String resolveUrl(const String& descriptionUrl, const String& urlBase, const String& controlPath);
};

#endif // USE_DLNA
