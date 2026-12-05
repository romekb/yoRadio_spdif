#include "../options.h"
#ifdef USE_DLNA

#include "dlna_worker.h"
#include "../config.h"
#include "../display.h"
#include "../player.h"
#include "../netserver.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#ifndef DLNA_WORKER_STACK
#define DLNA_WORKER_STACK 16384
#endif
#ifndef DLNA_WORKER_QUEUE_LENGTH
#define DLNA_WORKER_QUEUE_LENGTH 4
#endif

enum DlnaJobType : uint8_t {
  DLNA_JOB_DISCOVER,
  DLNA_JOB_SELECT,
  DLNA_JOB_ROOT,
  DLNA_JOB_FOLDER,
  DLNA_JOB_OPEN,
  DLNA_JOB_TRACK_PAGE,
  DLNA_JOB_RESTORE
};

struct DlnaJob {
  DlnaJobType type;
  uint8_t serverIndex;
  uint32_t startingIndex;
  char objectId[128];
};

static QueueHandle_t s_dlnaQueue = nullptr;
static TaskHandle_t s_dlnaTask = nullptr;
static volatile uint32_t s_pendingPlaylistPage = UINT32_MAX;

static void dlnaAppendJsonString(String& output, const char* value) {
  if(!value) value = "";
  output += '"';
  for(const unsigned char* p = (const unsigned char*)value; *p; ++p) {
    if(*p == '"' || *p == '\\') {
      output += '\\';
      output += (char)*p;
    } else if(*p < 0x20) {
      char escaped[7];
      snprintf(escaped, sizeof(escaped), "\\u%04x", (unsigned)*p);
      output += escaped;
    } else {
      output += (char)*p;
    }
  }
  output += '"';
}

static void dlnaSendError(const char* message) {
  String response;
  response.reserve(160);
  response = "{\"dlna_event\":\"error\",\"message\":";
  dlnaAppendJsonString(response, message);
  response += "}";
  websocket.textAll(response.c_str());
}

static void dlnaSendServers() {
  const uint8_t count = dlnaDiscoverServers(3000);
  String response;
  response.reserve(256 + count * 320);
  response = "{\"dlna_event\":\"servers\",\"count\":";
  response += String(count);
  response += ",\"selected\":";
  response += dlnaServerSelected() ? "true" : "false";
  response += ",\"servers\":[";
  for(uint8_t i = 0; i < count; ++i) {
    const DlnaServer* server = dlnaServerAt(i);
    if(!server) continue;
    if(i) response += ',';
    response += "{\"index\":";
    response += String(i);
    response += ",\"location\":";
    dlnaAppendJsonString(response, server->location);
    response += ",\"server\":";
    dlnaAppendJsonString(response, server->server);
    response += "}";
  }
  response += "]}";
  websocket.textAll(response.c_str());
}

static bool dlnaStopPlayerForSelection() {
  if(!player.isRunning() && player.status() != PLAYING) return true;
  player.sendCommand({PR_STOP, 0});
  const uint32_t started = millis();
  while((player.isRunning() || player.status() == PLAYING) &&
        (uint32_t)(millis() - started) < 5000) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  return !player.isRunning() && player.status() != PLAYING;
}

static void dlnaSendListing(const char* objectId, uint32_t startingIndex, bool root) {
  DlnaBrowsePage* page = dlnaCreateBrowsePage();
  if(!page) {
    dlnaSendError("Brak pamięci na stronę przeglądania");
    return;
  }

  const bool ok = root ? dlnaBrowseRoot(page, startingIndex)
                       : dlnaBrowseFolder(objectId, page, startingIndex);
  if(!ok) {
    dlnaFreeBrowsePage(page);
    dlnaSendError("Błąd zapytania Browse DLNA");
    return;
  }

  String response;
  response.reserve(512 + (size_t)page->count * 360);
  response = "{\"dlna_event\":\"listing\",\"objectId\":";
  dlnaAppendJsonString(response, root ? "0" : objectId);
  response += ",\"startingIndex\":";
  response += String(page->startingIndex);
  response += ",\"numberReturned\":";
  response += String(page->numberReturned);
  response += ",\"totalMatches\":";
  response += String(page->totalMatches);
  response += ",\"entries\":[";
  for(uint8_t i = 0; i < page->count; ++i) {
    const DlnaEntry& entry = page->entries[i];
    if(i) response += ',';
    response += "{\"id\":";
    dlnaAppendJsonString(response, entry.id);
    response += ",\"title\":";
    dlnaAppendJsonString(response, entry.title);
    response += ",\"container\":";
    response += entry.isContainer ? "true" : "false";
    response += ",\"mime\":";
    dlnaAppendJsonString(response, entry.mime);
    response += "}";
  }
  response += "]}";
  dlnaFreeBrowsePage(page);
  websocket.textAll(response.c_str());
}

