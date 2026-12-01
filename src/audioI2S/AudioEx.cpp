#include "AudioEx.h"
#include "spdif.h"
#include "../core/options.h"
#include "../core/config.h"
#include "../core/player.h"
#include "../core/display.h"
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <strings.h>

extern void audio_info(const char*) __attribute__((weak));
extern void audio_id3data(const char*) __attribute__((weak));
extern void audio_id3artist(const char*) __attribute__((weak));
extern void audio_id3album(const char*) __attribute__((weak));
extern void audio_id3title(const char*) __attribute__((weak));
extern void audio_bitrate(const char*) __attribute__((weak));
extern void audio_showstation(const char*) __attribute__((weak));
extern void audio_showstreamtitle(const char*) __attribute__((weak));
extern void audio_eof_mp3(const char*) __attribute__((weak));
extern void audio_eof_stream(const char*) __attribute__((weak));
extern void audio_lasthost(const char*) __attribute__((weak));
extern void audio_icyurl(const char*) __attribute__((weak));
extern void audio_icydescription(const char*) __attribute__((weak));
extern void audio_beginSDread() __attribute__((weak));
extern void audio_progress(uint32_t, uint32_t) __attribute__((weak));

extern Player player;

namespace {
std::atomic<bool> s_spdifOutput{false};
bool s_spdifInitialized = false;
uint32_t s_spdifClockRate = 0;
std::atomic<uint8_t> s_vuLeft{0};
std::atomic<uint8_t> s_vuRight{0};

uint32_t spdifClockForRate(uint32_t rate) {
    if (!rate) rate = 44100;
    while (rate < 32000) rate *= 2;
    return rate * 2;
}

void audioInfoAdapter(Audio::msg_t m) {
    const char* value = m.msg ? m.msg : "";
    switch (m.e) {
        case Audio::evt_info:
        case Audio::evt_log:
            if (audio_info) audio_info(value);
            break;
        case Audio::evt_id3data:
            if (strncmp(value, "Artist: ", 8) == 0 && audio_id3artist) audio_id3artist(value + 8);
            else if (strncmp(value, "Album: ", 7) == 0 && audio_id3album) audio_id3album(value + 7);
            else if (strncmp(value, "Title: ", 7) == 0 && audio_id3title) audio_id3title(value + 7);
            else if (strncasecmp(value, "ARTIST=", 7) == 0 && audio_id3artist) audio_id3artist(value + 7);
            else if (strncasecmp(value, "ALBUM=", 6) == 0 && audio_id3album) audio_id3album(value + 6);
            else if (strncasecmp(value, "TITLE=", 6) == 0 && audio_id3title) audio_id3title(value + 6);
            if (audio_id3data) audio_id3data(value);
            break;
        case Audio::evt_bitrate:
            if (audio_bitrate) audio_bitrate(value);
            break;
        case Audio::evt_name:
            if (audio_showstation) audio_showstation(value);
            break;
        case Audio::evt_streamtitle:
            if (audio_showstreamtitle) audio_showstreamtitle(value);
            break;
        case Audio::evt_eof:
            if (config.getMode() == PM_SDCARD) {
                if (audio_eof_mp3) audio_eof_mp3(value);
            } else {
                if (audio_eof_stream) audio_eof_stream(value);
            }
            break;
        case Audio::evt_lasthost:
            if (audio_lasthost) audio_lasthost(value);
            break;
        case Audio::evt_icyurl:
            if (audio_icyurl) audio_icyurl(value);
            break;
        case Audio::evt_icydescription:
            if (audio_icydescription) audio_icydescription(value);
            break;
        default:
            break;
    }
}
} // namespace

AudioEx::AudioEx() : Audio(I2S_NUM_1) {
    Audio::audio_info_callback = audioInfoAdapter;
}

void AudioEx::setOutput(bool spdif) {
    bool enable = spdif && (SPDIF_OUT != 255);
    s_spdifOutput.store(enable, std::memory_order_release);
    spdif_clear_queue();

    if (enable) {
        s_spdifClockRate = spdifClockForRate(getSampleRate());
        if (!s_spdifInitialized) {
            spdif_init(44100);
            s_spdifInitialized = true;
            spdif_set_sample_rate(s_spdifClockRate);
        } else {
            spdif_set_sample_rate(s_spdifClockRate);
            spdif_set_enabled(true);
        }
    } else if (s_spdifInitialized) {
        spdif_set_enabled(false);
        // Restore the I2S1 GPIO matrix if SPDIF previously used the same DATA pin.
        if (!Audio::setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT)) {
            log_e("Failed to restore I2S DAC pin routing");
        }
    }
}

void AudioEx::setDefaults() {
    m_pendingFilePos = 0;
    eofHeader = false;
    stopSong();
    spdif_clear_queue();
}

