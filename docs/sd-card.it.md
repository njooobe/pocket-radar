# La scheda SD

[English](sd-card.md) · **Italiano**

Lo slot sul retro del display è facoltativo: senza scheda il dispositivo
funziona uguale. Con una scheda **FAT32** inserita (collegamenti in
[hardware/wiring.it.md](../hardware/wiring.it.md)) usa quello che trova nella cartella
`pocket-radar/`:

| File | A cosa serve |
|---|---|
| `basemap.prmap` | una mappa al posto di quella interna (stesso formato, può essere più grande e più dettagliata) |
| `aircraft.prair` | i nomi dei tipi di aereo e delle compagnie: con questo file tra le pagine di un volo c'è quella sull'aereo |
| `relief.prrel` | la forma della terra: con questo file la mappa ombreggia monti e valli |
| `firmware.bin` | un firmware nuovo da installare: nel menu compare la voce *Aggiorna* |
| `log.txt` | gli avvisi del firmware con data e ora: resta anche dopo lo spegnimento. Oltre 256 KB diventa `log.old` |

La cartella e il registro li crea il dispositivo. La scheda si gestisce da tre
parti: dall'app (che può anche rimetterci la mappa e il firmware), dal menu del
dispositivo e dal computer.

## Dall'app

Con il dispositivo collegato, la sezione **Scheda SD** dice quanto è grande la
scheda, quanto spazio resta e quali file ci sono, e permette di:

- **scaricare la mappa dettagliata** sulla scheda. La mappa non sta dentro
  l'app: è tra le release del progetto, e la sezione avvisa quando la scheda
  non ce l'ha o ne ha una più vecchia (*Novità: la mappa dettagliata*). Un
  solo pulsante, *Scarica sulla scheda*, la porta per la via più veloce che
  c'è: un dispositivo con il Wi-Fi la scarica da solo in circa due
  minuti; altrimenti il telefono la scarica e la manda via Bluetooth, circa
  undici minuti per i suoi 30 MB. In entrambi i casi la sezione e la notifica
  dell'app segnano a che punto è, e così la schermata Scheda SD del
  dispositivo; intanto il dispositivo continua a mostrare gli aerei. I nomi di aerei e
  compagnie arrivano allo stesso modo, con lo stesso pulsante: un quarto di
  megabyte. Così anche il rilievo, che è quello grosso: 105 MB, circa sette
  minuti per un dispositivo con il Wi-Fi e circa trentacinque via Bluetooth;
- **copiare il firmware** che l'app porta con sé, in mezzo minuto;
- **installare** il firmware che aspetta sulla scheda (il dispositivo si
  riavvia, con le stesse impostazioni);
- **eliminare** un file, **smontare** la scheda prima di toglierla e
  **montarla** (anche una appena inserita), **formattarla** (dopo una
  conferma).

Il file arriva con un altro nome e prende quello vero solo quando è completo e
la somma di controllo coincide: un file interrotto non tocca quello vecchio. Se
il collegamento cade a metà (il telefono si allontana, il dispositivo si spegne
un momento), alla volta dopo il file riparte da dove era arrivato; se nel
frattempo il dispositivo si è riavviato, ricomincia da capo. Le regole sono in
[protocol/ble-protocol.it.md](../protocol/ble-protocol.it.md), «File per la scheda».

