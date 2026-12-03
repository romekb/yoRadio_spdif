#include "options.h"
#include "recorder.h"

#if defined(USE_SD) && SDC_CS != 255

#include <Arduino.h>
#include <SD.h>
#include <FS.h>
#include <esp_heap_caps.h>
#include <time.h>
#include <string.h>
#include "config.h"
#include "sdmanager.h"

#ifndef REC_TASK_CORE
#define REC_TASK_CORE 0
#endif
#ifndef REC_TASK_PRIORITY
#define REC_TASK_PRIORITY 1
#endif
#ifndef REC_TASK_STACK
#define REC_TASK_STACK 8192
#endif
#ifndef REC_BUFFER_SECONDS
#define REC_BUFFER_SECONDS 10
#endif
#ifndef REC_BUFFER_MARGIN_PERCENT
#define REC_BUFFER_MARGIN_PERCENT 20
#endif
#ifndef REC_STREAM_TIMEOUT_MS
#define REC_STREAM_TIMEOUT_MS 30000
#endif

static uint8_t* s_ring = nullptr;
static uint8_t s_adifPrefix[4096];
static size_t s_adifPrefixLen = 0;
static uint64_t s_adifPrefixEndSeq = 0;
static bool s_adifPrefixValid = false;
static uint64_t s_adifFrameStarts[512];
static size_t s_adifFrameCount = 0;
static size_t s_adifFrameWrite = 0;
static size_t s_capacity = 0;
static uint64_t s_writeSeq = 0;
static uint64_t s_readSeq = 0;
static uint32_t s_bitrate = 0;
static uint32_t s_lastFeedMs = 0;
static int s_codec = 0;
static uint16_t s_station = 0;
static TaskHandle_t s_task = nullptr;
static bool s_acceptData = false;
static bool s_stopRequested = false;
static bool s_resetPending = false;
static bool s_startPending = false;
static bool s_failed = false;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static uint32_t mp3FrameLength(uint32_t h) {
    if((h & 0xFFE00000UL) != 0xFFE00000UL) return 0;
    uint8_t version = (h >> 19) & 3;
    uint8_t layer = (h >> 17) & 3;
    uint8_t bitrateIndex = (h >> 12) & 15;
    uint8_t sampleIndex = (h >> 10) & 3;
    uint8_t padding = (h >> 9) & 1;
    if(version == 1 || layer == 0 || bitrateIndex == 0 || bitrateIndex == 15 || sampleIndex == 3) return 0;

    static const uint16_t mpeg1[3][14] = {
        {32,64,96,128,160,192,224,256,288,320,352,384,416,448},
        {32,48,56,64,80,96,112,128,160,192,224,256,320,384},
        {32,40,48,56,64,80,96,112,128,160,192,224,256,320}
    };
    static const uint16_t mpeg2[3][14] = {
        {32,48,56,64,80,96,112,128,144,160,176,192,224,256},
        {8,16,24,32,40,48,56,64,80,96,112,128,144,160},
        {8,16,24,32,40,48,56,64,80,96,112,128,144,160}
    };
    static const uint32_t rates[3] = {44100,48000,32000};
    uint8_t layerIndex = 3 - layer;
    uint32_t sampleRate = rates[sampleIndex];
    if(version == 2) sampleRate /= 2;
    else if(version == 0) sampleRate /= 4;
    uint32_t bitrate = (version == 3 ? mpeg1[layerIndex][bitrateIndex-1] : mpeg2[layerIndex][bitrateIndex-1]) * 1000UL;
    if(layer == 3) return ((12UL * bitrate / sampleRate) + padding) * 4UL;
    if(layer == 1 && version != 3) return (72UL * bitrate / sampleRate) + padding;
    return (144UL * bitrate / sampleRate) + padding;
}

static uint8_t ringByte(uint64_t seq) {
    return s_ring[(size_t)(seq % s_capacity)];
}

static bool validFollowingFrame(uint64_t seq, uint64_t limit, uint32_t frameLength, uint32_t header) {
    if(!frameLength || seq + frameLength + 4 > limit) return false;
    uint32_t next = ((uint32_t)ringByte(seq + frameLength) << 24) |
                    ((uint32_t)ringByte(seq + frameLength + 1) << 16) |
                    ((uint32_t)ringByte(seq + frameLength + 2) << 8) |
                    ringByte(seq + frameLength + 3);
    if(!mp3FrameLength(next)) return false;
    const uint32_t compareMask = 0xFFFE0C00UL;
    return (header & compareMask) == (next & compareMask);
}

