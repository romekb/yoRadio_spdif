#include "driver/i2s_types.h"
#include "options.h"
#include "player.h"
#include "config.h"
#include "telnet.h"
#include "display.h"
#include "sdmanager.h"
#include "netserver.h"
#include "timekeeper.h"
#if defined(USE_DLNA)
#include "../dlna/dlna_playlist.h"
#include "../dlna/dlna_worker.h"
#endif
#include "recorder.h"
#include "../displays/tools/l10n.h"
#include "../pluginsManager/pluginsManager.h"
#ifdef USE_NEXTION
#include "../displays/nextion.h"
#endif
Player player;
QueueHandle_t playerQueue;

#if VS1053_CS!=255 && !I2S_INTERNAL
  #if VS_HSPI
    Player::Player(): Audio(VS1053_CS, VS1053_DCS, VS1053_DREQ, &SPI2) {}
  #else
    Player::Player(): Audio(VS1053_CS, VS1053_DCS, VS1053_DREQ, &SPI) {}
  #endif
  void ResetChip(){
    pinMode(VS1053_RST, OUTPUT);
    digitalWrite(VS1053_RST, LOW);
    delay(30);
    digitalWrite(VS1053_RST, HIGH);
    delay(100);
  }
#else
  #if !I2S_INTERNAL
    Player::Player() {}
  #else
    Player::Player(): Audio(true, I2S_DAC_CHANNEL_BOTH_EN)  {}
    //Player::Player(): Audio(true, I2S_DAC_CHANNEL_LEFT_EN)  {}  // only left for CYD board
  #endif
#endif


void Player::init() {

  Serial.print("##[BOOT]#\tplayer.init\t");
  playerQueue=NULL;
  _resumeFilePos = 0;
  _hasError=false;
  playerQueue = xQueueCreate( 5, sizeof( playerRequestParams_t ) );
  setOutputPins(false);
  setOutput(config.store.dbgtouch);   // I2S or SPDIF
  delay(50);
#ifdef MQTT_ROOT_TOPIC
  memset(burl, 0, MQTT_BURL_SIZE);
#endif
  if(MUTE_PIN!=255) pinMode(MUTE_PIN, OUTPUT);
  #if I2S_DOUT!=255
    #if !I2S_INTERNAL
      setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
    #endif
  #else
    SPI.begin();
    if(VS1053_RST>0) ResetChip();
    begin();
  #endif
  setBalance(config.store.balance);
  setTone(config.store.bass, config.store.middle, config.store.trebble);
  setVolume(0);
  _status = STOPPED;
  _volTimer=false;
  //randomSeed(analogRead(0));
  #if PLAYER_FORCE_MONO
    forceMono(true);
  #endif
  _loadVol(config.store.volume);
  setConnectionTimeout(CONNECTION_TIMEOUT, CONNECTION_TIMEOUT_SSL);
  Serial.println("done");
}

void Player::sendCommand(playerRequestParams_t request){
  if(playerQueue==NULL) return;
  xQueueSend(playerQueue, &request, PLQ_SEND_DELAY);
}

void Player::resetQueue(){
  if(playerQueue!=NULL) xQueueReset(playerQueue);
}

void Player::stopInfo() {
  config.setSmartStart(0);
  netserver.requestOnChange(MODE, 0);
}

void Player::setError(){
  _hasError=true;
  config.setTitle(config.tmpBuf);
  telnet.printf("##ERROR#:\t%s\n", config.tmpBuf);
}

void Player::setError(const char *e){
  strlcpy(config.tmpBuf, e, sizeof(config.tmpBuf));
  setError();
}

