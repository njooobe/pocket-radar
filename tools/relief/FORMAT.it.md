# Il rilievo (.prrel)

[English](FORMAT.md) · **Italiano**

`pocket-radar/relief.prrel` sulla scheda SD dice al dispositivo la forma della
terra: con questo file la mappa ombreggia monti e valli, come illuminati da
nord-ovest, e può schiarire le zone alte. Il file non contiene quote in metri:
per ogni cella di una griglia del mondo contiene quello che serve alla mappa
per colorare un pixel, già calcolato, in un byte.

[`build_relief.py`](build_relief.py) scrive il file a partire dall'altimetria
del mondo ETOPO 2022; il lettore è
[`relief.cpp`](../../firmware/components/core/src/relief.cpp). Il dispositivo
legge poche tessere per ogni vista, come fa con la mappa.

Tutti i numeri sono little-endian. Le posizioni si contano dall'inizio del file.

## Intestazione (12 byte)

| Posizione | Dimensione | Che cosa |
|---|---|---|
| 0 | 4 | `PRRL` |
| 4 | 2 | versione del formato: 1 |
| 6 | 2 | numero di livelli (al massimo 6) |
| 8 | 2 | celle lungo il lato di una tessera (da 8 a 128; il generatore ne usa 60) |
| 10 | 2 | 0 |

## Livelli (16 byte ciascuno, subito dopo l'intestazione)

Un livello è una griglia di tutto il mondo, da 90° N e 180° O, per righe verso
sud e, in una riga, verso est. I livelli vanno dal più grossolano al più fine;
una vista della mappa prende il più grossolano le cui celle non superano
1,6 pixel, o il più fine quando nessuno lo fa.

| Posizione | Dimensione | Che cosa |
|---|---|---|
| 0 | 2 | celle per grado |
| 2 | 2 | 0 |
| 4 | 4 | tessere in larghezza: 360 × celle per grado ÷ celle lungo una tessera |
| 8 | 4 | tessere in altezza: 180 × celle per grado ÷ celle lungo una tessera |
| 12 | 4 | posizione dell'indice del livello |

Il generatore scrive quattro livelli:

| Celle per grado | Una cella è | Per le viste |
|---|---|---|
| 15 | 240 secondi d'arco, circa 7 km | larghe 600 km |
| 30 | 120 secondi d'arco, circa 3,7 km | 300 km |
| 60 | 60 secondi d'arco, circa 1,9 km | 150 km |
| 120 | 30 secondi d'arco, circa 0,9 km | 75 km e più vicine |

## Indice (6 byte per tessera)

Una voce per ogni tessera del livello, per righe da nord, e in una riga da
180° O.

| Posizione | Dimensione | Che cosa |
|---|---|---|
| 0 | 4 | posizione della tessera |
| 4 | 2 | la sua lunghezza in byte; 0 = la tessera non c'è: solo mare, o terra piatta e bassa |

## Tessera

Un flusso deflate grezzo (RFC 1951, senza intestazione zlib o gzip) che si
espande in un byte per ogni cella della tessera, per righe da nord.

| Bit | Che cosa |
|---|---|
| 0–3 | l'ombra, un numero con segno da −8 a 7: 0 per il terreno piatto, di più per un pendio rivolto alla luce (da nord-ovest, 45° sopra l'orizzonte), di meno per uno rivolto dall'altra parte |
| 4–7 | la quota, da 0 a 15: 15 × √(metri ÷ 4000), così che i gradini siano più fitti in basso, dove sta la maggior parte della terra; 15 da 4000 m in su |

Il mare, e la terra sotto il suo livello, contano come quota 0. L'ombra si
calcola dalla pendenza tra le celle vicine a una cella, con le quote prima
moltiplicate (5 volte nel livello più grossolano, 3,5, 2,5 e 1,8 negli altri):
mediata su celle grandi la terra si addolcisce, e senza questo le montagne
svanirebbero nelle viste larghe.

## Dimensioni

Il rilievo del mondo è di 105 MB, di cui 74 MB sono il livello più fine:
133 000 tessere, di 0,8 KB in media e mai più di 3,3 KB. A una vista della
mappa ne serve una manciata: da una, nelle viste più vicine, a una ventina.
