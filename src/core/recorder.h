#ifndef RECORDER_H
#define RECORDER_H

#include <stddef.h>
#include <stdint.h>

void recorderConfigure(int codec, uint32_t bitrate);
void recorderFeed(const uint8_t* data, size_t length);
void recorderSetFlacStreamInfo(const uint8_t* streamInfo, size_t length);
void recorderObserveFlacData(const uint8_t* data, size_t length);
const char* recorderStart(int codec, uint32_t bitrate, uint16_t station);
void recorderStop();
bool recorderIsRecording();
void recorderWait();
void recorderReset();

#endif
