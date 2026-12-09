//v0.9.720 Módosítva! "clock_tts"
#include "Arduino.h"
#include "clock_tts/clock_tts.h" // Módosítás: plussz sor. "clock_tts"
#include "core/options.h"
#include "core/config.h"
#include "pluginsManager/pluginsManager.h"
#include "core/telnet.h"
#include "core/cpu_stats.h"
#include "core/player.h"
#include "core/display.h"
#include "core/network.h"
#include "core/netserver.h"
#include "core/controls.h"
#include "core/ftpserver.h"
#if defined(USE_DLNA)
#include "dlna/dlna_worker.h"
#endif
//#include "core/mqtt.h"
#include "core/optionschecker.h"
#include "core/timekeeper.h"
#ifdef USE_NEXTION
#include "displays/nextion.h"
#endif

#if USE_OTA
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
#include <NetworkUdp.h>
#else
#include <WiFiUdp.h>
#endif
#include <ArduinoOTA.h>
#endif

#if DSP_HSPI || TS_HSPI || VS_HSPI
SPIClass  SPI2(HSPI);
#endif

extern __attribute__((weak)) void yoradio_on_setup();

#if USE_OTA
void setupOTA(){
  if(strlen(config.store.mdnsname)>0)
    ArduinoOTA.setHostname(config.store.mdnsname);
#ifdef OTA_PASS
  ArduinoOTA.setPassword(OTA_PASS);
#endif
  ArduinoOTA
    .onStart([]() {
      player.sendCommand({PR_STOP, 0});
      display.putRequest(NEWMODE, UPDATING);
      telnet.printf("Start OTA updating %s\n", ArduinoOTA.getCommand() == U_FLASH?"firmware":"filesystem");
    })
    .onEnd([]() {
      telnet.printf("\nEnd OTA update, Rebooting...\n");
      ESP.restart();
    })
    .onProgress([](unsigned int progress, unsigned int total) {
      telnet.printf("Progress OTA: %u%%\r", (progress / (total / 100)));
    })
    .onError([](ota_error_t error) {
      telnet.printf("Error[%u]: ", error);
      if (error == OTA_AUTH_ERROR) {
        telnet.printf("Auth Failed\n");
      } else if (error == OTA_BEGIN_ERROR) {
        telnet.printf("Begin Failed\n");
      } else if (error == OTA_CONNECT_ERROR) {
        telnet.printf("Connect Failed\n");
      } else if (error == OTA_RECEIVE_ERROR) {
        telnet.printf("Receive Failed\n");
      } else if (error == OTA_END_ERROR) {
        telnet.printf("End Failed\n");
      }
    });
  ArduinoOTA.begin();
}
#endif

