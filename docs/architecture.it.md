# Architettura

[English](architecture.md) · **Italiano**

## In una figura

```
             Internet                                Internet
                │                                        │
        ┌───────┴────────┐   Bluetooth LE     ┌──────────┴──────────┐
        │  Pocket Radar  │◄──────────────────►│  telefono Android   │
        │   (ESP32-S3)   │  impostazioni,     │  app + servizio in  │
        │                │  aerei, tratte,    │  sottofondo         │
        └───────┬────────┘  posizione         └─────────────────────┘
                │ Wi-Fi (quando c'è una rete conosciuta)
                ▼
     adsb.fi / adsb.lol (aerei), adsbdb.com (tratte)
```

Il dispositivo sa fare tutto da solo: scarica gli aerei, disegna la mappa che
ha in memoria, mostra le tratte. Il telefono serve a due cose: cambiare le
impostazioni comodamente e fare da ponte verso Internet dove non c'è Wi-Fi.

## Da dove arrivano i dati

La regola sta in `firmware/main/sources.cpp`:

1. Se il Wi-Fi è collegato e risponde, il dispositivo scarica da solo. Al
   telefono non costa nulla.
2. Se il Wi-Fi manca, o fallisce due volte di fila, il dispositivo chiede gli
   aerei al telefono (messaggio *Vista* con il segnale «mi servono gli
   aerei»). Appena il Wi-Fi torna a funzionare glielo fa sapere e il telefono
   smette.
3. A schermo spento nessuno scarica niente.

Il Bluetooth segue la stessa logica (`pr/phone_link.h`, con i suoi test): resta
spento finché il telefono non serve, perché un collegamento aperto raddoppia
il consumo del chip. Si riaccende quando il Wi-Fi non porta gli aerei, quando
la mappa segue il telefono e non sa ancora dov'è, mentre il menu è aperto e
per cinque minuti dopo l'accensione; dal menu si può tenerlo sempre acceso. I conti sono in
[power.it.md](power.it.md).

Tra un aggiornamento e l'altro gli aerei vengono spostati lungo la loro rotta
alla loro velocità, così il movimento è continuo anche con dati ogni 8 secondi.

## Firmware

```
firmware/
  components/
    core/      parte portabile: nessuna dipendenza da ESP-IDF
    board/     display, tasti, retroilluminazione, batteria, scheda SD, altoparlante, spegnimento
    storage/   impostazioni e reti Wi-Fi (NVS), mappa (partizione mappata in memoria)
    net/       Wi-Fi, HTTPS, servizi degli aerei, orologio
  bootloader_components/
    power_hold/  il pin che tiene accesa l'alimentazione, portato alto prima che parta il firmware
  main/        mette insieme i pezzi: interfaccia, sorgenti dati, Bluetooth, console USB
```

### La parte portabile (`components/core`)

È C++17 senza dipendenze: si compila uguale per l'ESP32 e per il PC. Contiene
tutto ciò che decide *cosa si vede*:

| File | Compito |
|---|---|
| `canvas`, `font`, `sprites`, `theme` | disegno su un'immagine RGB565 in memoria, testo, sagome degli aerei, colori |
| `geo` | proiezione, distanze, spostamento lungo una rotta |
| `basemap` | lettura e disegno della mappa ([formato](../tools/basemap/FORMAT.it.md)) |
| `relief`, `inflate` | la forma della terra con cui la mappa si ombreggia: per una vista, le poche tessere del rilievo che copre, espanse e portate sui pixel ([formato](../tools/relief/FORMAT.it.md)). L'espansione è fatta qui e non dal chip, così il PC legge lo stesso file con lo stesso codice |
| `traffic` | tabella degli aerei, del percorso che ognuno ha fatto da quando è stato visto, e delle tratte già chieste |
| `adsb_json` | lettura della risposta dei servizi scorrendo il testo, senza costruirne una copia in memoria |
| `gzip` | la risposta arriva compressa, un quarto del testo: qui si trovano i byte compressi e la somma di controllo, e la ROM del chip li espande |
| `protocol`, `settings` | messaggi Bluetooth e impostazioni ([protocollo](../protocol/ble-protocol.it.md)) |
| `phone_link` | quando il Bluetooth deve restare acceso e quando può riposare |
| `map_file` | la mappa letta da un file (la scheda SD) attraverso una piccola memoria |
| `file_receiver` | un file che arriva dal telefono per la scheda: pezzi in ordine, riprese, scrittura a blocchi e somma di controllo, senza sapere né di Bluetooth né di schede (le prove usano una scheda finta in memoria) |
| `keys` | dalle linee dei tre tasti a cosa è stato premuto: tocchi, pressioni lunghe, ripetizioni, i due tasti laterali insieme (le prove li premono) |
| `ui`, `ui_screens`, `strings`, `format` | schermate, cosa fanno i tasti, testi in ogni lingua, unità di misura |

L'interfaccia parla con il resto attraverso `pr::Host` (in `ui.h`): poche
funzioni come «la vista è cambiata», «mi serve la tratta di questo volo»,
«imposta la luminosità». Il firmware e il simulatore ne danno ciascuno la
propria versione. Per questo ogni schermata si può provare e fotografare sul PC
(`tools/sim`), e i test (`tests/test_main.cpp`) girano in un centesimo di
secondo.

### Sulla scheda

