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
static SemaphoreHandle_t s_browseMutex = nullptr;

static bool dlnaEnsureMutexes() {
  if (!s_pageMutex) s_pageMutex = xSemaphoreCreateMutex();
  if (!s_browseMutex) s_browseMutex = xSemaphoreCreateMutex();
  return s_pageMutex && s_browseMutex;
}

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
  if (!dlnaEnsureMutexes() ||
      xSemaphoreTake(s_browseMutex, portMAX_DELAY) != pdTRUE) return false;

  DlnaServer server{};
  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  // Starting a new selection invalidates the old server/playlist even if
  // resolving the new server later fails.
  s_serverSelected = false;
  s_controlUrl = "";
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_currentTrack = 0;
  s_pageStart = UINT32_MAX;
  DlnaBrowsePage* oldPage = s_page;
  s_page = nullptr;
  const bool valid = s_servers && index < s_serverCount;
  if (valid) server = s_servers[index];
  xSemaphoreGive(s_pageMutex);
  if (oldPage) s_client.freeBrowsePage(oldPage);
  if (!valid) {
    Serial.printf("[DLNA][SELECT] invalid server index=%u count=%u serversAllocated=%u\n",
                  (unsigned)index, (unsigned)s_serverCount, s_servers ? 1U : 0U);
    xSemaphoreGive(s_browseMutex);
    return false;
  }

#ifdef DLNA_DEBUG
  Serial.printf("[DLNA][SELECT] resolving server index=%u location='%s' usn='%s'\n",
                (unsigned)index, server.location, server.usn);
#endif
  // Description HTTP request must not hold the playlist/cache mutex.
  String controlUrl;
  if (!s_client.resolveContentDirectory(server, controlUrl)) {
    Serial.println("[DLNA][SELECT] resolveContentDirectory failed");
    xSemaphoreGive(s_browseMutex);
    return false;
  }

  DlnaBrowsePage* page = s_client.createBrowsePage();
  if (!page) {
    Serial.println("[DLNA] Browse page allocation failed");
    xSemaphoreGive(s_browseMutex);
    return false;
  }

  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    s_client.freeBrowsePage(page);
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  s_controlUrl = controlUrl;
  s_page = page;
  s_serverSelected = true;
  xSemaphoreGive(s_pageMutex);

#ifdef DLNA_DEBUG
  Serial.printf("[DLNA][SELECT] server selected; controlURL='%s'\n", controlUrl.c_str());
#endif
  xSemaphoreGive(s_browseMutex);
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
  if (!dlnaEnsureMutexes() ||
      xSemaphoreTake(s_browseMutex, portMAX_DELAY) != pdTRUE) return;
  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    xSemaphoreGive(s_browseMutex);
    return;
  }
  s_serverSelected = false;
  s_controlUrl = "";
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_currentTrack = 0;
  s_pageStart = UINT32_MAX;
  DlnaBrowsePage* oldPage = s_page;
  s_page = nullptr;
  xSemaphoreGive(s_pageMutex);
  if (oldPage) s_client.freeBrowsePage(oldPage);
  xSemaphoreGive(s_browseMutex);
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
  if (!page || !dlnaEnsureMutexes() ||
      xSemaphoreTake(s_browseMutex, portMAX_DELAY) != pdTRUE) return false;
  String controlUrl;
  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  const bool selected = s_serverSelected;
  if (selected) controlUrl = s_controlUrl;
  xSemaphoreGive(s_pageMutex);
  const bool result = selected && s_client.browse(controlUrl, "0", startingIndex, page);
  xSemaphoreGive(s_browseMutex);
  return result;
}

bool dlnaBrowseFolder(const char* objectId, DlnaBrowsePage* page, uint32_t startingIndex) {
  if (!objectId || !objectId[0] || !page || !dlnaEnsureMutexes() ||
      xSemaphoreTake(s_browseMutex, portMAX_DELAY) != pdTRUE) return false;
  String controlUrl;
  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  const bool selected = s_serverSelected;
  if (selected) controlUrl = s_controlUrl;
  xSemaphoreGive(s_pageMutex);
  const bool result = selected && s_client.browse(controlUrl, objectId, startingIndex, page);
  xSemaphoreGive(s_browseMutex);
  return result;
}

