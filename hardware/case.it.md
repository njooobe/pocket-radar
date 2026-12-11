# Contenitore

[English](case.md) · **Italiano**

**Una proposta: non concordata, non modellata, non stampata.** Dove
starebbero i pezzi in un contenitore stampato di **39,2 × 99,0 × 21,0 mm**,
disegnato in scala con le misure note finora. Lo scopo è il contenitore più
piccolo che tenga tutto. Alcune misure non sono ancora state prese: qui e nei
disegni hanno un *, e le misure del contenitore si spostano con loro.

![Il contenitore da fuori, una sezione per il lungo e due di traverso, con le misure](img/case.it.svg)

Il display, la scheda ESP32-S3 e la batteria sono impilati uno dietro
l'altro e occupano i 60 mm in alto. La scheda ha le prese USB in alto e
l'antenna verso il basso, oltre la fine del display. I tre tasti sono sotto il
display. Il fondo tiene il caricatore, con la sua presa USB-C attraverso la
parete in basso, il circuito dell'interruttore e del regolatore, l'adattatore
della scheda e, se c'è il suono, l'altoparlante con il suo amplificatore.

![L'interno del contenitore in tre strati: il display e i tasti, la scheda ESP32 e il caricatore, la batteria e l'adattatore della scheda](img/case-inside.it.svg)

Gli stessi pezzi in tre strati, ciascuno visto da davanti: quello che sta
subito dietro la parete davanti, poi lo strato della scheda, poi quello che
sta contro la parete dietro. Un contorno tratteggiato è un pezzo di cui la
misura non è certa.

Stampati al 100% i due disegni sono a grandezza naturale, tranne le due
sezioni ingrandite: la barra da 50 mm su ciascuno dice se la stampante ha
tenuto la scala. Li fa `tools/dev/case_layout.py`: le misure si cambiano lì, e
le due lingue seguono.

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
| Altoparlante (facoltativo, non ancora scelto) | fino a Ø23* × 5* | lo spazio che gli è riservato |
| Amplificatore (facoltativo, scheda MAX98357A) | 17,8* × 19,4* × 3,0* | la scheda di Adafruit; le altre cambiano |
| Circuito dell'interruttore e del regolatore | fino a 15,7 × 28,0 × 4,0 | lo spazio che gli è riservato; il circuito è costruito, non misurato |

Lo slot SD del display non è nell'elenco: va dissaldato, e l'adattatore ne
prende il posto, come spiega
[wiring.it.md](wiring.it.md#un-adattatore-microsd-al-posto-dello-slot). Anche i
pin del display e della scheda si tolgono: i fili si saldano alle piazzole.

## Da dove vengono le misure del contenitore

Ogni parete è di 1,6 mm, e un pezzo sta a 0,5 mm dalle pareti che ha accanto.

**Larghezza, 39,2.** La batteria è il pezzo più largo: 35,0, con 0,5 per
parte e le due pareti.

**Spessore, 21,0.** La pila dietro l'immagine, da davanti (sezione A–A):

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
| Parete dietro | 1,6 |

Il fondo ha la stessa profondità per la sua pila (sezione B–B):
l'altoparlante (5,0*), il caricatore (4,9*), l'amplificatore accanto al
circuito dell'interruttore e del regolatore (4,0*) e l'adattatore della scheda
(2,1) contro la parete dietro, con 1,8 di margine tra l'uno e l'altro.

**Lunghezza, 99,0.** La parete in alto e 0,5 di gioco (2,1), la scheda con
l'antenna (63,39), 3,9 di aria tra l'antenna e il caricatore, il caricatore
(28,0*) e la parete in basso (1,6). Il display finisce a 60,1 dall'alto, i
tasti hanno il centro a 69,3 e l'altoparlante a 85,4.

## Perché i pezzi stanno dove stanno

- **L'antenna punta verso i tasti.** Sono i 6,2 mm del modulo che sporgono
  oltre la fine della scheda. Sopra non ha quasi niente di metallo: la scheda
  del display ne copre i primi 0,9 mm, la batteria finisce 4,6 mm prima e il
  caricatore comincia 3,9 mm dopo. I tasti stanno appena più in basso, sul
  davanti. I due fili della batteria le passano accanto, lungo una parete.
- **Il lato piatto della scheda ESP32 guarda la batteria.** Il modulo, le
  prese e i pulsanti guardano il display; le saldature dei fili si limano
  piatte dal lato della batteria e il foglio le copre.
- **Il circuito di protezione della batteria è in basso**, così i suoi fili
  arrivano corti al caricatore.
- **Il display ha i pin della scheda SD (J4) in alto e i suoi otto pin (J2) in
  basso.** L'immagine comincia allora a 10,75* mm dall'alto del contenitore, e
  il margine più largo è sotto, verso i tasti. Se l'immagine esce capovolta,
  la gira *Picture turned by 180 degrees* in menuconfig.
- **Il caricatore è al centro della parete in basso**, così la presa di
  ricarica è centrata: a 19,6 da ciascun lato, a 9,7* dal davanti.
- **L'adattatore della scheda sta di traverso, contro la parete dietro**, il
  più lontano possibile dall'antenna. La scheda resta dentro: per cambiarla si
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
- L'altoparlante e l'amplificatore, una volta scelti.

## Ancora da decidere

- Come si apre e si chiude il contenitore: quale parete fa da coperchio, e che
  cosa la tiene.
- Un'apertura in alto per le prese USB-C della scheda, per la console e per
  caricare il firmware, oppure nessuna.
- Suono o niente suono. Senza l'altoparlante il contenitore non è più corto:
  la lunghezza del fondo la decide il caricatore.
- La finestra: il suo bordo e se la copre qualcosa di trasparente.
- I cappucci dei tasti e come si tengono fermi gli interruttori.