static void dlnaWorkerTask(void*) {
  DlnaJob job;
  for(;;) {
    if(xQueueReceive(s_dlnaQueue, &job, portMAX_DELAY) != pdTRUE) continue;
    switch(job.type) {
      case DLNA_JOB_DISCOVER:
        dlnaSendServers();
        break;
      case DLNA_JOB_SELECT:
        if(!dlnaStopPlayerForSelection()) {
          dlnaSendError("Nie udało się zatrzymać odtwarzacza przed wyborem serwera");
        } else if(!dlnaSelectServer(job.serverIndex)) {
          dlnaSendError("Nie można wybrać serwera DLNA");
        } else {
          const DlnaServer* selected = dlnaServerAt(job.serverIndex);
          if(selected) dlnaSaveResumeServer(*selected);
          dlnaSendListing("0", 0, true);
        }
        break;
      case DLNA_JOB_ROOT:
        dlnaSendListing("0", job.startingIndex, true);
        break;
      case DLNA_JOB_FOLDER:
        dlnaSendListing(job.objectId, job.startingIndex, false);
        break;
      case DLNA_JOB_OPEN: {
        if(!dlnaStopPlayerForSelection()) {
          dlnaSendError("Nie udało się zatrzymać odtwarzacza przed otwarciem playlisty");
          break;
        }
        uint32_t trackCount = 0;
        if(!dlnaOpenPlaylist(job.objectId, trackCount)) {
          dlnaSendError("Folder jest pusty albo zawiera podfoldery zamiast samych utworów");
          break;
        }
        config.lastStation(1);
        dlnaSaveResumePlaylist(job.objectId, 1);
        String response = "{\"dlna_event\":\"playlist\",\"tracks\":";
        response += String(trackCount);
        response += "}";
        websocket.textAll(response.c_str());
        player.sendCommand({PR_PLAY, 1});
        break;
      }
      case DLNA_JOB_TRACK_PAGE: {
        DlnaEntry entry{};
        const bool loaded = dlnaGetPlaylistTrack(job.startingIndex, entry);
        s_pendingPlaylistPage = UINT32_MAX;
        if(loaded) display.putRequest(NEXTSTATION, config.lastStation());
        break;
      }
      case DLNA_JOB_RESTORE: {
        DlnaResumeState state{};
        dlnaLoadResumeState(state);
        if(!state.playlistObjectId[0] || (!state.serverUsn[0] && !state.serverLocation[0])) {
          dlnaSendError("Brak zapisanego serwera lub playlisty DLNA");
          break;
        }

        int selectedIndex = -1;
        for(uint8_t attempt = 0; attempt < 3 && selectedIndex < 0; ++attempt) {
          const uint8_t count = dlnaDiscoverServers(3000);
          for(uint8_t i = 0; i < count; ++i) {
            const DlnaServer* candidate = dlnaServerAt(i);
            if(!candidate) continue;
            const bool match = state.serverUsn[0] && candidate->usn[0]
              ? strcmp(candidate->usn, state.serverUsn) == 0
              : state.serverLocation[0] && strcmp(candidate->location, state.serverLocation) == 0;
            if(match) { selectedIndex = i; break; }
          }
          if(selectedIndex < 0 && attempt < 2) vTaskDelay(pdMS_TO_TICKS(1500));
        }
        if(selectedIndex < 0) {
          dlnaSendError("Nie odnaleziono zapisanego serwera DLNA");
          break;
        }
        if(!dlnaSelectServer((uint8_t)selectedIndex)) {
          dlnaSendError("Nie można ponownie połączyć z zapisanym serwerem DLNA");
          break;
        }
        uint32_t trackCount = 0;
        if(!dlnaOpenPlaylist(state.playlistObjectId, trackCount) || !trackCount) {
          dlnaSendError("Nie można odtworzyć zapisanej playlisty DLNA");
          break;
        }
        uint16_t track = state.lastTrack;
        if(!track || track > trackCount) track = 1;
        config.lastStation(track);
        dlnaSaveResumePlaylist(state.playlistObjectId, track);
        String response = "{\"dlna_event\":\"playlist\",\"tracks\":";
        response += String(trackCount);
        response += ",\"restored\":true,\"index\":";
        response += String(track);
        response += "}";
        websocket.textAll(response.c_str());
        Serial.printf("[DLNA] Restored playlist at track %u/%lu\n", (unsigned)track, (unsigned long)trackCount);
        player.sendCommand({PR_PLAY, track});
        break;
      }
      default:
        break;
    }
  }
}

