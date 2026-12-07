#pragma once

#include "dlna_playlist.h"

#ifdef USE_DLNA
bool dlnaWorkerDiscover();
bool dlnaWorkerSelectServer(uint8_t index);
bool dlnaWorkerBrowseRoot(uint32_t startingIndex = 0);
bool dlnaWorkerBrowseFolder(const char* objectId, uint32_t startingIndex = 0);
bool dlnaWorkerOpenPlaylist(const char* objectId);
bool dlnaWorkerReadId3V1(const char* url, uint32_t fileSize, uint16_t track);
void dlnaWorkerResetTrackMetadata(uint16_t track);
void dlnaWorkerMarkId3V2Title();
bool dlnaWorkerHasId3V2Title(uint16_t track);
void dlnaWorkerMarkId3V1Title(uint16_t track);
bool dlnaWorkerHasId3V1Title(uint16_t track);
bool dlnaWorkerRestore(bool autoPlay);
#endif
