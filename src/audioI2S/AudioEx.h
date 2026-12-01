#pragma once

#include "Audio.h"
#include <stdint.h>

// yoRadio compatibility layer around upstream ESP32-audioI2S 4.0.1.
// I2S1 is reserved for the library; the SPDIF transmitter owns I2S0.
class AudioEx : public Audio {
public:
    AudioEx();

    void setOutput(bool spdif);
    void setDefaults();

    bool connecttoFS(fs::FS& fs, const char* path, uint32_t resumeFilePos = 0);
    void loop();

    // Preserve the legacy yoRadio API and its byte-position semantics.
    uint32_t getFilePos();
    bool setFilePos(uint32_t pos);

    uint16_t get_VUlevel(uint16_t dimension);

    bool eofHeader = false;

private:
    uint32_t m_pendingFilePos = 0;
};