void setup() {
  Serial.begin(115200);
#if defined(USE_DLNA)
#ifdef DLNA_DEBUG
  Serial.println("[DLNA][BOOT] setup entered");
#endif
#endif
  cpuStatsBegin();
  if(REAL_LEDBUILTIN!=255) pinMode(REAL_LEDBUILTIN, OUTPUT);
  if (yoradio_on_setup) yoradio_on_setup();
  pm.on_setup();
  config.init();
#if defined(USE_DLNA)
#ifdef DLNA_DEBUG
  Serial.printf("[DLNA][BOOT] config.init done: mode=%u smartstart=%u lastTrack=%u USN='%s' LOCATION='%s' playlist='%s'\n",
                (unsigned)config.getMode(), (unsigned)config.store.smartstart,
                (unsigned)config.store.dlnaLastTrack, config.store.dlnaServerUsn,
                config.store.dlnaServerLocation, config.store.dlnaPlaylistObjectId);
#endif
#endif
  display.init();
#if defined(USE_DLNA)
#ifdef DLNA_DEBUG
  Serial.println("[DLNA][BOOT] display.init done");
#endif
#endif
  player.init();
#if defined(USE_DLNA)
#ifdef DLNA_DEBUG
  Serial.println("[DLNA][BOOT] player.init done");
#endif
#endif
  network.begin();
#if defined(USE_DLNA)
#ifdef DLNA_DEBUG
  Serial.printf("[DLNA][BOOT] network.begin done: status=%u\n", (unsigned)network.status);
#endif
#endif
  if (network.status != CONNECTED && network.status!=SDREADY) {
#if defined(USE_DLNA)
#ifdef DLNA_DEBUG
    Serial.println("[DLNA][BOOT] ABORT restore: network is not CONNECTED/SDREADY");
#endif
#endif
    netserver.begin();
    initControls();
    display.putRequest(DSP_START);
    while(!display.ready()) delay(10);
    return;
  }
  if(SDC_CS!=255) {
    display.putRequest(WAITFORSD, 0);
    Serial.print("##[BOOT]#\tSD search\t");
  }
  config.initPlaylistMode();
#if defined(USE_DLNA)
#ifdef DLNA_DEBUG
  Serial.printf("[DLNA][BOOT] initPlaylistMode done: mode=%u count=%u lastStation=%u station='%s'\n",
                (unsigned)config.getMode(), (unsigned)config.playlistLength(),
                (unsigned)config.lastStation(), config.station.name);
#endif
#endif
  netserver.begin();
  telnet.begin();
  initControls();
  display.putRequest(DSP_START);
  while(!display.ready()) delay(10);
#if defined(USE_DLNA)
#ifdef DLNA_DEBUG
  Serial.println("[DLNA][BOOT] display ready; startup restore stage");
#endif
#endif
#if defined(USE_DLNA)
  if(config.getMode()==PM_DLNA) {
    const bool autoPlay = config.store.smartstart == 1;
#ifdef DLNA_DEBUG
    Serial.printf("[DLNA][BOOT] queue restore: autoPlay=%u\n", autoPlay ? 1U : 0U);
#endif
    const bool queued = dlnaWorkerRestore(autoPlay);
#ifdef DLNA_DEBUG
    Serial.printf("[DLNA][BOOT] restore enqueue result=%u\n", queued ? 1U : 0U);
#endif
  }
#endif
  #if USE_OTA
    setupOTA();
  #endif
  if (config.getMode()==PM_SDCARD) player.initHeaders(config.station.url);
  player.lockOutput=false;
#if defined(USE_DLNA)
#ifdef DLNA_DEBUG
  Serial.println("[DLNA][BOOT] player output unlocked; setup continuing");
#endif
#endif
  if (config.store.smartstart == 1 && config.getMode()!=PM_DLNA) {
    player.sendCommand({PR_PLAY, config.lastStation()});
  }
  #if CLOCK_TTS_ENABLED
   clock_tts_setup(); // Módosítás: plussz sor. "clock_tts"
  #endif
  pm.on_end_setup();
}

void loop() {
  cpuStatsLoop();
  if(config.modeChangePending) {
    config.modeChangePending = false;
    config.changeMode(config.newConfigMode);
  }
#if 0
  // check heap memory every 30 seconds
  // borrowed from https://github.com/Witaliy76/JC3248W535C
  static uint32_t lastMemoryCheck = 0;
  static size_t minMemory = SIZE_MAX;
  static size_t maxMemory = 0;
  
  if (millis() - lastMemoryCheck > 30000) { 
    size_t freeHeap = ESP.getFreeHeap();
    
    // statistic
    if (freeHeap < minMemory) minMemory = freeHeap;
    if (freeHeap > maxMemory) maxMemory = freeHeap;
    
    if (freeHeap < 60000) {
      Serial.printf("##[EMERGENCY]# Main: EMERGENCY MEMORY! Only %u bytes free\n", freeHeap);
      Serial.printf("##[STATS]# Main: Memory stats - Min: %u, Max: %u, Current: %u\n", 
                   minMemory, maxMemory, freeHeap);
      // Принудительная очистка памяти
      heap_caps_check_integrity_all(true);
      delay(5);
      size_t newFreeHeap = ESP.getFreeHeap();
      Serial.printf("##[DEBUG]# Main: After cleanup: %u bytes free (+%d)\n", 
                   newFreeHeap, (int)(newFreeHeap - freeHeap));
    }
    lastMemoryCheck = millis();
  }

#endif

  timekeeper.loop1();
  telnet.loop();
  if (network.status == CONNECTED || network.status==SDREADY) {
    player.loop();
#if USE_OTA
    ArduinoOTA.handle();
#endif
  }
  // FTP is serviced in small chunks so it does not monopolize the audio loop.
  #if defined(USE_SD) && SDC_CS != 255 && (!defined(FTP_SERVER_ENABLED) || FTP_SERVER_ENABLED)
  ftpServer.loop();
  #endif
  loopControls();
  #ifdef NETSERVER_LOOP1
  netserver.loop();
  #endif
  #if CLOCK_TTS_ENABLED
   clock_tts_loop(); // Módosítás: plussz sor.  "clock_tts"
  #endif 
}

#include "core/audiohandlers.h"