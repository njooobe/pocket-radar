# Pocket Radar

Un visore da tasca che mostra gli aerei in volo su una mappa, in tempo reale.
ESP32-S3, display TFT 128×160, tre tasti. Funziona da solo via Wi-Fi oppure
appoggiandosi a un telefono Android via Bluetooth LE.

> Stato: in sviluppo. Vedi [docs/](docs/) per il progetto e lo stato dei lavori.

## Com'è organizzata la repo

| Cartella | Contenuto |
|---|---|
| `firmware/` | Firmware ESP-IDF. `components/core` è la parte portabile (grafica, mappa, aerei, schermate, protocollo): non dipende dall'hardware e gira identica sul PC. |
| `android/` | App Android (Kotlin): configurazione e ponte dati via Bluetooth. |
| `protocol/` | Specifica del protocollo Bluetooth, unica per firmware e app. |
| `tools/` | `basemap` costruisce la mappa, `fontgen` il font, `sim` è il simulatore su PC. |
| `hardware/` | Collegamenti e componenti. |
| `docs/` | Progetto, architettura, decisioni. |

## Provare senza hardware

```sh
uv run tools/basemap/build_basemap.py          # scarica i dati e crea out/basemap.prmap
cmake -S tools/sim -B build -G Ninja && cmake --build build
ctest --test-dir build                          # test della parte portabile
./build/pr_sim --map out/basemap.prmap --traffic tools/sim/samples/rome.json --sheet out/schermate.png
```

L'ultima riga salva un'immagine con tutte le schermate, disegnate dallo stesso
codice che gira sul dispositivo.

## Dati e licenze di terzi

- Mappa: [Natural Earth](https://www.naturalearthdata.com/) e [OurAirports](https://ourairports.com/), pubblico dominio.
- Font: Silkscreen, SIL Open Font License 1.1 (`tools/fontgen/OFL.txt`).
- Posizioni degli aerei: [adsb.lol](https://adsb.lol) (dati ODbL), tratte da [adsbdb.com](https://www.adsbdb.com).