| Attività | Dove | Cosa fa |
|---|---|---|
| interfaccia | `main.cpp` | legge i tasti, aggiorna e disegna un'immagine quando serve (da 5 volte al secondo a una, secondo quanto si muovono gli aerei), manda al display solo le righe cambiate |
| sorgenti | `sources.cpp` | scarica gli aerei e le tratte via Wi-Fi, decide quando chiedere al telefono |
| Bluetooth | `ble.cpp` | abbinamento, ricezione dei messaggi; un'attività separata spedisce le risposte |
| console | `console.cpp` | comandi di servizio sulla porta USB (`tools/dev/radarctl.py`) |
| scheda SD | `card.cpp`, `card_files.cpp`, `journal.cpp`, `update.cpp` | mappa dettagliata, registro degli avvisi, file ricevuti via Wi-Fi o dal telefono (un'attività li scrive sulla scheda), i file dell'elenco del progetto (`data/files.txt`, letto da `pr/data_list.h`: la mappa dettagliata, le tabelle degli aerei, che `pr/aircraft_info.h` legge dalla memoria, e il rilievo, letto poche tessere alla volta come la mappa) scaricati dalle sue release in un'attività sua, firmware nuovo da installare. Montare, smontare e formattare tocca all'attività dell'interfaccia: la scheda può stare sui fili del display, e allora i due non devono parlare insieme; appena montata una scheda, toglie quello che i trasferimenti interrotti hanno lasciato a metà |
| energia | `power.cpp` | lascia dormire il chip quando nessun computer ascolta sulla USB, misura quanto dorme |
| suono | `sound.cpp` | i pochi suoni del dispositivo, calcolati mentre suonano |

Lo stato condiviso (`app.h`: impostazioni, aerei, tratte, interfaccia) è
protetto da un solo mutex. Chi scarica dalla rete lo prende soltanto per
copiare dentro il risultato, mai durante l'attesa.

### Memoria

La flash da 16 MB è divisa così (`partitions.csv`):

| Partizione | Dimensione | Contenuto |
|---|---|---|
| `nvs` | 24 KB | impostazioni, reti Wi-Fi, abbinamenti Bluetooth |
| `ota_0`, `ota_1` | 3 MB ciascuna | il firmware (1,5 MB oggi); un firmware nuovo dalla scheda SD va in quella che non è in uso, e il bootloader torna al vecchio se il nuovo non parte |
| `basemap` | 8 MB | la mappa (7 MB oggi), letta direttamente dalla flash |
| `storage` | 1,9 MB | libera |

Gli 8 MB di PSRAM ospitano i buffer grandi (la risposta dei servizi, le
immagini); la memoria interna resta per Wi-Fi, Bluetooth e TLS.

## App Android

```
android/app/src/main/java/app/pocketradar/
  ble/       Protocol.kt (messaggi), RadarLink.kt (collegamento), DeviceScanner.kt (ricerca),
             FileSender.kt (un file per la scheda: finestra, riprese)
  data/      AdsbApi.kt (aerei e tratte), PosixTimeZone.kt (fuso orario per il dispositivo),
             CardFiles.kt (il firmware che l'app porta per la scheda),
             DataFiles.kt (l'elenco dei file del progetto, e lo scaricamento della mappa per un dispositivo senza Wi-Fi)
  gateway/   GatewayService.kt (servizio in sottofondo), Radar.kt (stato condiviso)
  ui/        schermate Compose
```

`GatewayService` è un servizio in primo piano: tiene il collegamento, risponde
alle richieste del dispositivo (aerei, tratte, posizione) e mostra una
notifica con il tasto *Ferma*. Le schermate non parlano mai direttamente con
il Bluetooth: leggono `Radar.state` e chiedono modifiche con
`Radar.configure { … }`, che il servizio spedisce.

L'app parla inglese, e italiano su un telefono in italiano (`res/values-it`).
Non usa librerie esterne oltre ad AndroidX e non raccoglie dati: le
richieste vanno dal telefono ai servizi pubblici degli aerei, con la sola
posizione del centro della mappa.

## Protocollo

Un servizio Bluetooth con due caratteristiche (una per verso). Ogni messaggio
è un byte di tipo seguito dai dati, spezzato in pacchetti se non entra in uno
solo. Le impostazioni viaggiano come elenco di «etichetta, lunghezza, valore»,
così se ne possono aggiungere senza rompere le versioni vecchie. Il
collegamento è cifrato e richiede il codice mostrato sul display. I dettagli
sono in [protocol/ble-protocol.it.md](../protocol/ble-protocol.it.md).

Perché le due parti non possano divergere, `protocol/test-vectors.json`
contiene messaggi d'esempio generati dal codice C++ del firmware; i test
dell'app e del telefono finto verificano di produrre gli stessi byte.

## Come si estende

| Voglio… | Tocco… |
|---|---|
| una nuova impostazione | `settings.h/.cpp` (nuova etichetta), `Protocol.kt`, la schermata dell'app; poi rigenero i vettori |
| una nuova schermata | `ui.h` (`Screen`), `ui.cpp` (tasti), `ui_screens.cpp` (disegno), i suoi testi in `strings.h/.cpp`; la provo con `pr_sim` |
| una nuova lingua | `Language` in `strings.h` e una tabella in `strings.cpp` (un test controlla che ogni testo ci stia), `res/values-xx` nell'app; la mappa porta due nomi, inglese e italiano (`build_basemap.py`) |
| un altro servizio per gli aerei | `net/adsb_client.cpp` sul dispositivo, `AdsbApi.kt` nell'app |
| mappe più ricche | `tools/basemap/build_basemap.py`: il formato lascia spazio a più dettagli ([formato](../tools/basemap/FORMAT.it.md)) |
| un'altra scheda o un altro display | solo `components/board`, e il pin in `bootloader_components/power_hold` |
| la batteria | `board/battery.cpp` e `board/power.cpp` ci sono già: i pin sono nel menuconfig, il circuito in [hardware/wiring.it.md](../hardware/wiring.it.md) |