static bool findMp3Start(uint64_t first, uint64_t limit, uint64_t* found) {
    if(limit < first + 8) return false;
    for(uint64_t p = first; p + 8 <= limit; ++p) {
        uint32_t h = ((uint32_t)ringByte(p) << 24) |
                     ((uint32_t)ringByte(p + 1) << 16) |
                     ((uint32_t)ringByte(p + 2) << 8) |
                     ringByte(p + 3);
        uint32_t frameLength = mp3FrameLength(h);
        if(frameLength && validFollowingFrame(p, limit, frameLength, h)) {
            *found = p;
            return true;
        }
    }
    return false;
}

static uint32_t aacFrameLength(uint64_t seq, uint64_t limit, uint32_t* header) {
    if(seq + 7 > limit) return 0;
    uint8_t b0 = ringByte(seq), b1 = ringByte(seq + 1), b2 = ringByte(seq + 2);
    uint8_t b3 = ringByte(seq + 3), b4 = ringByte(seq + 4), b5 = ringByte(seq + 5);
    if(b0 != 0xFF || (b1 & 0xF6) != 0xF0) return 0;
    uint8_t frequency = (b2 >> 2) & 0x0F;
    uint8_t channels = ((b2 & 1) << 2) | (b3 >> 6);
    uint32_t length = ((uint32_t)(b3 & 3) << 11) | ((uint32_t)b4 << 3) | (b5 >> 5);
    uint8_t headerLength = (b1 & 1) ? 7 : 9;
    if(frequency == 15 || !channels || length < headerLength) return 0;
    if(header) *header = ((uint32_t)b1 << 16) | ((uint32_t)b2 << 8) | b3;
    return length;
}

static bool findAacStart(uint64_t first, uint64_t limit, uint64_t* found) {
    for(uint64_t p = first; p + 14 <= limit; ++p) {
        uint32_t header = 0;
        uint32_t frameLength = aacFrameLength(p, limit, &header);
        if(!frameLength || p + frameLength + 7 > limit) continue;
        uint32_t nextHeader = 0;
        if(aacFrameLength(p + frameLength, limit, &nextHeader) &&
           (header & 0x00FFFDC0UL) == (nextHeader & 0x00FFFFC0UL)) {
            *found = p;
            return true;
        }
    }
    return false;
}

static bool findAdifStart(uint64_t first, uint64_t limit, uint64_t* found) {
    if(limit < first + 8) return false;
    for(uint64_t p = first; p + 8 <= limit; ++p) {
        if(ringByte(p) == 'A' && ringByte(p + 1) == 'D' &&
           ringByte(p + 2) == 'I' && ringByte(p + 3) == 'F') {
            *found = p;
            return true;
        }
    }
    return false;
}

static bool findAdifFrameStart(uint64_t oldest, uint64_t limit, uint64_t* found) {
    bool result = false;
    portENTER_CRITICAL(&s_mux);
    size_t first = (s_adifFrameWrite + 512 - s_adifFrameCount) % 512;
    for(size_t i = 0; i < s_adifFrameCount; ++i) {
        uint64_t seq = s_adifFrameStarts[(first + i) % 512];
        if(seq >= oldest && seq < limit) {
            *found = seq;
            result = true;
            break;
        }
    }
    portEXIT_CRITICAL(&s_mux);
    return result;
}

static void resetRingLocked() {
    s_writeSeq = 0;
    s_readSeq = 0;
    s_failed = false;
    s_adifPrefixLen = 0;
    s_adifPrefixEndSeq = 0;
    s_adifPrefixValid = false;
    s_adifFrameCount = 0;
    s_adifFrameWrite = 0;
}

