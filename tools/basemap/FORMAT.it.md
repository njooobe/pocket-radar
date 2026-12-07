# Formato della mappa (`.prmap`), versione 2

[English](FORMAT.md) · **Italiano**

Mappa vettoriale del mondo pensata per essere letta direttamente dalla flash,
senza caricarla in memoria. La produce `build_basemap.py`, la legge
`firmware/components/core/src/basemap.cpp`. Tutti i numeri sono little-endian.

Lo script fa due mappe con lo stesso formato:

| Comando | File | Dove va | Cosa contiene |
|---|---|---|---|
| `build_basemap.py` | `out/basemap.prmap` (7 MB) | nella flash (`idf.py basemap-flash`) | terre, laghi, fiumi, confini, aree urbane; 7 300 città, 5 300 aeroporti, 61 000 piste |
| `build_basemap.py --card` | `out/basemap-card.prmap` (30 MB) | sulla scheda SD, come `pocket-radar/basemap.prmap` | lo stesso, più un terzo livello con strade, ferrovie, 227 000 centri abitati, 6 300 campi di volo minori, e le vie di rullaggio, i piazzali e i terminal degli aeroporti |

Le due mappe sono identiche fino a 150 km di larghezza della vista; quella per
la scheda cambia da 75 km in giù. Un firmware che non conosce le aggiunte legge
comunque la mappa per la scheda: salta gli elementi che non conosce.

## Intestazione (32 byte)

| Offset | Tipo | Contenuto |
|---|---|---|
| 0 | 4 caratteri | `PRBM` |
| 4 | u16 | versione (2) |
| 6 | u16 | numero di livelli di dettaglio |
| 8 | u32 | posizione dell'elenco delle città |
| 12 | u32 | numero di città |
| 16 | u32 | posizione dell'elenco degli aeroporti |
| 20 | u32 | numero di aeroporti |
| 24 | u32 | dimensione del file |
| 28 | u32 | riservato |

Segue la tabella dei livelli (16 byte ciascuno), dal meno dettagliato:

| Tipo | Contenuto |
|---|---|
| u16 | lato del riquadro in centesimi di grado (1000 = 10°) |
| u16 | colonne (360° / lato) |
| u16 | righe (180° / lato) |
| u16 | opzioni: il bit 0 dice che i riquadri di questo livello portano con sé i nomi (vedi sotto); gli altri bit sono riservati |
| u32 | scala minima in metri per pixel: si usa il primo livello dell'elenco la cui soglia non supera la scala della vista (l'ultimo ha soglia 0) |
| u32 | posizione dell'indice dei riquadri |

Nella mappa per la flash i livelli sono due: riquadri di 10° dai dati Natural
Earth 1:50 000 000 (per le viste da 2 km per pixel in su) e riquadri di 2° dai
dati 1:10 000 000. La mappa per la scheda ne ha un terzo, con riquadri di 1°,
usato sotto gli 800 m per pixel (viste da 75 km in giù): è l'unico con strade,
ferrovie, nomi e il sedime degli aeroporti.

## Indice e riquadri

L'indice di un livello ha una voce di 8 byte per riquadro, per righe da nord a
sud e, in ogni riga, da ovest a est:

| Tipo | Contenuto |
|---|---|
| u32 | posizione dei dati del riquadro |
| u32 | lunghezza dei dati; il bit 31 dice che lo sfondo del riquadro è terra |

Un riquadro tutto mare o tutta terra ha lunghezza zero. I dati sono un elenco
di elementi:

| Tipo | Contenuto |
|---|---|
| u8 | tipo: 1 terra, 2 area urbana, 3 lago, 4 fiume, 5 confine, 6 strada, 7 ferrovia, 8 centro abitato, 9 campo di volo, 10 pista, 11 via di rullaggio, 12 piazzale, 13 terminal |
| u8 | importanza: più basso il numero, più importante l'elemento |
| u16 | numero di punti *n* |
| n × (u16, u16) | punti: x da ovest a est, y da nord a sud |

Le coordinate sono relative al riquadro: 0 è il bordo ovest (o nord), 65535 il
bordo est (o sud). Terra, aree urbane, laghi, piazzali e terminal sono anelli
chiusi, riempiti con la regola pari-dispari; fiumi, confini, strade, ferrovie
e vie di rullaggio sono linee spezzate.
Gli elementi stanno nel riquadro nell'ordine in cui vanno disegnati.

Strade (tipo 6): l'importanza è 0 per autostrade e superstrade, 1 per le strade
principali, 2 per le altre. Il dispositivo le aggiunge avvicinandosi: solo le
autostrade a 75 km, tutte da 20 km.

Le piste (tipo 10) stanno nei livelli con riquadri di 2° o meno. Ognuna è due
punti, una testata e l'altra. I bit 0-1 dell'importanza danno la misura: 0 da
2400 m, 1 da 1200 m, 2 più corta. Una pista che attraversa il bordo di un
riquadro sta in tutti e due, tagliata lì: il bit 6 dice che il primo punto è
una testata della pista stessa, il bit 7 lo dice del secondo. Il dispositivo
disegna le linee a puntini dell'avvicinamento solo da queste testate, e solo
per la misura 0. Aggiunge le piste avvicinandosi: misura 0 a 150 km, misura 1
a 75 km, tutte da 40 km.

I bit 2-5 danno la larghezza della pista a passi di 5 m, da 1 (5 m) a 15 (75 m
o più); 0 quando le fonti non la dicono. Nelle due viste più vicine (10 e
5 km) il dispositivo disegna la pista larga quanto è, e una di larghezza
ignota la prende per larga 45, 30 o 18 m secondo la misura. Un firmware più
vecchio di questi bit legge la sola misura.

