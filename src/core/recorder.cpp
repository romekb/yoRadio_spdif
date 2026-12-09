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
#include "netserver.h"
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
#ifndef REC_OGG_HEADER_MAX
#define REC_OGG_HEADER_MAX 65536
#endif

static uint8_t* s_ring = nullptr;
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
static uint8_t s_flacHeader[42] = {0};
static bool s_flacHeaderValid = false;
static uint8_t s_flacCapture[42] = {0};
static size_t s_flacCaptureLength = 0;
static bool s_flacCaptureRejected = false;
static uint8_t* s_oggHeader = nullptr;
static size_t s_oggCaptureLength = 0, s_oggParsedLength = 0, s_oggHeaderLength = 0;
static uint64_t s_oggCaptureStartSeq = 0, s_oggHeaderEndSeq = 0;
static uint8_t s_oggPacketProbe[16] = {0};
static size_t s_oggPacketProbeLength = 0;
static uint16_t s_oggPacketsCompleted = 0, s_oggExpectedPackets = 0;
static bool s_oggFlacUnknownCount = false, s_oggMode = false;
static bool s_oggHeaderReady = false, s_oggCaptureFailed = false;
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

static uint8_t flacCrc8(const uint8_t* data, size_t length) {
    uint8_t crc = 0;
    for(size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for(uint8_t bit = 0; bit < 8; ++bit)
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
    }
    return crc;
}

static bool validFlacFrameHeader(uint64_t seq, uint64_t limit) {
    uint8_t header[16];
    size_t available = (size_t)((limit - seq) > sizeof(header) ? sizeof(header) : (limit - seq));
    if(available < 6) return false;
    for(size_t i = 0; i < available; ++i) header[i] = ringByte(seq + i);
    if(header[0] != 0xFF || (header[1] & 0xFE) != 0xF8) return false;
    uint8_t blockCode = header[2] >> 4;
    uint8_t rateCode = header[2] & 0x0F;
    uint8_t channelAssignment = header[3] >> 4;
    uint8_t sampleSize = (header[3] >> 1) & 7;
    if(!blockCode || rateCode == 15 || channelAssignment > 10 || sampleSize == 3 || sampleSize == 7 || (header[3] & 1)) return false;

    size_t pos = 4;
    uint8_t first = header[pos++];
    uint8_t utfLength;
    if((first & 0x80) == 0) utfLength = 1;
    else if((first & 0xE0) == 0xC0) utfLength = 2;
    else if((first & 0xF0) == 0xE0) utfLength = 3;
    else if((first & 0xF8) == 0xF0) utfLength = 4;
    else if((first & 0xFC) == 0xF8) utfLength = 5;
    else if((first & 0xFE) == 0xFC) utfLength = 6;
    else if(first == 0xFE) utfLength = 7;
    else return false;
    if(pos + utfLength - 1 > available) return false;
    for(uint8_t i = 1; i < utfLength; ++i)
        if((header[pos++] & 0xC0) != 0x80) return false;

    if(blockCode == 6) ++pos;
    else if(blockCode == 7) pos += 2;
    if(rateCode == 12) ++pos;
    else if(rateCode == 13 || rateCode == 14) pos += 2;
    if(pos >= available || pos >= sizeof(header)) return false;
    return flacCrc8(header, pos) == header[pos];
}

static bool findFlacStart(uint64_t first, uint64_t limit, uint64_t* found) {
    if(limit < first + 8) return false;
    for(uint64_t p = first; p + 8 <= limit; ++p) {
        if(ringByte(p) == 0xFF && validFlacFrameHeader(p, limit)) {
            *found = p;
            return true;
        }
    }
    return false;
}


