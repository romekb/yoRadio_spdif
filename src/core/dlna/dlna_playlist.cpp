#include "../options.h"
#ifdef USE_DLNA

#include "dlna_playlist.h"
#include <string.h>

static DlnaClient s_client;
static DlnaServer s_servers[DLNA_MAX_SERVERS];
static uint8_t s_serverCount = 0;
static bool s_serverSelected = false;
static String s_controlUrl;
static String s_playlistObjectId;
static uint32_t s_playlistTrackCount = 0;
static DlnaBrowsePage* s_page = nullptr;
static uint32_t s_pageStart = UINT32_MAX;

uint8_t dlnaDiscoverServers(uint32_t timeoutMs) {
  s_serverSelected = false;
  s_controlUrl = "";
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_pageStart = UINT32_MAX;
  if (s_page) {
    s_client.freeBrowsePage(s_page);
    s_page = nullptr;
  }
  s_serverCount = s_client.discover(s_servers, DLNA_MAX_SERVERS, timeoutMs);
  return s_serverCount;
}

uint8_t dlnaServerCount() {
  return s_serverCount;
}

const DlnaServer* dlnaServerAt(uint8_t index) {
  return index < s_serverCount ? &s_servers[index] : nullptr;
}

bool dlnaSelectServer(uint8_t index) {
  s_serverSelected = false;
  s_controlUrl = "";
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_pageStart = UINT32_MAX;
  if (s_page) {
    s_client.freeBrowsePage(s_page);
    s_page = nullptr;
  }
  if (index >= s_serverCount) return false;

  if (!s_client.resolveContentDirectory(s_servers[index], s_controlUrl)) {
    s_controlUrl = "";
    return false;
  }

  if (!s_page) s_page = s_client.createBrowsePage();
  if (!s_page) {
    s_controlUrl = "";
    Serial.println("[DLNA] Browse page allocation failed");
    return false;
  }

  s_serverSelected = true;
  return true;
}

void dlnaDisconnectServer() {
  s_serverSelected = false;
  s_controlUrl = "";
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_pageStart = UINT32_MAX;
  if (s_page) {
    s_client.freeBrowsePage(s_page);
    s_page = nullptr;
  }
}

bool dlnaServerSelected() {
  return s_serverSelected;
}

DlnaBrowsePage* dlnaCreateBrowsePage() {
  return s_client.createBrowsePage();
}

void dlnaFreeBrowsePage(DlnaBrowsePage* page) {
  s_client.freeBrowsePage(page);
}

bool dlnaBrowseRoot(DlnaBrowsePage* page, uint32_t startingIndex) {
  return s_serverSelected && s_client.browse(s_controlUrl, "0", startingIndex, page);
}

bool dlnaBrowseFolder(const char* objectId, DlnaBrowsePage* page, uint32_t startingIndex) {
  if (!s_serverSelected || !objectId || !objectId[0] || !page) return false;
  return s_client.browse(s_controlUrl, objectId, startingIndex, page);
}

bool dlnaOpenPlaylist(const char* objectId, uint32_t& trackCount) {
  trackCount = 0;
  if (!s_serverSelected || !objectId || !objectId[0]) return false;
  if (!s_page) s_page = s_client.createBrowsePage();
  if (!s_page) return false;

  if (!s_client.browse(s_controlUrl, objectId, 0, s_page)) return false;
  if (!s_page->numberReturned || !s_page->count) return false;

  // A folder-as-playlist has a direct sequence of tracks. Nested containers
  // are intentionally not flattened into a recursive NAS-wide index.
  for (uint8_t i = 0; i < s_page->count; ++i) {
    if (s_page->entries[i].isContainer) {
      Serial.println("[DLNA] Selected folder contains subfolders; choose a folder containing tracks");
      return false;
    }
  }

  s_playlistObjectId = objectId;
  s_playlistTrackCount = s_page->totalMatches;
  s_pageStart = 0;
  trackCount = s_playlistTrackCount;
  Serial.printf("[DLNA] Virtual playlist opened: %lu tracks, objectId=%s\n",
                (unsigned long)s_playlistTrackCount, objectId);
  return s_playlistTrackCount > 0;
}

bool dlnaGetPlaylistTrack(uint32_t index, DlnaEntry& entry) {
  if (!s_serverSelected || !s_playlistObjectId.length() || !s_page ||
      index >= s_playlistTrackCount) return false;

  uint32_t pageStart = (index / DLNA_PAGE_SIZE) * DLNA_PAGE_SIZE;
  if (s_pageStart != pageStart) {
    if (!s_client.browse(s_controlUrl, s_playlistObjectId, pageStart, s_page)) return false;
    s_pageStart = pageStart;
  }

  uint32_t offset = index - s_pageStart;
  if (offset >= s_page->count || s_page->entries[offset].isContainer || !s_page->entries[offset].url[0]) return false;
  entry = s_page->entries[offset];
  return true;
}

void dlnaClosePlaylist() {
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_pageStart = UINT32_MAX;
  if (s_page) {
    s_client.freeBrowsePage(s_page);
    s_page = nullptr;
  }
}

uint32_t dlnaPlaylistTrackCount() {
  return s_playlistTrackCount;
}

const char* dlnaPlaylistObjectId() {
  return s_playlistObjectId.c_str();
}

#endif // USE_DLNA
