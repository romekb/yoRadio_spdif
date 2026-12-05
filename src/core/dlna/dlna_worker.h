#pragma once

#include "dlna_playlist.h"

#ifdef USE_DLNA
bool dlnaWorkerDiscover();
bool dlnaWorkerSelectServer(uint8_t index);
bool dlnaWorkerBrowseRoot(uint32_t startingIndex = 0);
bool dlnaWorkerBrowseFolder(const char* objectId, uint32_t startingIndex = 0);
bool dlnaWorkerOpenPlaylist(const char* objectId);
bool dlnaWorkerRequestPlaylistPage(uint32_t index);
bool dlnaWorkerRestore();
#endif