bool dlnaOpenPlaylist(const char* objectId, uint32_t& trackCount) {
  trackCount = 0;
  if (!objectId || !objectId[0] || !dlnaEnsureMutexes() ||
      xSemaphoreTake(s_browseMutex, portMAX_DELAY) != pdTRUE) return false;

  String controlUrl;
  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  const bool valid = s_serverSelected && s_controlUrl.length();
  if (valid) controlUrl = s_controlUrl;
  xSemaphoreGive(s_pageMutex);
  if (!valid) {
    Serial.printf("[DLNA][PLAYLIST] invalid open state: serverSelected=%u objectId='%s'\n",
                  s_serverSelected ? 1U : 0U, objectId);
    xSemaphoreGive(s_browseMutex);
    return false;
  }

  // Fetch into a private page. The shared cache remains readable by HTTP
  // callbacks while the server is processing this potentially slow request.
  DlnaBrowsePage* freshPage = s_client.createBrowsePage();
  if (!freshPage) {
    Serial.println("[DLNA][PLAYLIST] browse page allocation failed");
    xSemaphoreGive(s_browseMutex);
    return false;
  }
#ifdef DLNA_DEBUG
  Serial.printf("[DLNA][PLAYLIST] Browse start objectId='%s'\n", objectId);
#endif
  if (!s_client.browse(controlUrl, objectId, 0, freshPage)) {
    Serial.println("[DLNA][PLAYLIST] Browse failed");
    s_client.freeBrowsePage(freshPage);
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  if (!freshPage->numberReturned || !freshPage->count) {
#ifdef DLNA_DEBUG
    Serial.printf("[DLNA][PLAYLIST] empty Browse result: numberReturned=%lu parsed=%u total=%lu\n",
                  (unsigned long)freshPage->numberReturned, (unsigned)freshPage->count,
                  (unsigned long)freshPage->totalMatches);
#endif
    s_client.freeBrowsePage(freshPage);
    xSemaphoreGive(s_browseMutex);
    return false;
  }

  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    s_client.freeBrowsePage(freshPage);
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  if (!s_serverSelected || s_controlUrl != controlUrl) {
    xSemaphoreGive(s_pageMutex);
    s_client.freeBrowsePage(freshPage);
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  if (!s_page) {
    s_page = freshPage;
    freshPage = nullptr;
  } else {
    memcpy(s_page, freshPage, sizeof(DlnaBrowsePage));
  }
  s_playlistObjectId = objectId;
  s_currentTrack = 0;
  s_playlistTrackCount = s_page->totalMatches;
  s_pageStart = 0;
  trackCount = s_playlistTrackCount;
  const bool opened = trackCount > 0;
#ifdef DLNA_DEBUG
  Serial.printf("[DLNA] Virtual playlist opened: %lu tracks, objectId=%s\n",
                (unsigned long)s_playlistTrackCount, objectId);
#endif
  xSemaphoreGive(s_pageMutex);
  if (freshPage) s_client.freeBrowsePage(freshPage);
  xSemaphoreGive(s_browseMutex);
  return opened;
}

bool dlnaGetPlaylistTrack(uint32_t index, DlnaEntry& entry) {
  if (!dlnaEnsureMutexes() ||
      xSemaphoreTake(s_browseMutex, portMAX_DELAY) != pdTRUE) return false;

  String controlUrl;
  String objectId;
  uint32_t pageStart = (index / DLNA_PAGE_SIZE) * DLNA_PAGE_SIZE;
  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  if (!s_serverSelected || !s_playlistObjectId.length() || !s_page ||
      index >= s_playlistTrackCount) {
    xSemaphoreGive(s_pageMutex);
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  if (s_pageStart == pageStart) {
    const uint32_t offset = index - s_pageStart;
    const bool found = offset < s_page->count;
    if (found) entry = s_page->entries[offset];
    xSemaphoreGive(s_pageMutex);
    xSemaphoreGive(s_browseMutex);
    return found;
  }
  controlUrl = s_controlUrl;
  objectId = s_playlistObjectId;
  xSemaphoreGive(s_pageMutex);

  DlnaBrowsePage* freshPage = s_client.createBrowsePage();
  if (!freshPage || !s_client.browse(controlUrl, objectId, pageStart, freshPage)) {
    if (freshPage) s_client.freeBrowsePage(freshPage);
    xSemaphoreGive(s_browseMutex);
    return false;
  }

  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    s_client.freeBrowsePage(freshPage);
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  bool found = false;
  if (s_serverSelected && s_controlUrl == controlUrl &&
      s_playlistObjectId == objectId && s_page) {
    memcpy(s_page, freshPage, sizeof(DlnaBrowsePage));
    s_pageStart = pageStart;
    const uint32_t offset = index - s_pageStart;
    if (offset < s_page->count) {
      entry = s_page->entries[offset];
      found = true;
    }
  }
  xSemaphoreGive(s_pageMutex);
  s_client.freeBrowsePage(freshPage);
  xSemaphoreGive(s_browseMutex);
  return found;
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
  if (!dlnaEnsureMutexes() ||
      xSemaphoreTake(s_browseMutex, portMAX_DELAY) != pdTRUE) return false;

  String controlUrl;
  String objectId;
  uint32_t trackCount = 0;
  uint32_t currentTrack = 0;
  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  playableTrack = s_currentTrack;
  if (!s_serverSelected || !s_playlistObjectId.length() || !s_page ||
      !s_playlistTrackCount || !requestedTrack || requestedTrack > s_playlistTrackCount) {
    xSemaphoreGive(s_pageMutex);
    xSemaphoreGive(s_browseMutex);
    return false;
  }
  controlUrl = s_controlUrl;
  objectId = s_playlistObjectId;
  trackCount = s_playlistTrackCount;
  currentTrack = s_currentTrack;
  xSemaphoreGive(s_pageMutex);

  // With no previously playing item (initial restore), default to searching up.
  const bool searchUp = !currentTrack || (!forceSearchDown && requestedTrack >= currentTrack);
  uint32_t index = requestedTrack - 1;
  DlnaBrowsePage* freshPage = nullptr;
  bool result = false;

  for (uint32_t checked = 0; checked < trackCount; ++checked) {
    const uint32_t pageStart = (index / DLNA_PAGE_SIZE) * DLNA_PAGE_SIZE;
    DlnaEntry entry{};
    bool haveEntry = false;

    if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) break;
    if (!s_serverSelected || s_controlUrl != controlUrl ||
        s_playlistObjectId != objectId || s_playlistTrackCount != trackCount || !s_page) {
      xSemaphoreGive(s_pageMutex);
      break;
    }
    if (s_pageStart == pageStart) {
      const uint32_t offset = index - s_pageStart;
      if (offset < s_page->count) {
        entry = s_page->entries[offset];
        haveEntry = true;
      }
      xSemaphoreGive(s_pageMutex);
    } else {
      xSemaphoreGive(s_pageMutex);
      if (!freshPage) freshPage = s_client.createBrowsePage();
      if (!freshPage || !s_client.browse(controlUrl, objectId, pageStart, freshPage)) break;
      if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) break;
      if (s_serverSelected && s_controlUrl == controlUrl &&
          s_playlistObjectId == objectId && s_playlistTrackCount == trackCount && s_page) {
        memcpy(s_page, freshPage, sizeof(DlnaBrowsePage));
        s_pageStart = pageStart;
        const uint32_t offset = index - s_pageStart;
        if (offset < s_page->count) {
          entry = s_page->entries[offset];
          haveEntry = true;
        }
      }
      xSemaphoreGive(s_pageMutex);
    }

    if (haveEntry && dlnaIsPlayableEntry(entry)) {
      playableTrack = index + 1;
      result = true;
      break;
    }
    if (searchUp) index = (index + 1) % trackCount;
    else index = index ? index - 1 : trackCount - 1;
  }

  if (freshPage) s_client.freeBrowsePage(freshPage);
  xSemaphoreGive(s_browseMutex);
  return result;
}

void dlnaMarkTrackPlaying(uint32_t track) {
  if (!track || !s_pageMutex ||
      xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) return;
  if (track <= s_playlistTrackCount) s_currentTrack = track;
  xSemaphoreGive(s_pageMutex);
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
  if (!dlnaEnsureMutexes() ||
      xSemaphoreTake(s_browseMutex, portMAX_DELAY) != pdTRUE) return;
  if (xSemaphoreTake(s_pageMutex, portMAX_DELAY) != pdTRUE) {
    xSemaphoreGive(s_browseMutex);
    return;
  }
  s_playlistObjectId = "";
  s_playlistTrackCount = 0;
  s_currentTrack = 0;
  s_pageStart = UINT32_MAX;
  DlnaBrowsePage* oldPage = s_page;
  s_page = nullptr;
  xSemaphoreGive(s_pageMutex);
  if (oldPage) s_client.freeBrowsePage(oldPage);
  xSemaphoreGive(s_browseMutex);
}

uint32_t dlnaPlaylistTrackCount() {
  return s_playlistTrackCount;
}

const char* dlnaPlaylistObjectId() {
  return s_playlistObjectId.c_str();
}

#endif // USE_DLNA
