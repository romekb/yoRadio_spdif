Zmodyfikowana wersja projektu yoRadio (eRadio) z: https://github.com/e2002/yoradio <br>
English version of Readme bellow.

<img src="yoRadio_mis.jpg" width="280" height="200">  <img src="settings.jpg" width="284" height="200">

https://www.youtube.com/watch?v=0B93uhm7WAI<br>https://www.youtube.com/watch?v=uwM8PoyT15s

Nowa wersja oparta na pliku yoRadio_ESP32-S3_N16R8_ILI9488_v0.9.720_V-Tom_v04.2.zip. 
Działa z wyświetlaczem ST7789 320x240 i 272x76, ILI9341** 320x240, oraz 480x320 ILI9488**, ST7796**, AXS15231B i NV3041A (Guition), LCD ST7920 oraz oled SSD1306/SH1106.
Obsługiwany jest standardowy układ ESP32 WROVER (lub WROOM + zewnętrzna pamięć PSRAM) lub ESP32-S3. PSRAM wymagany.<br>
** nie testowałem tych modeli TFT ale powinny działać.

Co nowego lub się zmieniło:
- Ulepszono obsługę SPDIF. Teraz stream SPDIF nie jest przerywany przy zmianie utworu lub przerwach w dekodowaniu. Wysyłana jest "cisza" poprawnie zakodowana w BMC.
- Poprawa stabilności serwera WWW.
- Dodano serwer FTP do przesyłania plików do/z karty SD. Szczegółowy opis poniżej.
- Dodano przestakiwanie pomiędzy dwoma ostatnio wybranymi stacjami (recall). Nacisnienie przycisku "0" na pilocie przechodzi na poprzednio odtwarzaną stację.
- Aktualizacja biblioteki obsługi pilota do wersji 2.9.0. Nareszcie pilot działa jak powinien. Polecam aktualizację każdemu kto używa pilota IR.
- Włączanie/wyłączanie wyświetlania imienin z poziomu przeglądarki (strona ustawień). Wymagane ponowne wgranie zawartości folderu data/www do SPIFFS, oraz odświerzenie cache przeglądarki.
- Dodany plugin monitorowania napięcia baterii (ikona stanu baterii) - w myoptions.h definiuje się pin ADC (#define BATT_MON_PIN) a resztę konfiguruje się w BattMon.h (w folderze plugins).
- Poprawki kasowania VU metra
- Dodano wyjście do załączania zewnętrznego wzmacniacza (#define PWR_SWITCH_PIN)
- Pewniejszy odbiór sygnałów pilora IR - wyłączenie dekodowania HASH (w myoptions.h) oraz "max_skip" ustawiony na 4.
- Dodany plugin obslugujacy diodę led WS2812 (np na płytkach SUPERMINI).
- Poprawiony VU meter.
- Długie przyciśnięcie enkodera 1 w stanie STOP wyłącza radio.
- Dodana obsługa wyświetlaczy 480x272 na chipach NV3041A - Guition JC4827W543.
- Jak jest włączona opcja "Numbered playlist" to numer stacji jest również wyświetlany na ekranie playera (np 12:RMF FM)
- W trybie wpisywania numerów z pilota przycisk * kasuje ostatnią cyfrę, a Next/Prew zwieksza i zmniejsza wybrany numer
- Fajna animacja wyłączania (wejscie w sleep, POWER z pilota, lub długie nacisniecie touchscreena w trybie STOP)
- Napisany od nowa driver AXS15231B, poprawki widżetu imienin, troche poprawek błędów oraz ulepszeń.
- Poprawione migotanie czasu podczas pobierania czasu z NTP jeśli użyty jest moduł RTC.
- Odblokowany VU widget na OLED'ach 128x64
- Funkcja przewijania utworu odtwarzanego z karty SD przy pomocy enkodera 1. Wciśnij enkoder i obróć wciśnięty. Można puścić przycisk, i teraz obracając enkoder przewijamy utwór w przód/tył. Po 5 sekundach bezruchu enkoder wraca do standardowego trybu.
- Przetestowane na oledach SSD1306/SH1106 128x64. Poprawione ekrany na tych oledach, wyświetlany jest widżet bitrate + parę innych poprawek.
- Dodane dwa przyciski na pilocie IR. Dedykowany włącz/wyłącz, oraz przycisk MUTE. Należy wgrać ponownie do esp zawartość folderu "data/www" po czym odświerzyć cache przeglądarki. W IR Record powinny być widoczne dodatkowe przyciski. Następnie na nowo trzeba ustawić kody przycisków pilota.
- Radykalnie poprawiona dokładność zegarka
- Dodano obsługę wyświetlaczy AXS15231B z pojemnościowym zintegrowanym touchscteenem (moduł GUITION JC3248W535)
- Lewo/Prawo na touchscreenie podczas odtwarzania z karty SD działa jako przewijanie utworu.
- Odczyt ID3 tagów (również v1) z plików MP3 na karcie SD
- W trybie odtwarzania z SD pasek głośności zmienia kolor i staje się w paskiem postępu ostwarzania utworu. Pokazywany jest też czas do końca utworu.
- Dodano opcje TS_MIRROR_X i TS_MIRROR_Y dla ustalenia prawidłowej orientacji touchscreena.
- Więcej kontroli przez touchscreen. Klik u góry po lewej lub prawej - poprzednia/nastepna stacja, góra-środek - przełączanie WEB/SD, klik na dole po lewej/prawej - regulacja głośności z repetycją. W trybie playlisty klik prawo-góra daje -1/-10 na liście (-10 po przytrzymaniu), prawo-dół daje +1/+10 na liście (+10 po przytrzymaniu), a klik na lewej połowie ekranu zatwierdza wybór.
- Dodano możliwość zmiany jasności wyświetlacza z pilota IR i touchscreena. Jak odtwarzanie jest zatrzymane to jasność regulują przyciski głoścości / lewo-prawo na touchscreenie.
- Zainstalowana wyszukiwarka stacji radiowych - lupka w interfejscie www.
- Jednoczesne działanie wielu scroll'i na ekranie.
- Brak strony z ustawieniami głośności. Zmiana głośności jest sygnalizowana tylko za pomocą paska głośności i wartości na głównym ekranie odtwarzacza.
- Tylko przycisk „Play” na pilocie może wybudzić odtwarzacz z trybu uśpienia/wygaszacza ekranu.
- Dodano przewijanie dla wyświetlania imienin (PL, NL, HU)
- Zmieniono układ wyświetlacza. Dla wyświetlaczy o rozdzielczości 320x240 i 480x320
- Dodano obsługę wielu języków: EN, RU, PL, HU, NL, EL.
- Dodano obsługę wyjścia SPDIF. Może to być wyjście koncentryczne (COAX) lub optyczne (OPTICAL).


Wyjście audio można przełączać między zewnętrznym przetwornikiem I2S a SPDIF z poziomu interfejsu WWW lub pilota IR. W danej chwili aktywne jest tylko jedno wyjście. W interfejsie WWW przełącznik „Touch debug” pełni funkcję wyboru wyjścia SPDIF; w folderze „data” znajduje się zmodyfikowana strona z opisem „SPDIF output”.

Projekt korzysta z biblioteki audioI2S 4.0.1. Wymagany jest Arduino-ESP32 core 3.3.3 (ESP-IDF 5.5.1) oraz pamięć PSRAM. Dla klasycznego ESP32 wymagany jest zewnętrzny układ PSRAM; na ESP32-S3 również należy włączyć PSRAM. Klasyczny ESP32 jest obsługiwany z ograniczeniami wydajności opisanymi przez autora biblioteki.

Dla dekodowania FLAC i obsługi sieci należy zastosować przygotowane biblioteki binarne dla Arduino-ESP32 3.3.3, dobrane do konkretnego układu (ESP32 lub ESP32-S3): https://github.com/ArturNadolski/yoRadio-Fusion-MOD/tree/main/Audio_IDF_MOD

Dla obsługi kart SD przez SPI przygotowany jest również patch „SD_library_path_Arduino_ESP_v3.3.3”: zastąp nim plik „sd_diskio.cpp” w „Arduino15/packages/esp32/hardware/esp32/3.3.3/libraries/SD/src/”. Patch dla core 3.0.7 w osobnym katalogu nie jest zamienny z wersją 3.3.3; szczegóły instalacji są w README tego patcha.

W pliku „myoptions.h” należy zdefiniować pin wyjściowy SPDIF, np. „#define SPDIF_OUT xx”. Pin SPDIF może być współdzielony z linią DATA przetwornika I2S, ponieważ wyjścia są przełączane i nie pracują jednocześnie. Jeżeli SPDIF_OUT pozostanie niezdefiniowany lub będzie ustawiony na 255, obsługa SPDIF zostanie wyłączona.

Sprzętoweo wyjście COAXIAL SPDIF jest proste. 
W przypadku COAX wystarczy wstawić rezystor szeregowy 470 omów między pinem zadeklarowanym jako SPDIF_OUT a gniazdem cinch, które jest wyjściem COAX. 
Do wyjścia optycznego można użyć nadajnika TOSLINK, takiego jak FCR684214T lub TOTX173, lub dowolnego innego. 
W niektórych przypadkach wystarczy nawet czerwona dioda LED z rezystorem szeregowym 100 omów.

Załączam mój plik „myoptions.h” w celach referencyjnych dla CYD. Plik myoptions_32.h jest dla IPS ESP32 CYD (https://www.lcdwiki.com/3.2inch_ESP32-32E_Display), a myoptions_35.h dla Guition JC3248W535 <br>
Używam płytki ESP32 CYD z dodanym układem pamięci PSRAM, przetwornikiem cyfrowo-analogowym PCM5102A i koncentrycznym wyjœciem SPDIF podłączonym do pinu Data przetwornika DAC.

Uwaga: poniższe wyniki testów dotyczą wcześniejszej wersji projektu. Integracja audioI2S 4.0.1 na gałęzi test wymaga jeszcze kompilacji i walidacji na sprzęcie.

Testy wcześniejszej wersji przeprowadzono na radiach internetowych, korzystając ze strumieni AAC i MP3 oraz plików MP3 na karcie SD (MP3 do 320 kbps, AAC około 200 kbps, a także OGG-FLAC, OGG-OPUS i OGG-VORBIS).

------------------------------------------------------------------------------------------------------

This is modified version of yoRadio (eRadio) project from: https://github.com/e2002/yoradio

New version based on yoRadio_ESP32-S3_N16R8_ILI9488_v0.9.720_V-Tom_v04.2.zip.
Tested with ST7789 320x240 and 272x76 displays, AXS15231B and NV3041A 480x320 from Guition modules, ST7920 LCD and oled's SSD1306/SH1106. Should work on ILI9341, ILI9488, ST7796 displays too.
Standard ESP32 WROVER (or WROOM + External PSRAM) or ESP32-S3 is supported. PSRAM is required especially for AXS15231B display.

What's new or changed:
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


The audio output can be switched between the external I2S DAC and SPDIF from the WWW interface or the IR remote. Only one output is active at a time. In the WWW interface, the existing “Touch debug” switch selects SPDIF; the modified settings page in the “data” folder labels it “SPDIF output”.

The project uses audioI2S 4.0.1. Arduino-ESP32 core 3.3.3 (ESP-IDF 5.5.1) and PSRAM are required. Classic ESP32 boards need external PSRAM; PSRAM must also be enabled on ESP32-S3. Classic ESP32 is supported with the performance limitations documented by the library author.

For FLAC decoding and network support, install the prepared binary libraries for Arduino-ESP32 3.3.3 matching the target chip (classic ESP32 or ESP32-S3): https://github.com/ArturNadolski/yoRadio-Fusion-MOD/tree/main/Audio_IDF_MOD

A separate patch for SPI SD-card operation is also provided in “SD_library_path_Arduino_ESP_v3.3.3”: replace “sd_diskio.cpp” in “Arduino15/packages/esp32/hardware/esp32/3.3.3/libraries/SD/src/”. The separate 3.0.7 patch is not interchangeable with the 3.3.3 source; see the patch README for installation.

Define the SPDIF output pin in “myoptions.h”, for example “#define SPDIF_OUT xx”. The SPDIF pin may share the I2S DAC DATA pin because the outputs are switched and are never active simultaneously. If SPDIF_OUT is undefined or set to 255, SPDIF support is disabled.

In hardware, the COAXIAL spdif output is simple. For COAX just put a 470 ohm series resistor between the pin declared as SPDIF_OUT and the cinch socket that is the COAX output.
For optical output you can use TOSLINK transmitter like FCR684214T or TOTX173, or any other. In some cases, even a red LED with a 100 ohm series resistor is sufficient.

I provide my "myoptions.h" file for reference for CYD. File myoptions_32.h is for IPS ESP32 CYD (https://www.lcdwiki.com/3.2inch_ESP32-32E_Display), and myoptions_35.h is for Guition JC3248W535 <br> 
I use CYD module with additional PSRAM chip, PCM5102A DAC and coaxial spdif output connected to Data pin of DAC for common usage.

Note: the test results below refer to the previous project version. The audioI2S 4.0.1 integration on branch test still requires compilation and hardware validation.

The previous version was tested with internet radio AAC and MP3 streams and MP3 files on SD card (MP3 up to 320 kbps, AAC around 200 kbps, and OGG-FLAC, OGG-OPUS and OGG-VORBIS).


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

FTP is enabled by default when SD support is compiled in. Set `FTP_SERVER_ENABLED false` to disable it. Default username and password are "yoradio". If `FTP_SERVER_ENABLED` is not defined, the default is enabled. The FTP control server starts whenever Wi-Fi is connected, regardless of SD-card availability. The firmware attempts to mount the SD card only when a client opens a new FTP control session and the card is not already mounted. If mounting fails, the FTP session remains available, but file and directory operations return `550 No media`; the next new FTP session can trigger another mount attempt. A pending mount waits until audio playback has stopped.

Connect using the ESP32 IP address, port 21, the configured username/password, and **passive (PASV) mode**. The passive data port is fixed at 50009; allow TCP ports 21 and 50009 on the local network/firewall. Supported operations include directory listing, changing directory, download (`RETR`), upload/overwrite (`STOR`), append/resume upload (`APPE`), create/remove directory (`MKD`/`RMD`), delete (`DELE`), rename (`RNFR`/`RNTO`), and file size (`SIZE`).

**Security and operational notes:** classic FTP sends credentials and file contents without encryption. Use it only on a trusted LAN; do not expose its ports to the Internet. Change the example password. The server currently supports one control session at a time and does not implement FTPS, SFTP, active mode, or offset-based restart with `REST`. Interrupted uploads can be continued by an FTP client that uses `APPE`, which appends the remaining bytes to the existing file. Avoid overwriting or deleting the audio file that is currently playing. The firmware source was updated, but a target-board compile and hardware transfer test are still required before treating this feature as production-verified.


After a successful FTP upload (`STOR` or `APPE`), delete (`DELE`) or rename (`RNTO`), the firmware rebuilds yoRadio's SD playlist and index files after the 5-second idle debounce (`/data/playlistsd.csv` and `/data/indexsd.dat`, as defined by the project configuration). This makes supported audio files visible without rebooting when yoRadio is operating in SD-card playback mode. In WEB playback mode yoRadio intentionally uses its separate SPIFFS web-radio playlist, so files on SD are not added to that web-radio station list. The SD playlist scanner currently indexes MP3, M4A, AAC, WAV and FLAC files; other file types are not added to the audio station list.
