#ifndef dsp_full_loc
#define dsp_full_loc
#include <pgmspace.h>
#include "../myoptions.h"

const char mon[] PROGMEM = "mo";
const char tue[] PROGMEM = "tu";
const char wed[] PROGMEM = "we";
const char thu[] PROGMEM = "th";
const char fri[] PROGMEM = "fr";
const char sat[] PROGMEM = "sa";
const char sun[] PROGMEM = "su";

const char monf[] PROGMEM = "monday";
const char tuef[] PROGMEM = "tuesday";
const char wedf[] PROGMEM = "wednesday";
const char thuf[] PROGMEM = "thursday";
const char frif[] PROGMEM = "friday";
const char satf[] PROGMEM = "saturday";
const char sunf[] PROGMEM = "sunday";

const char jan[] PROGMEM = "january";
const char feb[] PROGMEM = "february";
const char mar[] PROGMEM = "march";
const char apr[] PROGMEM = "april";
const char may[] PROGMEM = "may";
const char jun[] PROGMEM = "june";
const char jul[] PROGMEM = "july";
const char aug[] PROGMEM = "august";
const char sep[] PROGMEM = "september";
const char octt[] PROGMEM = "october";
const char nov[] PROGMEM = "november";
const char decc[] PROGMEM = "december";

const char wn_N[]      PROGMEM = "NORTH";
const char wn_NNE[]    PROGMEM = "NNE";
const char wn_NE[]     PROGMEM = "NE";
const char wn_ENE[]    PROGMEM = "ENE";
const char wn_E[]      PROGMEM = "EAST";
const char wn_ESE[]    PROGMEM = "ESE";
const char wn_SE[]     PROGMEM = "SE";
const char wn_SSE[]    PROGMEM = "SSE";
const char wn_S[]      PROGMEM = "SOUTH";
const char wn_SSW[]    PROGMEM = "SSW";
const char wn_SW[]     PROGMEM = "SW";
const char wn_WSW[]    PROGMEM = "WSW";
const char wn_W[]      PROGMEM = "WEST";
const char wn_WNW[]    PROGMEM = "WNW";
const char wn_NW[]     PROGMEM = "NW";
const char wn_NNW[]    PROGMEM = "NNW";

const char* const dow[]     PROGMEM = { sun, mon, tue, wed, thu, fri, sat };
const char* const dowf[]    PROGMEM = { sunf, monf, tuef, wedf, thuf, frif, satf };
const char* const mnths[]   PROGMEM = { jan, feb, mar, apr, may, jun, jul, aug, sep, octt, nov, decc };
const char* const wind[]    PROGMEM = { wn_N, wn_NNE, wn_NE, wn_ENE, wn_E, wn_ESE, wn_SE, wn_SSE, wn_S, wn_SSW, wn_SW, wn_WSW, wn_W, wn_WNW, wn_NW, wn_NNW, wn_N };

const char    const_PlReady[]    PROGMEM = "[ready]";
const char  const_PlLoading[]    PROGMEM = "[loading playlist]";
const char  const_PlStopped[]    PROGMEM = "[stopped]";
const char  const_PlConnect[]    PROGMEM = "[connecting]";
const char  const_DlgVolume[]    PROGMEM = "VOLUME";
const char    const_DlgLost[]    PROGMEM = "* LOST *";
const char  const_DlgUpdate[]    PROGMEM = "* UPDATING *";
const char const_DlgNextion[]    PROGMEM = "* NEXTION *";
const char const_getWeather[]    PROGMEM = "";
const char  const_waitForSD[]    PROGMEM = "INDEX SD";

const char        apNameTxt[]    PROGMEM = "AP NAME";
const char        apPassTxt[]    PROGMEM = "PASSWORD";
const char       bootstrFmt[]    PROGMEM = "Trying to %s";
const char        apSettFmt[]    PROGMEM = "SETTINGS PAGE ON: HTTP://%s/";

#ifdef WEATHER_FMT_SHORT // Módosítás
const char weatherFmt[] PROGMEM = "%.1f\011C  \007  %d hPa  \007  %d%% RH";
#else
#if EXT_WEATHER
  #ifdef WEATHER_WIND_UNITS_KPH
    const char       weatherFmt[]    PROGMEM = "%s, %.1f\011C \007 feels like: %.1f\011C \007 pressure: %d hPa \007 humidity: %d%% \007 wind: %.0f kph [%s]";
  #else
    const char       weatherFmt[]    PROGMEM = "%s, %.1f\011C \007 feels like: %.1f\011C \007 pressure: %d hPa \007 humidity: %d%% \007 wind: %.1f m/s [%s]";
  #endif
#else
const char       weatherFmt[]    PROGMEM = "%s, %.1f\011C \007 pressure: %d hPa \007 humidity: %d%%";
#endif
#endif
const char     weatherUnits[]    PROGMEM = "metric";   /* standard, metric, imperial */
const char      weatherLang[]    PROGMEM = "en";       /* https://openweathermap.org/current#multi */


// DLNA browser strings
const char dlna_title[] PROGMEM = "DLNA media library";
const char dlna_connecting[] PROGMEM = "Connecting...";
const char dlna_searchServers[] PROGMEM = "Search servers";
const char dlna_returnPlayer[] PROGMEM = "Back to player";
const char dlna_back[] PROGMEM = "Back";
const char dlna_root[] PROGMEM = "Root folder";
const char dlna_playFolder[] PROGMEM = "Play folder";
const char dlna_previous[] PROGMEM = "Previous";
const char dlna_next[] PROGMEM = "Next";
const char dlna_emptyFolder[] PROGMEM = "This folder is empty.";
const char dlna_noServers[] PROGMEM = "No DLNA servers found.";
const char dlna_detectedServers[] PROGMEM = "Detected servers:";
const char dlna_selectServer[] PROGMEM = "Select a server:";
const char dlna_connectedSearching[] PROGMEM = "Connected. Searching for DLNA servers...";
const char dlna_switchToDlna[] PROGMEM = "Switch the radio to DLNA mode, then search for servers.";
const char dlna_wsDisconnected[] PROGMEM = "WebSocket disconnected. Refresh the page to reconnect.";
const char dlna_wsError[] PROGMEM = "WebSocket connection error.";
const char dlna_dlnaError[] PROGMEM = "DLNA error";
const char dlna_usingSelected[] PROGMEM = "Using the previously selected DLNA server.";
const char dlna_connectingTo[] PROGMEM = "Connecting to";
const char dlna_folderLoaded[] PROGMEM = "Folder contents loaded.";
const char dlna_playlistOpened[] PROGMEM = "Opened playlist:";
const char dlna_tracksSuffix[] PROGMEM = "tracks. Starting playback.";
const char dlna_open[] PROGMEM = "Open";
const char dlna_noEntries[] PROGMEM = "No entries";
const char dlna_of[] PROGMEM = "of";
const char dlna_mediaServer[] PROGMEM = "Media server";
#endif
