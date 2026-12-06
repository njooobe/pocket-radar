# La scheda SD

Lo slot sul retro del display è facoltativo: senza scheda il dispositivo
funziona uguale. Con una scheda **FAT32** inserita (collegamenti in
[hardware/wiring.md](../hardware/wiring.md)) usa quello che trova nella cartella
`pocket-radar/`:

| File | A cosa serve |
|---|---|
| `basemap.prmap` | una mappa al posto di quella interna (stesso formato, può essere più grande e più dettagliata) |
| `firmware.bin` | un firmware nuovo da installare: nel menu compare la voce *Aggiorna* |
| `log.txt` | gli avvisi del firmware con data e ora: resta anche dopo lo spegnimento. Oltre 256 KB diventa `log.old` |

La cartella e il registro li crea il dispositivo. Nel menu, alla voce *Info*,
si legge se la scheda è vista e quale mappa è in uso.

## La mappa dettagliata

La mappa interna (6 MB) si ferma a coste, confini, fiumi, città principali e
aeroporti con voli di linea. Quella per la scheda (22 MB) aggiunge, dalla vista
da 75 km in giù, **strade principali, ferrovie, 227 000 centri abitati e 6 000
campi di volo minori**:

```sh
uv run tools/basemap/build_basemap.py --card     # crea out/basemap-card.prmap
```

I nomi dei centri abitati vengono da [GeoNames](https://www.geonames.org/)
(licenza CC BY 4.0); il resto da Natural Earth e OurAirports, come la mappa
interna.

## Mandare un file alla scheda senza toglierla

Il computer lo passa al dispositivo attraverso il Wi-Fi di casa (devono essere
sulla stessa rete; la USB serve solo a dare l'ordine):

```sh
tools/dev/radarctl.py sd put out/basemap-card.prmap basemap.prmap
tools/dev/radarctl.py sd put firmware/build/pocket_radar.bin firmware.bin
```

Il file arriva con un altro nome e prende quello vero solo quando è completo e
la somma di controllo coincide: se la rete cade a metà resta tutto com'era.
La mappa da 22 MB passa in due minuti e mezzo, e il dispositivo la adotta
subito; all'accensione la apre in mezzo secondo. In alternativa si copia il file nella cartella `pocket-radar/` dal
computer, con un lettore di schede.

## Aggiornare il firmware dalla scheda

Con `pocket-radar/firmware.bin` sulla scheda (è il file `build/pocket_radar.bin`
che esce dalla compilazione, con quel nome), nel menu compare **Aggiorna** con
la versione trovata. Scegliendola il dispositivo copia il firmware nella metà
di memoria che non sta usando, lo controlla e riparte da lì. Se il firmware
nuovo non arriva ad accendere l'interfaccia, al riavvio successivo torna da
solo quello di prima, e quel file non viene più proposto. Durante
l'installazione (una ventina di secondi) non va spento.

Dal computer: `tools/dev/radarctl.py update` dice quale copia del firmware è in
uso, se l'ultima installata non è partita e se sulla scheda ce n'è una da
installare; `update install` la installa.

Il ritorno al firmware di prima si può provare: compilando con l'opzione
`PR_TEST_BAD_FIRMWARE` (`idf.py menuconfig`, menu *Pocket Radar: applicazione*) esce un
firmware che si ferma apposta prima di dichiararsi funzionante. Mandato alla
scheda e installato, deve sparire al primo riavvio e lasciare nel registro la
riga `test firmware: stopping before the confirmation`. L'opzione va poi
tolta.

## Comandi

Dal computer, con la scheda collegata via USB:

```sh
tools/dev/radarctl.py sd          # stato della scheda e mappa in uso
tools/dev/radarctl.py sd ls       # i file nella cartella
tools/dev/radarctl.py sd log      # le ultime righe del registro
tools/dev/radarctl.py sd rm nome  # cancella un file della cartella
tools/dev/radarctl.py sd eject    # prima di sfilare la scheda da acceso
```

Se la scheda viene tolta mentre il dispositivo è acceso, la mappa torna quella
interna; per riprenderla dopo averla rimessa: `sd mount`, o spegni e riaccendi.