static void recorderTask(void* parameter) {
    (void)parameter;
    File file;
    char path[80];
    time_t now = time(nullptr);
    struct tm tmNow;
    const char* extension = (s_codec == 2) ? "mp3" : "aac";
    if(now < 1700000000 || !localtime_r(&now, &tmNow)) {
        Serial.println("REC: system time is not set");
        goto task_exit;
    }
    if(!sdman.ready) {
        Serial.println("REC: SD card is not mounted");
        goto task_exit;
    }
    if(!sdman.exists("/RECORDINGS") && !sdman.mkdir("/RECORDINGS")) {
        Serial.println("REC: cannot create RECORDINGS directory");
        goto task_exit;
    }
    snprintf(path, sizeof(path), "/RECORDINGS/Radio%03u_%02u%02u%02u_%02u%02u%02u.%s",
             (unsigned)s_station, (unsigned)((tmNow.tm_year + 1900) % 100),
             (unsigned)(tmNow.tm_mon + 1), (unsigned)tmNow.tm_mday,
             (unsigned)tmNow.tm_hour, (unsigned)tmNow.tm_min, (unsigned)tmNow.tm_sec, extension);
    file = sdman.open(path, FILE_WRITE);
    if(!file) {
        Serial.println("REC: cannot create output file");
        goto task_exit;
    }

    {
        uint32_t startedAt = millis();
        bool syncFound = false;
        uint64_t startSeq = 0;
        if(s_codec == 3 && s_adifPrefixValid && s_adifPrefixLen) {
            if(file.write(s_adifPrefix, s_adifPrefixLen) != s_adifPrefixLen) {
                Serial.println("REC: ADIF header write error");
                file.close();
                sdman.remove(path);
                goto task_exit;
            }
            uint64_t limit;
            uint64_t oldest;
            portENTER_CRITICAL(&s_mux);
            limit = s_writeSeq;
            oldest = (limit > s_capacity) ? limit - s_capacity : 0;
            startSeq = s_adifPrefixEndSeq;
            syncFound = (oldest <= s_adifPrefixEndSeq);
            portEXIT_CRITICAL(&s_mux);
            if(!syncFound) syncFound = findAdifFrameStart(oldest, limit, &startSeq);
        }
        while(!syncFound && millis() - startedAt < 5000) {
            uint64_t limit;
            uint64_t oldest;
            portENTER_CRITICAL(&s_mux);
            limit = s_writeSeq;
            oldest = (limit > s_capacity) ? limit - s_capacity : 0;
            portEXIT_CRITICAL(&s_mux);
            syncFound = (s_codec == 2) ? findMp3Start(oldest, limit, &startSeq) :
                        (s_adifPrefixValid ? findAdifFrameStart(oldest, limit, &startSeq) :
                         (findAdifStart(oldest, limit, &startSeq) || findAacStart(oldest, limit, &startSeq)));
            if(!syncFound) vTaskDelay(pdMS_TO_TICKS(20));
        }
        if(!syncFound) {
            Serial.println(s_codec == 2 ? "REC: MP3 frame sync not found in buffer" : "REC: AAC ADTS/ADIF start not found in buffer");
            file.close();
            sdman.remove(path);
            goto task_exit;
        }
        portENTER_CRITICAL(&s_mux);
        s_readSeq = startSeq;
        s_startPending = false;
        portEXIT_CRITICAL(&s_mux);
        Serial.printf("REC: recording to %s\n", path);
    }

    {
        uint8_t chunk[4096];
        bool writeError = false;
        for(;;) {
            size_t count = 0;
            bool stopNow = false;
            portENTER_CRITICAL(&s_mux);
            uint64_t available = s_writeSeq - s_readSeq;
            if(!s_stopRequested && (uint32_t)(millis() - s_lastFeedMs) > REC_STREAM_TIMEOUT_MS) {
                s_stopRequested = true;
            }
            if(available > s_capacity) {
                s_failed = true;
                s_stopRequested = true;
                writeError = true;
            } else if(available) {
                count = (size_t)(available > sizeof(chunk) ? sizeof(chunk) : available);
                size_t pos = (size_t)(s_readSeq % s_capacity);
                size_t firstPart = count;
                if(firstPart > s_capacity - pos) firstPart = s_capacity - pos;
                memcpy(chunk, s_ring + pos, firstPart);
                if(count > firstPart) memcpy(chunk + firstPart, s_ring, count - firstPart);
                s_readSeq += count;
            }
            stopNow = s_stopRequested && (s_readSeq == s_writeSeq);
            portEXIT_CRITICAL(&s_mux);

            if(count) {
                size_t written = file.write(chunk, count);
                if(written != count) {
                    Serial.println("REC: SD write error");
                    writeError = true;
                    break;
                }
            } else if(stopNow) {
                break;
            } else {
                vTaskDelay(pdMS_TO_TICKS(2));
            }
        }
        file.flush();
        file.close();
        config.saveValue(&config.store._reserved,
                         (uint16_t)(config.store._reserved | SD_PLAYLIST_DIRTY_FLAG));
        Serial.println("REC: SD playlist index marked dirty");
        if(writeError) Serial.println("REC: recording stopped because of an error");
    }

task_exit:
    portENTER_CRITICAL(&s_mux);
    s_task = nullptr;
    s_startPending = false;
    s_stopRequested = false;
    if(s_resetPending) {
        resetRingLocked();
        s_resetPending = false;
        s_acceptData = false;
    }
    portEXIT_CRITICAL(&s_mux);
    vTaskDelete(nullptr);
}