void Player::_stop(bool alreadyStopped){
  log_i("%s called", __func__);
  if(config.getMode()==PM_SDCARD && !alreadyStopped) config.sdResumePos = player.getFilePos()-player.inBufferFilled();
#if defined(USE_DLNA)
  else if(config.getMode()==PM_DLNA && !alreadyStopped) {
    uint32_t pos = player.getFilePos();
    uint32_t buffered = player.inBufferFilled();
    config.dlnaResumePos = pos > buffered ? pos - buffered : 0;
    config.dlnaResumeTrack = config.lastStation();
  }
#endif
  _status = STOPPED;
  recorderStop();
  setOutputPins(false);
  if(!_hasError) config.setTitle((display.mode()==LOST || display.mode()==UPDATING)?"":LANG::const_PlStopped);
  config.station.bitrate = 0;
  config.setBitrateFormat(BF_UNKNOWN);
  #ifdef USE_NEXTION
    nextion.bitrate(config.station.bitrate);
  #endif
  setDefaults();
  if(!alreadyStopped) stopSong();
  netserver.requestOnChange(BITRATE, 0);
  display.putRequest(DBITRATE);
  display.putRequest(PSTOP);
  //setDefaults();
  //if(!alreadyStopped) stopSong();
  if(!lockOutput) stopInfo();
  if (player_on_stop_play) player_on_stop_play();
  pm.on_stop_play();
}

void Player::initHeaders(const char *file) {
  if(strlen(file)==0 || true) return; //TODO Read TAGs
  connecttoFS(sdman,file);
  eofHeader = false;
  while(!eofHeader) Audio::loop();
  //netserver.requestOnChange(SDPOS, 0);
  setDefaults();
}
void resetPlayer(){
  if(!config.store.watchdog) return;
  player.resetQueue();
  player.sendCommand({PR_STOP, 0});
  player.loop();
}

#ifndef PL_QUEUE_TICKS
  #define PL_QUEUE_TICKS 0
#endif
#ifndef PL_QUEUE_TICKS_ST
  #define PL_QUEUE_TICKS_ST 15
#endif
void Player::loop() {
  if(playerQueue==NULL) return;
  playerRequestParams_t requestP;
  if(xQueueReceive(playerQueue, &requestP, isRunning()?PL_QUEUE_TICKS:PL_QUEUE_TICKS_ST)){
    switch (requestP.type){
      case PR_STOP: _stop(); break;
      case PR_PLAY: {
        uint16_t stationId = (uint16_t)abs(requestP.payload);
        if (requestP.payload>0) config.setLastStation(stationId);
#if defined(USE_DLNA)
        if (config.getMode()==PM_DLNA && stationId) {
          // Fully close the previous HTTP stream before the synchronous Browse.
          // stopSong() only stops playback; setDefaults() also closes _client.
          if (_status == PLAYING) {
            setDefaults();
            setOutputPins(false);
            _status = STOPPED;
          }
          uint32_t playableTrack = 0;
          if (!dlnaFindPlayableTrack(stationId, playableTrack,
                                     (requestP.flags & PRF_DLNA_SEARCH_DOWN) != 0)) {
            if (playableTrack) config.setLastStation((uint16_t)playableTrack);
            else config.setLastStation(1);
            Serial.printf("[DLNA] No supported MP3/AAC/M4A track found from position %u\n", (unsigned)stationId);
            config.setTitle("[NO SUPPORTED DLNA TRACK]");
            netserver.requestOnChange(ITEM, 0);
            break;
          }
          stationId = (uint16_t)playableTrack;
          config.setLastStation(stationId);
        }
#endif
        _play(stationId);
#if defined(USE_DLNA)
        if (config.getMode()==PM_DLNA && stationId && status()==PLAYING)
          dlnaMarkTrackPlaying(stationId);
#endif
        if (player_on_station_change) player_on_station_change(); 
        pm.on_station_change();
        break;
      }
      case PR_TOGGLE: {
        toggle();
        break;
      }
      case PR_VOL: {
        config.setVolume(requestP.payload);
        Audio::setVolume(volToI2S(requestP.payload));
        break;
      }
      #ifdef USE_SD
      case PR_CHECKSD: {
        if(config.getMode()==PM_SDCARD){
          if(!sdman.cardPresent()){
            sdman.stop();
            config.changeMode(PM_WEB);
          }
        }
        break;
      }
      #endif
      case PR_VUTONUS: {
        if(config.vuThreshold>5) config.vuThreshold--;
        break;
      }
      case PR_BURL: {
      #ifdef MQTT_ROOT_TOPIC
        if(strlen(burl)>0){
          browseUrl();
        }
      #endif
        break;
      }
          
      default: break;
    }
  }
  Audio::loop();
  if(!isRunning() && _status==PLAYING) _stop(true);
  if(_volTimer){
    if((millis()-_volTicks)>3000){
      config.saveVolume();
      _volTimer=false;
    }
  }
  /*
#ifdef MQTT_ROOT_TOPIC
  if(strlen(burl)>0){
    browseUrl();
  }
#endif*/
}

