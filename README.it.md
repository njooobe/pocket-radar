# Pocket Radar

[English](README.md) · **Italiano**

Un visore da tasca che mostra su una mappa gli aerei in volo, in tempo reale.
ESP32-S3, display TFT 128×160, tre tasti. Funziona da solo con il Wi-Fi oppure
appoggiandosi a un telefono Android via Bluetooth.

![Le schermate del dispositivo](docs/img/screens.it.png)

L'immagine qui sopra è prodotta dal simulatore su PC, che esegue lo stesso
codice del dispositivo.

## Cosa fa

- Mappa del mondo già a bordo (coste, confini, fiumi, laghi, aree urbane,
  città e aeroporti), otto livelli di zoom da 600 a 5 km di larghezza.
- 61 000 piste, dai 150 km di larghezza in
  giù, con una linea a puntini di cinque miglia nautiche da ogni testata di
  quelle lunghe: è dove gli aerei si allineano per atterrare (*Piste*, sotto
  *Mappa* nel menu).
  Nelle due viste più vicine una pista è larga quanto è davvero, e con la
  mappa per la scheda SD gli aeroporti mostrano piazzali, vie di rullaggio e
  terminal.
- Monti e valli ombreggiati sulla mappa, come illuminati da nord-ovest, quando
  la scheda SD ha il rilievo del mondo: 105 MB che il dispositivo scarica da
  solo (*Rilievo*, sotto *Mappa* nel menu; [docs/sd-card.it.md](docs/sd-card.it.md)).
- Aerei aggiornati ogni pochi secondi e mossi in modo fluido tra un
  aggiornamento e l'altro; scheda di ogni volo con tratta, quota, velocità,
  rotta, salita o discesa, distanza, modello e marche.
- Una pagina sulla tratta, dopo quella del volo: a che punto è l'aereo, quanto
  gli manca, e una stima del tempo che resta e dell'atterraggio. C'è quando si
  conoscono i due aeroporti della tratta.
- Una pagina sull'aereo, l'ultima: il nome del tipo, la
  compagnia, quanti motori e di che genere, la classe di peso. Servono i nomi
  di aerei e compagnie sulla scheda SD, un quarto di megabyte che il
  dispositivo scarica da solo ([docs/sd-card.it.md](docs/sd-card.it.md)).
- Dove un aereo è stato e dove sta andando: quello selezionato si porta
  dietro il percorso fatto da quando il dispositivo l'ha visto, e davanti ha
  una linea tratteggiata fin dove sarà nei prossimi minuti se continua così,
  con un segno a ogni minuto. Gli altri possono avere una scia corta, oppure
  punti dietro e una linea davanti come su uno schermo radar (*Tracce*, sotto
  *Mappa* nel menu).
- Due modi di ricevere i dati, scelti da solo: **Wi-Fi** quando c'è una rete
  conosciuta, altrimenti il **telefono** via Bluetooth.
- App Android per scegliere i luoghi da osservare, dargli le reti Wi-Fi e
  regolare lo schermo. Con «Segui il telefono» la mappa si sposta con te.