void recorderConfigure(int codec, uint32_t bitrate) {
    if((codec != 2 && codec != 3) || !bitrate) return;
    if(bitrate < 1000) bitrate *= 1000;
    portENTER_CRITICAL(&s_mux);
    if(s_ring && s_codec == codec) {
        if(!s_task && !s_acceptData) {
            resetRingLocked();
            s_acceptData = true;
        }
        portEXIT_CRITICAL(&s_mux);
        return;
    }
    if(s_task || s_acceptData) {
        portEXIT_CRITICAL(&s_mux);
        return;
    }
    portEXIT_CRITICAL(&s_mux);

    size_t capacity = ((uint64_t)bitrate * REC_BUFFER_SECONDS *
                       (100 + REC_BUFFER_MARGIN_PERCENT)) / 800;
    if(capacity < 32768) capacity = 32768;
    uint8_t* buffer = (uint8_t*)heap_caps_malloc(capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(!buffer) {
        Serial.println("REC: cannot allocate PSRAM buffer");
        return;
    }

    uint8_t* oldBuffer = nullptr;
    portENTER_CRITICAL(&s_mux);
    if(!s_task && !s_acceptData) {
        oldBuffer = s_ring;
        s_ring = buffer;
        s_capacity = capacity;
        s_codec = codec;
        s_bitrate = bitrate;
        resetRingLocked();
        s_acceptData = true;
        buffer = nullptr;
    }
    portEXIT_CRITICAL(&s_mux);
    if(oldBuffer) heap_caps_free(oldBuffer);
    if(buffer) heap_caps_free(buffer);
}

void recorderFeed(const uint8_t* data, size_t length) {
    if(!data || !length) return;
    portENTER_CRITICAL(&s_mux);
    if(s_ring && s_acceptData) {
        size_t pos = (size_t)(s_writeSeq % s_capacity);
        size_t firstPart = length;
        if(firstPart > s_capacity - pos) firstPart = s_capacity - pos;
        memcpy(s_ring + pos, data, firstPart);
        if(length > firstPart) memcpy(s_ring, data + firstPart, length - firstPart);
        if(s_codec == 3 && !s_adifPrefixValid && length >= 8 &&
           data[0] == 'A' && data[1] == 'D' && data[2] == 'I' && data[3] == 'F') {
            s_adifPrefixLen = (length > sizeof(s_adifPrefix)) ? sizeof(s_adifPrefix) : length;
            memcpy(s_adifPrefix, data, s_adifPrefixLen);
            s_adifPrefixEndSeq = s_writeSeq + s_adifPrefixLen;
            s_adifPrefixValid = true;
        } else if(s_codec == 3 && s_adifPrefixValid) {
            s_adifFrameStarts[s_adifFrameWrite] = s_writeSeq;
            s_adifFrameWrite = (s_adifFrameWrite + 1) % 512;
            if(s_adifFrameCount < 512) s_adifFrameCount++;
        }
        s_writeSeq += length;
        s_lastFeedMs = millis();
    }
    portEXIT_CRITICAL(&s_mux);
}

const char* recorderStart(int codec, uint32_t bitrate, uint16_t station) {
    if(codec != 2 && codec != 3) return "REC: not yet implemented for this format";
    if(!sdman.ready && !sdman.start()) return "REC: SD card mount failed";
    if(!s_ring) recorderConfigure(codec, bitrate);
    if(!s_ring) return "REC: bitrate not ready or PSRAM allocation failed";
    portENTER_CRITICAL(&s_mux);
    if(s_task || s_startPending) {
        portEXIT_CRITICAL(&s_mux);
        return "REC: already active";
    }
    s_station = station;
    s_stopRequested = false;
    s_resetPending = false;
    s_failed = false;
    s_lastFeedMs = millis();
    s_startPending = true;
    BaseType_t created = xTaskCreatePinnedToCore(recorderTask, "recorder", REC_TASK_STACK,
                                                  nullptr, REC_TASK_PRIORITY, &s_task, REC_TASK_CORE);
    if(created != pdPASS) {
        s_task = nullptr;
        s_startPending = false;
        portEXIT_CRITICAL(&s_mux);
        return "REC: cannot create recorder task";
    }
    portEXIT_CRITICAL(&s_mux);
    return "REC: start requested";
}

void recorderStop() {
    portENTER_CRITICAL(&s_mux);
    if(s_task || s_startPending) s_stopRequested = true;
    portEXIT_CRITICAL(&s_mux);
}

void recorderWait() {
    for(;;) {
        bool active;
        portENTER_CRITICAL(&s_mux);
        active = (s_task != nullptr) || s_startPending;
        portEXIT_CRITICAL(&s_mux);
        if(!active) break;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

void recorderReset() {
    portENTER_CRITICAL(&s_mux);
    if(s_task || s_startPending) {
        s_stopRequested = true;
        s_resetPending = true;
        s_acceptData = false;
    } else {
        resetRingLocked();
        s_codec = 0;
        s_bitrate = 0;
        s_acceptData = false;
    }
    portEXIT_CRITICAL(&s_mux);
}

#else

void recorderConfigure(int, uint32_t) {}
void recorderFeed(const uint8_t*, size_t) {}
const char* recorderStart(int, uint32_t, uint16_t) { return "REC: SD support is disabled"; }
void recorderStop() {}
void recorderWait() {}
void recorderReset() {}

#endif