Vie di rullaggio (tipo 11), piazzali (tipo 12) e terminal (tipo 13) stanno
solo nel livello più dettagliato della mappa per la scheda, con punti ogni
5 m circa. La loro importanza è 0. Il dispositivo disegna i piazzali dalla
vista da 10 km, le vie di rullaggio e i terminal in quella da 5 km, e niente
di tutto questo quando le piste sono spente. Un firmware che non li conosce
li salta.

### Nomi dentro i riquadri

Nei livelli con il bit 0 delle opzioni, i centri abitati (tipo 8) e i campi di
volo minori (tipo 9) stanno nel riquadro che li contiene, dopo le geometrie e
dal più importante al meno importante. Usano la stessa intestazione degli altri
elementi: il primo «punto» è la posizione, i seguenti sono il testo, quattro
byte per punto, riempito con zeri (al più 48 byte).

| Tipo | Importanza | Testo |
|---|---|---|
| 8 centro abitato | da 0 (metropoli) a 255 (abitanti sconosciuti): 255 − 14,2 · ln(abitanti + 1) | i nomi (vedi sotto), già accorciati a 18 caratteri |
| 9 campo di volo | 6 aeroporto medio senza codice IATA, 9 piccolo con codice IATA, 10 piccolo con il solo codice ICAO | il codice (3 o 4 caratteri) |

Così i nomi arrivano insieme al riquadro, che per disegnare la terra va letto
comunque: da una scheda SD non costano nessuna lettura in più. Quando la vista
usa un livello con i nomi, il dispositivo prende i centri abitati solo da lì
(l'elenco generale in fondo al file li ripeterebbe) e aggiunge i campi di volo
agli aeroporti dell'elenco generale. Ogni riquadro porta al più 800 centri
abitati, i più popolosi.

## Città e aeroporti

Due elenchi in fondo al file, ordinati dal più importante al meno importante
(numero più basso = più importante). A ogni zoom il lettore mostra solo quelli
entro una soglia: si ferma al primo oltre la soglia, o quando lo schermo ha
abbastanza scritte. L'ordine quindi conta. Il dispositivo mette i due elenchi
in un'unica coda, una città prima di un aeroporto della stessa importanza:
vicini, ci sta solo uno dei due.

Città (56 byte): `i32` latitudine × 100 000, `i32` longitudine × 100 000, `u8`
importanza, `u8` riservato, 46 byte con i nomi (vedi sotto) riempiti con zeri.

Aeroporto (16 byte): `i32` latitudine, `i32` longitudine, `u8` importanza,
codice IATA di 3 caratteri, codice ICAO di 4 caratteri. Se il codice IATA è
vuoto il dispositivo scrive quello ICAO.

## Nomi

Un luogo ha il nome inglese, in UTF-8 e in maiuscolo, al più 22 byte. Se in
italiano ha un altro nome (MUNICH, MONACO DI BAVIERA) seguono uno zero e il nome
italiano, con lo stesso limite. Il dispositivo scrive il nome della lingua
scelta, o quello inglese se il luogo non ne ha un altro; un nome oltre i 22 byte
non viene scritto. Due nomi che differiscono solo negli accenti sono lo stesso
nome. Vengono dai campi `name_en` e `name_it` di Natural Earth; i centri
abitati che Natural Earth non conosce hanno il solo nome di GeoNames.

## Leggere dalla scheda

Dalla flash la mappa si legge senza costo; dalla scheda ogni accesso al file
pesa (circa mezzo megabyte al secondo). `FileMapSource` tiene in memoria gli
elenchi delle città e degli aeroporti e l'indice del primo livello (325 KB,
letti all'apertura) e ricorda i riquadri appena usati. Ridisegnare una vista
mai vista prima costa da 2 a 7 letture, meno di 70 KB, a qualsiasi zoom:
`pr_sim --card` lo misura.

## Aggiungere dettagli

Il lettore salta i tipi di elemento che non conosce e i livelli sono elencati
nel file (al più quattro), quindi una mappa più ricca (un livello più fine, una
sola regione ad alta risoluzione, un nuovo tipo di elemento) si ottiene
cambiando solo lo script: `CARD_LODS` in `build_basemap.py` descrive la mappa
per la scheda.

## Fonti dei dati

- [Natural Earth](https://www.naturalearthdata.com), pubblico dominio: terre,
  acque, confini, aree urbane, città, strade, ferrovie.
- [OpenStreetMap](https://www.openstreetmap.org), © OpenStreetMap
  contributors, [Open Database License](https://opendatacommons.org/licenses/odbl/1-0/): le piste (59 000) e, nella
  mappa per la scheda, vie di rullaggio, piazzali e terminal.
  `osm_airports.py` li chiede alla copia di OpenStreetMap di
  [QLever](https://qlever.dev/osm-planet), tutto il mondo in una richiesta, e
  tiene la risposta in `cache/`. Una pista disegnata a pezzi viene ricomposta;
  restano fuori quelle in disuso e quelle sull'acqua. Chi distribuisce una
  mappa fatta con questi dati deve [citare OpenStreetMap](https://www.openstreetmap.org/copyright), e i dati
  della mappa restano sotto la stessa licenza: le due mappe sono offerte con
  quella.
- [OurAirports](https://ourairports.com/data/), pubblico dominio: aeroporti, e
  le piste che OpenStreetMap non ha, tra quelle di cui OurAirports conosce le
  due testate (1 500). Restano fuori le piste chiuse, quelle sull'acqua e
  quelle le cui testate non tornano con la lunghezza dichiarata.
- [GeoNames](https://www.geonames.org), licenza
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/): i centri abitati
  della mappa per la scheda (`cities500`). Chi distribuisce quella mappa deve
  citare GeoNames.
