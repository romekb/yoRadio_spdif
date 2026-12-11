#include "../core/options.h"
#ifdef USE_DLNA

#include "dlna_playlist.h"
#include "../core/config.h"
#include <string.h>
#include <strings.h>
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
static uint32_t s_currentTrack = 0;
static SemaphoreHandle_t s_pageMutex = nullptr;

void dlnaLoadResumeState(DlnaResumeState& state) {
  memset(&state, 0, sizeof(state));
  strlcpy(state.serverUsn, config.store.dlnaServerUsn, sizeof(state.serverUsn));
  strlcpy(state.serverLocation, config.store.dlnaServerLocation, sizeof(state.serverLocation));
  strlcpy(state.playlistObjectId, config.store.dlnaPlaylistObjectId, sizeof(state.playlistObjectId));
  state.lastTrack = config.store.dlnaLastTrack ? config.store.dlnaLastTrack : 1;
}

void dlnaSaveResumeServer(const DlnaServer& server) {
  config.saveValue(config.store.dlnaServerUsn, server.usn, sizeof(config.store.dlnaServerUsn), false);
  config.saveValue(config.store.dlnaServerLocation, server.location, sizeof(config.store.dlnaServerLocation), false);
  // A playlist object ID is scoped to its server; invalidate the old one.
  config.saveValue(config.store.dlnaPlaylistObjectId, "", sizeof(config.store.dlnaPlaylistObjectId), false);
  config.saveValue(&config.store.dlnaLastTrack, (uint16_t)1, false);
  EEPROM.commit();
}

void dlnaSaveResumePlaylist(const char* objectId, uint16_t track) {
  config.saveValue(config.store.dlnaPlaylistObjectId,
                   objectId && objectId[0] ? objectId : "",
                   sizeof(config.store.dlnaPlaylistObjectId), false);
  config.saveValue(&config.store.dlnaLastTrack, (uint16_t)(track ? track : 1), false);
  EEPROM.commit();
}

void dlnaSaveResumeTrack(uint16_t track) {
  if (config.store.dlnaPlaylistObjectId[0])
    config.saveValue(&config.store.dlnaLastTrack, (uint16_t)(track ? track : 1));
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
  s_currentTrack = 0;
  s_pageStart = UINT32_MAX;
  if (s_page) {
    s_client.freeBrowsePage(s_page);
    s_page = nullptr;
  }
  if (!s_servers || index >= s_serverCount) {
    Serial.printf("[DLNA][SELECT] invalid server index=%u count=%u serversAllocated=%u\n",
                  (unsigned)index, (unsigned)s_serverCount, s_servers ? 1U : 0U);
    if (s_pageMutex) xSemaphoreGive(s_pageMutex);
    return false;
  }
#ifdef DLNA_DEBUG      
  Serial.printf("[DLNA][SELECT] resolving server index=%u location='%s' usn='%s'\n",
                (unsigned)index, s_servers[index].location, s_servers[index].usn);
#endif                
  if (!s_client.resolveContentDirectory(s_servers[index], s_controlUrl)) {
    Serial.println("[DLNA][SELECT] resolveContentDirectory failed");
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
#ifdef DLNA_DEBUG      
  Serial.printf("[DLNA][SELECT] server selected; controlURL='%s'\n", s_controlUrl.c_str());
#endif  
  if (s_pageMutex) xSemaphoreGive(s_pageMutex);
  return true;
}

bool dlnaSelectServerDirect(const DlnaServer& server) {
  if (!server.location[0]) return false;
  if (!s_servers) {
    s_servers = (DlnaServer*)heap_caps_malloc(
        DLNA_MAX_SERVERS * sizeof(DlnaServer), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_servers) {
      Serial.println("[DLNA][SELECT] direct server table allocation failed");
      return false;
    }
  }
  s_servers[0] = server;
  s_serverCount = 1;
#ifdef DLNA_DEBUG      
  Serial.printf("[DLNA][SELECT] trying saved server directly: LOCATION='%s' USN='%s'\n",
                server.location, server.usn);
#endif                
  return dlnaSelectServer(0);
}

void dlnaDisconnectServer() {
  if (s_pageMutex && xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) return;
  s_serverSelected = false;
  s_controlUrl = "";
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_currentTrack = 0;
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
  if (!s_pageMutex) {
    Serial.println("[DLNA][PLAYLIST] mutex creation failed");
    return false;
  }
  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    Serial.println("[DLNA][PLAYLIST] mutex acquisition failed");
    return false;
  }
  if (!s_serverSelected || !objectId || !objectId[0]) {
    Serial.printf("[DLNA][PLAYLIST] invalid open state: serverSelected=%u objectId='%s'\n",
                  s_serverSelected ? 1U : 0U, objectId ? objectId : "(null)");
    xSemaphoreGive(s_pageMutex);
    return false;
  }
  if (!s_page) s_page = s_client.createBrowsePage();
  if (!s_page) {
    Serial.println("[DLNA][PLAYLIST] browse page allocation failed");
    xSemaphoreGive(s_pageMutex);
    return false;
  }

#ifdef DLNA_DEBUG      
  Serial.printf("[DLNA][PLAYLIST] Browse start objectId='%s'\n", objectId);
#endif  
  if (!s_client.browse(s_controlUrl, objectId, 0, s_page)) {
    Serial.println("[DLNA][PLAYLIST] Browse failed");
    xSemaphoreGive(s_pageMutex);
    return false;
  }
  if (!s_page->numberReturned || !s_page->count) {
#ifdef DLNA_DEBUG      
    Serial.printf("[DLNA][PLAYLIST] empty Browse result: numberReturned=%lu parsed=%u total=%lu\n",
                  (unsigned long)s_page->numberReturned, (unsigned)s_page->count,
                  (unsigned long)s_page->totalMatches);
#endif                  
    xSemaphoreGive(s_pageMutex);
    return false;
  }

  // Preserve the server's complete object order. Containers and unsupported
  // resources remain in the playlist index and are skipped only at playback.
  s_playlistObjectId = objectId;
  s_currentTrack = 0;
  s_playlistTrackCount = s_page->totalMatches;
  s_pageStart = 0;
  trackCount = s_playlistTrackCount;
#ifdef DLNA_DEBUG      
  Serial.printf("[DLNA] Virtual playlist opened: %lu tracks, objectId=%s\n",
                (unsigned long)s_playlistTrackCount, objectId);
#endif                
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
  if (offset >= s_page->count) {
    xSemaphoreGive(s_pageMutex);
    return false;
  }
  entry = s_page->entries[offset];
  xSemaphoreGive(s_pageMutex);
  return true;
}

