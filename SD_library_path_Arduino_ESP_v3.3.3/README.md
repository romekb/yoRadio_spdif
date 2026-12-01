# Patch biblioteki SD dla Arduino-ESP32 3.3.3

Ten katalog zawiera plik `sd_diskio.cpp` oparty na oryginalnym źródle biblioteki SD z Arduino-ESP32 **3.3.3**. Zawiera poprawki inicjalizacji kart SPI oraz zapisu wieloblokowego, przeniesione z późniejszych poprawek Espressif:

- `4e086ff` — poprawki CMD0, CRC i argumentów/timeoutów ACMD41/CMD1.
- `c1edb83` — oczekiwanie na zakończenie zapisu po STOP TRAN przed CMD13 oraz prawidłowe dekodowanie tokenów odpowiedzi karty.

## Instalacja w Arduino IDE

1. Zamknij Arduino IDE.
2. Zrób kopię oryginalnego `sd_diskio.cpp`.
3. Zastąp plik w pakiecie Arduino-ESP32 3.3.3 plikiem z tego katalogu.
4. Uruchom ponownie Arduino IDE i skompiluj projekt.

Ścieżka docelowa:

```
Arduino15/packages/esp32/hardware/esp32/3.3.3/libraries/SD/src/sd_diskio.cpp
```

Typowe lokalizacje Arduino15:

- Windows: `%LOCALAPPDATA%/Arduino15`
- Linux: `~/.arduino15`
- macOS: `~/Library/Arduino15`

## Ważne

- To jest osobny patch dla core 3.3.3. **Nie kopiuj pliku z katalogu `SD_library_path_Arduino_ESP_v3.0.7` do core 3.3.3** — tamten plik jest oparty na innym wydaniu źródeł.
- Po aktualizacji lub ponownej instalacji pakietu ESP32 Arduino IDE może przywrócić oryginalny plik.
- Zachowaj kopię oryginału, aby móc łatwo cofnąć zmianę.
- Patch został przygotowany na bazie źródła core 3.3.3 i poprawek Espressif; wymaga jeszcze kompilacji oraz testu karty SD/FTP na docelowych płytkach.
