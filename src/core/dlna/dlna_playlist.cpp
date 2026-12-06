#include "../options.h"
#ifdef USE_DLNA

#include "dlna_playlist.h"
#include <string.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

static DlnaClient s_client;
static DlnaServer* s_servers = nullptr;
static uint8_t s_serverCount = 0;
static bool s_serverSelected = false;
static String s_controlUrl;
static String s_playlistObjectId;
static uint32_t s_playlistTrackCount = 0;
static DlnaBrowsePage* s_page = nullptr;
static uint32_t s_pageStart = UINT32_MAX;
static SemaphoreHandle_t s_pageMutex = nullptr;

static const char* DLNA_PREF_NAMESPACE = "yoradio_dlna";

void dlnaLoadResumeState(DlnaResumeState& state) {
  memset(&state, 0, sizeof(state));
  state.lastTrack = 1;
  Preferences prefs;
  if (!prefs.begin(DLNA_PREF_NAMESPACE, true)) return;
  prefs.getString("server_usn", state.serverUsn, sizeof(state.serverUsn));
  prefs.getString("server_loc", state.serverLocation, sizeof(state.serverLocation));
  prefs.getString("playlist_id", state.playlistObjectId, sizeof(state.playlistObjectId));
  state.lastTrack = prefs.getUShort("last_track", 1);
  prefs.end();
}

void dlnaSaveResumeServer(const DlnaServer& server) {
  Preferences prefs;
  if (!prefs.begin(DLNA_PREF_NAMESPACE, false)) return;
  prefs.putString("server_usn", server.usn);
  prefs.putString("server_loc", server.location);
  // A playlist object ID is scoped to its server; invalidate the old one.
  prefs.remove("playlist_id");
  prefs.putUShort("last_track", 1);
  prefs.end();
}

void dlnaSaveResumePlaylist(const char* objectId, uint16_t track) {
  Preferences prefs;
  if (!prefs.begin(DLNA_PREF_NAMESPACE, false)) return;
  if (objectId && objectId[0]) prefs.putString("playlist_id", objectId);
  else prefs.remove("playlist_id");
  prefs.putUShort("last_track", track ? track : 1);
  prefs.end();
}

void dlnaSaveResumeTrack(uint16_t track) {
  Preferences prefs;
  if (!prefs.begin(DLNA_PREF_NAMESPACE, false)) return;
  if (prefs.isKey("playlist_id")) prefs.putUShort("last_track", track ? track : 1);
  prefs.end();
}

uint8_t dlnaDiscoverServers(uint32_t timeoutMs) {
  // The server descriptors are ordinary text data, not DMA memory.
  // Allocate this table once in PSRAM to preserve scarce INTERNAL RAM.
  if (!s_servers) {
    s_servers = (DlnaServer*)heap_caps_malloc(
        DLNA_MAX_SERVERS * sizeof(DlnaServer), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_servers) {
      s_serverCount = 0;
      Serial.println("[DLNA] Server list PSRAM allocation failed");
      return 0;
    }
  }
  // Refresh the server list without invalidating an active server/folder
  // selection. Playback may continue while SSDP discovery is running.
  s_serverCount = s_client.discover(s_servers, DLNA_MAX_SERVERS, timeoutMs);
  return s_serverCount;
}

uint8_t dlnaServerCount() {
  return s_serverCount;
}

const DlnaServer* dlnaServerAt(uint8_t index) {
  return s_servers && index < s_serverCount ? &s_servers[index] : nullptr;
}

bool dlnaSelectServer(uint8_t index) {
  if (s_pageMutex && xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) return false;
  s_serverSelected = false;
  s_controlUrl = "";
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_pageStart = UINT32_MAX;
  if (s_page) {
    s_client.freeBrowsePage(s_page);
    s_page = nullptr;
  }
  if (!s_servers || index >= s_serverCount) {
    if (s_pageMutex) xSemaphoreGive(s_pageMutex);
    return false;
  }

  if (!s_client.resolveContentDirectory(s_servers[index], s_controlUrl)) {
    s_controlUrl = "";
    if (s_pageMutex) xSemaphoreGive(s_pageMutex);
    return false;
  }

  if (!s_page) s_page = s_client.createBrowsePage();
  if (!s_page) {
    s_controlUrl = "";
    Serial.println("[DLNA] Browse page allocation failed");
    if (s_pageMutex) xSemaphoreGive(s_pageMutex);
    return false;
  }

  s_serverSelected = true;
  if (s_pageMutex) xSemaphoreGive(s_pageMutex);
  return true;
}