static bool dlnaIsPlayableEntry(const DlnaEntry& entry) {
  if (entry.isContainer || !entry.url[0]) return false;
  if (!strcasecmp(entry.mime, "audio/mpeg") ||
      !strcasecmp(entry.mime, "audio/mp3") ||
      !strcasecmp(entry.mime, "audio/aac") ||
      !strcasecmp(entry.mime, "audio/aacp") ||
      !strcasecmp(entry.mime, "audio/vnd.dlna.adts") ||
      !strcasecmp(entry.mime, "audio/mp4") ||
      !strcasecmp(entry.mime, "audio/x-m4a")) return true;

  // Some servers omit or misreport the MIME type. Check the URL path,
  // excluding query parameters and fragments.
  const char* path = strrchr(entry.url, '/');
  path = path ? path + 1 : entry.url;
  const char* suffix = strpbrk(path, "?#");
  const size_t pathLength = suffix ? (size_t)(suffix - path) : strlen(path);
  const char* dot = nullptr;
  for (size_t i = 0; i < pathLength; ++i) if (path[i] == '.') dot = path + i;
  if (!dot) return false;
  const size_t extLength = pathLength - (size_t)(dot - path);
  return (extLength == 4 || extLength == 5) &&
         (!strncasecmp(dot, ".mp3", 4) || !strncasecmp(dot, ".aac", 4) ||
          !strncasecmp(dot, ".m4a", 4) || !strncasecmp(dot, ".flac", 4));
}

bool dlnaFindPlayableTrack(uint32_t requestedTrack, uint32_t& playableTrack, bool forceSearchDown) {
  playableTrack = s_currentTrack;
  if (!s_pageMutex) s_pageMutex = xSemaphoreCreateMutex();
  if (!s_pageMutex || xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) return false;
  if (!s_serverSelected || !s_playlistObjectId.length() || !s_page ||
      !s_playlistTrackCount || !requestedTrack || requestedTrack > s_playlistTrackCount) {
    xSemaphoreGive(s_pageMutex);
    return false;
  }

  // With no previously playing item (initial restore), default to searching up.
  const bool searchUp = !s_currentTrack || (!forceSearchDown && requestedTrack >= s_currentTrack);
  uint32_t index = requestedTrack - 1;
  for (uint32_t checked = 0; checked < s_playlistTrackCount; ++checked) {
    const uint32_t pageStart = (index / DLNA_PAGE_SIZE) * DLNA_PAGE_SIZE;
    if (s_pageStart != pageStart) {
      if (!s_client.browse(s_controlUrl, s_playlistObjectId, pageStart, s_page)) {
        xSemaphoreGive(s_pageMutex);
        return false;
      }
      s_pageStart = pageStart;
    }

    const uint32_t offset = index - s_pageStart;
    if (offset < s_page->count && dlnaIsPlayableEntry(s_page->entries[offset])) {
      playableTrack = index + 1;
      xSemaphoreGive(s_pageMutex);
      return true;
    }

    if (searchUp) index = (index + 1) % s_playlistTrackCount;
    else index = index ? index - 1 : s_playlistTrackCount - 1;
  }
  xSemaphoreGive(s_pageMutex);
  return false;
}

void dlnaMarkTrackPlaying(uint32_t track) {
  if (!track || track > s_playlistTrackCount) return;
  s_currentTrack = track;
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
  if (offset >= s_page->count) {
    xSemaphoreGive(s_pageMutex);
    return false;
  }
  strlcpy(title, s_page->entries[offset].title, titleSize);
  xSemaphoreGive(s_pageMutex);
  return true;
}

bool dlnaGetCachedPlaylistTitleBlocking(uint32_t index, char* title, size_t titleSize) {
  if (!title || !titleSize || !s_pageMutex ||
      xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) return false;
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
  if (offset >= s_page->count) {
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
  s_currentTrack = 0;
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
