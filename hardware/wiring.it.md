# Collegamenti

[English](wiring.md) · **Italiano**

Scheda: ESP32-S3 con 16 MB di flash e 8 MB di PSRAM (modulo N16R8).
Display: TFT SPI da 1,8" 128×160 «v1.1» (controller ST7735S), con lo slot SD sul retro.

I numeri sono i GPIO dell'ESP32-S3. Si possono cambiare tutti senza toccare il
codice: `idf.py menuconfig` → *Pocket Radar: board*.

## Display

| Pin del display | ESP32-S3 | Note |
|---|---|---|
| VCC | 3V3 | vedi sotto |
| GND | GND | |
| CS | GPIO 10 | |
| RESET | GPIO 8 | |
| A0 (o DC) | GPIO 9 | |
| SDA | GPIO 11 | |
| SCK | GPIO 12 | |
| LED | GPIO 7, attraverso un transistor | la retroilluminazione: vedi sotto |

**VCC va a 3V3.** Il modulo ha un proprio regolatore e
accetterebbe anche 5 V su VCC, ma su molte schede ESP32-S3 il pin 5V non porta
fuori la tensione della USB (serve un ponticello a saldare, spesso marcato
IN-OUT): il controller resta alimentato a metà attraverso i fili dei segnali,
risponde ai comandi e l'immagine esce **sbiadita, quasi bianca**. A 3V3 funziona
sempre. Se sulla scheda un solo pin 3V3 dà tensione (è capitato), unisci i fili
che ne hanno bisogno (VCC e il transistor della retroilluminazione) in una fila
della breadboard.

Fili corti (meno di 15 cm). La frequenza SPI è 10 MHz, adatta ai fili volanti
di una breadboard; si cambia nel menuconfig.

### La retroilluminazione

La retroilluminazione è fatta di due LED bianchi alimentati dal pin LED: circa
40 mA, più di quanto un pin possa dare. Se è collegata direttamente al GPIO 7,
il pin lavora al limite (con la forza solita dà circa 20 mA, e la sua tensione
cala) e la luce viene più debole. Per questo il pin LED lo alimenta da 3V3 un
transistor PNP, e il GPIO 7 comanda solo il transistor, con circa 2,5 mA; il
segnale PWM del firmware sul GPIO 7 regola la luminosità:

