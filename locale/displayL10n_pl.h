#ifndef dsp_full_loc
#define dsp_full_loc
#include <pgmspace.h>
#include "../myoptions.h"
/*************************************************************************************
    HOWTO:
    Copy this file to yoRadio/locale/displayL10n_custom.h
    and modify it
*************************************************************************************/
const char mon[] PROGMEM = "pon";
const char tue[] PROGMEM = "wto";
const char wed[] PROGMEM = "śro";
const char thu[] PROGMEM = "czw";
const char fri[] PROGMEM = "pią";
const char sat[] PROGMEM = "sob";
const char sun[] PROGMEM = "nie";

const char monf[] PROGMEM = "poniedziałek";
const char tuef[] PROGMEM = "wtorek";
const char wedf[] PROGMEM = "środa";
const char thuf[] PROGMEM = "czwartek";
const char frif[] PROGMEM = "piątek";
const char satf[] PROGMEM = "sobota";
const char sunf[] PROGMEM = "niedziela";
/*
const char jan[] PROGMEM = "styczeń";
const char feb[] PROGMEM = "luty";
const char mar[] PROGMEM = "marzec";
const char apr[] PROGMEM = "kwiecień";
const char may[] PROGMEM = "maj";
const char jun[] PROGMEM = "czerwiec";
const char jul[] PROGMEM = "lipiec";
const char aug[] PROGMEM = "sierpień";
const char sep[] PROGMEM = "wrzesień";
const char octt[] PROGMEM = "październik";
const char nov[] PROGMEM = "listopad";
const char decc[] PROGMEM = "grudzień";
*/
const char jan[] PROGMEM = "01";
const char feb[] PROGMEM = "02";
const char mar[] PROGMEM = "03";
const char apr[] PROGMEM = "04";
const char may[] PROGMEM = "05";
const char jun[] PROGMEM = "06";
const char jul[] PROGMEM = "07";
const char aug[] PROGMEM = "08";
const char sep[] PROGMEM = "09";
const char octt[] PROGMEM = "10";
const char nov[] PROGMEM = "11";
const char decc[] PROGMEM = "12";

const char wn_N[]      PROGMEM = "północny"; //północ 
const char wn_NNE[]    PROGMEM = "północny"; //północny północny wschód
const char wn_NE[]     PROGMEM = "północno-wschodni"; //północny wschód
const char wn_ENE[]    PROGMEM = "wschodni"; //wschodni północny wschód
const char wn_E[]      PROGMEM = "wschodni"; //wschód 
const char wn_ESE[]    PROGMEM = "wschodni"; //wschodni południowy wschód 
const char wn_SE[]     PROGMEM = "południowo-wschodni"; //południowy wschód 
const char wn_SSE[]    PROGMEM = "południowy"; //południowy południowy wschód 
const char wn_S[]      PROGMEM = "południowy"; //południe 
const char wn_SSW[]    PROGMEM = "południowy"; //południowy południowy zachód 
const char wn_SW[]     PROGMEM = "południowo-zachodni"; //południowy zachód 
const char wn_WSW[]    PROGMEM = "zachodni"; //zachodni południowy zachód 
const char wn_W[]      PROGMEM = "zachodni"; //zachód 
const char wn_WNW[]    PROGMEM = "zachodni"; //zachodni północny zachód  
const char wn_NW[]     PROGMEM = "północno-zachodni"; //północny zachód 
const char wn_NNW[]    PROGMEM = "północny"; //północny północny zachód 

const char* const dow[]     PROGMEM = { sun, mon, tue, wed, thu, fri, sat };
const char* const dowf[]    PROGMEM = { sunf, monf, tuef, wedf, thuf, frif, satf };
const char* const mnths[]   PROGMEM = { jan, feb, mar, apr, may, jun, jul, aug, sep, octt, nov, decc };
const char* const wind[]    PROGMEM = { wn_N, wn_NNE, wn_NE, wn_ENE, wn_E, wn_ESE, wn_SE, wn_SSE, wn_S, wn_SSW, wn_SW, wn_WSW, wn_W, wn_WNW, wn_NW, wn_NNW, wn_N };