- Con una **scheda SD** una mappa molto più dettagliata (strade, ferrovie,
  227 000 centri abitati), il registro degli avvisi e gli aggiornamenti del
  firmware senza cavo. La scheda si gestisce dal menu e dall'app. La mappa è tra le
  [release](https://github.com/njooobe/pocket-radar/releases): con il Wi-Fi il
  dispositivo la scarica da solo, altrimenti la scarica l'app e la manda via
  Bluetooth, anche su una scheda nuova o formattata:
  [docs/sd-card.it.md](docs/sd-card.it.md).
- Avvisa quando un aereo passa entro 5 km e quando uno dichiara un'emergenza
  (lo disegna in rosso); con un piccolo altoparlante lo fa anche sentire.
- Parla inglese o italiano, scelto dal menu o dall'app; i nomi sulla mappa
  seguono (MUNICH, MONACO DI BAVIERA).
- Pensato per la batteria: tra un disegno e l'altro il processore dorme, le
  radio si svegliano solo quando serve e la luce del display si abbassa
  quando nessuno tocca i tasti. Il Bluetooth parte sempre acceso, così l'app
  trova subito il dispositivo; messo su *se serve* resta spento finché il
  telefono non serve (per collegare l'app a casa si apre il menu del
  dispositivo) e la batteria dura circa un terzo in più. Conti e scelta della
  batteria in
  [docs/power.it.md](docs/power.it.md).

## Stato

| Parte | Stato |
|---|---|
| Firmware (Wi-Fi, mappa, aerei, tratte, menu, avvisi) | provato sulla scheda vera |
| Display, tre tasti, scheda SD | collegati e provati ([hardware/wiring.it.md](hardware/wiring.it.md)) |
| Bluetooth (abbinamento con codice, dati dal telefono, impostazioni) | provato con un telefono Android e con il «telefono finto» sul PC |
| App Android | compila, test automatici verdi (comprese le schermate, disegnate sul PC), usata con un telefono vero; le sezioni nuove (suono, batteria, scheda SD) **da provare** sul telefono |
| Risparmio di energia | attivo; le quote di tempo sono misurate, i milliampere sono una stima da confermare con uno strumento |
| Bluetooth acceso solo quando serve | provato sul dispositivo e con il telefono vero: il Bluetooth si spegne da solo due minuti e mezzo dopo l'ultimo messaggio del telefono, l'app mostra l'avviso «fa da solo» e aprendo l'app il collegamento c'è in un secondo e mezzo. *Collega adesso* è **da provare** sul telefono |
| Luce del display che si abbassa da sola | provata sulla scheda, con il transistor sul GPIO 7 ([hardware/wiring.it.md](hardware/wiring.it.md)) |
| Aggiornamento del firmware dalla scheda SD | provato sulla scheda, compreso il ritorno da solo al firmware di prima quando quello nuovo non parte |
| Scheda SD dal telefono e dal menu | sul dispositivo provato con il «telefono finto»: formattata dal telefono e rimessa la mappa da 22 MB via Bluetooth (47 KB/s), pezzi persi e ripresa dopo un collegamento caduto, firmware mandato e installato; menu provato sul display, anche scaricando la mappa dettagliata via Wi-Fi (21 MB in 80 s) e togliendo il Wi-Fi a metà, che lascia la mappa che c'era. Con l'elenco dei file: il dispositivo l'ha letto, ha visto che la mappa mancava, l'ha scaricata (22 MB in 85 s) e l'ha detto al «finto telefono», anche quando a chiederla è stato quello; i nomi di aerei e compagnie sono arrivati allo stesso modo (proposti come 260 KB, scaricati in pochi secondi) e la pagina dell'aereo ha mostrato gli aerei in volo in quel momento. La sezione dell'app, e la mappa scaricata dal telefono, sono **da provare** su un telefono |
| Inglese e italiano | dispositivo, app e nomi sulla mappa. Sulla scheda: il menu cambia lingua e la scelta resta dopo un riavvio; i nomi sulla mappa sono controllati nel simulatore e dai test. L'app in italiano è **da provare** sul telefono |
| Altoparlante | firmware pronto, **da provare** quando c'è l'amplificatore |
| Batteria | [docs/power.it.md](docs/power.it.md) dice quale batteria, e [hardware/wiring.it.md](hardware/wiring.it.md) ha il suo circuito, ora costruito: a batteria ● accende il dispositivo, che resta acceso. Lo spegnimento, la USB collegata insieme e la misura della batteria sono **da provare** |
| Contenitore | c'è una disposizione disegnata in scala, come proposta da concordare: [hardware/case.it.md](hardware/case.it.md). Diversi pezzi sono **da misurare**; niente è modellato o stampato |

## Come si usa il dispositivo

| Dove | ◀ / ▶ | ● breve | ● tenuto |
|---|---|---|---|
| Mappa | zoom | seleziona l'aereo più vicino al centro | menu |
| Mappa con un aereo selezionato | aereo precedente / successivo | scheda del volo | toglie la selezione |
| Scheda del volo e le sue pagine | sfogliano le pagine di quell'aereo: il volo, la tratta (quando si conoscono i due aeroporti), l'aereo (quando sulla scheda SD ci sono i nomi degli aerei) | torna alla mappa, con l'aereo ancora selezionato | torna alla mappa senza selezione |
| Menu | voce precedente / successiva | cambia la voce | esce |
| Scheda SD (dal menu) | azione precedente / successiva | la fa (*Formatta* chiede un secondo OK) | torna al menu |
| Spostare la mappa (◀ e ▶ insieme) | girano la freccia | sposta la mappa dove punta la freccia | torna alla mappa |
| Cosa mostra la mappa (*Mappa* nel menu) | cosa precedente / successiva | la cambia | torna alla mappa |

Tenendo ● per tre secondi il dispositivo si spegne; si riaccende premendo ●.
Dal menu si cambiano il luogo, la luminosità, dopo quanto la luce si abbassa (*Attenua*), il display va
a riposo (*Riposo*) e il dispositivo si spegne da solo (*Spegni dopo*), le
unità di misura, ogni quanto chiedere gli aerei, il volume, quando tenere acceso il Bluetooth (*Telefono*: sempre, o
solo se serve) e la lingua; *Info* mostra il collegamento, se il telefono è
collegato, la mappa in uso e la scheda SD; *Scheda SD* mostra lo spazio e
permette di smontarla, montarla (anche una inserita a dispositivo acceso),
formattarla e, con il Wi-Fi, scaricarci la mappa dettagliata. Se sulla scheda
c'è un firmware nuovo compare anche *Aggiorna*.

*Mappa* nel menu sceglie cosa mostra la mappa, con la mappa stessa sotto gli
occhi: una striscia in basso ha una cosa alla volta, ◀ ▶ passano dall'una
all'altra, ● la cambia e la mappa sopra mostra subito il cambiamento; ● tenuto
torna alla mappa. Le cose sono il filtro (tutti, in volo, sopra FL200, sotto
FL100), di chi la mappa disegna il percorso (*Tracce*: dell'aereo selezionato,
una scia per tutti, o stile radar), le piste (*Piste*: no, sì, o con le linee
a puntini dell'avvicinamento) e, quando la scheda SD ha il rilievo, la forma
della terra (*Rilievo*: no, ombre, o tinte, che schiarisce anche le zone
alte).

◀ e ▶ premuti insieme sulla mappa, oppure *Sposta mappa* nel menu, spostano
la vista con i tasti: una freccia dal centro mostra dove la
porta ●, un quarto di schermo a pressione, e ◀ ▶ girano la freccia di un ottavo
di giro. Di nuovo i due tasti insieme, o ● tenuto, e si torna alla mappa e al
suo zoom. Una croce segna il centro di una mappa spostata: resta lì, con gli
aerei intorno, finché non si sceglie di nuovo un luogo (dall'app, o dal menu:
è la sua prima voce, quindi ● tenuto e poi ● riporta la mappa indietro). *Salva luogo* la tiene
poi tra i luoghi (al massimo sei), con il nome della città o del paese più
vicino tra quelli della mappa, o con le coordinate se non ce n'è, e con un
numero se un altro luogo ha già quel nome («ROME 2»); l'app può rinominarlo.

![La mappa spostata: una croce al centro con una freccia verso est, Roma in basso a sinistra, e in fondo cosa fanno i tasti](docs/img/lcd-move.it.png)

Il puntino in alto a sinistra dice da dove arrivano i dati: verde Wi-Fi,
azzurro telefono, arancione nessun collegamento.

## Mettere tutto in funzione

Serve una volta sola. I comandi partono dalla cartella della repo.

**1. La mappa** (scarica i dati pubblici e crea `out/basemap.prmap`, 7 MB):

```sh
uv run tools/basemap/build_basemap.py
```

**2. Il firmware** ([ESP-IDF](https://docs.espressif.com/projects/esp-idf/) 5.5):

```sh
cd firmware
idf.py build
idf.py -p /dev/ttyACM0 flash
idf.py -p /dev/ttyACM0 basemap-flash     # la mappa: solo la prima volta o quando cambia
```

**3. I collegamenti** di display e tasti: [hardware/wiring.it.md](hardware/wiring.it.md),
che spiega anche come correggere colori e margini del pannello.

**4. L'app Android** (Android 12 o successivo):

```sh
cd android
./gradlew assembleRelease
adb install app/build/outputs/apk/release/app-release.apk
```

Serve un JDK 17 o successivo (quello di Android Studio va bene:
`export JAVA_HOME=/opt/android-studio/jbr`). L'APK è firmato con la chiave di
sviluppo del computer che lo compila.

Apri l'app, tocca *Cerca il dispositivo* e scrivi il codice di sei cifre che
compare sul display. Poi aggiungi una rete Wi-Fi e i luoghi che ti interessano.

In alternativa la rete si può dare via USB, senza telefono:

```sh
tools/dev/radarctl.py wifi add "nome della rete" "password"
```

## Com'è organizzata la repo

| Cartella | Contenuto |
|---|---|
| `firmware/` | Firmware ESP-IDF. `components/core` è la parte portabile (grafica, mappa, aerei, schermate, protocollo): non dipende dall'hardware e gira identica sul PC. |
| `android/` | App Android (Kotlin, Jetpack Compose): impostazioni e ponte dati via Bluetooth. |
| `protocol/` | Il protocollo Bluetooth, unico per firmware e app, con i vettori di prova condivisi. |
| `tools/` | `basemap` costruisce la mappa, `fontgen` il font, `sim` è il simulatore, `dev/radarctl.py` parla con la scheda via USB, `fakephone` fa la parte del telefono dal PC. |
| `hardware/` | [Collegamenti](hardware/wiring.it.md), con lo schema, e la disposizione del [contenitore](hardware/case.it.md). |
| `docs/` | [Architettura](docs/architecture.it.md), [scheda SD](docs/sd-card.it.md), [consumi e batteria](docs/power.it.md), la pagina di progetto (`docs/index.it.html`). |

Ogni documento è in inglese, con accanto il gemello in italiano (`.it.md`).

## Sviluppare

Prima di ogni commit `tools/dev/check.sh` fa tutte le prove della CI in
locale: documenti (ognuno ha il gemello italiano, e ogni collegamento porta a
un file), parte portabile, vettori del protocollo, telefono finto, firmware e
app (test, controlli, APK).

Senza hardware:

```sh
cmake -S tools/sim -B build -G Ninja && cmake --build build
ctest --test-dir build                          # test della parte portabile e del protocollo
./build/pr_sim --map out/basemap.prmap --traffic tools/sim/samples/rome.json --sheet out/screens.png
./build/pr_sim --map out/basemap.prmap --traffic tools/sim/samples/rome.json --scene detail --lang it --out scheda.png
cd android && ./gradlew testDebugUnitTest       # test dell'app; disegna anche le sue schermate in app/build/screens
tools/dev/doc_images.py                         # tutte le immagini di docs/img, in inglese e in italiano
```

Con la scheda collegata via USB:

```sh
tools/dev/radarctl.py status                    # stato del dispositivo
tools/dev/radarctl.py shot schermo.png          # fotografia dello schermo
tools/dev/radarctl.py key r r o                 # preme i tasti: l, r, o (●), h (● tenuto)
tools/dev/radarctl.py warnings                  # gli ultimi avvisi del firmware, con l'ora
tools/dev/radarctl.py lcd probe                 # il display risponde? (vedi hardware/wiring.it.md)
tools/dev/radarctl.py power                     # quanto dorme il processore, quanto stanno sveglie le radio
tools/dev/radarctl.py sd put file nome          # manda un file alla scheda SD via Wi-Fi
tools/dev/radarctl.py update                    # quale firmware gira, e se sulla scheda ce n'è uno da installare
tools/dev/radarctl.py try away on               # come fuori casa: cerca le reti Wi-Fi e non le trova (off per tornare)
tools/dev/radarctl.py help                      # tutti i comandi
tools/fakephone/fakephone.py --serial /dev/ttyACM0   # il PC fa da telefono via Bluetooth
```

Se il dispositivo non riceve gli aerei via Wi-Fi: la riga `wifi` di `status`
dice segnale, canale e sonno della radio, la riga `services` quale servizio
risponde; un `ping` dal PC all'indirizzo del dispositivo mostra se la rete perde
pacchetti. `try wifisleep none` (la radio non dorme mai) e `try wifiwide off`
(niente canale doppio) dicono se c'entrano il risparmio o la larghezza del
canale. Attenzione: il dispositivo usa solo la banda a 2,4 GHz, un computer
collegato alla stessa rete spesso usa quella a 5 GHz e non si accorge dei
disturbi.

Chi cambia il protocollo aggiorna `protocol/ble-protocol.md` (e il gemello
italiano) e rigenera i vettori con
`./build/pr_vectors > protocol/test-vectors.json`: i test di firmware, app e
telefono finto li confrontano tutti con quel file.

Ogni modifica passa dalla CI (`.github/workflows/ci.yml`): documenti, parte
portabile, firmware e app.

## Licenza

Pocket Radar (firmware, app e strumenti) è software libero: si può
ridistribuire e/o modificare secondo i termini della GNU General Public
License pubblicata dalla Free Software Foundation, versione 2 della licenza o
(a scelta) qualsiasi versione successiva. Non ha alcuna garanzia. Il testo
completo è in [LICENSE](LICENSE).

«Qualsiasi versione successiva» è ciò che permette di distribuire firmware e
app insieme alle librerie su cui sono costruiti, che hanno la licenza Apache
2.0 (ESP-IDF, NimBLE, AndroidX): la Free Software Foundation la considera
incompatibile con la sola versione 2. Il font e i dati della mappa mantengono
le loro licenze, qui sotto.

## Dati e licenze di terzi

- Mappa: [Natural Earth](https://www.naturalearthdata.com/) e [OurAirports](https://ourairports.com/), pubblico dominio.
  Piste, vie di rullaggio, piazzali e terminal: © [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors,
  [Open Database License](https://opendatacommons.org/licenses/odbl/1-0/). I file di mappa che ne derivano (`basemap.prmap`, quella interna
  e quella per la scheda SD) sono offerti con quella licenza; il dispositivo lo dice nella schermata *Info*.
  La mappa dettagliata della scheda SD contiene anche i nomi dei centri abitati di
  [GeoNames](https://www.geonames.org/), con licenza [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
- Rilievo (`relief.prrel` della scheda SD): ricavato da
  [ETOPO 2022](https://www.ncei.noaa.gov/products/etopo-global-relief-model), il modello globale del rilievo dei
  National Centers for Environmental Information della NOAA, pubblico dominio (doi:10.25921/fd45-gt74).
- Nomi dei tipi di aereo e delle compagnie (`aircraft.prair` della scheda SD): la
  [banca dati degli aerei di Mictronics](https://github.com/Mictronics/aircraft-database),
  resa disponibile con la [Open Database Commons Attribution License 1.0](https://opendatacommons.org/licenses/by/1-0/).
- Font: Silkscreen, SIL Open Font License 1.1 (`tools/fontgen/OFL.txt`); le
  bitmap ricavate da esso (`firmware/components/core/src/font_data.cpp`) mantengono quella licenza.
- Posizioni degli aerei: [adsb.fi](https://adsb.fi) (solo per uso personale e non commerciale,
  al più una richiesta al secondo), con [adsb.lol](https://adsb.lol) (dati ODbL) come riserva:
  senza chiave adsb.lol concede 500 richieste al giorno, cioè un'ora con una richiesta ogni 8
  secondi. Chi risponde «troppe richieste» (429) viene lasciato stare per il tempo che chiede
  (`firmware/components/core/include/pr/providers.h`). Tratte da [adsbdb.com](https://www.adsbdb.com).
  Sono servizi gratuiti gestiti da volontari: il dispositivo chiede i dati solo a schermo acceso.
