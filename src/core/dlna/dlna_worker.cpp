#include "../options.h"
#ifdef USE_DLNA

#include "dlna_worker.h"
#include "../config.h"
#include "../player.h"
#include "../netserver.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <WiFiClient.h>
#include <HTTPClient.h>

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
  DLNA_JOB_ID3V1,
  DLNA_JOB_RESTORE
};

struct DlnaJob {
  DlnaJobType type;
  uint8_t serverIndex;
  uint32_t startingIndex;
  uint32_t fileSize;
  uint16_t track;
  char objectId[128];
  char url[512];
};

static QueueHandle_t s_dlnaQueue = nullptr;
static TaskHandle_t s_dlnaTask = nullptr;

// Track-scoped flag: ID3v2 title always takes precedence over the ID3v1 fallback.
static volatile uint16_t s_metadataTrack = 0;
static volatile uint16_t s_id3v2TitleTrack = 0;
static volatile uint16_t s_id3v1TitleTrack = 0;

void dlnaWorkerResetTrackMetadata(uint16_t track) {
  s_metadataTrack = track;
  s_id3v2TitleTrack = 0;
  s_id3v1TitleTrack = 0;
}

void dlnaWorkerMarkId3V2Title() {
  if(config.getMode() == PM_DLNA) s_id3v2TitleTrack = s_metadataTrack;
}

bool dlnaWorkerHasId3V2Title(uint16_t track) {
  return track && s_metadataTrack == track && s_id3v2TitleTrack == track;
}

void dlnaWorkerMarkId3V1Title(uint16_t track) {
  if(track && s_metadataTrack == track) s_id3v1TitleTrack = track;
}

bool dlnaWorkerHasId3V1Title(uint16_t track) {
  return track && s_metadataTrack == track && s_id3v1TitleTrack == track;
}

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


static void dlnaId3Field(const uint8_t* source, size_t length, char* output, size_t outputSize) {
  if(!output || !outputSize) return;
  while(length && (source[length - 1] == ' ' || source[length - 1] == 0)) --length;

  char raw[61];
  if(length > sizeof(raw) - 1) length = sizeof(raw) - 1;
  memcpy(raw, source, length);
  raw[length] = 0;

  size_t used = 0;
  for(size_t i = 0; i < length;) {
    uint8_t c = (uint8_t)raw[i];
    if(c < 0x80) {
      if(used + 1 >= outputSize) break;
      output[used++] = (char)c;
      ++i;
      continue;
    }

    size_t utf8Length = c >= 0xF0 && c <= 0xF4 ? 4 :
                        c >= 0xE0 && c <= 0xEF ? 3 :
                        c >= 0xC2 && c <= 0xDF ? 2 : 0;
    bool validUtf8 = utf8Length && i + utf8Length <= length;
    for(size_t j = 1; validUtf8 && j < utf8Length; ++j) {
      uint8_t next = (uint8_t)raw[i + j];
      if(next < 0x80 || next > 0xBF) validUtf8 = false;
    }
    if(validUtf8) {
      if(used + utf8Length >= outputSize) break;
      memcpy(output + used, raw + i, utf8Length);
      used += utf8Length;
      i += utf8Length;
    } else {
      // Match Audio::latinToUTF8(), including its Polish 0xF1 correction.
      if(c == 0xF1) c = 0xC1;
      if(used + 2 >= outputSize) break;
      output[used++] = (char)(0xC0 | (c >> 6));
      output[used++] = (char)(0x80 | (c & 0x3F));
      ++i;
    }
  }
  output[used] = 0;
}