L'app porta il firmware solo se c'era quando è stata costruita
(`firmware/build/pocket_radar.bin`), e lo propone solo se è di una versione
diversa da quella del dispositivo. Quali file scaricare lo impara da un breve
elenco che il progetto pubblica ([più sotto](#lelenco-dei-file)); senza
internet sul telefono la sezione dice che non ha potuto controllare, e nulla
di più cambia.

## Dal menu del dispositivo

La voce **Scheda SD** (con OK lungo si apre il menu) mostra lo stato della
scheda, lo spazio, la mappa in uso e un file in arrivo dal telefono. In basso
le azioni, scelte con ◀ ▶ e fatte con OK:

- **Smonta**: il dispositivo smette di usarla e torna alla mappa interna; la
  scheda si può togliere. **Monta** la riprende, e prende anche una scheda
  inserita a dispositivo acceso: lo slot non avvisa quando ne entra una.
- **Formatta**: il primo OK chiede *Cancella tutto?*, il secondo (entro cinque
  secondi) cancella la scheda e la rifà FAT32. Serve anche per una scheda
  che il dispositivo non legge: quelle oltre 32 GB escono di fabbrica in exFAT.
Con il Wi-Fi la schermata ha una riga in più, **Dati**. Quando la schermata si
apre il dispositivo legge l'elenco dei file del progetto e dice *Aggiornati*,
oppure *Nuovi* con quanto c'è da scaricare (*Nessuna risposta* quando l'elenco
non è arrivato). Poi:

- **Scarica dati**, presente solo quando c'è qualcosa di nuovo: il dispositivo
  lo scarica sulla scheda, i 30 MB della mappa dettagliata in circa due
  minuti, e comincia a usarlo. La riga mostra a che punto è; intanto il
  dispositivo si può usare, e una nota avvisa della fine ovunque ci si trovi
  (*Dati aggiornati* o *Download fallito*). Se un file non arriva intero, o il
  suo codice di controllo non corrisponde, resta quello che c'era sulla scheda.

Alla voce *Info* si legge se la scheda è vista e quale mappa è in uso.

## La mappa dettagliata

La mappa interna (7 MB) si ferma a coste, confini, fiumi, città principali,
aeroporti con voli di linea e piste. Quella per la scheda (30 MB) aggiunge,
dalla vista da 75 km in giù, **strade principali, ferrovie, 227 000 centri
abitati e 6 300 campi di volo minori**, e nelle due viste più vicine il
sedime degli aeroporti: i **piazzali** da 10 km, **vie di rullaggio e
terminal** a 5 km.

Una copia pronta è allegata alle
[release](https://github.com/njooobe/pocket-radar/releases) del progetto. Il
dispositivo la prende da lì da solo con il suo Wi-Fi (*Scarica dati*, qui
sopra), e l'app la porta quando il dispositivo non ce l'ha (*Scarica sulla
scheda*). A mano: si scarica `basemap.prmap` dall'ultima release della mappa e
lo si copia nella cartella `pocket-radar/` della scheda, con un lettore di
schede o con `sd put` (più sotto); oppure si fa scaricare al dispositivo un
indirizzo qualsiasi, dal computer:

```sh
tools/dev/radarctl.py sd fetch https://github.com/njooobe/pocket-radar/releases/download/map-2026-12-07b/basemap.prmap basemap.prmap c36f5884
```

L'ultima parola è il codice di controllo del file: se quello che arriva non
corrisponde, resta la mappa di prima. Per costruire la mappa da sé:

```sh
uv run tools/basemap/build_basemap.py --card     # produce out/basemap-card.prmap
```

### L'elenco dei file

Né il firmware né l'app hanno l'indirizzo della mappa scritto dentro. Tutti e
due leggono [`data/files.txt`](../data/files.txt) dal ramo principale del
repository: una riga per ogni file, con il nome che ha sulla scheda, la
versione del suo formato, la dimensione, il CRC-32 e dove si trova. Una mappa
nuova è una release nuova e una riga nuova: niente firmware nuovo, niente app
nuova. Un file può esserci in più formati, e ogni firmware prende quello che
legge.

Il dispositivo annota dimensione e codice di controllo di ogni file che riceve
intero in `pocket-radar/data.txt`, ed è così che distingue il file dell'elenco
da uno più vecchio. Una mappa copiata con un lettore di schede si riconosce
dalla sola dimensione.

Per pubblicare una mappa nuova: la si costruisce, si allega
`out/basemap-card.prmap` a una release nuova con il nome `basemap.prmap`, poi
si scrive l'elenco e lo si manda:

```sh
tools/dev/data_list.py --tag map-2026-12-07     # scrive data/files.txt per quella release
tools/dev/data_list.py --check                  # ogni riga ben formata
```

L'elenco va per ultimo: dispositivi e telefoni cominciano a chiedere il file
appena lo leggono.

I nomi dei centri abitati vengono da [GeoNames](https://www.geonames.org/)
(licenza CC BY 4.0). Piste, vie di rullaggio, piazzali e terminal sono
© [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors: la mappa è offerta con la
[Open Database License](https://opendatacommons.org/licenses/odbl/1-0/), e la schermata *Info* del dispositivo lo
riporta. Il resto viene da Natural Earth e OurAirports. La mappa interna ha
le stesse fonti, senza GeoNames.

## I nomi di aerei e compagnie

Il traffico dice di ogni aereo le marche e il tipo in quattro lettere
(`A21N`). Con `aircraft.prair` sulla scheda il dispositivo sa anche che cosa
vogliono dire quelle lettere, e di chi è il volo. Le pagine di un volo, che
◀ ▶ sfogliano, finiscono allora con quella sull'aereo:
il nome del tipo (*AIRBUS A-321neo*), la compagnia, le marche, quanti motori e
di che genere, la classe di peso (leggero, medio, pesante, super) e
l'indirizzo con cui il transponder è conosciuto. Quello che non è un aeroplano
qualsiasi lo dice: elicottero, idrovolante, anfibio. Con il file la pagina
sulla tratta sa dire anche quando atterrerà un volo appena decollato: sa se
l'aereo è un jet o un turboelica, e quindi a che velocità andrà in crociera.

La compagnia è quella a cui l'ICAO ha dato le tre lettere del nominativo, con
il nome con cui è registrata: *Italia Trasporto Aereo* per ITA Airways. Un
aereo privato, che ha per nominativo le sue marche, non ne ha.

Il file (0,25 MB) arriva come la mappa: *Scarica dati* sul dispositivo,
*Scarica sulla scheda* nell'app, o a mano dalle
[release](https://github.com/njooobe/pocket-radar/releases) del progetto. Il
dispositivo lo legge tutto in memoria quando la scheda viene montata. Per
costruirlo e pubblicarlo:

```sh
python3 tools/aircraft/build_aircraft.py        # produce out/aircraft.prair
tools/dev/data_list.py --tag aircraft-2026-12-07 --file aircraft.prair   # la sua riga dell'elenco, dopo la release
```

I dati sono le tabelle dei tipi e degli operatori della
[banca dati degli aerei di Mictronics](https://github.com/Mictronics/aircraft-database),
resa disponibile con la
[ODC Attribution License](https://opendatacommons.org/licenses/by/1-0/). Il
formato è in [tools/aircraft/FORMAT.it.md](../tools/aircraft/FORMAT.it.md).

## Il rilievo

Con `relief.prrel` sulla scheda la terra della mappa non è più di un colore
solo: monti e valli si vedono come illuminati da nord-ovest, sulla mappa
interna come su quella dettagliata. *Mappa* nel menu ha allora una cosa in più
da scegliere, *Rilievo*: *Ombre* (come parte il dispositivo), *Tinte*
(ombreggiato, e con le zone alte più chiare) o *No*; l'app ha la stessa scelta
tra quelle della mappa. Senza il file la scelta non c'è, e la terra è
disegnata uniforme.

Il file contiene il mondo intero quattro volte, per le viste da 600 a 75 km
di larghezza; le sue celle più fini sono di 30 secondi d'arco, poco meno di
un chilometro. Nelle viste più vicine di 75 km le stesse celle vengono
ingrandite: la forma di una valle c'è ancora, la singola collina no.

Il file (105 MB) arriva come la mappa: *Scarica dati* sul dispositivo, circa
sette minuti con il Wi-Fi; *Scarica sulla scheda* nell'app; oppure a mano
dalle [release](https://github.com/njooobe/pocket-radar/releases) del
progetto. Il dispositivo ne legge pochi kilobyte per ogni vista. Per
costruirlo e pubblicarlo:

```sh
uv run tools/relief/build_relief.py             # produce out/relief.prrel (la prima volta scarica 1,6 GB)
tools/dev/data_list.py --tag relief-2026-12-07 --file relief.prrel   # la sua riga dell'elenco, dopo la release
```

Le quote sono quelle di
[ETOPO 2022](https://www.ncei.noaa.gov/products/etopo-global-relief-model), il
modello globale del rilievo dei National Centers for Environmental Information
della NOAA (pubblico dominio; doi:10.25921/fd45-gt74). Il formato è in
[tools/relief/FORMAT.it.md](../tools/relief/FORMAT.it.md).

## Mandare un file alla scheda dal computer

Oltre che dall'app, un file si può mandare dal computer, che lo passa al
dispositivo attraverso il Wi-Fi di casa (devono essere sulla stessa rete; la USB
serve solo a dare l'ordine):

```sh
tools/dev/radarctl.py sd put out/basemap-card.prmap basemap.prmap
tools/dev/radarctl.py sd put firmware/build/pocket_radar.bin firmware.bin
```

Il file arriva con un altro nome e prende quello vero solo quando è completo e
la somma di controllo coincide: se la rete cade a metà resta tutto com'era.
La mappa da 30 MB passa in circa un minuto e mezzo, e il dispositivo la adotta
subito; all'accensione la apre in mezzo secondo. In alternativa si copia il
file nella cartella `pocket-radar/` dal computer, con un lettore di schede.

## Aggiornare il firmware dalla scheda

Con `pocket-radar/firmware.bin` sulla scheda (è il file `build/pocket_radar.bin`
che esce dalla compilazione, con quel nome), nel menu compare **Aggiorna** con
la versione trovata, e l'app propone **Installa**. Scegliendola il dispositivo
copia il firmware nella metà di memoria che non sta usando, lo controlla e
riparte da lì. Se il firmware nuovo non arriva ad accendere l'interfaccia, al
riavvio successivo torna da solo quello di prima, e quel file non viene più
proposto. Durante l'installazione (una ventina di secondi) non va spento.

Dal computer: `tools/dev/radarctl.py update` dice quale copia del firmware è in
uso, se l'ultima installata non è partita e se sulla scheda ce n'è una da
installare; `update install` la installa.

Il ritorno al firmware di prima si può provare: compilando con l'opzione
`PR_TEST_BAD_FIRMWARE` (`idf.py menuconfig`, menu *Pocket Radar: application*) esce un
firmware che si ferma apposta prima di dichiararsi funzionante. Mandato alla
scheda e installato, deve sparire al primo riavvio e lasciare nel registro la
riga `test firmware: stopping before the confirmation`. L'opzione va poi
tolta.

## Comandi

Dal computer, con la scheda collegata via USB:

```sh
tools/dev/radarctl.py sd          # stato della scheda, mappa in uso, tabelle degli aerei
tools/dev/radarctl.py sd ls       # i file nella cartella
tools/dev/radarctl.py sd log      # le ultime righe del registro
tools/dev/radarctl.py sd rm nome  # cancella un file della cartella
tools/dev/radarctl.py sd fetch url nome [crc32]  # il dispositivo scarica un file nella cartella, con il suo Wi-Fi
tools/dev/radarctl.py sd test [KB] # scrive 4 MB (o quanti dici) sulla scheda, li rilegge, li confronta
tools/dev/radarctl.py sd eject    # prima di sfilare la scheda da acceso
tools/dev/radarctl.py sd format yes  # cancella tutta la scheda e la rifà FAT32
```

E senza app, con il telefono finto sul computer (via Bluetooth, vedi
[tools/fakephone](../tools/fakephone/fakephone.py)):

```sh
uv run tools/fakephone/fakephone.py --card                     # com'è la scheda
uv run tools/fakephone/fakephone.py --send-file out/basemap-card.prmap basemap.prmap
uv run tools/fakephone/fakephone.py --card-do format           # anche eject, mount, install, cancel, delete NOME
```

Se la scheda viene tolta mentre il dispositivo è acceso, la mappa torna quella
interna; per riprenderla dopo averla rimessa: *Monta* dal menu o dall'app,
oppure `sd mount`.

Se gli scaricamenti su una scheda falliscono, o la scheda smette di rispondere
finché non la si sfila e la si rimette, `sd test` lo mostra senza la rete. Le
due cause incontrate finora stanno nei collegamenti: la scheda sui fili di
clock e dati del display, e il ponticello J1 del modulo del display lasciato
aperto ([hardware/wiring.it.md](../hardware/wiring.it.md#scheda-sd)).