void Player::setOutputPins(bool isPlaying) {
  if(REAL_LEDBUILTIN!=255) digitalWrite(REAL_LEDBUILTIN, LED_INVERT?!isPlaying:isPlaying);
  bool _ml = MUTE_LOCK?!MUTE_VAL:(isPlaying?!MUTE_VAL:MUTE_VAL);
  if(MUTE_PIN!=255) digitalWrite(MUTE_PIN, _ml);
}

void Player::_play(uint16_t stationId) {
  log_i("%s called, stationId=%d", __func__, stationId);
  _hasError=false;
  recorderReset();
  setOutputPins(false);
  setDefaults();
  _status = STOPPED;
//  setOutputPins(false);
  remoteStationName = false;
  
  if(!config.prepareForPlaying(stationId)) return;
  _loadVol(config.store.volume);
  
  const char* sourceUrl = config.station.url;
#if defined(USE_DLNA)
  uint32_t dlnaResumePos = 0;
  if(config.getMode()==PM_DLNA) {
    dlnaResumePos = (config.dlnaResumeTrack == stationId) ? config.dlnaResumePos : 0;
    if(!dlnaResumePos) config.dlnaResumePos = 0;
    config.dlnaResumeTrack = stationId;
    sourceUrl = config.dlnaUrl;
    dlnaWorkerResetTrackMetadata(stationId);
  }
#endif
  bool isConnected = false;
  if(config.getMode()==PM_SDCARD && SDC_CS!=255){
    isConnected=connecttoFS(sdman,config.station.url,config.sdResumePos==0?_resumeFilePos:config.sdResumePos-player.sd_min);
  }
  connproc = false;
  if(config.getMode()==PM_WEB
#if defined(USE_DLNA)
     || config.getMode()==PM_DLNA
#endif
  ) {
    isConnected=connecttohost(sourceUrl);
    if(!isConnected) {Serial.println("##Retry connection..."); isConnected=connecttohost(sourceUrl);}
#if defined(USE_DLNA)
    if(isConnected && config.getMode()==PM_DLNA && dlnaResumePos) {
      if(seekWebFile(dlnaResumePos)) config.dlnaResumePos = 0;
    }
#endif
  }
  connproc = true;
  if(isConnected){
    _status = PLAYING;
#if defined(USE_DLNA)
    if(config.getMode()==PM_DLNA && stationId) {
      DlnaEntry entry{};
      if(dlnaGetPlaylistTrack((uint32_t)stationId - 1, entry) && entry.size &&
         (!strcmp(entry.mime, "audio/mpeg") || strstr(entry.url, ".mp3"))) {
        dlnaWorkerReadId3V1(entry.url, entry.size, stationId);
      }
    }
#endif
    config.configPostPlaying(stationId);
//    setOutputPins(true);
    if (player_on_start_play) player_on_start_play();
    pm.on_start_play();
#if I2S_INTERNAL
    uint32_t s32 = 0x80008000;
    size_t m_i2s_bytesWritten = 0;
    i2s_write((i2s_port_t) I2S_NUM_0, (const char*) &s32, sizeof(uint32_t), &m_i2s_bytesWritten, 100);
#endif
    setOutputPins(true);
  }else{
    telnet.printf("##ERROR#:\tError connecting to %.128s\n", sourceUrl);
    snprintf(config.tmpBuf, sizeof(config.tmpBuf), "Error connecting to %.128s", sourceUrl); setError();
    _stop(true);
  };
}

