// v0.9.710
#ifndef AUDIOHANDLERS_H
#define AUDIOHANDLERS_H

#if defined(USE_DLNA)
#include "../dlna/dlna_worker.h"
#endif

//=============================================//
//              Audio handlers                 //
//=============================================//

void audio_info(const char *info) {
  if(player.lockOutput) return;
  if(config.store.audioinfo) telnet.printf("##AUDIO.INFO#: %s\n", info);
  #ifdef USE_NEXTION
    nextion.audioinfo(info);
  #endif
  if (strstr(info, "format is aac")  != NULL) { config.setBitrateFormat(BF_AAC); display.putRequest(DBITRATE); }
  if (strstr(info, "format is flac") != NULL) { config.setBitrateFormat(BF_FLAC); display.putRequest(DBITRATE); }
  if (strstr(info, "format is mp3")  != NULL) { config.setBitrateFormat(BF_MP3); display.putRequest(DBITRATE); }
  if (strstr(info, "format is wav")  != NULL) { config.setBitrateFormat(BF_WAV); display.putRequest(DBITRATE); }
  if (strstr(info, "format is opus") != NULL) { config.setBitrateFormat(BF_OPUS); display.putRequest(DBITRATE); }
  if (strstr(info, "format is vorbis") != NULL) { config.setBitrateFormat(BF_VORB); display.putRequest(DBITRATE); }
  if (strstr(info, "skip metadata") != NULL) {
#if defined(USE_DLNA)
    // ID3v1 is stored at the end of the MP3 file, so the absence of ID3v2
    // must not replace a title already obtained by the DLNA worker.
    if(config.getMode()!=PM_DLNA ||
       !dlnaWorkerHasId3V1Title(config.lastStation()))
#endif
      config.setTitle(config.station.name);
  }
  if (strstr(info, "Account already in use") != NULL || strstr(info, "HTTP/1.0 401") != NULL) {
    player.setError(info);
    
  }
  char* ici; char b[20]={0};
  if ((ici = strstr(info, "BitRate: ")) != NULL) {
    strlcpy(b, ici + 9, 50);
    audio_bitrate(b);
  }
}

void audio_bitrate(const char *info)
{
  if(config.store.audioinfo) telnet.printf("%s %s\n", "##AUDIO.BITRATE#:", info);
  config.station.bitrate = atoi(info) / 1000;
  display.putRequest(DBITRATE);
  #ifdef USE_NEXTION
    nextion.bitrate(config.station.bitrate);
  #endif
  netserver.requestOnChange(BITRATE, 0);
}

bool printable(const char *info) {
  if(L10N_LANGUAGE!=RU) return true;
  bool p = true;
  for (int c = 0; c < strlen(info); c++)
  {
    if ((uint8_t)info[c] > 0x7e || (uint8_t)info[c] < 0x20) p = false;
  }
  if (!p) p = (uint8_t)info[0] >= 0xC2 && (uint8_t)info[1] >= 0x80 && (uint8_t)info[1] <= 0xBF;
  return p;
}

void audio_showstation(const char *info) {
  bool p = printable(info) && (strlen(info) > 0);(void)p;
  if(player.remoteStationName){
    config.setStation(p?info:config.station.name);
    display.putRequest(NEWSTATION);
    netserver.requestOnChange(STATION, 0);
  }
}

void audio_showstreamtitle(const char *info) {
#if defined(USE_DLNA)
  // Audio.cpp sends an empty title during HTTP connection setup. Do not let
  // that initialization clear an ID3v1 title already fetched by the DLNA worker.
  if(config.getMode()==PM_DLNA && (!info || !info[0]) &&
     dlnaWorkerHasId3V1Title(config.lastStation())) return;
#endif
  if (strstr(info, "Account already in use") != NULL || strstr(info, "HTTP/1.0 401") != NULL || strstr(info, "HTTP/1.1 401") != NULL) player.setError(info);
  bool p = printable(info) && (strlen(info) > 0);
  #ifdef DEBUG_TITLES
    config.setTitle(DEBUG_TITLES);
  #else
//    config.setTitle(p?info:config.station.name);
    config.setTitle(p?info:"");
  #endif
}

void audio_id3v1(const char *info){
#if defined(USE_DLNA)
  if(config.getMode()==PM_DLNA && dlnaWorkerHasId3V2Title(config.lastStation())) return;
#endif
  audio_showstreamtitle(info);
}

void audio_error(const char *info) {
  player.setError(info);
}

void audio_id3artist(const char *info){
  if(printable(info)) config.setStation(info);
  display.putRequest(NEWSTATION);
  netserver.requestOnChange(STATION, 0);
}

void audio_id3album(const char *info){
  static bool complete;
  if(player.lockOutput) return;
  if(printable(info)){
    if(strlen(config.station.title)==0){
      config.setTitle(info);
      complete = false;
    }else if(!complete) {
      char tmp[BUFLEN+3];
      snprintf(tmp, BUFLEN+3, "%s - %s", config.station.title, info);
      config.setTitle(tmp);
      complete = true;
    }
  }
}

void audio_id3title(const char *info){
#if defined(USE_DLNA)
  if(config.getMode()==PM_DLNA) dlnaWorkerMarkId3V2Title();
#endif
  audio_id3album(info);
}

void audio_beginSDread(){
  config.setTitle("");
}

void audio_id3data(const char *info){  //id3 metadata
    if(player.lockOutput) return;
    telnet.printf("##AUDIO.ID3#: %s\n", info);
}

void audio_eof_mp3(const char *info){  //end of file
    config.sdResumePos = 0;
    player.next();
}

void audio_eof_stream(const char *info){
#if defined(USE_DLNA)
  if(config.getMode()==PM_DLNA){
    player.next();
    return;
  }
#endif
  player.sendCommand({PR_STOP, 0});
  if(!player.resumeAfterUrl) return;
  if (config.getMode()==PM_WEB){
    player.sendCommand({PR_PLAY, config.lastStation()});
  }else{
    player.setResumeFilePos( config.sdResumePos==0?0:config.sdResumePos-player.sd_min);
    player.sendCommand({PR_PLAY, config.lastStation()});
  }
}

void audio_progress(uint32_t startpos, uint32_t endpos){
  player.sd_min = startpos;
  player.sd_max = endpos;
  netserver.requestOnChange(SDLEN, 0);
}

#endif