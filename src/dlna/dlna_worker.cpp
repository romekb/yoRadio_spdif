#include "../core/options.h"
#ifdef USE_DLNA

#include "dlna_worker.h"
#include "../core/config.h"
#include "../core/player.h"
#include "../core/netserver.h"
#include "../displays/tools/l10n.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <WiFiClient.h>
#include <HTTPClient.h>

#ifndef DLNA_WORKER_STACK
#define DLNA_WORKER_STACK 8192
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
  bool autoPlay;
  uint8_t clientId;
  char objectId[128];
  char url[512];
};

static QueueHandle_t s_dlnaQueue = nullptr;
static TaskHandle_t s_dlnaTask = nullptr;
static volatile bool s_restorePending = false;
static volatile bool s_dlnaStopping = false;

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

static void dlnaSendToClient(uint8_t clientId, const char* response) {
  if(clientId) {
    websocket.text(clientId, response);
  } else {
    websocket.textAll(response);
  }
}

static void dlnaSendError(const char* message, uint8_t clientId = 0) {
  String response;
  response.reserve(160);
  response = "{\"dlna_event\":\"error\",\"message\":";
  dlnaAppendJsonString(response, message);
  response += "}";
  dlnaSendToClient(clientId, response.c_str());
}

static void dlnaSendServers(uint8_t clientId) {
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
  dlnaSendToClient(clientId, response.c_str());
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

static void dlnaSendListing(const char* objectId, uint32_t startingIndex, bool root, uint8_t clientId) {
  DlnaBrowsePage* page = dlnaCreateBrowsePage();
  if(!page) {
    dlnaSendError("Brak pamięci na stronę przeglądania", clientId);
    return;
  }

  const bool ok = root ? dlnaBrowseRoot(page, startingIndex)
                       : dlnaBrowseFolder(objectId, page, startingIndex);
  if(!ok) {
    dlnaFreeBrowsePage(page);
    dlnaSendError("Błąd zapytania Browse DLNA", clientId);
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
  dlnaSendToClient(clientId, response.c_str());
}


// Convert legacy Windows-1250 text to UTF-8. Valid UTF-8 is kept unchanged.
static size_t dlnaCp1250ToUtf8(const uint8_t* source, size_t length, char* output, size_t outputSize) {
  static const uint16_t cp1250[128] = {
    0x20AC,0xFFFD,0x201A,0xFFFD,0x201E,0x2026,0x2020,0x2021,
    0xFFFD,0x2030,0x0160,0x2039,0x015A,0x0164,0x017D,0x0179,
    0xFFFD,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,
    0xFFFD,0x2122,0x0161,0x203A,0x015B,0x0165,0x017E,0x017A,
    0x00A0,0x02C7,0x02D8,0x0141,0x00A4,0x0104,0x00A6,0x00A7,
    0x00A8,0x00A9,0x015E,0x00AB,0x00AC,0x00AD,0x00AE,0x017B,
    0x00B0,0x00B1,0x02DB,0x0142,0x00B4,0x00B5,0x00B6,0x00B7,
    0x00B8,0x0105,0x015F,0x00BB,0x013D,0x02DD,0x013E,0x017C,
    0x0154,0x00C1,0x00C2,0x0102,0x00C4,0x0139,0x0106,0x00C7,
    0x010C,0x00C9,0x0118,0x00CB,0x011A,0x00CD,0x00CE,0x010E,
    0x0110,0x0143,0x0147,0x00D3,0x00D4,0x0150,0x00D6,0x00D7,
    0x0158,0x016E,0x00DA,0x0170,0x00DC,0x00DD,0x0162,0x00DF,
    0x0155,0x00E1,0x00E2,0x0103,0x00E4,0x013A,0x0107,0x00E7,
    0x010D,0x00E9,0x0119,0x00EB,0x011B,0x00ED,0x00EE,0x010F,
    0x0111,0x0144,0x0148,0x00F3,0x00F4,0x0151,0x00F6,0x00F7,
    0x0159,0x016F,0x00FA,0x0171,0x00FC,0x00FD,0x0163,0x02D9
  };
  if (!output || !outputSize) return 0;
  size_t used = 0;
  for (size_t i = 0; i < length; ++i) {
    uint32_t code = source[i] < 0x80 ? source[i] : cp1250[source[i] - 0x80];
    size_t need = code < 0x80 ? 1 : code < 0x800 ? 2 : 3;
    if (used + need >= outputSize) break;
    if (need == 1) output[used++] = (char)code;
    else if (need == 2) {
      output[used++] = (char)(0xC0 | (code >> 6));
      output[used++] = (char)(0x80 | (code & 0x3F));
    } else {
      output[used++] = (char)(0xE0 | (code >> 12));
      output[used++] = (char)(0x80 | ((code >> 6) & 0x3F));
      output[used++] = (char)(0x80 | (code & 0x3F));
    }
  }
  output[used] = 0;
  return used;
}

static bool dlnaIsValidUtf8(const uint8_t* data, size_t length) {
  for (size_t i = 0; i < length;) {
    uint8_t c = data[i];
    if (c < 0x80) { ++i; continue; }
    size_t count = c >= 0xF0 && c <= 0xF4 ? 4 :
                   c >= 0xE0 && c <= 0xEF ? 3 :
                   c >= 0xC2 && c <= 0xDF ? 2 : 0;
    if (!count || i + count > length) return false;
    for (size_t j = 1; j < count; ++j)
      if (data[i + j] < 0x80 || data[i + j] > 0xBF) return false;
    if ((c == 0xE0 && data[i + 1] < 0xA0) ||
        (c == 0xED && data[i + 1] >= 0xA0) ||
        (c == 0xF0 && data[i + 1] < 0x90) ||
        (c == 0xF4 && data[i + 1] >= 0x90)) return false;
    i += count;
  }
  return true;
}

static void dlnaId3Field(const uint8_t* source, size_t length, char* output, size_t outputSize) {
  if (!output || !outputSize) return;
  while (length && (source[length - 1] == ' ' || source[length - 1] == 0)) --length;
  if (length > 60) length = 60;
  if (dlnaIsValidUtf8(source, length)) {
    if (length >= outputSize) length = outputSize - 1;
    memcpy(output, source, length);
    output[length] = 0;
  } else {
    dlnaCp1250ToUtf8(source, length, output, outputSize);
  }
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
#ifdef DLNA_DEBUG
    Serial.println("[DLNA][ID3v1] Enhanced TAG+");
#endif    
  } else if(memcmp(tag, "TAG", 3) == 0) {
    dlnaId3Field(tag + 3, 30, title, sizeof(title));
    dlnaId3Field(tag + 33, 30, artist, sizeof(artist));
    dlnaId3Field(tag + 63, 30, album, sizeof(album));
  } else {
#ifdef DLNA_DEBUG    
    Serial.println("[DLNA][ID3v1] No ID3v1 tag");
#endif    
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
#ifdef DLNA_DEBUG    
    Serial.println("[DLNA][ID3v1] skipped: ID3v2 title already available");
#endif    
    return;
  }
  Serial.printf("[DLNA][ID3v1]: %s\n", streamTitle);  
  dlnaWorkerMarkId3V1Title(job.track);
  audio_showstreamtitle(streamTitle);
}

static void dlnaWorkerTask(void*) {
  DlnaJob job;
  for(;;) {
    if(xQueueReceive(s_dlnaQueue, &job, pdMS_TO_TICKS(100)) != pdTRUE) {
      if(s_dlnaStopping) break;
      continue;
    }
    if(s_dlnaStopping) break;
#ifdef DLNA_DEBUG
    if(job.type == DLNA_JOB_RESTORE)
      Serial.printf("[DLNA][RESTORE] worker dequeued; autoPlay=%u\n", job.autoPlay ? 1U : 0U);
#endif    
    switch(job.type) {
      case DLNA_JOB_DISCOVER:
        dlnaSendServers(job.clientId);
        break;
      case DLNA_JOB_SELECT:
        if(!dlnaStopPlayerForSelection()) {
          dlnaSendError("Nie udało się zatrzymać odtwarzacza przed wyborem serwera", job.clientId);
        } else if(!dlnaSelectServer(job.serverIndex)) {
          dlnaSendError("Nie można wybrać serwera DLNA", job.clientId);
        } else {
          const DlnaServer* selected = dlnaServerAt(job.serverIndex);
          if(selected) dlnaSaveResumeServer(*selected);
          dlnaSendListing("0", 0, true, job.clientId);
        }
        break;
      case DLNA_JOB_ROOT:
        dlnaSendListing("0", job.startingIndex, true, job.clientId);
        break;
      case DLNA_JOB_FOLDER:
        dlnaSendListing(job.objectId, job.startingIndex, false, job.clientId);
        break;
      case DLNA_JOB_ID3V1:
        dlnaReadId3V1(job);
        break;
      case DLNA_JOB_OPEN: {
        if(!dlnaStopPlayerForSelection()) {
          dlnaSendError("Nie udało się zatrzymać odtwarzacza przed otwarciem playlisty", job.clientId);
          break;
        }
        uint32_t trackCount = 0;
        if(!dlnaOpenPlaylist(job.objectId, trackCount)) {
          dlnaSendError("Folder jest pusty albo nie można odczytać jego zawartości DLNA", job.clientId);
          break;
        }
        uint32_t playableTrack = 0;
        if(!dlnaFindPlayableTrack(1, playableTrack)) {
          dlnaSendError("Brak obsługiwanych utworów MP3/AAC/M4A w tej playliście", job.clientId);
          break;
        }
        config.lastStation((uint16_t)playableTrack);
        dlnaSaveResumePlaylist(job.objectId, (uint16_t)playableTrack);
        String response = "{\"dlna_event\":\"playlist\",\"tracks\":";
        response += String(trackCount);
        response += "}";
        dlnaSendToClient(job.clientId, response.c_str());
        netserver.requestOnChange(PLAYLIST, 0);
        player.sendCommand({PR_PLAY, (int32_t)playableTrack});
        break;
      }
      case DLNA_JOB_RESTORE: {
        if(config.getMode() != PM_DLNA) {
#ifdef DLNA_DEBUG          
          Serial.printf("[DLNA][RESTORE] skipped: current mode=%u is not DLNA\n", (unsigned)config.getMode());
#endif
          break;
        }
        if(dlnaServerSelected() && dlnaPlaylistTrackCount() > 0) {
#ifdef DLNA_DEBUG          
          Serial.printf("[DLNA][RESTORE] skipped: server and playlist already loaded (%lu tracks)\n",
                        (unsigned long)dlnaPlaylistTrackCount());
#else  
          dlnaPlaylistTrackCount();                      
#endif
          break;
        }
#ifdef DLNA_DEBUG          
        Serial.printf("[DLNA][RESTORE] begin; autoPlay=%u\n", job.autoPlay ? 1U : 0U);
#endif
        DlnaResumeState state{};
        dlnaLoadResumeState(state);
#ifdef DLNA_DEBUG          
        Serial.printf("[DLNA][RESTORE] saved state: USN='%s' LOCATION='%s' playlist='%s' track=%u\n",
                      state.serverUsn, state.serverLocation, state.playlistObjectId,
                      (unsigned)state.lastTrack);
#endif
        if(!state.playlistObjectId[0] || (!state.serverUsn[0] && !state.serverLocation[0])) {
          Serial.println("[DLNA][RESTORE] abort: saved server or playlist identifier is empty");
          dlnaSendError("Brak zapisanego serwera lub playlisty DLNA");
          break;
        }
        config.setTitle(LANG::const_PlLoading);
        int selectedIndex = -1;
        DlnaServer savedServer{};
        strlcpy(savedServer.usn, state.serverUsn, sizeof(savedServer.usn));
        strlcpy(savedServer.location, state.serverLocation, sizeof(savedServer.location));
#ifdef DLNA_DEBUG          
        Serial.println("[DLNA][RESTORE] trying saved server without SSDP");
#endif
        if(dlnaSelectServerDirect(savedServer)) {
          selectedIndex = 0;
#ifdef DLNA_DEBUG          
          Serial.println("[DLNA][RESTORE] saved server connected directly; SSDP skipped");
#endif
        } else {
          Serial.println("[DLNA][RESTORE] direct connection failed; falling back to SSDP discovery");
          for(uint8_t attempt = 0; attempt < 3 && selectedIndex < 0; ++attempt) {
            const uint8_t count = dlnaDiscoverServers(3000);
#ifdef DLNA_DEBUG          
            Serial.printf("[DLNA][RESTORE] SSDP fallback attempt %u: found %u server(s)\n",
                          (unsigned)(attempt + 1), (unsigned)count);
#endif
            for(uint8_t i = 0; i < count; ++i) {
              const DlnaServer* candidate = dlnaServerAt(i);
              if(!candidate) continue;
              const bool match = state.serverUsn[0] && candidate->usn[0]
                ? strcmp(candidate->usn, state.serverUsn) == 0
                : state.serverLocation[0] && strcmp(candidate->location, state.serverLocation) == 0;
#ifdef DLNA_DEBUG          
              Serial.printf("[DLNA][RESTORE] candidate %u: USN='%s' LOCATION='%s' match=%u\n",
                            (unsigned)i, candidate->usn, candidate->location, match ? 1U : 0U);
#endif 
              if(match) { selectedIndex = i; break; }
            }
            if(selectedIndex < 0 && attempt < 2) vTaskDelay(pdMS_TO_TICKS(1500));
          }
          if(selectedIndex < 0) {
            Serial.println("[DLNA][RESTORE] abort: saved server not found after SSDP fallback retries");
            dlnaSendError("Nie odnaleziono zapisanego serwera DLNA");
            break;
          }
#ifdef DLNA_DEBUG          
          Serial.printf("[DLNA][RESTORE] selecting SSDP server index %d\n", selectedIndex);
#endif          
          if(!dlnaSelectServer((uint8_t)selectedIndex)) {
            dlnaSendError("Nie można ponownie połączyć z zapisanym serwerem DLNA");
            break;
          }
        }
        uint32_t trackCount = 0;
#ifdef DLNA_DEBUG          
        Serial.printf("[DLNA][RESTORE] opening playlist objectId='%s'\n", state.playlistObjectId);
#endif          
        if(!dlnaOpenPlaylist(state.playlistObjectId, trackCount) || !trackCount) {
          dlnaSendError("Nie można odtworzyć zapisanej playlisty DLNA");
          break;
        }
        config.setTitle(LANG::const_PlReady);
        uint16_t track = state.lastTrack;
#ifdef DLNA_DEBUG          
        Serial.printf("[DLNA][RESTORE] playlist opened: %lu tracks\n", (unsigned long)trackCount);
#endif          
        if(!track || track > trackCount) track = 1;
        uint32_t playableTrack = 0;
        if(!dlnaFindPlayableTrack(track, playableTrack)) {
          dlnaSendError("Brak obsługiwanych utworów MP3/AAC/M4A w zapisanej playliście");
          break;
        }
        track = (uint16_t)playableTrack;
        config.lastStation(track);
        dlnaSaveResumePlaylist(state.playlistObjectId, track);
        String response = "{\"dlna_event\":\"playlist\",\"tracks\":";
        response += String(trackCount);
        response += ",\"restored\":true,\"index\":";
        response += String(track);
        response += "}";
        websocket.textAll(response.c_str());
        netserver.requestOnChange(PLAYLIST, 0);
#ifdef DLNA_DEBUG          
        Serial.printf("[DLNA] Restored playlist at track %u/%lu\n", (unsigned)track, (unsigned long)trackCount);
#endif
        if(job.autoPlay) {
#ifdef DLNA_DEBUG          
          Serial.printf("[DLNA][RESTORE] autoPlay enabled; queue PR_PLAY track=%u\n", (unsigned)track);
#endif
          player.sendCommand({PR_PLAY, track});
        } else {
#ifdef DLNA_DEBUG          
          Serial.println("[DLNA][RESTORE] autoPlay disabled; server and playlist restored, playback remains stopped");
#endif
        }
        break;
      }
      default:
        break;
    }
    if(job.type == DLNA_JOB_RESTORE) s_restorePending = false;
    if(s_dlnaStopping) break;
  }
  if(s_dlnaQueue) xQueueReset(s_dlnaQueue);
  s_restorePending = false;
  s_dlnaTask = nullptr;
  s_dlnaStopping = false;
  vTaskDelete(nullptr);
}

void dlnaWorkerStop() {
  if(s_dlnaTask) s_dlnaStopping = true;
}

static bool dlnaQueueJob(const DlnaJob& job) {
  if(s_dlnaStopping) return false;
  const bool isRestore = job.type == DLNA_JOB_RESTORE;
  if(isRestore) {
#ifdef DLNA_DEBUG          
    Serial.printf("[DLNA][RESTORE] enqueue requested; autoPlay=%u\n", job.autoPlay ? 1U : 0U);
#endif    
    if(dlnaServerSelected() && dlnaPlaylistTrackCount() > 0) {
#ifdef DLNA_DEBUG          
      Serial.printf("[DLNA][RESTORE] enqueue skipped: already loaded (%lu tracks)\n",
                    (unsigned long)dlnaPlaylistTrackCount());
#else   
      dlnaPlaylistTrackCount();                 
#endif
      return true;
    }
    if(s_restorePending) {
#ifdef DLNA_DEBUG          
      Serial.println("[DLNA][RESTORE] enqueue skipped: restore already pending");
#endif      
      return true;
    }
    s_restorePending = true;
  }
  if(!s_dlnaQueue) {
    s_dlnaQueue = xQueueCreate(DLNA_WORKER_QUEUE_LENGTH, sizeof(DlnaJob));
    if(!s_dlnaQueue) {
      if(isRestore) { s_restorePending = false; Serial.println("[DLNA][RESTORE] queue creation failed"); }
      dlnaSendError("Nie można utworzyć kolejki DLNA");
      return false;
    }
  }
  if(!s_dlnaTask) {
    if(xTaskCreate(dlnaWorkerTask, "dlna_worker", DLNA_WORKER_STACK,
                   nullptr, 1, &s_dlnaTask) != pdPASS) {
      if(isRestore) { s_restorePending = false; Serial.println("[DLNA][RESTORE] task creation failed"); }
      vQueueDelete(s_dlnaQueue);
      s_dlnaQueue = nullptr;
      s_dlnaStopping = false;
      dlnaSendError("Nie można utworzyć zadania DLNA");
      return false;
    }
  }
  if(xQueueSend(s_dlnaQueue, &job, 0) != pdTRUE) {
    if(isRestore) { s_restorePending = false; Serial.println("[DLNA][RESTORE] queue send failed"); }
    dlnaSendError("Kolejka żądań DLNA jest pełna", job.clientId);
    return false;
  }
#ifdef DLNA_DEBUG          
  if(isRestore) Serial.println("[DLNA][RESTORE] job accepted by worker queue");
#endif  
  return true;
}

bool dlnaWorkerDiscover(uint8_t clientId) {
  DlnaJob job{};
  job.type = DLNA_JOB_DISCOVER;
  job.clientId = clientId;
  return dlnaQueueJob(job);
}

bool dlnaWorkerSelectServer(uint8_t index, uint8_t clientId) {
  DlnaJob job{};
  job.type = DLNA_JOB_SELECT;
  job.serverIndex = index;
  job.clientId = clientId;
  return dlnaQueueJob(job);
}

bool dlnaWorkerBrowseRoot(uint32_t startingIndex, uint8_t clientId) {
  DlnaJob job{};
  job.type = DLNA_JOB_ROOT;
  job.startingIndex = startingIndex;
  job.clientId = clientId;
  return dlnaQueueJob(job);
}

bool dlnaWorkerBrowseFolder(const char* objectId, uint32_t startingIndex, uint8_t clientId) {
  if(!objectId || !objectId[0] || strlen(objectId) >= sizeof(DlnaJob::objectId)) return false;
  DlnaJob job{};
  job.type = DLNA_JOB_FOLDER;
  job.startingIndex = startingIndex;
  job.clientId = clientId;
  strlcpy(job.objectId, objectId, sizeof(job.objectId));
  return dlnaQueueJob(job);
}

bool dlnaWorkerOpenPlaylist(const char* objectId, uint8_t clientId) {
  if(!objectId || !objectId[0] || strlen(objectId) >= sizeof(DlnaJob::objectId)) return false;
  DlnaJob job{};
  job.type = DLNA_JOB_OPEN;
  job.clientId = clientId;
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

bool dlnaWorkerRestore(bool autoPlay) {
  DlnaJob job{};
  job.type = DLNA_JOB_RESTORE;
  job.autoPlay = autoPlay;
  return dlnaQueueJob(job);
}

#endif // USE_DLNA
