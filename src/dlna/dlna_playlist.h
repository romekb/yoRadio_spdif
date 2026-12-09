#pragma once
#include "dlna_client.h"

#ifdef USE_DLNA

// Persistent playback state stored in the main yoRadio config store.
struct DlnaResumeState {
  char serverUsn[128];
  char serverLocation[192];
  char playlistObjectId[128];
  uint16_t lastTrack;
};
void dlnaLoadResumeState(DlnaResumeState& state);
void dlnaSaveResumeServer(const DlnaServer& server);
void dlnaSaveResumePlaylist(const char* objectId, uint16_t track);
void dlnaSaveResumeTrack(uint16_t track);

// Discovery and selection
uint8_t dlnaDiscoverServers(uint32_t timeoutMs = 3000);
uint8_t dlnaServerCount();
const DlnaServer* dlnaServerAt(uint8_t index);
bool dlnaSelectServer(uint8_t index);
bool dlnaSelectServerDirect(const DlnaServer& server);
void dlnaDisconnectServer();
bool dlnaServerSelected();

// Directory browsing. Browse pages are allocated in PSRAM.
DlnaBrowsePage* dlnaCreateBrowsePage();
void dlnaFreeBrowsePage(DlnaBrowsePage* page);
bool dlnaBrowseRoot(DlnaBrowsePage* page, uint32_t startingIndex = 0);
bool dlnaBrowseFolder(const char* objectId, DlnaBrowsePage* page, uint32_t startingIndex = 0);

// Virtual playlist. The selected folder is treated as an ordered list of
// server objects; subfolders and unsupported files remain visible and are
// skipped only when selecting an item for playback.
bool dlnaOpenPlaylist(const char* objectId, uint32_t& trackCount);
bool dlnaGetPlaylistTrack(uint32_t index, DlnaEntry& entry);
// Resolve a server object index to a supported MP3/AAC/M4A track. Search
// direction follows the requested index relative to the current track;
// the search wraps and checks at most one complete playlist.
bool dlnaFindPlayableTrack(uint32_t requestedTrack, uint32_t& playableTrack,
                           bool forceSearchDown = false);
void dlnaMarkTrackPlaying(uint32_t track);
// Non-blocking cache-only accessor for display/UI tasks.
bool dlnaGetCachedPlaylistTitle(uint32_t index, char* title, size_t titleSize);
// Blocking cache-only accessor for HTTP playlist responses; waits for Browse to finish.
bool dlnaGetCachedPlaylistTitleBlocking(uint32_t index, char* title, size_t titleSize);
void dlnaClosePlaylist();
uint32_t dlnaPlaylistTrackCount();
const char* dlnaPlaylistObjectId();

#endif // USE_DLNA