void dlnaDisconnectServer() {
  if (s_pageMutex && xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) return;
  s_serverSelected = false;
  s_controlUrl = "";
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_pageStart = UINT32_MAX;
  if (s_page) {
    s_client.freeBrowsePage(s_page);
    s_page = nullptr;
  }
  if (s_pageMutex) xSemaphoreGive(s_pageMutex);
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
  if (!s_pageMutex) s_pageMutex = xSemaphoreCreateMutex();
  if (!s_pageMutex || xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) return false;
  if (!s_serverSelected || !objectId || !objectId[0]) { xSemaphoreGive(s_pageMutex); return false; }
  if (!s_page) s_page = s_client.createBrowsePage();
  if (!s_page) { xSemaphoreGive(s_pageMutex); return false; }

  if (!s_client.browse(s_controlUrl, objectId, 0, s_page)) { xSemaphoreGive(s_pageMutex); return false; }
  if (!s_page->numberReturned || !s_page->count) { xSemaphoreGive(s_pageMutex); return false; }

  // A folder-as-playlist has a direct sequence of tracks. Nested containers
  // are intentionally not flattened into a recursive NAS-wide index.
  for (uint8_t i = 0; i < s_page->count; ++i) {
    if (s_page->entries[i].isContainer) {
      Serial.println("[DLNA] Selected folder contains subfolders; choose a folder containing tracks");
      xSemaphoreGive(s_pageMutex);
      return false;
    }
  }

  s_playlistObjectId = objectId;
  s_playlistTrackCount = s_page->totalMatches;
  s_pageStart = 0;
  trackCount = s_playlistTrackCount;
  Serial.printf("[DLNA] Virtual playlist opened: %lu tracks, objectId=%s\n",
                (unsigned long)s_playlistTrackCount, objectId);
  const bool opened = s_playlistTrackCount > 0;
  xSemaphoreGive(s_pageMutex);
  return opened;
}

bool dlnaGetPlaylistTrack(uint32_t index, DlnaEntry& entry) {
  if (!s_pageMutex || xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) return false;
  if (!s_serverSelected || !s_playlistObjectId.length() || !s_page ||
      index >= s_playlistTrackCount) {
    xSemaphoreGive(s_pageMutex);
    return false;
  }

  uint32_t pageStart = (index / DLNA_PAGE_SIZE) * DLNA_PAGE_SIZE;
  if (s_pageStart != pageStart) {
    if (!s_client.browse(s_controlUrl, s_playlistObjectId, pageStart, s_page)) {
      xSemaphoreGive(s_pageMutex);
      return false;
    }
    s_pageStart = pageStart;
  }

  uint32_t offset = index - s_pageStart;
  if (offset >= s_page->count || s_page->entries[offset].isContainer || !s_page->entries[offset].url[0]) {
    xSemaphoreGive(s_pageMutex);
    return false;
  }
  entry = s_page->entries[offset];
  xSemaphoreGive(s_pageMutex);
  return true;
}

bool dlnaGetCachedPlaylistTitle(uint32_t index, char* title, size_t titleSize) {
  if (!title || !titleSize || !s_pageMutex ||
      xSemaphoreTake(s_pageMutex, 0) != pdTRUE) return false;
  if (!s_serverSelected || !s_playlistObjectId.length() || !s_page ||
      index >= s_playlistTrackCount) {
    xSemaphoreGive(s_pageMutex);
    return false;
  }

  const uint32_t pageStart = (index / DLNA_PAGE_SIZE) * DLNA_PAGE_SIZE;
  if (s_pageStart != pageStart) {
    xSemaphoreGive(s_pageMutex);
    return false;
  }

  const uint32_t offset = index - s_pageStart;
  if (offset >= s_page->count || s_page->entries[offset].isContainer ||
      !s_page->entries[offset].url[0]) {
    xSemaphoreGive(s_pageMutex);
    return false;
  }
  strlcpy(title, s_page->entries[offset].title, titleSize);
  xSemaphoreGive(s_pageMutex);
  return true;
}

void dlnaClosePlaylist() {
  if (s_pageMutex && xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) return;
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_pageStart = UINT32_MAX;
  if (s_page) {
    s_client.freeBrowsePage(s_page);
    s_page = nullptr;
  }
  if (s_pageMutex) xSemaphoreGive(s_pageMutex);
}

uint32_t dlnaPlaylistTrackCount() {
  return s_playlistTrackCount;
}

const char* dlnaPlaylistObjectId() {
  return s_playlistObjectId.c_str();
}

#endif // USE_DLNA
