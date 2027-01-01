### Zmodyfikowana wersja projektu yoRadio (eRadio) z: https://github.com/e2002/yoradio <br>
English version of Readme bellow.

<img src="yoRadio_mis.jpg" width="280" height="200">  <img src="settings.jpg" width="284" height="200">

https://www.youtube.com/watch?v=0B93uhm7WAI<br>https://www.youtube.com/watch?v=uwM8PoyT15s

Nowa wersja oparta na pliku yoRadio_ESP32-S3_N16R8_ILI9488_v0.9.720_V-Tom_v04.2.zip. Działa z wyświetlaczem ST7789 320x240 i 272x76, ILI9341** 320x240, oraz 480x320 ILI9488**, ST7796**, AXS15231B i NV3041A (Guition), LCD ST7920 oraz oled SSD1306/SH1106. Obsługiwany jest standardowy układ ESP32 WROVER (lub WROOM + zewnętrzna pamięć PSRAM) lub ESP32-S3. PSRAM wymagany!
### Dla tej wersji yoRadio zalecana wersja paczki ESP32 dla Arduino to 3.3.3
Poprawka streamów FLAC przygotowana jest dla tej wersji Arduino-ESP32.<br>
** nie testowałem tych modeli TFT ale powinny działać.

## Co nowego lub się zmieniło:
- Zmiana biblioteki IRremoteESP8266 na własną bibliotekę obsługi pilota IR opartą na sprzętowym bloku RMT w ESP32. Teraz obsługa pilota IR nie jest obarczona błędami spowodowanymi pracą innych zadań w yoradio.  
- Migracja do nowej wersji AsyncTCP/AsyncWebServer, migracja do Arduino-ESP32 v3.3.3, poprawa stabilności interfejsu www,usunięto niedziałające wsparcie dla VS1053, sporo poprawek błędów.
- Dodano przewijanie (seek) na plikach z DLNA (jak z SD). Dostępne z www/ir/touchscreen/encoder. Działa dla MP3, WAV i Flac. Nie działa dla plików M4A. Z pilota - długie naciśnięcie następny/poprzedni.
- Dodano odtwarzanie z serwerów DLNA będących w sieci lokalnej i wyszukiwanych po UPnP. Szczegółowy opis poniżej. Wymagane ponowne wgranie zawartości folderu data/www do SPIFFS, oraz odświeżenie cache przeglądarki.
- Dodano funkcje REC (nagrywanie streamu w trybie WEB). Stream zapisywany jest w oryginalnym formacie na kartę SD do folderu /RECORDINGS. Wymagane ponowne wgranie zawartości folderu data/www do SPIFFS, oraz odświeżenie cache przeglądarki. Szczegółowy opis poniżej.
- Poprawiono i ulepszono driver wyświetlacza AXS15231B (GUITION JC3248W535). Zmniejszone obciążenie procesora przez obsługę tego wyświetlacza.
- Ulepszono obsługę SPDIF. Teraz stream SPDIF nie jest przerywany przy zmianie utworu lub przerwach w dekodowaniu. Wysyłana jest "cisza" poprawnie zakodowana w BMC.
- Poprawa stabilności serwera WWW.
- Dodano serwer FTP do przesyłania plików do/z karty SD. Szczegółowy opis poniżej.
- Dodano przeskakiwanie pomiędzy dwoma ostatnio wybranymi stacjami (recall). Naciśnięcie przycisku "0" na pilocie przechodzi na poprzednio odtwarzaną stację.
- Aktualizacja biblioteki obsługi pilota do wersji 2.9.0. Nareszcie pilot działa jak powinien. Polecam aktualizację każdemu kto używa pilota IR.
- Włączanie/wyłączanie wyświetlania imienin z poziomu przeglądarki (strona ustawień). Wymagane ponowne wgranie zawartości folderu data/www do SPIFFS, oraz odświeżenie cache przeglądarki.
- Dodany plugin monitorowania napięcia baterii (ikona stanu baterii) - w myoptions.h definiuje się pin ADC (#define BATT_MON_PIN) a resztę konfiguruje się w BattMon.h (w folderze plugins).
- Poprawki kasowania VU metra
- Dodano wyjście do załączania zewnętrznego wzmacniacza (#define PWR_SWITCH_PIN)
- Pewniejszy odbiór sygnałów pilota IR - wyłączenie dekodowania HASH (w myoptions.h) oraz "max_skip" ustawiony na 4.
- Dodany plugin obsługujący diodę led WS2812 (np na płytkach SUPERMINI).
- Poprawiony VU meter.
- Długie przyciśnięcie enkodera 1 w stanie STOP wyłącza radio.
- Dodana obsługa wyświetlaczy 480x272 na chipach NV3041A - Guition JC4827W543.
- Jak jest włączona opcja "Numbered playlist" to numer stacji jest również wyświetlany na ekranie playera (np 12:RMF FM)
- W trybie wpisywania numerów z pilota przycisk * kasuje ostatnią cyfrę, a Next/Prew zwiększa i zmniejsza wybrany numer
- Fajna animacja wyłączania (wejście w sleep, POWER z pilota, lub długie naciśnięcie touchscreena w trybie STOP)
- Napisany od nowa driver AXS15231B, poprawki widżetu imienin, trochę poprawek błędów oraz ulepszeń.
- Poprawione migotanie czasu podczas pobierania czasu z NTP jeśli użyty jest moduł RTC.
- Odblokowany VU widget na OLED'ach 128x64
- Funkcja przewijania utworu odtwarzanego z karty SD przy pomocy enkodera 1. Wciśnij enkoder i obróć wciśnięty. Można puścić przycisk, i teraz obracając enkoder przewijamy utwór w przód/tył. Po 5 sekundach bezruchu enkoder wraca do standardowego trybu.
- Przetestowane na oledach SSD1306/SH1106 128x64. Poprawione ekrany na tych oledach, wyświetlany jest widżet bitrate + parę innych poprawek.
- Dodane dwa przyciski na pilocie IR. Dedykowany włącz/wyłącz, oraz przycisk MUTE. Należy wgrać ponownie do esp zawartość folderu "data/www" po czym odświeżyć cache przeglądarki. W IR Record powinny być widoczne dodatkowe przyciski. Następnie na nowo trzeba ustawić kody przycisków pilota.
- Radykalnie poprawiona dokładność zegarka
- Dodano obsługę wyświetlaczy AXS15231B z pojemnościowym zintegrowanym touchscteenem (moduł GUITION JC3248W535)
- Lewo/Prawo na touchscreenie podczas odtwarzania z karty SD działa jako przewijanie utworu.
- Odczyt ID3 tagów (również v1) z plików MP3 na karcie SD
- W trybie odtwarzania z SD pasek głośności zmienia kolor i staje się w paskiem postępu odtwarzania utworu. Pokazywany jest też czas do końca utworu.
- Dodano opcje TS_MIRROR_X i TS_MIRROR_Y dla ustalenia prawidłowej orientacji touchscreena.
- Więcej kontroli przez touchscreen. Klik u góry po lewej lub prawej - poprzednia/następna stacja, góra-środek - przełączanie WEB/SD, klik na dole po lewej/prawej - regulacja głośności z repetycją. W trybie playlisty klik prawo-góra daje -1/-10 na liście (-10 po przytrzymaniu), prawo-dół daje +1/+10 na liście (+10 po przytrzymaniu), a klik na lewej połowie ekranu zatwierdza wybór.
- Dodano możliwość zmiany jasności wyświetlacza z pilota IR i touchscreena. Jak odtwarzanie jest zatrzymane to jasność regulują przyciski głośności / lewo-prawo na touchscreenie.
- Zainstalowana wyszukiwarka stacji radiowych - lupka w interfejsie www.
- Jednoczesne działanie wielu scroll'i na ekranie.
- Brak strony z ustawieniami głośności. Zmiana głośności jest sygnalizowana tylko za pomocą paska głośności i wartości na głównym ekranie odtwarzacza.
- Tylko przycisk „Play” na pilocie może wybudzić odtwarzacz z trybu uśpienia/wygaszacza ekranu.
- Dodano przewijanie dla wyświetlania imienin (PL, NL, HU)
- Zmieniono układ wyświetlacza. Dla wyświetlaczy o rozdzielczości 320x240 i 480x320
- Dodano obsługę wielu języków: EN, RU, PL, HU, NL, EL.
- Dodano obsługę wyjścia SPDIF. Może to być wyjście koncentryczne (COAX) lub optyczne (OPTICAL).


Wyjście SPDIF może działać zamiennie ze zwykłym przetwornikiem cyfrowo-analogowym I2S lub wewnętrznym przetwornikiem cyfrowo-analogowym. Nie można używać SPDIF wraz z VS1053. 
Jedynym sposobem w tej sytuacji jest całkowite wyłączenie VS1053. 
Aktualny typ wyjścia można przełączać („w locie”) za pomocą „Ustawień” w interfejsie WWW. 
W tym celu używam przełącznika „Touch debug” na stronie ustawień. 
W folderze „data” udostępniam zmodyfikowaną stronę ustawień ze zmienionym opisem przełącznika z „Touch debug” na „SPDIF output”. 
W pliku „myoptions.h” należy dodać definicję pinu „#define SPDIF_OUT xx” dla zdefiniowania pinu wyjściowego SPDIF. 
Ten pin można zdefiniować też jako ten sam pin, co pin DATA dla konwertera I2S. 
Jeżeli pozostanie niezdefiniowany lub ustawiony na 255, obsługa SPDIF zostanie wyłączona.

Sprzętowo wyjście COAXIAL SPDIF jest proste. 
W przypadku COAX wystarczy wstawić rezystor szeregowy 470 omów między pinem zadeklarowanym jako SPDIF_OUT a gniazdem cinch, które jest wyjściem COAX. 
Do wyjścia optycznego można użyć nadajnika TOSLINK, takiego jak FCR684214T lub TOTX173, lub dowolnego innego. 
W niektórych przypadkach wystarczy nawet czerwona dioda LED z rezystorem szeregowym 100 omów.

Załączam mój plik „myoptions.h” w celach referencyjnych dla CYD. Plik myoptions_32.h jest dla IPS ESP32 CYD (https://www.lcdwiki.com/3.2inch_ESP32-32E_Display), a myoptions_35.h dla Guition JC3248W535 <br>
Używam płytki ESP32 CYD z dodanym układem pamięci PSRAM, przetwornikiem cyfrowo-analogowym PCM5102A i koncentrycznym wyjœciem SPDIF podłączonym do pinu Data przetwornika DAC.

Testy przeprowadzono na radiach internetowych, korzystając ze strumieni AAC, MP3, FLAC, OPUS, VORBIS oraz plików MP3/M4A(AAC) na karcie SD oraz serwerze DLNA działającym na NAS'ie z OMV6 z dużą ilością plików MP3 i M4A. Odtwarzanie FLAC z DLNA również było testowane i działa prawidłowo.

------------------------------------------------------------------------------------------------------

### This is modified version of yoRadio (eRadio) project from: https://github.com/e2002/yoradio

New version based on yoRadio_ESP32-S3_N16R8_ILI9488_v0.9.720_V-Tom_v04.2.zip.
Tested with ST7789 320x240 and 272x76 displays, AXS15231B and NV3041A 480x320 from Guition modules, ST7920 LCD and oled's SSD1306/SH1106. Should work on ILI9341, ILI9488, ST7796 displays too.
Standard ESP32 WROVER (or WROOM + External PSRAM) or ESP32-S3 is supported. PSRAM is required.
### For this version of yoRadio the recommended version of the ESP32 package for Arduino is 3.3.3
A fix for FLAC streams has been prepared for this version of Arduino-ESP32.

## What's new or changed:
- Replaced the IRremoteESP8266 library with a custom IR remote control library based on the ESP32's hardware RMT block. IR remote handling is now free from errors caused by the execution of other tasks within yoradio.
- Migration to a new version of AsyncTCP/AsyncWebServer, migration to Arduino-ESP32 v3.3.3, improved web interface stability, removed non-functional support for VS1053, many bugfixex.
- Added seeking functionality for DLNA files (similar to SD card playback). Accessible via web interface, IR remote, touchscreen, or encoder. Works for MP3 and FLAC files; does not work for M4A files. On IR remote - longpress prev/next.
- Added playback from DLNA servers located on the local network, discovered via UPnP. See the detailed description below. Requires re-uploading the contents of the `data/www` folder to SPIFFS and clearing your browser cache.
- Added a REC function (stream recording in WEB mode). The stream is saved in its original format to the `/RECORDINGS` folder on the SD card. Requires re-uploading the contents of the `data/www` folder to SPIFFS and clearing your browser cache. See the detailed description below.
- The AXS15231B (GUITION JC3248W535) display driver has been fixed and improved. CPU load resulting from the operation of this display has been reduced.
- Improved SPDIF handling. The SPDIF stream is no longer interrupted when changing tracks or during pauses in decoding; instead, "silence" encoded in the BMC format is transmitted.
- Improved web server stability.
- Added an FTP server for transferring files to/from the SD card. See the detailed description below.
- A station recall function has been added to toggle between the two most recently selected stations. Pressing the "0" button on the remote control switches to the previously played station.
- Updated the remote control library to version 2.9.0. Finally, the remote works as it should. I recommend updating this to anyone who uses an IR remote.
- Enabling/disabling the display of name days from the browser (settings page). Re-uploading the contents of the data/www folder to SPIFFS and refreshing the browser cache is required.
- Added a battery voltage monitoring plugin (battery status icon) - the ADC pin is defined in myoptions.h (#define BATT_MON_PIN) and the rest is configured in BattMon.h (in the plugins folder).
- Fixes for clearing the VU meter
- Added an output for switching an external amplifier (#define PWR_SWITCH_PIN)
- More reliable reception of IR remote control signals - disabling HASH decoding (in myoptions.h) and setting "max_skip" to 4.
- Added a plugin that supports the WS2812 LED (e.g., on SUPERMINI boards).
- Fixed VU meter.
- Long press of encoder 1 in STOP state turns off the radio.
- Added support for 480x272 displays on NV3041A chips - Guition JC4827W543.
- When the "Numbered playlist" option is enabled, the station number is also displayed on the player screen (e.g., 12:RMF FM).
- When entering numbers using the remote, the * button deletes the last digit, and the Next/Prew button increases or decreases the selected number.
- Cool shutdown animation (entering sleep mode, pressing POWER on the remote, or long-pressing the touchscreen in STOP mode).
- Rewritten AXS15231B driver, fixes for the name day widget, and some bug fixes and improvements.
- Fixed time flickering when getting time from NTP if RTC module is used.
- Now VU widget work on 128x64 OLED's too.
- Seek function for a song played from an SD card using the encoder 1. Press the encoder and rotate it. Now You can release the button and turn the encoder to fast forward/backward the song. After 5 seconds of inactivity, the encoder returns to standard mode.
- Tested on SSD1306/SH1106 128x64 OLEDs. Improved screens on these OLEDs, bitrate widget is displayed + a few other corrections.
- Two buttons have been added to the IR remote: a dedicated on/off button and a mute button. The contents of the "data/www" folder need to be re-uploaded to the ESP and then the browser cache needs to be refreshed. The additional buttons should now be visible in IR Record page. The remote's button codes need to be re-learned.
- Radically improved clock accuracy
- Added support for AXS15231B display with integrated capacitive touchscteen (GUITION JC3248W535 module)
- Left/right swipe on the touchscreen acts as a track scroller when playing from an SD card.
- Added ID3 tags (v1 tags too) reading from local MP3 dile on SD.
- In SD playback mode, the volume bar changes color and acts as a file playback progress bar. The time remaining in the song is also shown.
- Added TS_MIRROR_X and TS_MIRROR_Y options for propper touchscreen orientation setup.
- More touchscreen controls. Click at top left or right - prevous/next station, top-middle - switch WEB/SD, click on bottom left/right - volume down/up control with repeat. In playlist mode top-right click to -1/-10 list scroll (-10 after longpress), bottom-right click to +1/+10 list scroll (+10 after longpress). Click at left half of screen - select station.
- Added brightness control from IR remote / touchscreen. In STOP condition brightness can be controlled via volume keys / touchscreen left/right slide.
- Installed radio stations search engine
- Allow multiple scrolls working at the same time.
- No Volume page. Changing volume is indicated only via volume bar and value on main player screen.
- Only "Play" key on remote can wakeup player from sleep/screensaver mode.
- Added scroll for displaying name days (PL,NL,HU)
- Changed display layout. Only for 320x240 and 480x320 displays
- Added support for multiple languages: EN,RU,PL,HU,NL,EL
- Added support for SPDIF output. This can be either COAX or OPTICAL.


The SPDIF output can coexist with normal I2S DAC, or internal DAC. You can't use SPDIF with VS1053. Only way in this situation is completly disable VS1053.
You can switch ("on the fly") current output type via "Settings" in WWW interface. For this I use the "Touch debug" switch. 
In "data" folder I provide modified settings page with changed switch description from "Touch debug" to "SPDIF output".
In "myoptions.h" file you must add "#define SPDIF_OUT xx" pin definition for spdif usage. This pin can be defined as the same pin as the DATA pin for an I2S converter.
If left undefined or set to 255, SPDIF support is disabled.

In hardware, the COAXIAL spdif output is simple. For COAX just put a 470 ohm series resistor between the pin declared as SPDIF_OUT and the cinch socket that is the COAX output.
For optical output you can use TOSLINK transmitter like FCR684214T or TOTX173, or any other. In some cases, even a red LED with a 100 ohm series resistor is sufficient.

I provide my "myoptions.h" file for reference for CYD. File myoptions_32.h is for IPS ESP32 CYD (https://www.lcdwiki.com/3.2inch_ESP32-32E_Display), and myoptions_35.h is for Guition JC3248W535 <br> 
I use CYD module with additional PSRAM chip, PCM5102A DAC and coaxial spdif output connected to Data pin of DAC for common usage.

Tested on internet radio provided AAC, MP3, FLAC, OPUS and VORBIS streams, and on MP3/M4A(AAC) files on SD card and DLNA server on OMV6 NAS with many mp3 and m4A files.


## FTP access to the SD card / Dostęp FTP do karty SD

The firmware provide an FTP server for the SD card. It uses the existing `SDManager` (`sdman`) instance, so the FTP service and the audio player operate on the same mounted filesystem. When an FTP control session connects, active audio playback is paused so FTP can use the SD card and CPU without competing with the decoder. Playback is requested at the previous station when the FTP control session disconnects; the firmware retries the request if playback does not restart. Transfers use an 8 KiB buffer and bounded multi-block batches. After a successful upload, delete or rename, SD playlist indexing is delayed until there have been 5 seconds without further file changes, so uploading a directory triggers a single rebuild.

**Configuration:** add these definitions to your local `myoptions.h` (change the password before enabling FTP):

```cpp
#define FTP_SERVER_ENABLED true
#define FTP_USER "yoradio"
#define FTP_PASSWORD "replace-with-a-strong-password"
#define FTP_SERVER_PORT 21
#define FTP_PASSIVE_PORT 50009
```

FTP is enabled by default when SD support is compiled in. Set `FTP_SERVER_ENABLED false` to disable it. You can enable/disable FTP in Settings page on WWW interface. Default username and password are "yoradio". If `FTP_SERVER_ENABLED` is not defined, the default is enabled. The FTP control server starts whenever Wi-Fi is connected, regardless of SD-card availability. The firmware attempts to mount the SD card only when a client opens a new FTP control session and the card is not already mounted. If mounting fails, the FTP session remains available, but file and directory operations return `550 No media`; the next new FTP session can trigger another mount attempt. A pending mount waits until audio playback has stopped.

Connect using the ESP32 IP address, port 21, the configured username/password, and **passive (PASV) mode**. The passive data port is fixed at 50009; allow TCP ports 21 and 50009 on the local network/firewall. Supported operations include directory listing, changing directory, download (`RETR`), upload/overwrite (`STOR`), append/resume upload (`APPE`), create/remove directory (`MKD`/`RMD`), delete (`DELE`), rename (`RNFR`/`RNTO`), and file size (`SIZE`).

**Security and operational notes:** classic FTP sends credentials and file contents without encryption. Use it only on a trusted LAN; do not expose its ports to the Internet. Change the example password. The server currently supports one control session at a time and does not implement FTPS, SFTP, active mode, or offset-based restart with `REST`. Interrupted uploads can be continued by an FTP client that uses `APPE`, which appends the remaining bytes to the existing file. Avoid overwriting or deleting the audio file that is currently playing. The firmware source was updated, but a target-board compile and hardware transfer test are still required before treating this feature as production-verified.


After a successful FTP upload (`STOR` or `APPE`), delete (`DELE`) or rename (`RNTO`), the firmware rebuilds yoRadio's SD playlist and index files after the 5-second idle debounce (`/data/playlistsd.csv` and `/data/indexsd.dat`, as defined by the project configuration). This makes supported audio files visible without rebooting when yoRadio is operating in SD-card playback mode. In WEB playback mode yoRadio intentionally uses its separate SPIFFS web-radio playlist, so files on SD are not added to that web-radio station list. The SD playlist scanner currently indexes MP3, M4A, AAC, WAV and FLAC files; other file types are not added to the audio station list.

## REC – recording internet radio / Nagrywanie radia internetowego

### English

The REC function records the currently playing internet radio stream directly to the SD card. The stream is saved in its original audio format, without re-encoding, so the recording retains the format and quality supplied by the radio station.

**Basic operation:**
- Insert an SD card and make sure it is available to the player.
- Start playback of an internet radio station in **WEB** mode.
- Press the **REC** button in the web interface or the assigned **REC** key on an IR remote to start recording. Press the same control again to stop. Recording is indicated on the LCD by a flashing red circle. Its position on the LCD is defined in the "config" files for the respective displays. This is currently implemented for displays with a resolution of 320x240, 480x320, 480x272, 320x170.
- To use an IR remote, first teach yoRadio the remote's REC button code using the IR learning function, and assign it to the **REC** command.
- Recording can also be controlled from the serial/CLI interface with `recstart` and `recstop`.
- Recordings are stored in the `/RECORDINGS` directory. The firmware creates a filename containing the station number and recording date/time.

**10-second retrospective buffer:** yoRadio continuously keeps approximately the latest 10 seconds of the incoming audio stream in PSRAM. When REC is started, this buffered audio is written to the beginning of the recording, followed by the live stream. This means the recording includes the moments just before the REC command — useful when you press REC a little late and want to avoid missing the beginning of a song or broadcast segment. The buffer becomes usable after the stream format and bitrate have been identified.

REC is available only in **WEB** mode. The recording control is hidden/disabled in **SD** and **DLNA** modes. An SD card with sufficient free space is required.

### Polski

Funkcja REC nagrywa aktualnie odtwarzany strumień radia internetowego bezpośrednio na kartę SD. Strumień jest zapisywany w oryginalnym formacie audio, bez ponownego kodowania, dzięki czemu nagranie zachowuje format i jakość nadawaną przez stację.

**Podstawowa obsługa:**
- Włóż kartę SD i upewnij się, że jest dostępna dla odtwarzacza.
- Uruchom odtwarzanie stacji internetowej w trybie **WEB**.
- Naciśnij przycisk **REC** w interfejsie WWW lub przypisany przycisk **REC** na pilocie IR, aby rozpocząć nagrywanie. Ponowne naciśnięcie tego samego przycisku zatrzymuje nagrywanie. Nagrywanie sygnalizowane jest na LCD migającym czerwonym kółkiem. Położenie na LCD definiuje się w plikach "config" poszczególnych wyświetlaczy. Aktualnie zrobione jest dla wyświetlaczy o rozdzielczościach 320x240, 480x320, 480x272, 320x170.
- Aby korzystać z pilota, najpierw naucz yoRadio kodu przycisku REC za pomocą funkcji uczenia pilota IR i przypisz go do komendy **REC**.
- Nagrywaniem można sterować również przez interfejs szeregowy/CLI poleceniami `recstart` i `recstop`.
- Nagrania są zapisywane w katalogu `/RECORDINGS`. Nazwa pliku zawiera numer stacji oraz datę i godzinę nagrania.

**10-sekundowy bufor wsteczny:** yoRadio stale przechowuje w PSRAM około 10 ostatnich sekund odbieranego strumienia audio. Po uruchomieniu REC zawartość tego bufora trafia na początek nagrania, a następnie zapisywany jest bieżący strumień. Dzięki temu nagranie obejmuje również chwilę przed naciśnięciem REC — przydaje się, gdy naciśniesz przycisk z niewielkim opóźnieniem i nie chcesz stracić początku utworu lub fragmentu audycji. Bufor jest dostępny po rozpoznaniu formatu strumienia i bitrate'u.

REC działa wyłącznie w trybie **WEB**. Przycisk nagrywania jest ukryty/nieaktywny w trybach **SD** i **DLNA**. Do nagrywania potrzebna jest karta SD z odpowiednią ilością wolnego miejsca.

---

## DLNA – playback from a local media server / Odtwarzanie z lokalnego serwera multimediów

### English

DLNA mode allows yoRadio to discover and play audio files shared by a UPnP/DLNA media server on the local network (for example, a NAS running MiniDLNA). Audio is streamed over the network; an SD card is **not** required.

**Basic operation:**
- Make sure the media server is running, its library is available, and the ESP32 is connected to the same local network.
- Switch the player to **DLNA** mode using the mode-selection control.
- Open the DLNA browser in the web interface, select a discovered media server, and browse its shared folders.
- Select a folder containing audio tracks, then choose a track to start playback. The tracks in the selected folder are treated as a playlist.
- Folder browsing is non-recursive: subfolders are not automatically merged into the current playlist. Open a subfolder separately to browse its contents.
- Use the mode-selection control to return to **WEB** radio or **SD** playback.

The available servers and files depend on the UPnP/DLNA server configuration and on the audio formats supported by the firmware.

### Polski

Tryb DLNA pozwala wyszukiwać i odtwarzać pliki audio udostępniane przez serwer multimediów UPnP/DLNA w sieci lokalnej (na przykład NAS z MiniDLNA). Dźwięk jest przesyłany przez sieć — karta SD **nie jest wymagana**.

**Podstawowa obsługa:**
- Upewnij się, że serwer multimediów działa, jego biblioteka jest dostępna, a ESP32 jest podłączony do tej samej sieci lokalnej.
- Przełącz odtwarzacz w tryb **DLNA** za pomocą przełącznika trybu pracy.
- Otwórz przeglądarkę DLNA w interfejsie WWW, wybierz znaleziony serwer i przejdź do udostępnionych katalogów.
- Wybierz katalog zawierający utwory audio, a następnie wybierz utwór do odtworzenia. Utwory z wybranego katalogu tworzą playlistę.
- Przeglądanie katalogów nie jest rekurencyjne: podkatalogi nie są automatycznie dołączane do bieżącej playlisty. Aby zobaczyć ich zawartość, należy wejść do podkatalogu osobno.
- Za pomocą przełącznika trybu możesz wrócić do radia **WEB** lub odtwarzania z karty **SD**.

Dostępność serwerów i plików zależy od konfiguracji serwera UPnP/DLNA oraz formatów audio obsługiwanych przez firmware.
