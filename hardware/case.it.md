# Contenitore

[English](case.md) · **Italiano**

**Modellato in 3D, alla prima stampa di prova.** Dove stanno i pezzi in un
contenitore stampato di **41,2 × 79,4 × 27,9 mm**, disegnato in scala con le
misure note finora. Lo scopo è il contenitore più corto che tenga tutto: il
display e i tasti, niente sotto. Alcune misure non sono ancora state prese: qui
e nei disegni hanno un *, e le misure del contenitore si spostano con loro.

![Il contenitore da fuori, una sezione per il lungo e due di traverso, con le misure](img/case.it.svg)

Il display, la scheda ESP32-S3 e la batteria sono impilati uno dietro
l'altro e occupano i 60 mm in alto. La scheda ha le prese USB in alto e
l'antenna verso il basso, oltre la fine del display. I tre tasti sono sotto il
display, e il contenitore finisce subito dopo. Dietro la batteria c'è un
quarto strato: il caricatore, con la sua presa USB-C attraverso il fianco
destro, il circuito dell'interruttore e del regolatore e l'adattatore della
scheda. L'altoparlante non c'è.

![L'interno del contenitore in quattro strati: il display e i tasti, la scheda ESP32, la batteria, il caricatore con il circuito di accensione e l'adattatore della scheda](img/case-inside.it.svg)

Gli stessi pezzi in quattro strati, ciascuno visto da davanti: quello che
sta subito dietro la parete davanti, poi lo strato della scheda, poi quello
della batteria, poi quello che sta contro la parete dietro. Un contorno tratteggiato è un pezzo di cui la
misura non è certa.

Stampati al 100% i due disegni sono a grandezza naturale, tranne le due
sezioni ingrandite: la barra da 50 mm su ciascuno dice se la stampante ha
tenuto la scala. Li fa `tools/dev/case_layout.py`: le misure si cambiano lì, e
le due lingue seguono.

## Il modello 3D

[3d/case.scad](3d/case.scad) (OpenSCAD) fa i quattro pezzi da stampare, con
le stesse misure dei disegni: quando ne cambia una, va cambiata in tutti e due
i file.

| Pezzo | Che cos'è | Come si stampa |
|---|---|---|
| `body` | il guscio: il davanti e le pareti | il davanti sul piatto, senza supporti |
| `lid` | il retro, con quattro viti M2 × 6 autofilettanti | la faccia esterna in alto |
| `keys` | i tre cappucci, incollati sulla punta degli steli | il bordino sul piatto |
| `backer` | la piastra dei pulsanti, che il retro tiene ferma | la piastra sul piatto |

    openscad -D 'part="body"' -o body.stl hardware/3d/case.scad

Il guscio ha la finestra aperta, quattro perni per i fori del display,
un'apertura in alto per le due prese USB-C della scheda e la presa di ricarica
nel fianco destro. Le viti entrano in quattro colonnine che stanno solo nello
strato dietro la batteria. Gli steli dei pulsanti si accorciano a 9,5 mm dal
corpo del pulsante: il cappuccio poggia contro il davanti, il pulsante sulla
piastra, le sue gambe passano nei fori della piastra. La piastra tocca le due
pareti di lato e quella in basso; le sue due gambe sono 3 mm più lunghe del
necessario e si limano in punta finché il retro si chiude. La scheda, la batteria e
il caricatore si tengono con biadesivo o colla a caldo.

## I pezzi e le loro misure

In millimetri. *Costruttore* vuol dire il disegno, il datasheet o la scheda
prodotto di chi lo fa.

| Pezzo | Misura | Da dove viene |
|---|---|---|
| Scheda del display (lcdwiki MSP1803) | 34,5 × 58,0, spessa 1,6* | costruttore; lo spessore è supposto |
| I suoi quattro fori | Ø3,2, a 3,0 dai bordi: distanti 28,5 × 52,0 | costruttore |
| Il suo pannello | 34,7 × 46,7 × 2,4 | costruttore |
| L'immagine | 28,03 × 35,04, a 3,0 dal lato del pannello opposto al cavo piatto | costruttore |
| Scheda ESP32-S3 (YD-ESP32-S3), senza pin | 27,94 × 57,15, lunga 63,39 con l'antenna, spessa 4,8 | il disegno della scheda; lo spessore è misurato |
| Le sue file di pin | 22 pin per lato a 2,54, le file distanti 25,4 | il disegno della scheda |
| Il suo modulo (ESP32-S3-WROOM-1) | 18,0 × 25,5 | costruttore |
| Batteria (Akyga AKY0638) | cella 35,0 × 50,5 × 6,5 al massimo, lunga 52,5 con il circuito di protezione | costruttore |
| Caricatore (modulo TP4056 con USB-C) | 17,3* × 28,0* × 4,9* | quello che danno i negozi per questo tipo di modulo |
| Adattatore della scheda (da microSD a SD) | 24,0 × 32,0 × 2,1 | la misura di una scheda SD |
| Tasti | 6 × 6, alti circa 3,5* senza il pulsante | il tipo comune |
| Circuito dell'interruttore e del regolatore | fino a 15,7 × 28,0 × 4,0 | lo spazio che gli è riservato; il circuito è costruito, non misurato |

