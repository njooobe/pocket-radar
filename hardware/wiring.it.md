# Collegamenti

[English](wiring.md) · **Italiano**

Scheda: ESP32-S3 con 16 MB di flash e 8 MB di PSRAM (modulo N16R8).
Display: TFT SPI da 1,8" 128×160 «v1.1» (controller ST7735S), con lo slot SD sul retro.

I numeri sono i GPIO dell'ESP32-S3. Si possono cambiare tutti senza toccare il
codice: `idf.py menuconfig` → *Pocket Radar: board*.

## Tutto il circuito

![La scheda ESP32-S3 con il display, il transistor della retroilluminazione, il lettore della scheda, i tasti e l'amplificatore](img/board.it.svg)

Tutto quello che è collegato alla scheda; le sezioni qui sotto lo percorrono un
pezzo alla volta. Il filo colorato è il 3V3. Il lettore è disegnato come
l'adattatore microSD descritto in [Scheda SD](#scheda-sd): lo slot sul display
usa gli stessi quattro segnali. I cinque fili a destra proseguono nel disegno
in [Alimentazione](#alimentazione-batteria-caricatore-e-interruttore).

![Le due file di pin della scheda, viste da sopra con l'antenna in alto, e che cosa va su ciascuno](img/pins.it.svg)

La scheda vista da sopra, antenna in alto: i quadrati pieni sono i pin usati,
quelli tratteggiati sono dell'amplificatore. L'ordine è quello della
ESP32-S3-DevKitC-1 di Espressif, che questa scheda segue; contano i nomi
stampati accanto ai pin. Non usare i GPIO 35–37 (sono della PSRAM), 19–20
(USB), 0, 3, 45 e 46 (avvio).

I disegni li fa `tools/dev/schematic.py`: il circuito si cambia lì, e le due
lingue lo seguono.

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

**VCC va a 3V3, e il ponticello J1 sul retro del modulo va chiuso con una
goccia di stagno.** Il modulo ha un proprio regolatore a 3,3 V, per chi lo
alimenta a 5 V, e J1 lo scavalca
([lo schema del modulo](https://www.lcdwiki.com/res/MSP1803/MSP1803-1.8-SPI.pdf)
li mostra entrambi, con il pannello e lo slot della scheda sull'uscita del
regolatore). Alimentato a 3,3 V con J1 aperto, il regolatore non riesce a
tenere la sua uscita: al pannello e alla scheda arriva un po' meno di 3,3 V, e
ancora meno mentre la scheda assorbe corrente per scrivere. Con J1 chiuso
ricevono il 3V3 della scheda così com'è. **Da quel momento su VCC non devono
mai arrivare 5 V**: andrebbero dritti al pannello e alla scheda.

I 5 V su VCC con J1 aperto non sono una scorciatoia: su molte schede ESP32-S3
il pin 5V non porta fuori la tensione della USB (serve un ponticello a saldare,
spesso marcato IN-OUT), il controller resta alimentato a metà attraverso i fili
dei segnali, risponde ai comandi e l'immagine esce **sbiadita, quasi bianca**.
Se sulla scheda un solo pin 3V3 dà tensione (è capitato), unisci i fili che ne
hanno bisogno (VCC e il transistor della retroilluminazione) in una fila della
breadboard.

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

Il tasto centrale sveglia anche il dispositivo dallo spegnimento. Con
l'interruttore della batteria (in
[Alimentazione](#alimentazione-batteria-caricatore-e-interruttore)) lo stesso
tasto dà corrente: uno dei suoi piedini va allora al punto chiamato K invece
che al GPIO 5, che lo legge attraverso un diodo.

Per controllare i fili: `tools/dev/radarctl.py buttons 20` dice in che stato è
ogni linea e conta i contatti che vede mentre premi. Il tasto sinistro stava
sul GPIO 4, accanto agli altri: sulla scheda in uso quel pin del connettore non
arriva al chip (come uno dei due pin 3V3), quindi è passato al 15.

## Scheda SD

Lo slot è sul retro del display e ha i suoi quattro pin, sul lato corto opposto
a quelli del display (vanno saldati). Ognuno va a un pin della scheda:

| Pin del display | ESP32-S3 | Note |
|---|---|---|
| SD_SCK | GPIO 40 | |
| SD_MOSI | GPIO 41 | |
| SD_MISO | GPIO 13 | |
| SD_CS | GPIO 14 | |

**I fili di clock e dati della scheda sono suoi, non quelli del display.**
SD_SCK e SD_MOSI potrebbero andare su SCK e SDA del display (GPIO 12 e 11): il
chip distingue i due dai fili CS, e con alcune schede funziona (una da 4 GB ha
ricevuto così uno scaricamento da 105 MB). Una microSD da 8 GB in un adattatore
no: ogni volta che il display veniva disegnato mentre la scheda scriveva, prima
o poi, dopo 0,1-23 MB, la scheda si perdeva e non rispondeva più finché non le
si toglieva l'alimentazione, sfilandola. Con il display tenuto in silenzio la
stessa scheda ha scritto 128 MB senza un errore; sui suoi fili, 100 MB con il
display che disegnava come sempre, e poi i file del progetto (135 MB) via
Wi-Fi. Per condividere i fili lo stesso, metti -1 in *SD SCK* e *SD MOSI*
(menuconfig, *Pocket Radar: board*).

La scheda è alimentata attraverso il modulo: J1, in [Display](#display), conta
anche per lei.

La scheda deve essere formattata **FAT32** (quelle fino a 32 GB lo sono già;
exFAT non viene letto). Il dispositivo funziona uguale anche senza: sulla scheda
stanno le cose in più, tutte nella cartella `pocket-radar/` (vedi
[docs/sd-card.it.md](../docs/sd-card.it.md)).

Per controllare: `tools/dev/radarctl.py sd` dice se la scheda risponde, quanto è
grande e da dove viene la mappa in uso. Se risponde `none (… FF …)` nessuno
parla sul filo SD_MISO: controlla i quattro fili. `01` vuol dire che la scheda
c'è e ha risposto. `tools/dev/radarctl.py sd test` poi scrive 4 MB sulla
scheda, li rilegge e li confronta, senza rete di mezzo: una scheda può
rispondere, mostrare i suoi file e fallire lo stesso lì, e allora sono le due
cose qui sopra da guardare (i suoi fili, J1).

### Un adattatore microSD al posto dello slot

Lo slot aggiunge circa 3 mm dietro il display. Per un contenitore sottile si
può dissaldare, e l'adattatore venduto insieme alle microSD diventa il lettore:
sei fili sottili saldati ai suoi contatti dorati e agli stessi GPIO, senza
cambiare nulla nel firmware.

| Contatto dell'adattatore | ESP32-S3 |
|---|---|
| 1 (CS) | GPIO 14 |
| 2 (MOSI) | GPIO 41 |
| 3 (GND; anche il 6 è massa) | GND |
| 4 (VDD) | 3V3 |
| 5 (SCK) | GPIO 40 |
| 7 (MISO) | GPIO 13 |

Il contatto 9 è quello accanto all'angolo tagliato, arretrato rispetto agli
altri; seguono quelli da 1 a 8 (li mostra l'ultimo disegno in
[Alimentazione](#alimentazione-batteria-caricatore-e-interruttore)). Stagna i
fili e tocca ogni contatto solo un attimo: la plastica intorno si ammorbidisce.
Previsto per il contenitore, non ancora provato.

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

## Alimentazione: batteria, caricatore e interruttore

**Costruito, e provato solo in parte.** Il circuito è sul dispositivo, e a
batteria il tasto ● lo accende e resta acceso. Lo spegnimento, quello che
succede con la USB collegata e la misura della batteria sono ancora da
provare: l'elenco è alla fine della sezione. Quale batteria, e quanto dura:
[docs/power.it.md](../docs/power.it.md).

![Alimentazione: batteria, caricatore, l'interruttore sul tasto centrale, il regolatore a 3,3 V e la misura della batteria](img/power.it.svg)

Una cella al litio con la sua protezione va a un caricatore TP4056. L'`OUT+`
del caricatore porta la tensione della batteria (da 3,0 a 4,2 V, in rosso nel
disegno) e il suo `OUT−` è la massa di tutto. Un regolatore AP2112K-3.3 fa i
3,3 V per il pin 3V3 della scheda, da cui il display, la sua luce, la scheda SD
e l'amplificatore sono alimentati come prima. Non c'è un interruttore a
slitta: il tasto ● accende il regolatore attraverso un transistor, e il
firmware lo tiene acceso.

La tensione della batteria va in tre posti soltanto: l'emettitore di Q1, R4 e
il VIN del regolatore. Non deve mai arrivare al pin 3V3, a un GPIO o
all'amplificatore.

### Come si accende e si spegne

1. **Spento.** R1 tiene chiuso Q1 e R3 tiene EN a 0 V: il regolatore è spento.
   Dalla batteria prendono ancora corrente R4 e R5 (2 µA) e il modulo del
   caricatore stesso.
2. **● premuto.** Il punto K va a GND, Q1 si apre e EN sale alla tensione della
   batteria: parte il regolatore, e con lui l'ESP32.
3. **Resta acceso.** Il firmware porta alto il GPIO 2, che attraverso D3 tiene
   su EN quando il tasto viene lasciato.
4. **● tenuto per tre secondi.** Il firmware lascia andare il GPIO 2; quando il
   tasto viene rilasciato EN scende e la corrente è tolta. Spento dal menu, o
   da *Spegni dopo*, la corrente va via subito: nessun tasto tiene su EN.

D2 permette al GPIO 5 di leggere lo stesso tasto senza che la tensione della
batteria arrivi al pin. D1 tiene i 3,3 V della scheda fuori da Q1 quando la
batteria non c'è.

### I componenti

| Componente | Valore | Tra |
|---|---|---|
| Q1 | BC327, o un piccolo PNP qualsiasi | emettitore sulla tensione della batteria, collettore su EN, base su R1 e R2 |
| R1 | 100 kΩ | emettitore e base di Q1 |
| R2 | 100 kΩ | base di Q1 e D1 |
| R3 | 100 kΩ | EN e GND |
| D1 | 1N4148 | R2 e K, fascia verso K |
| D2 | 1N4148 | GPIO 5 e K, fascia verso K |
| D3 | 1N4148 | GPIO 2 e EN, fascia verso EN |
| R4, R5 | 1 MΩ ciascuna | tensione della batteria, GPIO 1, GND |
| C1 | 100 nF | GPIO 1 e GND |
| C2 | 1 µF o più | VIN del regolatore e GND |
| C3 | 1 µF | VOUT del regolatore e GND |

I diodi sono piccoli diodi di segnale: uno Schottky al posto di D2 lascia
passare, all'indietro, abbastanza corrente da accendere Q1 da solo. R4 e R5
sono grandi perché restano sulla batteria a dispositivo spento: 2 µA. R1 va
direttamente tra i due piedini di Q1, come la 10 kΩ sul transistor della
retroilluminazione.

![I piedini: i due transistor, i diodi, il regolatore, un condensatore elettrolitico e l'adattatore della scheda](img/legs.it.svg)

### Il caricatore

Un modulo TP4056 **con protezione** ha sei piazzole: la batteria su `B+` e
`B−`, il resto del circuito su `OUT+` e `OUT−`. Quello senza
protezione non ha le piazzole `OUT`: non è quello per questo circuito.

- **Corrente di carica.** Questi moduli di solito arrivano regolati per 1 A,
  con una resistenza marcata 122 (1,2 kΩ) accanto al chip. La corrente è circa
  1200 diviso la resistenza in kΩ: con 2,4 kΩ al suo posto sono circa 500 mA,
  adatti a una cella da 1000–1200 mAh e a un modulo che dentro un contenitore
  deve restare tiepido.
- **Primo collegamento.** Con la batteria appena saldata `OUT+` può segnare
  0 V: collegare una volta il caricatore alla USB sveglia la protezione.
- **Fili della batteria.** Tagliali e spellali uno alla volta, e controlla con
  il multimetro qual è il positivo prima di saldare.

### Il regolatore

Dalla scheda tecnica dell'AP2112: parte con EN sopra 1,5 V e si ferma sotto
0,4 V, accetta fino a 6 V in ingresso, dà 600 mA ed è stabile con condensatori
da 1 µF ceramici, al tantalio o elettrolitici (con un elettrolitico, la
striscia va a GND). C2 e C3 stanno entro un centimetro dal chip.

Il chip è un SOT25, lungo 3 mm con i piedini a 0,95 mm l'uno dall'altro: va su
una basetta adattatrice SOT-23, oppure capovolto con un filo sottile su ogni
piedino e una goccia di colla sopra. Capovolto, VIN e VOUT sono ancora dalla
stessa parte, uno di fronte all'altro, e GND è ancora il piedino centrale dei
tre.

Va bene un altro regolatore se ha bassa caduta, dà almeno 600 mA e ha un pin
di abilitazione non collegato all'ingresso. Il comune AMS1117 no: gli servono
4,4 V in ingresso e non ha il pin di abilitazione.

### Controlli prima di collegare la scheda

Tre pile AA fanno da batteria e da caricatore.

1. **Il regolatore da solo.** Le pile su VIN e GND, EN unito a VIN: VOUT segna
   3,3 V. EN su GND: 0 V.
2. **L'interruttore da solo.** Le pile sull'emettitore di Q1 e GND: EN segna
   0 V. Toccando GND con K segna la tensione delle pile; toccando il positivo
   delle pile con il filo per il GPIO 2, circa 0,6 V in meno.
3. **Insieme.** VOUT segna 3,3 V solo mentre K tocca GND.
4. **La misura della batteria.** Il filo per il GPIO 1 segna circa metà della
   tensione delle pile, un po' meno perché il multimetro lo carica.
5. **Il tasto ●.** Con la scheda sulla USB e il tasto spostato su K,
   `tools/dev/radarctl.py buttons 20` conta ogni pressione.
6. **Per ultimo**, VOUT al pin 3V3 della scheda, dopo che ha segnato 3,3 V.

### Con anche la USB collegata

Il regolatore della scheda alimenta lo stesso 3V3 dalla USB. Da spento,
l'AP2112 collega la sua uscita a massa attraverso 60 Ω (è nella sua scheda
tecnica): con la scheda che va dalla USB e l'AP2112 spento, circa 55 mA si
perdono lì e il chip si scalda. Per questo il firmware tiene alto EN ogni
volta che gira, anche sulla USB; i due regolatori alimentano allora il 3V3
fianco a fianco, e lavora quello regolato un po' più in alto.

Ne seguono due cose:

- **Collegare la USB alla scheda accende il dispositivo.** Il chip parte e
  porta alto il GPIO 2, come dopo una pressione di ●.
- **Spento sulla USB, il dispositivo dorme.** La corrente non si può togliere
  finché la USB alimenta la scheda: il display si spegne e il chip dorme, con
  il GPIO 2 ancora alto, finché non si preme ●. Ogni dieci minuti si sveglia e
  lascia andare il GPIO 2 per un terzo di secondo: se nel frattempo la USB è
  stata staccata, questo toglie la corrente. Un dispositivo spento sulla USB
  e poi staccato può quindi continuare a prendere corrente dalla batteria,
  dormendo, fino a dieci minuti.

Il pulsante RST della scheda, con la sola batteria, spegne il dispositivo: il
reset lascia andare il GPIO 2, e il regolatore si ferma prima che il chip sia
ripartito.

### La parte del firmware

- **Il GPIO 2** lo porta alto il bootloader, come prima cosa che fa, così ●
  non va tenuto premuto mentre il chip parte. Resta poi alto attraverso
  riavvii, blocchi e sonno, finché il firmware non lo lascia andare per
  spegnere. Nel menuconfig è *Pin that keeps the power on*, sotto *Pocket
  Radar: power switch*; lì -1 è per un dispositivo senza questo circuito.
- **Il bootloader lo scrive `idf.py flash`**, non un firmware installato dalla
  scheda SD o dall'app. Un dispositivo che ha ricevuto questo firmware in quel
  modo tiene il suo vecchio bootloader finché non viene caricato una volta
  dalla USB: fino ad allora ● va tenuto premuto finché il display non si
  accende.
- **La misura della batteria** è sul GPIO 1 (*ADC input of the battery*), con
  il rapporto a 200 per due resistenze uguali. Finché il partitore non è sul
  pin la misura vaga (tra 1,9 e 4,1 V in pochi secondi, sul banco) e la
  batteria mostrata non significa niente.

### La prima volta a batteria

Di questi, finora sul dispositivo è stato provato solo il primo. Con il
firmware caricato dalla USB, e poi la USB staccata:

1. **● premuto e lasciato.** Il dispositivo parte e resta acceso.
2. **● tenuto per tre secondi.** Il display si spegne; lasciato il tasto, il
   pin 3V3 segna 0 V.
3. ***Spegni dopo* a 5 minuti**, e i tasti lasciati stare: lo stesso, da solo.
4. **Con la USB nella scheda.** Tenendo ● il display si spegne e il 3V3 resta
   a 3,3 V; ● riaccende. Staccata mentre è spento, il 3V3 scende a 0 V entro
   dieci minuti.
5. **La misura della batteria.** `tools/dev/radarctl.py status` mostra la
   tensione della batteria: confrontala con un multimetro su `OUT+`. *Divider
   ratio* nel menuconfig corregge una differenza costante.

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
