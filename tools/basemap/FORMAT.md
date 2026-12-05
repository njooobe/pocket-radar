# Formato della mappa (`.prmap`), versione 1

Mappa vettoriale del mondo pensata per essere letta direttamente dalla flash,
senza caricarla in memoria. La produce `build_basemap.py`, la legge
`firmware/components/core/src/basemap.cpp`. Tutti i numeri sono little-endian.

## Intestazione (32 byte)

| Offset | Tipo | Contenuto |
|---|---|---|
| 0 | 4 caratteri | `PRBM` |
| 4 | u16 | versione (1) |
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
| u16 | riservato |
| u32 | scala minima in metri per pixel: si usa il primo livello dell'elenco la cui soglia non supera la scala della vista (l'ultimo ha soglia 0) |
| u32 | posizione dell'indice dei riquadri |

Oggi i livelli sono due: riquadri di 10° dai dati Natural Earth 1:50 000 000
(per le viste da 2 km per pixel in su) e riquadri di 2° dai dati 1:10 000 000.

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
| u8 | tipo: 1 terra, 2 area urbana, 3 lago, 4 fiume, 5 confine |
| u8 | importanza: più basso il numero, più importante l'elemento (oggi conta solo per i fiumi) |
| u16 | numero di punti *n* |
| n × (u16, u16) | punti: x da ovest a est, y da nord a sud |

Le coordinate sono relative al riquadro: 0 è il bordo ovest (o nord), 65535 il
bordo est (o sud). Terra, aree urbane e laghi sono anelli chiusi, riempiti con
la regola pari-dispari; fiumi e confini sono linee spezzate.

## Città e aeroporti

Due elenchi in fondo al file, ordinati dal più importante al meno importante
(numero più basso = più importante). A ogni zoom il lettore mostra solo quelli
entro una soglia e si ferma quando lo schermo ha abbastanza scritte.

Città (32 byte): `i32` latitudine × 100 000, `i32` longitudine × 100 000, `u8`
importanza, `u8` riservato, nome di 22 byte in UTF-8 riempito con zeri.

Aeroporto (16 byte): `i32` latitudine, `i32` longitudine, `u8` importanza,
codice IATA di 3 caratteri, codice ICAO di 4 caratteri.

## Aggiungere dettagli

Il lettore salta i tipi di elemento che non conosce e i livelli sono elencati
nel file, quindi una mappa più ricca (strade, un terzo livello di dettaglio,
una sola regione ad alta risoluzione) si ottiene cambiando solo lo script. Una
mappa più grande della partizione andrà su scheda SD: basta una nuova
`MapSource` che legga dal file invece che dalla flash.