static bool ensureOggHeaderBuffer() {
    if(s_oggHeader) return true;
    s_oggHeader = (uint8_t*)heap_caps_malloc(REC_OGG_HEADER_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(!s_oggHeader) {
        Serial.println("REC: cannot allocate Ogg header buffer");
        return false;
    }
    return true;
}

static void resetOggCapture() {
    s_oggCaptureLength = s_oggParsedLength = s_oggHeaderLength = 0;
    s_oggCaptureStartSeq = s_oggHeaderEndSeq = 0;
    s_oggPacketProbeLength = 0;
    s_oggPacketsCompleted = s_oggExpectedPackets = 0;
    s_oggFlacUnknownCount = false;
    s_oggHeaderReady = s_oggCaptureFailed = false;
    memset(s_oggPacketProbe, 0, sizeof(s_oggPacketProbe));
}

static void observeOggData(const uint8_t* data, size_t length, uint64_t sequenceStart) {
    if(!data || !length || s_oggHeaderReady || s_oggCaptureFailed) return;
    if(!ensureOggHeaderBuffer()) { s_oggCaptureFailed = true; return; }
    if(!s_oggCaptureLength) s_oggCaptureStartSeq = sequenceStart;
    if(length > REC_OGG_HEADER_MAX - s_oggCaptureLength) {
        s_oggCaptureFailed = true;
        Serial.println("REC: Ogg headers exceed capture limit");
        return;
    }
    memcpy(s_oggHeader + s_oggCaptureLength, data, length);
    s_oggCaptureLength += length;

    while(s_oggParsedLength + 27 <= s_oggCaptureLength) {
        const size_t page = s_oggParsedLength;
        if(memcmp(s_oggHeader + page, "OggS", 4) != 0 || s_oggHeader[page + 4] != 0) {
            s_oggCaptureFailed = true;
            Serial.println("REC: invalid Ogg page while capturing headers");
            return;
        }
        const uint8_t segments = s_oggHeader[page + 26];
        const size_t tableEnd = page + 27 + segments;
        if(tableEnd > s_oggCaptureLength) return;
        size_t payloadLength = 0;
        for(uint8_t i = 0; i < segments; ++i) payloadLength += s_oggHeader[page + 27 + i];
        const size_t pageEnd = tableEnd + payloadLength;
        if(pageEnd > s_oggCaptureLength) return;

        size_t payloadPos = tableEnd;
        for(uint8_t i = 0; i < segments; ++i) {
            const uint8_t lace = s_oggHeader[page + 27 + i];
            const size_t copyLength = (lace < sizeof(s_oggPacketProbe) - s_oggPacketProbeLength)
                                    ? lace : sizeof(s_oggPacketProbe) - s_oggPacketProbeLength;
            if(copyLength) {
                memcpy(s_oggPacketProbe + s_oggPacketProbeLength, s_oggHeader + payloadPos, copyLength);
                s_oggPacketProbeLength += copyLength;
            }
            payloadPos += lace;
            if(lace < 255) {
                ++s_oggPacketsCompleted;
                if(s_oggPacketsCompleted == 1) {
                    if(s_oggPacketProbeLength >= 8 && memcmp(s_oggPacketProbe, "OpusHead", 8) == 0) {
                        s_oggExpectedPackets = 2;
                    } else if(s_oggPacketProbeLength >= 7 && s_oggPacketProbe[0] == 1 &&
                              memcmp(s_oggPacketProbe + 1, "vorbis", 6) == 0) {
                        s_oggExpectedPackets = 3;
                    } else if(s_oggPacketProbeLength >= 9 && s_oggPacketProbe[0] == 0x7F &&
                              memcmp(s_oggPacketProbe + 1, "FLAC", 4) == 0) {
                        uint16_t following = ((uint16_t)s_oggPacketProbe[7] << 8) | s_oggPacketProbe[8];
                        if(following) s_oggExpectedPackets = (uint16_t)(following + 1);
                        else s_oggFlacUnknownCount = true;
                    } else {
                        s_oggCaptureFailed = true;
                        Serial.println("REC: unsupported Ogg identification packet");
                        return;
                    }
                } else if(s_oggFlacUnknownCount && s_oggPacketProbeLength &&
                          (s_oggPacketProbe[0] & 0x80)) {
                    s_oggExpectedPackets = s_oggPacketsCompleted;
                }
                s_oggPacketProbeLength = 0;
            }
        }
        s_oggParsedLength = pageEnd;
        if(s_oggExpectedPackets && s_oggPacketsCompleted >= s_oggExpectedPackets) {
            s_oggHeaderLength = pageEnd;
            s_oggHeaderEndSeq = s_oggCaptureStartSeq + pageEnd;
            portENTER_CRITICAL(&s_mux);
            s_oggHeaderReady = true;
            portEXIT_CRITICAL(&s_mux);
            Serial.printf("REC: Ogg headers captured: %u bytes\n", (unsigned)s_oggHeaderLength);
            return;
        }
    }
}

static bool findOggStart(uint64_t first, uint64_t limit, uint64_t* found) {
    if(limit < first + 28) return false;
    for(uint64_t p = first; p + 28 <= limit; ++p) {
        if(ringByte(p) != 'O' || ringByte(p + 1) != 'g' ||
           ringByte(p + 2) != 'g' || ringByte(p + 3) != 'S' ||
           ringByte(p + 4) != 0 || (ringByte(p + 5) & 0x01)) continue;
        uint8_t segments = ringByte(p + 26);
        if(p + 27 + segments > limit) continue;
        uint64_t pageLength = 27 + segments;
        for(uint8_t i = 0; i < segments; ++i) pageLength += ringByte(p + 27 + i);
        if(p + pageLength <= limit) { *found = p; return true; }
    }
    return false;
}

static void resetRingLocked() {
    s_writeSeq = 0;
    s_readSeq = 0;
    s_failed = false;
}

static uint32_t oggPageCrc32(const uint8_t* page, size_t length) {
    uint32_t crc = 0;
    for(size_t i = 0; i < length; ++i) {
        uint8_t value = (i >= 22 && i <= 25) ? 0 : page[i];
        crc ^= (uint32_t)value << 24;
        for(uint8_t bit = 0; bit < 8; ++bit)
            crc = (crc & 0x80000000UL) ? (crc << 1) ^ 0x04C11DB7UL : crc << 1;
    }
    return crc;
}

static bool flacFrameHeaderSamples(const uint8_t* header, size_t available,
                                   size_t* headerLength, uint32_t* samples) {
    if(available < 6 || header[0] != 0xFF || (header[1] & 0xFE) != 0xF8) return false;
    uint8_t blockCode = header[2] >> 4;
    uint8_t rateCode = header[2] & 0x0F;
    uint8_t channelAssignment = header[3] >> 4;
    uint8_t sampleSize = (header[3] >> 1) & 7;
    if(!blockCode || rateCode == 15 || channelAssignment > 10 ||
       sampleSize == 3 || sampleSize == 7 || (header[3] & 1)) return false;
    size_t pos = 4;
    uint8_t first = header[pos++];
    uint8_t utfLength;
    if((first & 0x80) == 0) utfLength = 1;
    else if((first & 0xE0) == 0xC0) utfLength = 2;
    else if((first & 0xF0) == 0xE0) utfLength = 3;
    else if((first & 0xF8) == 0xF0) utfLength = 4;
    else if((first & 0xFC) == 0xF8) utfLength = 5;
    else if((first & 0xFE) == 0xFC) utfLength = 6;
    else if(first == 0xFE) utfLength = 7;
    else return false;
    if(pos + utfLength - 1 > available) return false;
    for(uint8_t i = 1; i < utfLength; ++i) {
        if((header[pos++] & 0xC0) != 0x80) return false;
    }
    uint32_t blockSize = 0;
    if(blockCode == 1) blockSize = 192;
    else if(blockCode <= 5) blockSize = 576UL << (blockCode - 2);
    else if(blockCode == 6) {
        if(pos >= available) return false;
        blockSize = (uint32_t)header[pos++] + 1;
    } else if(blockCode == 7) {
        if(pos + 2 > available) return false;
        blockSize = (((uint32_t)header[pos] << 8) | header[pos + 1]) + 1;
        pos += 2;
    } else blockSize = 256UL << (blockCode - 8);
    if(rateCode == 12) pos += 1;
    else if(rateCode == 13 || rateCode == 14) pos += 2;
    if(pos >= available || pos >= 16 || flacCrc8(header, pos) != header[pos]) return false;
    *headerLength = pos + 1;
    *samples = blockSize;
    return true;
}

static void recorderScanFlacSamples(const uint8_t* data, size_t length,
                                    uint8_t* scanBuffer, size_t* pendingLength,
                                    uint64_t* totalSamples, bool final) {
    size_t pending = *pendingLength;
    if(pending) memcpy(scanBuffer, scanBuffer + 4096, pending);
    if(length) memcpy(scanBuffer + pending, data, length);
    size_t scanLength = pending + length;
    size_t scanLimit = final ? scanLength : (scanLength >= 16 ? scanLength - 15 : 0);
    for(size_t i = 0; i < scanLimit; ++i) {
        if(scanBuffer[i] != 0xFF || i + 1 >= scanLength || (scanBuffer[i + 1] & 0xFE) != 0xF8) continue;
        size_t headerLength = 0;
        uint32_t samples = 0;
        if(flacFrameHeaderSamples(scanBuffer + i, scanLength - i, &headerLength, &samples)) {
            *totalSamples += samples;
            if(*totalSamples > 0xFFFFFFFFFULL) *totalSamples = 0xFFFFFFFFFULL;
            i += headerLength - 1;
        }
    }
    if(final) {
        *pendingLength = 0;
    } else {
        size_t keep = scanLength < 15 ? scanLength : 15;
        if(keep) memcpy(scanBuffer + 4096, scanBuffer + scanLength - keep, keep);
        *pendingLength = keep;
    }
}

static void recorderFinalizeFlacHeader(File& file, uint64_t totalSamples) {
    if(!totalSamples) {
        Serial.println("REC: FLAC sample count unavailable");
        return;
    }
    s_flacHeader[8 + 13] = (uint8_t)((s_flacHeader[8 + 13] & 0xF0) | ((totalSamples >> 32) & 0x0F));
    for(uint8_t i = 0; i < 4; ++i)
        s_flacHeader[8 + 14 + i] = (uint8_t)(totalSamples >> (24 - 8 * i));
    if(!file.seek(0) || file.write(s_flacHeader, sizeof(s_flacHeader)) != sizeof(s_flacHeader))
        Serial.println("REC: cannot update FLAC STREAMINFO");
    else
        Serial.printf("REC: FLAC duration samples %llu\n", (unsigned long long)totalSamples);
}
static bool recorderWriteOggFlacPages(File& file, uint32_t recordingStartedAt) {
    static const size_t OGG_MAX_PAGE_SIZE = 65307;
    static const uint64_t OGG_FLAC_FIRST_PAGE_SAMPLES = 16384;
    uint8_t* page = (uint8_t*)heap_caps_malloc(OGG_MAX_PAGE_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(!page) {
        Serial.println("REC: cannot allocate Ogg page buffer");
        return false;
    }

    bool success = true;
    bool baseReady = false;
    uint64_t granuleBase = 0;
    for(;;) {
        size_t pageLength = 0;
        uint64_t pageSeq = 0;
        bool pageReady = false;
        bool stopNow = false;
        bool waitForData = false;
        bool timeLimitReached = false;

        portENTER_CRITICAL(&s_mux);
        uint64_t available = s_writeSeq - s_readSeq;
        if(!s_stopRequested && MAX_REC_TIME > 0 &&
           (uint32_t)(millis() - recordingStartedAt) >= (uint32_t)MAX_REC_TIME * 60000UL) {
            s_stopRequested = true;
            timeLimitReached = true;
        }
        if(!s_stopRequested && (uint32_t)(millis() - s_lastFeedMs) > REC_STREAM_TIMEOUT_MS)
            s_stopRequested = true;
        if(available > s_capacity) {
            s_failed = true;
            s_stopRequested = true;
            success = false;
        } else if(available >= 27) {
            uint8_t header[282];
            size_t pos = (size_t)(s_readSeq % s_capacity);
            size_t firstPart = 27;
            if(firstPart > s_capacity - pos) firstPart = s_capacity - pos;
            memcpy(header, s_ring + pos, firstPart);
            if(27 > firstPart) memcpy(header + firstPart, s_ring, 27 - firstPart);
            if(memcmp(header, "OggS", 4) != 0 || header[4] != 0) {
                success = false;
            } else {
                uint8_t segments = header[26];
                size_t tableLength = 27 + segments;
                if(available >= tableLength) {
                    pos = (size_t)(s_readSeq % s_capacity);
                    firstPart = tableLength;
                    if(firstPart > s_capacity - pos) firstPart = s_capacity - pos;
                    memcpy(header, s_ring + pos, firstPart);
                    if(tableLength > firstPart) memcpy(header + firstPart, s_ring, tableLength - firstPart);
                    pageLength = tableLength;
                    for(uint8_t i = 0; i < segments; ++i) pageLength += header[27 + i];
                    if(pageLength > OGG_MAX_PAGE_SIZE) {
                        success = false;
                    } else if(available >= pageLength) {
                        pageSeq = s_readSeq;
                        pageReady = true;
                    } else {
                        pageLength = 0;
                        waitForData = true;
                    }
                } else {
                    waitForData = true;
                }
            }
        } else if(available) {
            waitForData = true;
        }
        if(s_stopRequested && !pageReady) {
            s_readSeq = s_writeSeq;
            stopNow = true;
        } else if(!pageReady) {
            stopNow = s_stopRequested && (s_readSeq == s_writeSeq);
        }
        if(!pageReady && !stopNow && success) waitForData = true;
        portEXIT_CRITICAL(&s_mux);

        if(timeLimitReached) Serial.println("REC: maximum recording time reached");
        if(!success) {
            Serial.println("REC: invalid Ogg page or page buffer overflow");
            break;
        }
        if(pageReady) {
            size_t pos = (size_t)(pageSeq % s_capacity);
            size_t firstPart = pageLength;
            if(firstPart > s_capacity - pos) firstPart = s_capacity - pos;
            memcpy(page, s_ring + pos, firstPart);
            if(pageLength > firstPart) memcpy(page + firstPart, s_ring, pageLength - firstPart);

            portENTER_CRITICAL(&s_mux);
            if(s_readSeq != pageSeq || (s_writeSeq - s_readSeq) > s_capacity) {
                success = false;
            } else {
                s_readSeq += pageLength;
            }
            portEXIT_CRITICAL(&s_mux);
            if(!success) {
                Serial.println("REC: Ogg ring buffer overrun");
                break;
            }

            uint64_t granule = 0;
            for(uint8_t i = 0; i < 8; ++i)
                granule |= (uint64_t)page[6 + i] << (8 * i);
            if(granule != UINT64_MAX) {
                if(!baseReady) {
                    granuleBase = (granule >= OGG_FLAC_FIRST_PAGE_SAMPLES)
                                ? granule - OGG_FLAC_FIRST_PAGE_SAMPLES : 0;
                    baseReady = true;
                }
                granule = (granule >= granuleBase) ? granule - granuleBase : 0;
                for(uint8_t i = 0; i < 8; ++i)
                    page[6 + i] = (uint8_t)(granule >> (8 * i));
                uint32_t crc = oggPageCrc32(page, pageLength);
                page[22] = (uint8_t)crc;
                page[23] = (uint8_t)(crc >> 8);
                page[24] = (uint8_t)(crc >> 16);
                page[25] = (uint8_t)(crc >> 24);
            }
            if(file.write(page, pageLength) != pageLength) {
                Serial.println("REC: SD write error");
                success = false;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(1));
        } else if(stopNow) {
            break;
        } else if(waitForData) {
            vTaskDelay(pdMS_TO_TICKS(2));
        }
    }
    heap_caps_free(page);
    return success;
}
static void recorderTask(void* parameter) {
    (void)parameter;
    File file;
    char path[80];
    time_t now = time(nullptr);
    struct tm tmNow;
    const bool oggRecording = s_oggMode;
    const size_t oggHeaderLength = s_oggHeaderLength;
    const char* extension = (s_codec == 2) ? "mp3" :
                            ((s_codec == 3) ? "aac" :
                            ((s_codec == 7) ? "opus" :
                            ((s_codec == 9) ? "ogg" : (oggRecording ? "oga" : "flac"))));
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
    if(oggRecording) {
        size_t written = file.write(s_oggHeader, oggHeaderLength);
        if(written != oggHeaderLength) {
            Serial.println("REC: cannot write Ogg headers");
            file.close();
            sdman.remove(path);
            goto task_exit;
        }
    } else if(s_codec == 5) {
        size_t written = file.write(s_flacHeader, sizeof(s_flacHeader));
        if(written != sizeof(s_flacHeader)) {
            Serial.println("REC: cannot write FLAC header");
            file.close();
            sdman.remove(path);
            goto task_exit;
        }
    }

    uint32_t recordingStartedAt = 0;
    {
        uint32_t startedAt = millis();
        bool syncFound = false;
        uint64_t startSeq = 0;
        while(!syncFound && millis() - startedAt < 5000) {
            uint64_t limit;
            uint64_t oldest;
            portENTER_CRITICAL(&s_mux);
            limit = s_writeSeq;
            oldest = (limit > s_capacity) ? limit - s_capacity : 0;
            portEXIT_CRITICAL(&s_mux);
            if(oggRecording) {
                uint64_t searchFrom = (oldest > s_oggHeaderEndSeq) ? oldest : s_oggHeaderEndSeq;
                syncFound = findOggStart(searchFrom, limit, &startSeq);
            } else if(s_codec == 2) syncFound = findMp3Start(oldest, limit, &startSeq);
            else if(s_codec == 3) syncFound = findAacStart(oldest, limit, &startSeq);
            else syncFound = findFlacStart(oldest, limit, &startSeq);
            if(!syncFound) vTaskDelay(pdMS_TO_TICKS(20));
        }
        if(!syncFound) {
            if(oggRecording) Serial.println("REC: Ogg page not found in buffer");
            else if(s_codec == 2) Serial.println("REC: MP3 frame sync not found in buffer");
            else if(s_codec == 3) Serial.println("REC: AAC ADTS frame sync not found in buffer");
            else Serial.println("REC: FLAC frame sync not found in buffer");
            file.close();
            sdman.remove(path);
            goto task_exit;
        }
        portENTER_CRITICAL(&s_mux);
        s_readSeq = startSeq;
        s_startPending = false;
        portEXIT_CRITICAL(&s_mux);
        recordingStartedAt = millis();
        Serial.printf("REC: recording to %s\n", path);
    }

    {
        bool writeError = false;
        uint8_t* flacScanBuffer = nullptr;
        size_t flacPendingLength = 0;
        uint64_t flacTotalSamples = 0;
        if(!oggRecording && s_codec == 5) {
            flacScanBuffer = (uint8_t*)heap_caps_malloc(4096 + 15, MALLOC_CAP_8BIT);
            if(!flacScanBuffer) Serial.println("REC: cannot allocate FLAC scanner buffer");
        }
        if(oggRecording && s_codec == 5) {
            writeError = !recorderWriteOggFlacPages(file, recordingStartedAt);
        } else {
            uint8_t chunk[4096];
            for(;;) {
            size_t count = 0;
            bool stopNow = false;
            bool timeLimitReached = false;
            portENTER_CRITICAL(&s_mux);
            uint64_t available = s_writeSeq - s_readSeq;
            if(!s_stopRequested && MAX_REC_TIME > 0 &&
               (uint32_t)(millis() - recordingStartedAt) >= (uint32_t)MAX_REC_TIME * 60000UL) {
                s_stopRequested = true;
                timeLimitReached = true;
            }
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

            if(timeLimitReached) Serial.println("REC: maximum recording time reached");
            if(count) {
                size_t written = file.write(chunk, count);
                if(written != count) {
                    Serial.println("REC: SD write error");
                    writeError = true;
                    break;
                }
                if(flacScanBuffer)
                    recorderScanFlacSamples(chunk, count, flacScanBuffer, &flacPendingLength, &flacTotalSamples, false);
                vTaskDelay(pdMS_TO_TICKS(1));
            } else if(stopNow) {
                break;
            } else {
                vTaskDelay(pdMS_TO_TICKS(2));
            }
            }
        }
        if(flacScanBuffer) {
            recorderScanFlacSamples(nullptr, 0, flacScanBuffer, &flacPendingLength, &flacTotalSamples, true);
            recorderFinalizeFlacHeader(file, flacTotalSamples);
            heap_caps_free(flacScanBuffer);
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
        s_flacHeaderValid = false;
        s_flacCaptureLength = 0;
        s_flacCaptureRejected = false;
        s_oggMode = false;
        resetOggCapture();
    }
    portEXIT_CRITICAL(&s_mux);
    netserver.requestOnChange(RECSTATUS, 0);
    vTaskDelete(nullptr);
}

void recorderConfigure(int codec, uint32_t bitrate) {
    if(config.getMode() != PM_WEB) return;
    if((codec != 2 && codec != 3 && codec != 5 && codec != 7 && codec != 9) || !bitrate) return;
    if(codec == 7 || codec == 9) {
        s_oggMode = true;
        if(!ensureOggHeaderBuffer()) return;
    }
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

void recorderSetFlacStreamInfo(const uint8_t* streamInfo, size_t length) {
    if(!streamInfo || length != 34) return;
    portENTER_CRITICAL(&s_mux);
    memcpy(s_flacHeader, "fLaC", 4);
    s_flacHeader[4] = 0x80;
    s_flacHeader[5] = 0;
    s_flacHeader[6] = 0;
    s_flacHeader[7] = 34;
    memcpy(s_flacHeader + 8, streamInfo, 34);
    s_flacHeader[8 + 13] &= 0xF0;
    memset(s_flacHeader + 8 + 14, 0, 4);
    memset(s_flacHeader + 8 + 18, 0, 16);
    s_flacHeaderValid = true;
    portEXIT_CRITICAL(&s_mux);
}


void recorderObserveFlacData(const uint8_t* data, size_t length) {
    if(config.getMode() != PM_WEB || !data || !length) return;
    uint8_t streamInfo[34];
    bool streamInfoReady = false;
    bool oggDetected = false;

    portENTER_CRITICAL(&s_mux);
    if(!s_flacHeaderValid && !s_flacCaptureRejected) {
        size_t copyLength = sizeof(s_flacCapture) - s_flacCaptureLength;
        if(copyLength > length) copyLength = length;
        memcpy(s_flacCapture + s_flacCaptureLength, data, copyLength);
        s_flacCaptureLength += copyLength;

        if(s_flacCaptureLength >= 4 && memcmp(s_flacCapture, "OggS", 4) == 0) {
            s_oggMode = true;
            s_flacCaptureRejected = true;
            oggDetected = true;
        } else if(s_flacCaptureLength >= 4 && memcmp(s_flacCapture, "fLaC", 4) != 0) {
            s_flacCaptureRejected = true;
        } else if(s_flacCaptureLength >= 8) {
            uint8_t blockType = s_flacCapture[4] & 0x7F;
            uint32_t blockLength = ((uint32_t)s_flacCapture[5] << 16) |
                                   ((uint32_t)s_flacCapture[6] << 8) |
                                   s_flacCapture[7];
            if(blockType != 0 || blockLength != 34) {
                s_flacCaptureRejected = true;
            } else if(s_flacCaptureLength == sizeof(s_flacCapture)) {
                memcpy(streamInfo, s_flacCapture + 8, sizeof(streamInfo));
                streamInfoReady = true;
            }
        }
    }
    portEXIT_CRITICAL(&s_mux);

    if(oggDetected) {
        if(ensureOggHeaderBuffer()) recorderConfigure(5, 1000000);
    }
    if(streamInfoReady) recorderSetFlacStreamInfo(streamInfo, sizeof(streamInfo));
}

void recorderFeed(const uint8_t* data, size_t length) {
    if(config.getMode() != PM_WEB || !data || !length) return;
    uint64_t sequenceStart;
    int codec;
    portENTER_CRITICAL(&s_mux);
    sequenceStart = s_writeSeq;
    codec = s_codec;
    bool accepting = s_ring && s_acceptData;
    portEXIT_CRITICAL(&s_mux);
    if(!accepting) return;
    if(codec == 5 && !s_oggMode && length >= 4 && memcmp(data, "OggS", 4) == 0) {
        s_oggMode = true;
        ensureOggHeaderBuffer();
    }
    if(s_oggMode) observeOggData(data, length, sequenceStart);
    portENTER_CRITICAL(&s_mux);
    if(s_ring && s_acceptData) {
        size_t pos = (size_t)(s_writeSeq % s_capacity);
        size_t firstPart = length;
        if(firstPart > s_capacity - pos) firstPart = s_capacity - pos;
        memcpy(s_ring + pos, data, firstPart);
        if(length > firstPart) memcpy(s_ring, data + firstPart, length - firstPart);
        s_writeSeq += length;
        s_lastFeedMs = millis();
    }
    portEXIT_CRITICAL(&s_mux);
}

const char* recorderStart(int codec, uint32_t bitrate, uint16_t station) {
    if(config.getMode() != PM_WEB) return "REC: available only in WEB mode";
    if(codec != 2 && codec != 3 && codec != 5 && codec != 7 && codec != 9)
        return "REC: not yet implemented for this format";
    if(s_oggMode && (!s_oggHeaderReady || s_oggCaptureFailed))
        return "REC: Ogg stream headers are not ready";
    if(codec == 5 && !s_oggMode && !s_flacHeaderValid)
        return "REC: FLAC stream header is not ready";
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
    netserver.requestOnChange(RECSTATUS, 0);
    return "REC: start requested";
}

void recorderStop() {
    portENTER_CRITICAL(&s_mux);
    if(s_task || s_startPending) s_stopRequested = true;
    portEXIT_CRITICAL(&s_mux);
}

bool recorderIsRecording() {
    bool active;
    portENTER_CRITICAL(&s_mux);
    active = (s_task != nullptr) || s_startPending;
    portEXIT_CRITICAL(&s_mux);
    return active;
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
    uint8_t* releaseRing = nullptr;
    uint8_t* releaseOggHeader = nullptr;
    portENTER_CRITICAL(&s_mux);
    if(s_task || s_startPending) {
        s_stopRequested = true;
        s_resetPending = true;
        s_acceptData = false;
    } else {
        resetRingLocked();
        s_codec = 0;
        s_bitrate = 0;
        s_flacHeaderValid = false;
        s_flacCaptureLength = 0;
        s_flacCaptureRejected = false;
        s_oggMode = false;
        resetOggCapture();
        s_acceptData = false;
        if(config.getMode() != PM_WEB) {
            releaseRing = s_ring;
            s_ring = nullptr;
            s_capacity = 0;
            releaseOggHeader = s_oggHeader;
            s_oggHeader = nullptr;
        }
    }
    portEXIT_CRITICAL(&s_mux);
    if(releaseRing) heap_caps_free(releaseRing);
    if(releaseOggHeader) heap_caps_free(releaseOggHeader);
}

#else

void recorderConfigure(int, uint32_t) {}
void recorderFeed(const uint8_t*, size_t) {}
void recorderSetFlacStreamInfo(const uint8_t*, size_t) {}
void recorderObserveFlacData(const uint8_t*, size_t) {}
const char* recorderStart(int, uint32_t, uint16_t) { return "REC: SD support is disabled"; }
void recorderStop() {}
bool recorderIsRecording() { return false; }
void recorderWait() {}
void recorderReset() {}

#endif