Lo slot SD del display non è nell'elenco: va dissaldato, e l'adattatore ne
prende il posto, come spiega
[wiring.it.md](wiring.it.md#un-adattatore-microsd-al-posto-dello-slot). Anche i
pin del display e della scheda si tolgono: i fili si saldano alle piazzole.

## Da dove vengono le misure del contenitore

Ogni parete è di 1,6 mm, e un pezzo sta a 0,5 mm dalle pareti che ha accanto.
In tre punti c'è più spazio, per il circuito volante e i suoi fili, che
occupano più di quanto un disegno possa dire: ai lati della batteria, davanti
al quarto strato e sotto i tasti.

**Larghezza, 41,2.** La batteria è il pezzo più largo: 35,0, con 1,5 per
parte per i fili e le due pareti.

**Spessore, 27,9.** La pila dietro l'immagine, da davanti (sezione A–A):

| Strato | Spessore |
|---|---|
| Parete davanti, con la finestra sull'immagine | 1,6 |
| Pannello del display | 2,4 |
| Scheda del display | 1,6* |
| Fili e saldature tra le due schede | 1,5* |
| Scheda ESP32-S3, con i componenti verso il display | 4,8 |
| Foglio isolante, perché nessuna saldatura tocchi la batteria | 0,5* |
| Batteria | 6,5 |
| Spazio se la batteria si gonfia | 0,5 |
| Spazio per i fili e il circuito volante | 2,0 |
| Quarto strato: il caricatore, il pezzo più spesso (sezione B–B) | 4,9* |
| Parete dietro | 1,6 |

Nel quarto strato ogni pezzo sta di traverso e contro la parete dietro.
Dall'alto: il caricatore (17,3*), il circuito dell'interruttore e del
regolatore (15,7*) e l'adattatore della scheda (24,0), con 0,5 tra l'uno e
l'altro. Nella sezione A–A, dietro la batteria, ci sono 4,8 liberi e poi
l'adattatore (2,1).

**Lunghezza, 79,4.** I tasti hanno il centro a 69,3 dall'alto; da lì metà
cappuccio (3,5), 5,0 di spazio per i fili dei tasti e la parete in basso
(1,6). Il display finisce
a 60,1 dall'alto, la scheda con l'antenna a 65,5.

## Perché i pezzi stanno dove stanno

- **L'antenna punta verso i tasti.** Sono i 6,2 mm del modulo che sporgono
  oltre la fine della scheda. Sopra non ha quasi niente di metallo: la scheda
  del display ne copre i primi 0,9 mm, la batteria finisce 4,6 mm prima e
  l'adattatore della scheda, nel quarto strato, ne copre i primi 0,85 mm. Sotto
  l'antenna c'è solo la parete in basso. I tasti stanno appena più in basso, sul
  davanti. I due fili della batteria le passano accanto, lungo una parete.
- **Il lato piatto della scheda ESP32 guarda la batteria.** Il modulo, le
  prese e i pulsanti guardano il display; le saldature dei fili si limano
  piatte dal lato della batteria e il foglio le copre.
- **Il circuito di protezione della batteria è in basso**: i suoi fili
  risalgono dietro la batteria fino al caricatore, in alto nel quarto strato.
- **Il display ha i pin della scheda SD (J4) in alto e i suoi otto pin (J2) in
  basso.** L'immagine comincia allora a 10,75* mm dall'alto del contenitore, e
  il margine più largo è sotto, verso i tasti. Se l'immagine esce capovolta,
  la gira *Picture turned by 180 degrees* in menuconfig.
- **Il caricatore sta in alto nel quarto strato, di traverso**, con la presa
  di ricarica nel fianco destro: a 10,75* dall'alto, a 23,5* dal davanti.
  Così non si confonde con le due prese USB-C della scheda, in alto.
- **L'adattatore della scheda sta di traverso, contro la parete dietro**,
  sotto il caricatore e il circuito. La scheda resta dentro: per cambiarla si
  apre il contenitore e si solleva l'adattatore sui suoi fili, che vanno
  lasciati un po' lunghi.
- **I quattro fori del display non possono avere viti che attraversano il
  contenitore**: sono sopra i bordi della scheda ESP32 e sopra la batteria. Ci
  possono entrare dei perni del guscio davanti, per tenere fermo il display.

## Ancora da misurare

- Il display: lo spessore della sua scheda, l'altezza di quello che resta sul
  retro senza lo slot, e dove comincia l'immagine dal bordo della scheda
  (10,75 dall'alto del contenitore suppone il pannello centrato sulla sua
  scheda).
- La scheda ESP32: dove sono le sue due prese USB-C e di quanto sporgono.
- Il caricatore: lunghezza, larghezza, altezza, e dov'è la sua presa.
- I tasti: l'altezza con il pulsante, e i cappucci.
- Il circuito dell'interruttore e del regolatore così com'è stato costruito.
- La batteria così com'è, filo compreso: le misure qui sono le più grandi che
  il costruttore ammette.

## Ancora da decidere

- Se girare la batteria, con il circuito di protezione in alto: i fili per il
  caricatore sarebbero più corti.
- Come si apre e si chiude il contenitore: quale parete fa da coperchio, e che
  cosa la tiene.
- Un'apertura in alto per le prese USB-C della scheda, per la console e per
  caricare il firmware, oppure nessuna.
- La finestra: il suo bordo e se la copre qualcosa di trasparente.
- I cappucci dei tasti e come si tengono fermi gli interruttori.
