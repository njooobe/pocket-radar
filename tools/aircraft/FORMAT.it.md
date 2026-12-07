# Le tabelle degli aerei (.prair)

[English](FORMAT.md) · **Italiano**

`pocket-radar/aircraft.prair` sulla scheda SD dice al dispositivo che cos'è un
tipo di aereo e di chi è un nominativo. Il traffico dice già le marche di ogni
aereo e il suo tipo come lo scrive l'ICAO (`A21N`); le tabelle ne fanno un
nome (*AIRBUS A-321neo*), i motori e il peso, e delle tre lettere con cui
comincia il nominativo di un volo (`ITY894`) la compagnia.

Il file lo scrive [`build_aircraft.py`](build_aircraft.py); lo legge
[`aircraft_info.cpp`](../../firmware/components/core/src/aircraft_info.cpp).
Il dispositivo tiene tutto il file in memoria: è un quarto di megabyte.

Tutti i numeri sono little-endian. Gli offset contano dall'inizio del file.

## Intestazione (36 byte)

| Offset | Dimensione | Che cosa |
|---|---|---|
| 0 | 4 | `PRAC` |
| 4 | 2 | versione del formato: 1 |
| 6 | 2 | 0 |
| 8 | 4 | numero dei tipi |
| 12 | 4 | offset dei tipi |
| 16 | 4 | numero degli operatori |
| 20 | 4 | offset degli operatori |
| 24 | 4 | offset dei nomi |
| 28 | 4 | dimensione dei nomi |
| 32 | 4 | versione della banca dati d'origine, per chi legge il file |

Chi legge rifiuta un file di un'altra versione, o le cui tabelle o i cui nomi
non stanno dentro il file.

## Tipi (12 byte l'uno)

Ordinati per sigla, come byte: chi legge ne trova uno dimezzando.

| Offset | Dimensione | Che cosa |
|---|---|---|
| 0 | 4 | sigla ICAO del tipo, seguita da zeri quando è più corta (`A1`) |
| 4 | 1 | specie: `L` aeroplano terrestre, `S` idrovolante, `A` anfibio, `H` elicottero, `G` autogiro, `T` convertiplano |
| 5 | 1 | motori: `0`–`8`, oppure `C` per due accoppiati a una sola elica |
| 6 | 1 | genere di motore: `J` jet, `T` turboelica o turboalbero, `P` a pistoni, `E` elettrico, `R` a razzo |
| 7 | 1 | categoria di turbolenza di scia: `L` leggero, `M` medio, `H` pesante, `J` super |
| 8 | 4 | il nome: offset tra i nomi |

Uno zero al posto di una lettera dice «non si sa». Le lettere che chi legge
non conosce vanno trattate allo stesso modo.

## Operatori (8 byte l'uno)

Ordinati per le tre lettere.

| Offset | Dimensione | Che cosa |
|---|---|---|
| 0 | 3 | la sigla ICAO della compagnia: quella con cui cominciano i nominativi dei suoi voli |
| 3 | 1 | 0 |
| 4 | 4 | il nome: offset tra i nomi |

## Nomi

Testi UTF-8, ognuno chiuso da uno zero, uno dopo l'altro. Il primo byte è uno
zero: l'offset 0 è «nessun nome». Anche l'ultimo byte è uno zero. I nomi
uguali ci sono una volta sola. I testi hanno solo lettere Latin-1, che sono
quelle che il carattere del dispositivo disegna.

## I dati

I tipi e gli operatori vengono dalla
[banca dati degli aerei di Mictronics](https://github.com/Mictronics/aircraft-database),
resa disponibile con la
[Open Database Commons Attribution License (ODC-By) 1.0](https://opendatacommons.org/licenses/by/1-0/).
Il suo elenco dei singoli aerei (marche e tipo per indirizzo) non è usato: i
servizi del traffico mandano già tutte e due le cose.