static bool dlnaQueueJob(const DlnaJob& job) {
  if(!s_dlnaQueue) {
    s_dlnaQueue = xQueueCreate(DLNA_WORKER_QUEUE_LENGTH, sizeof(DlnaJob));
    if(!s_dlnaQueue) {
      dlnaSendError("Nie można utworzyć kolejki DLNA");
      return false;
    }
  }
  if(!s_dlnaTask) {
    if(xTaskCreate(dlnaWorkerTask, "dlna_worker", DLNA_WORKER_STACK,
                   nullptr, 1, &s_dlnaTask) != pdPASS) {
      vQueueDelete(s_dlnaQueue);
      s_dlnaQueue = nullptr;
      dlnaSendError("Nie można utworzyć zadania DLNA");
      return false;
    }
  }
  if(xQueueSend(s_dlnaQueue, &job, 0) != pdTRUE) {
    dlnaSendError("Kolejka żądań DLNA jest pełna");
    return false;
  }
  return true;
}

bool dlnaWorkerDiscover() {
  DlnaJob job{};
  job.type = DLNA_JOB_DISCOVER;
  return dlnaQueueJob(job);
}

bool dlnaWorkerSelectServer(uint8_t index) {
  DlnaJob job{};
  job.type = DLNA_JOB_SELECT;
  job.serverIndex = index;
  return dlnaQueueJob(job);
}

bool dlnaWorkerBrowseRoot(uint32_t startingIndex) {
  DlnaJob job{};
  job.type = DLNA_JOB_ROOT;
  job.startingIndex = startingIndex;
  return dlnaQueueJob(job);
}

bool dlnaWorkerBrowseFolder(const char* objectId, uint32_t startingIndex) {
  if(!objectId || !objectId[0] || strlen(objectId) >= sizeof(DlnaJob::objectId)) return false;
  DlnaJob job{};
  job.type = DLNA_JOB_FOLDER;
  job.startingIndex = startingIndex;
  strlcpy(job.objectId, objectId, sizeof(job.objectId));
  return dlnaQueueJob(job);
}

bool dlnaWorkerOpenPlaylist(const char* objectId) {
  if(!objectId || !objectId[0] || strlen(objectId) >= sizeof(DlnaJob::objectId)) return false;
  DlnaJob job{};
  job.type = DLNA_JOB_OPEN;
  strlcpy(job.objectId, objectId, sizeof(job.objectId));
  return dlnaQueueJob(job);
}

bool dlnaWorkerRequestPlaylistPage(uint32_t index) {
  const uint32_t pageStart = (index / DLNA_PAGE_SIZE) * DLNA_PAGE_SIZE;
  if(s_pendingPlaylistPage != UINT32_MAX) return s_pendingPlaylistPage == pageStart;
  s_pendingPlaylistPage = pageStart;
  DlnaJob job{};
  job.type = DLNA_JOB_TRACK_PAGE;
  job.startingIndex = pageStart;
  if(!dlnaQueueJob(job)) {
    s_pendingPlaylistPage = UINT32_MAX;
    return false;
  }
  return true;
}

bool dlnaWorkerRestore() {
  DlnaJob job{};
  job.type = DLNA_JOB_RESTORE;
  return dlnaQueueJob(job);
}

#endif // USE_DLNA