const char    const_PlReady[]    PROGMEM = "[gotowy]";
const char  const_PlLoading[]    PROGMEM = "[wczytywanie listy]";
const char  const_PlStopped[]    PROGMEM = "[stop]";
const char  const_PlConnect[]    PROGMEM = "[łączenie]";
const char  const_DlgVolume[]    PROGMEM = "GŁOŚNOŚĆ";
const char    const_DlgLost[]    PROGMEM = "*ROZŁĄCZONY*";
const char  const_DlgUpdate[]    PROGMEM = "AKTUALIZACJA";
const char const_DlgNextion[]    PROGMEM = "* NEXTION *";
const char const_getWeather[]    PROGMEM = "";
const char  const_waitForSD[]    PROGMEM = "CZYTAM KARTĘ";

const char        apNameTxt[]    PROGMEM = "NAZWA AP";
const char        apPassTxt[]    PROGMEM = "HASŁO";
const char       bootstrFmt[]    PROGMEM = "Łączę z %s";
const char        apSettFmt[]    PROGMEM = "STRONA KONFIGURACYJNA: HTTP://%s/";

#ifdef WEATHER_FMT_SHORT
const char weatherFmt[] PROGMEM = "%.1f\011C  \007  %d hPa  \007  %d%% RH";
#else
#if EXT_WEATHER
  #ifdef WEATHER_WIND_UNITS_KPH
    const char       weatherFmt[]    PROGMEM = "%s, %.1f\011C \007 Odcz: %.1f\011C \007 Ciśn: %dhPa \007 Wilg: %d%% \007 Wiatr: %.0fkm/h, %s";
  #else
    const char       weatherFmt[]    PROGMEM = "%s, %.1f\011C \007 Odcz: %.1f\011C \007 Ciśn: %dhPa \007 Wilg: %d%% \007 Wiatr: %.1fm/s, %s";
  #endif
#else
const char       weatherFmt[]    PROGMEM = "%s, %.1f\011C \007 Ciśnienie: %d hPa \007 Wilgotność: %d%%";
#endif
#endif

const char     weatherUnits[]    PROGMEM = "metric";   /* standard, metric, imperial */
const char      weatherLang[]    PROGMEM = "pl";       /* https://openweathermap.org/current#multi */


// DLNA browser strings
const char dlna_title[] PROGMEM = "Biblioteka multimediów DLNA";
const char dlna_connecting[] PROGMEM = "Łączenie...";
const char dlna_searchServers[] PROGMEM = "Szukaj serwerów";
const char dlna_returnPlayer[] PROGMEM = "Powrót do odtwarzacza";
const char dlna_back[] PROGMEM = "Wstecz";
const char dlna_root[] PROGMEM = "Katalog główny";
const char dlna_playFolder[] PROGMEM = "Odtwarzaj folder";
const char dlna_previous[] PROGMEM = "Poprzednia";
const char dlna_next[] PROGMEM = "Następna";
const char dlna_emptyFolder[] PROGMEM = "Ten folder jest pusty.";
const char dlna_noServers[] PROGMEM = "Nie znaleziono serwerów DLNA.";
const char dlna_detectedServers[] PROGMEM = "Wykryte serwery:";
const char dlna_selectServer[] PROGMEM = "Wybierz serwer:";
const char dlna_connectedSearching[] PROGMEM = "Połączono. Wyszukiwanie serwerów DLNA...";
const char dlna_switchToDlna[] PROGMEM = "Przełącz radio w tryb DLNA, a następnie wyszukaj serwery.";
const char dlna_wsDisconnected[] PROGMEM = "Rozłączono WebSocket. Odśwież stronę, aby połączyć ponownie.";
const char dlna_wsError[] PROGMEM = "Błąd połączenia WebSocket.";
const char dlna_dlnaError[] PROGMEM = "Błąd DLNA";
const char dlna_usingSelected[] PROGMEM = "Używam ostatnio wybranego serwera DLNA.";
const char dlna_connectingTo[] PROGMEM = "Łączenie z";
const char dlna_folderLoaded[] PROGMEM = "Wczytano zawartość katalogu.";
const char dlna_playlistOpened[] PROGMEM = "Otworzono playlistę:";
const char dlna_tracksSuffix[] PROGMEM = "utworów. Rozpoczynam odtwarzanie.";
const char dlna_open[] PROGMEM = "Otwórz";
const char dlna_noEntries[] PROGMEM = "Brak pozycji";
const char dlna_of[] PROGMEM = "z";
const char dlna_mediaServer[] PROGMEM = "Serwer multimediów";
#endif