#ifdef MQTT_ROOT_TOPIC
void Player::browseUrl(){
  _hasError=false;
  remoteStationName = true;
  config.setDspOn(1);
  resumeAfterUrl = _status==PLAYING;
  display.putRequest(PSTOP);
  setOutputPins(false);
  config.setTitle(LANG::const_PlConnect);
  if (connecttohost(burl)){
    _status = PLAYING;
    config.setTitle("");
    netserver.requestOnChange(MODE, 0);
    setOutputPins(true);
    display.putRequest(PSTART);
    if (player_on_start_play) player_on_start_play();
    pm.on_start_play();
  }else{
    telnet.printf("##ERROR#:\tError connecting to %.128s\n", burl);
    snprintf(config.tmpBuf, sizeof(config.tmpBuf), "Error connecting to %.128s", burl); setError();
    _stop(true);
  }
  //memset(burl, 0, MQTT_BURL_SIZE);
}
#endif

void Player::prev(bool startPlay) {
  uint16_t lastStation = config.lastStation();
  if(config.getMode()==PM_WEB
#if defined(USE_DLNA)
     || config.getMode()==PM_DLNA
#endif
     || !config.store.sdsnuffle){
    if(config.getMode()==PM_WEB) config.saveValue(&config.store.recallStation, lastStation);
    if (lastStation == 1) config.lastStation(config.playlistLength()); else config.lastStation(lastStation-1);
  }
  if(startPlay) {
#if defined(USE_DLNA)
    if(config.getMode()==PM_DLNA && lastStation==1)
      sendCommand({PR_PLAY, config.lastStation(), PRF_DLNA_SEARCH_DOWN});
    else
#endif
      sendCommand({PR_PLAY, config.lastStation()});
  } else{
    config.sdResumePos = 0;
    display.putRequest(NEXTSTATION, config.lastStation());
  }
}

void Player::next(bool startPlay) {
  uint16_t lastStation = config.lastStation();
  if(config.getMode()==PM_WEB
#if defined(USE_DLNA)
     || config.getMode()==PM_DLNA
#endif
     || !config.store.sdsnuffle){
    if(config.getMode()==PM_WEB) config.saveValue(&config.store.recallStation, lastStation);
    if (lastStation == config.playlistLength()) config.lastStation(1); else config.lastStation(lastStation+1);
  }else{
    config.lastStation(random(1, config.playlistLength()));
  }
  config.sdResumePos = 0;
  if(startPlay) sendCommand({PR_PLAY, config.lastStation()});
  else {
    config.sdResumePos = 0;
    display.putRequest(NEXTSTATION, config.lastStation());
  }
}

void Player::SDSeekTo(int16_t value) {
  if(value < -100) value = -100;
  if(value > 100)  value = 100;
  int32_t step = (sd_max - sd_min) / 100;
  int32_t curr = getFilePos()-player.inBufferFilled() + step*value;
  if(curr > sd_max-sd_min-512) curr = sd_max-sd_min-512;
  if(curr < 0) curr = 0;
#ifdef USE_DLNA  
  if(config.getMode() == PM_DLNA) 
    seekWebFile(curr + sd_min);
  else 
#endif  
    config.setSDpos(curr);
}


void Player::toggle() {
  if (_status == PLAYING) {
    sendCommand({PR_STOP, 0});
  } else {
    sendCommand({PR_PLAY, config.lastStation()});
  }
}

void Player::stepVol(bool up) {
  if (up) {
    if (config.store.volume <= 100 - config.store.volsteps) {
      setVol(config.store.volume + config.store.volsteps);
    }else{
      setVol(100);
    }
  } else {
    if (config.store.volume >= config.store.volsteps) {
      setVol(config.store.volume - config.store.volsteps);
    }else{
      setVol(0);
    }
  }
}

uint8_t Player::volToI2S(uint8_t volume) {
  int vol = map(volume, 0, 100 - config.station.ovol * 3 , 0, 100);
  if (vol > 100) vol = 100;
  if (vol < 0) vol = 0;
  return vol;
}

void Player::_loadVol(uint8_t volume) {
  setVolume(volToI2S(volume));
}

void Player::setVol(uint8_t volume) {
  _volTicks = millis();
  _volTimer = true;
  player.sendCommand({PR_VOL, volume});
}