static void dlnaReadId3V1(const DlnaJob& job) {
  if(!job.url[0] || job.fileSize < 256) return;

  const uint32_t rangeStart = job.fileSize - 256;
  char range[48];
  snprintf(range, sizeof(range), "bytes=%lu-%lu",
           (unsigned long)rangeStart, (unsigned long)(job.fileSize - 1));

  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(3000);
  if(!http.begin(client, job.url)) return;
  http.addHeader("Range", range);
  const int code = http.GET();
  if(code != 206 || http.getSize() != 256) {
    Serial.printf("[DLNA][ID3v1] Range request failed: HTTP %d, length %d\n", code, http.getSize());
    http.end();
    return;
  }

  uint8_t tail[256];
  size_t received = 0;
  Stream* stream = http.getStreamPtr();
  uint32_t lastData = millis();
  while(stream && received < sizeof(tail) &&
        (uint32_t)(millis() - lastData) < 3000) {
    int available = stream->available();
    if(available > 0) {
      size_t chunk = (size_t)available;
      if(chunk > sizeof(tail) - received) chunk = sizeof(tail) - received;
      size_t count = stream->readBytes((char*)tail + received, chunk);
      if(count) {
        received += count;
        lastData = millis();
      }
    } else if(!http.connected()) {
      break;
    } else {
      vTaskDelay(pdMS_TO_TICKS(1));
    }
  }
  http.end();
  if(received != sizeof(tail)) {
    Serial.printf("[DLNA][ID3v1] Incomplete tail: %u/256 bytes\n", (unsigned)received);
    return;
  }

  char title[121], artist[121], album[121];
  const uint8_t* tagPlus = tail + 29;
  const uint8_t* tag = tail + 128;
  if(memcmp(tagPlus, "TAG+", 4) == 0) {
    dlnaId3Field(tagPlus + 4, 60, title, sizeof(title));
    dlnaId3Field(tagPlus + 64, 60, artist, sizeof(artist));
    dlnaId3Field(tagPlus + 124, 60, album, sizeof(album));
    Serial.println("[DLNA][ID3v1] Enhanced TAG+");
  } else if(memcmp(tag, "TAG", 3) == 0) {
    dlnaId3Field(tag + 3, 30, title, sizeof(title));
    dlnaId3Field(tag + 33, 30, artist, sizeof(artist));
    dlnaId3Field(tag + 63, 30, album, sizeof(album));
  } else {
    Serial.println("[DLNA][ID3v1] No ID3v1 tag");
    return;
  }

  char streamTitle[BUFLEN];
  streamTitle[0] = 0;
  if(title[0]) strlcpy(streamTitle, title, sizeof(streamTitle));
  if(artist[0]) {
    if(streamTitle[0]) strlcat(streamTitle, " - ", sizeof(streamTitle));
    strlcat(streamTitle, artist, sizeof(streamTitle));
  }
  if(album[0]) {
    if(streamTitle[0]) strlcat(streamTitle, ", ", sizeof(streamTitle));
    strlcat(streamTitle, album, sizeof(streamTitle));
  }
  if(!streamTitle[0]) return;

  // A slow Range request must not overwrite metadata after the user has
  // already switched to another DLNA track.
  if(config.getMode() != PM_DLNA || config.lastStation() != job.track ||
     strcmp(config.dlnaUrl, job.url) != 0) return;

  if(dlnaWorkerHasId3V2Title(job.track)) {
    Serial.println("[DLNA][ID3v1] skipped: ID3v2 title already available");
    return;
  }

  Serial.printf("[DLNA][ID3v1] fallback: %s\n", streamTitle);
  dlnaWorkerMarkId3V1Title(job.track);
  audio_showstreamtitle(streamTitle);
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
      case DLNA_JOB_ID3V1:
        dlnaReadId3V1(job);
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
      case DLNA_JOB_RESTORE: {
        DlnaResumeState state{};
        dlnaLoadResumeState(state);
        if(!state.playlistObjectId[0] || (!state.serverUsn[0] && !state.serverLocation[0])) {
          dlnaSendError("Brak zapisanego serwera lub playlisty DLNA");
          break;
        }
        config.setTitle("[LOADING PLAYLIST]");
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

bool dlnaWorkerReadId3V1(const char* url, uint32_t fileSize, uint16_t track) {
  DlnaJob job{};
  if(!url || !url[0] || strlen(url) >= sizeof(job.url) || fileSize < 256) return false;
  job.type = DLNA_JOB_ID3V1;
  job.fileSize = fileSize;
  job.track = track;
  strlcpy(job.url, url, sizeof(job.url));
  return dlnaQueueJob(job);
}

bool dlnaWorkerRestore() {
  DlnaJob job{};
  job.type = DLNA_JOB_RESTORE;
  return dlnaQueueJob(job);
}

#endif // USE_DLNA