bool AudioEx::connecttoFS(fs::FS& fs, const char* path, uint32_t resumeFilePos) {
    eofHeader = false;
    m_pendingFilePos = resumeFilePos;
    bool ok = Audio::connecttoFS(fs, path);
    if (!ok) {
        m_pendingFilePos = 0;
        return false;
    }
    if (audio_beginSDread) audio_beginSDread();
    if (audio_progress) audio_progress(0, getFileSize());
    return true;
}

void AudioEx::loop() {
    static int lastCodec = -1;
    if (m_pendingFilePos && isRunning() && getBitRate()) {
        if (setAudioFilePosition(m_pendingFilePos)) m_pendingFilePos = 0;
    }

    Audio::loop();
    if (!isRunning()) {
        s_vuLeft.store(0, std::memory_order_relaxed);
        s_vuRight.store(0, std::memory_order_relaxed);
    }

    // Header parsing can make the bitrate and data start available in this call.
    if (m_pendingFilePos && isRunning() && getBitRate()) {
        if (setAudioFilePosition(m_pendingFilePos)) m_pendingFilePos = 0;
    }

    if (getCodec() != 0 && getBitRate()) eofHeader = true;

    const int codec = getCodec();
    if (codec != lastCodec && codec != 0) {
        lastCodec = codec;
        switch (codec) {
            case 1: config.setBitrateFormat(BF_WAV); break;
            case 2: config.setBitrateFormat(BF_MP3); break;
            case 3:
            case 4: config.setBitrateFormat(BF_AAC); break;
            case 5: config.setBitrateFormat(BF_FLAC); break;
            case 6: config.setBitrateFormat(BF_OPUS); break;
            case 7: config.setBitrateFormat(BF_VORB); break;
            case 8: config.setBitrateFormat(BF_OGG); break;
            default: config.setBitrateFormat(BF_UNKNOWN); break;
        }
        display.putRequest(DBITRATE);
    }

}

uint32_t AudioEx::getFilePos() {
    // The old yoRadio API returned the read position before subtracting buffered bytes.
    return getAudioFilePosition() + inBufferFilled();
}

bool AudioEx::setFilePos(uint32_t pos) {
    return setAudioFilePosition(pos);
}

uint16_t AudioEx::get_VUlevel(uint16_t dimension) {
    if (dimension > 255) dimension = 255;
    if (!config.store.vumeter || config.vuThreshold == 0 || (s_vuLeft.load(std::memory_order_relaxed) == 0 && s_vuRight.load(std::memory_order_relaxed) == 0)) {
        return (dimension << 8) | (dimension & 0xFF);
    }
    uint16_t left = std::min<uint16_t>(s_vuLeft.load(std::memory_order_relaxed), config.vuThreshold);
    uint16_t right = std::min<uint16_t>(s_vuRight.load(std::memory_order_relaxed), config.vuThreshold);
    uint8_t l = map(left, config.vuThreshold, 0, 0, dimension);
    uint8_t r = map(right, config.vuThreshold, 0, 0, dimension);
    return (static_cast<uint16_t>(l) << 8) | r;
}

// Called by audioI2S 4.0.1 after volume, balance and tone processing.
void audio_process_i2s(int32_t* outBuff, int16_t validSamples, bool* continueI2S) {
    if (!outBuff || validSamples <= 0) return;

    int32_t peakLeft = 0;
    int32_t peakRight = 0;
    for (int32_t i = 0; i + 1 < validSamples; i += 2) {
        int32_t left = outBuff[i] >> 16;
        int32_t right = outBuff[i + 1] >> 16;
        peakLeft = std::max(peakLeft, std::abs(left));
        peakRight = std::max(peakRight, std::abs(right));
    }
    s_vuLeft.store(static_cast<uint8_t>(std::min<int32_t>(255, peakLeft >> 7)), std::memory_order_relaxed);
    s_vuRight.store(static_cast<uint8_t>(std::min<int32_t>(255, peakRight >> 7)), std::memory_order_relaxed);

    if (!s_spdifOutput.load(std::memory_order_acquire)) {
        if (continueI2S) *continueI2S = true;
        return;
    }

    if (continueI2S) *continueI2S = false;

    uint32_t sourceRate = player.getSampleRate();
    uint32_t clockRate = spdifClockForRate(sourceRate);
    if (clockRate != s_spdifClockRate) {
        s_spdifClockRate = clockRate;
        spdif_set_sample_rate(clockRate);
    }

    int16_t sample[2];
    for (int32_t i = 0; i + 1 < validSamples; i += 2) {
        sample[0] = static_cast<int16_t>(outBuff[i] >> 16);
        sample[1] = static_cast<int16_t>(outBuff[i + 1] >> 16);
        bool ok = spdif_write(sample);
        if (sourceRate < 32000 && ok) ok = spdif_write(sample);
        if (sourceRate < 16000 && ok) {
            ok = spdif_write(sample);
            if (ok) ok = spdif_write(sample);
        }
        if (!ok) break;
    }
}