- **emettitore** (E) a 3V3;
- **collettore** (C) al pin LED del display;
- **base** (B) al GPIO 7 attraverso **1 kΩ**;
- **10 kΩ** tra base e 3V3: la luce resta spenta quando il pin non è comandato
  (all'accensione, durante un riavvio, mentre si scrive il firmware).

```text
  BC557: lato piatto verso di te, piedini in basso
        _________
       |  BC557  |
       |_________|
         |  |  |
         C  B  E
         |  |  |
         |  |  +-------------+------ 3V3
         |  |                |
         |  +-----[10 kΩ]----+
         |  |
         |  +-----[1 kΩ]------------ GPIO 7
         |
         +-------------------------- pin LED del display
```

La 10 kΩ si può saldare direttamente tra i piedini B ed E, che sono vicini; una
guaina termorestringente sui piedini, e ne escono tre fili. Per riconoscere i
piedini con il multimetro in prova diodi: puntale nero su quello centrale,
rosso su ciascuno degli altri due: circa 0,6–0,7 V tutte e due le volte.

Qui 3V3 è la tensione a 3,3 V che alimenta anche la scheda e il VCC del
display: mai la batteria e mai i 5 V. Con più di 3,3 V sull'emettitore il
GPIO 7 non riesce più a spegnere la luce, e i LED assorbirebbero più dei loro
80 mA massimi.

Il transistor capovolge il segnale (pin basso, luce accesa). Il firmware lo sa
da *Backlight on when the pin is low* (menuconfig, *Pocket Radar: board*),
attivo di serie: compilato senza, la luminosità va al contrario e la luce si
accende quando dovrebbe riposare.

Il BC557 tiene per sé circa 0,1 V a luce piena; un BC327 è uguale. Un MOSFET a
canale P che con 3,3 V sul gate conduce in pieno (per esempio l'AO3401),
collegato allo stesso modo, ne tiene pochi millivolt: un po' più di luce al
massimo. Source al posto dell'emettitore, gate al posto della base, drain al
posto del collettore.

Per verificare che il transistor conduca in pieno: con *Schermo* al 100%, il
multimetro tra emettitore e collettore segna circa 0,1 V. Mezzo volt o più vuol
dire di no: controlla che sulla base ci sia la resistenza da 1 kΩ.

## Tasti

Tre pulsanti normalmente aperti, ciascuno tra il GPIO e GND. Le resistenze di
pull-up sono quelle interne: non serve altro.

| Tasto | ESP32-S3 |
|---|---|
| ◀ sinistra | GPIO 15 |
| ● centrale | GPIO 5 |
| ▶ destra | GPIO 6 |

Il tasto centrale sveglia anche il dispositivo dallo spegnimento.

Per controllare i fili: `tools/dev/radarctl.py buttons 20` dice in che stato è
ogni linea e conta i contatti che vede mentre premi. Il tasto sinistro stava
sul GPIO 4, accanto agli altri: sulla scheda in uso quel pin del connettore non
arriva al chip (come uno dei due pin 3V3), quindi è passato al 15.

## Scheda SD

Lo slot è sul retro del display e ha i suoi quattro pin, sul lato corto opposto
a quelli del display (vanno saldati). Due fili vanno sugli stessi GPIO del
display, due sono suoi:

| Pin del display | ESP32-S3 | Note |
|---|---|---|
| SD_SCK | GPIO 12 | insieme a SCK |
| SD_MOSI | GPIO 11 | insieme a SDA |
| SD_MISO | GPIO 13 | |
| SD_CS | GPIO 14 | |

La scheda deve essere formattata **FAT32** (quelle fino a 32 GB lo sono già;
exFAT non viene letto). Il dispositivo funziona uguale anche senza: sulla scheda
stanno le cose in più, tutte nella cartella `pocket-radar/` (vedi
[docs/sd-card.it.md](../docs/sd-card.it.md)).

Per controllare: `tools/dev/radarctl.py sd` dice se la scheda risponde, quanto è
grande e da dove viene la mappa in uso. Se risponde `none (… FF …)` nessuno
parla sul filo SD_MISO: controlla i quattro fili. `01` vuol dire che la scheda
c'è e ha risposto.

## Altoparlante (facoltativo)

L'ESP32-S3 non ha un'uscita audio analogica: serve un piccolo amplificatore
**digitale I2S**. Il più comune è il **MAX98357A** (una schedina da 3 W con
sette pin), con un altoparlante da **4 o 8 Ω, 1–3 W** (va bene uno da 28 o
40 mm). Non vanno bene gli amplificatori analogici come il PAM8403: vogliono un
segnale che questa scheda non produce.

| Pin del MAX98357A | ESP32-S3 | Note |
|---|---|---|
| VIN | 3V3 | funziona da 2,5 a 5,5 V: a 5 V suona più forte, a 3,3 V basta per gli avvisi |
| GND | GND | |
| BCLK | GPIO 16 | |
| LRC | GPIO 17 | |
| DIN | GPIO 18 | |
| SD | GPIO 21 | spegne l'amplificatore tra un suono e l'altro; senza questo filo resta sempre acceso (2 mA) |
| GAIN | libero | 9 dB; a GND 12 dB, a VIN 6 dB |

I due morsetti dell'altoparlante vanno all'uscita della schedina, mai a GND.
Il firmware è già pronto: suona all'accensione, quando un aereo passa entro
5 km e quando un aereo dichiara un'emergenza (codici 7500, 7600, 7700). Il
volume si regola dal menu (*Suono*) e dall'app; per provarlo:
`tools/dev/radarctl.py sound`.

## Batteria

| Funzione | ESP32-S3 | Note |
|---|---|---|
| Misura della batteria | GPIO 1 | partitore con due resistenze uguali (es. 100 kΩ + 100 kΩ) tra il positivo della batteria e GND, il punto di mezzo al GPIO 1; si attiva nel menuconfig |

Quale batteria, quanto dura e come collegarla: [docs/power.it.md](../docs/power.it.md).

Non usare i GPIO 35–37 (sono della PSRAM), 19–20 (USB), 0, 3, 45 e 46 (avvio).

## Prima accensione

```sh
cd firmware
idf.py -p /dev/ttyACM0 flash          # firmware
idf.py -p /dev/ttyACM0 basemap-flash  # mappa (una volta sola, dopo tools/basemap/build_basemap.py)
```

Poi, dal PC, con la scheda collegata via USB:

```sh
tools/dev/radarctl.py wifi add "nome rete" "password"   # oppure dall'app Android
tools/dev/radarctl.py lcd test                           # immagine di prova
```

### Se il display resta spento

Il display ha due circuiti indipendenti: il **controller**, che riceve
l'immagine, e la **retroilluminazione**, che la rende visibile ed è alimentata
solo dal pin LED. Il firmware sa interrogare il primo:

```sh
tools/dev/radarctl.py lcd probe
```

| Risposta | Significato | Cosa controllare |
|---|---|---|
| `answers (id 7C 89 F0, status 08 -> 98)` | il controller è alimentato, collegato e ubbidisce | se lo schermo è buio manca solo la luce: il transistor e i suoi fili (vedi sopra) |
| `answers but does not obey` | sente la linea dati ma non i comandi | CS, A0, RESET |
| `does NOT answer` | il controller non è raggiunto | VCC, GND, CS, SCK, SDA |
| `A0 line     does NOT work` | i parametri dei comandi non passano | il filo A0 |
| `over SPI    the setup does NOT get through` | a piena velocità i dati si rovinano | fili più corti, o frequenza SPI più bassa |

Se tutto risulta a posto ma l'immagine è sbagliata, `lcd peek` rilegge dalla
memoria del pannello alcuni pixel dell'immagine di prova e li mette accanto a
quelli inviati. Se coincidono (rosso `F8 00 00`, verde `00 FC 00`, blu
`00 00 F8`; la risposta arriva spostata di un bit) i dati sono giusti e il
difetto è elettrico: un'immagine **sbiadita, quasi bianca** è il segno di
un'alimentazione insufficiente sul pin VCC (sposta VCC da 5V a 3V3).

Per la retroilluminazione: illumina lo schermo di lato con una torcia; se si
intravede l'immagine, il pannello funziona e manca solo la tensione sul pin
LED. Guarda i piedini e i fili del transistor, e il pin LED stesso: è
all'estremità del connettore, quella che più facilmente resta fuori da una fila
della breadboard o fa cattivo contatto se il connettore del display non è
saldato. Una luce che va al contrario (buia al massimo, accesa quando il
display riposa) vuol dire un firmware compilato senza *Backlight on when the
pin is low*. Mai collegare il pin LED a 5V.

`lcd probe` ripete anche l'inizializzazione: usalo dopo aver spostato un filo,
senza riavviare. Lo stesso esito compare nella riga `panel` di `status`.

### Regolare il pannello

I display ST7735 «uguali» differiscono per piccoli dettagli. L'immagine di
prova mostra, dall'alto, quattro fasce **rossa, verde, blu e bianca**, poi una
sfumatura dal nero (a sinistra) al bianco; tutto intorno una cornice bianca
larga un pixel e, nell'angolo in alto a sinistra, una piccola freccia nera.

| Cosa vedi | Comando |
|---|---|
| La prima fascia è blu invece che rossa | `lcd bgr` (per tornare indietro: `lcd rgb`) |
| I colori sono in negativo | `lcd invert` |
| L'immagine è capovolta | `lcd flip` |
| La cornice manca su un lato, o c'è una riga di pixel casuali | `lcd offset 2 1` (prova anche `1 2`, `2 3`) |

Quando è tutto giusto: `lcd save` (resta memorizzato) e di nuovo `lcd test`
per tornare al radar. I comandi si danno con `tools/dev/radarctl.py`, per
esempio `tools/dev/radarctl.py lcd offset 2 1`.
