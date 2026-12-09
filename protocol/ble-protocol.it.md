# Protocollo Bluetooth LE — versione 1

[English](ble-protocol.md) · **Italiano**

Come si parlano il dispositivo e il telefono. Questa è la fonte di verità: il
firmware lo implementa in `firmware/components/core/src/protocol.cpp`, l'app
Android in `android/app/src/main/java/.../ble/Protocol.kt`, il telefono finto
per le prove in `tools/fakephone/fakephone.py`. Chi cambia una delle tre parti
aggiorna anche questo file.

## Ruoli

Il dispositivo è la periferica e si annuncia con il nome «Pocket Radar» e con
l'UUID del servizio. Il telefono è la centrale: si collega, si abbina e apre le
notifiche. Un solo telefono per volta.

Al collegamento il dispositivo chiede di cifrare il canale. La prima volta
mostra sul display un codice di sei cifre da scrivere sul telefono (abbinamento
con codice, LE Secure Connections); dalle volte successive la cifratura parte da
sola. Finché il canale non è cifrato e autenticato il dispositivo non accetta
scritture e non invia nulla.

## Servizio

| | UUID | Proprietà |
|---|---|---|
| Servizio | `7a1e0001-5c1d-4e8a-9b6f-2d3c4b5a6978` | |
| RX, dal telefono al dispositivo | `7a1e0002-5c1d-4e8a-9b6f-2d3c4b5a6978` | scrittura, scrittura senza risposta |
| TX, dal dispositivo al telefono | `7a1e0003-5c1d-4e8a-9b6f-2d3c4b5a6978` | notifica |

## Pacchetti

Un messaggio può essere più lungo di una scrittura, quindi viaggia a pezzi.
Ogni scrittura o notifica è un pacchetto:

| Byte | Contenuto |
|---|---|
| 0 | bit 0 = primo pezzo del messaggio, bit 1 = ultimo pezzo |
| 1… | pezzo del messaggio, al massimo MTU − 4 byte |

Un messaggio corto sta in un solo pacchetto con entrambi i bit. Un pacchetto con
il bit «primo» fa sempre ricominciare il messaggio: se il collegamento cade a
metà non resta nulla di sfasato. Un messaggio non supera 8192 byte.

## Messaggi

Il primo byte è il tipo. I numeri sono little-endian. Le coordinate sono gradi
moltiplicati per 100 000, in interi con segno a 32 bit. I testi stanno in campi
di lunghezza fissa, in UTF-8, riempiti con zeri (un carattere non va mai
spezzato). Chi riceve un tipo che non conosce lo ignora; chi riceve un messaggio più lungo del previsto ignora i byte in più:
così le versioni future restano compatibili.

### Dal telefono al dispositivo

**`0x01` Hello** — primo messaggio dopo il collegamento.

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | u8 | versione del protocollo (1) |
| 2 | u32 | ora attuale, secondi Unix (0 = sconosciuta) |
| 6 | i16 | scostamento del fuso in minuti (informativo) |

Il dispositivo risponde con Status, Config e View. Subito dopo il primo
abbinamento il canale può non essere ancora cifrato e il messaggio va perso: il
telefono ripete Hello ogni due secondi finché non riceve Status.

**`0x02` Traffic** — un pezzo della fotografia degli aerei.

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | u8 | bit 0 = primo pezzo della fotografia, bit 1 = ultimo |
| 2 | u8 | numero di aerei in questo messaggio |
| 3 | 44 × n | aerei |

Una fotografia sostituisce la precedente: gli aerei che non compaiono vengono
tolti. Una fotografia vuota è un messaggio con entrambi i bit e zero aerei.
Il dispositivo ne tiene al massimo 800: se sono di più il telefono manda gli 800
più vicini al centro della vista.

Aereo (44 byte):

| Offset | Tipo | Contenuto |
|---|---|---|
| 0 | u32 | bit 0–23 indirizzo ICAO, bit 24 = indirizzo non ICAO, bit 30 = rotta valida, bit 31 = a terra |
| 4 | i32 | latitudine |
| 8 | i32 | longitudine |
| 12 | i16 | quota in passi di 25 piedi |
| 14 | u16 | velocità al suolo, decimi di nodo |
| 16 | u16 | rotta, centesimi di grado (0–35999) |
| 18 | i16 | velocità verticale, piedi al minuto |
| 20 | u8 | categoria ADS-B (es. `0xA3`), 0 = sconosciuta |
| 21 | u8 | età della posizione, decimi di secondo (255 = 25,5 s o più) |
| 22 | 4 | tipo ICAO (es. `A320`) |
| 26 | 8 | nominativo |
| 34 | 9 | marche |
| 43 | u8 | codice d'emergenza del transponder: 0 nessuno, 1 = 7500, 2 = 7600, 3 = 7700 |

**`0x03` Route** — risposta a RouteReq.

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | u8 | bit 0: tratta trovata; bit 1: le coordinate degli aeroporti sono valide |
| 2 | 8 | nominativo |
| 10 | 4 | aeroporto di partenza, codice IATA |
| 14 | 4 | aeroporto di arrivo, codice IATA |
| 18 | 16 | città di partenza |
| 34 | 16 | città di arrivo |
| 50 | 16 | compagnia |
| 66 | i32 | latitudine dell'aeroporto di partenza |
| 70 | i32 | longitudine dell'aeroporto di partenza |
| 74 | i32 | latitudine dell'aeroporto di arrivo |
| 78 | i32 | longitudine dell'aeroporto di arrivo |

Le coordinate servono al dispositivo per scartare le tratte impossibili: gli
archivi sono indicizzati per nominativo e a volte riportano una tratta vecchia.
Se l'aereo non può trovarsi tra i due aeroporti (deviazione oltre il 25 % più
400 km) la tratta non viene mostrata. Un messaggio che si ferma al byte 65 è
accettato come tratta senza coordinate.

**`0x04` ConfigSet** — dal byte 1 in poi, impostazioni in formato TLV (vedi sotto).
Il dispositivo le applica, le salva e risponde con Config.

**`0x05` ConfigGet** — nessun contenuto. Il dispositivo risponde con Config.

**`0x06` Location** — posizione del telefono.

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | i32 | latitudine |
| 5 | i32 | longitudine |

Va inviata quando View chiede di seguire il telefono: subito, poi a ogni
spostamento apprezzabile.

**`0x07` FileBegin** — annuncia un file per la scheda SD (vedi «File per la
scheda» più avanti).

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | 16 | nome del file nella cartella del dispositivo |
| 17 | u32 | dimensione in byte |
| 21 | u32 | CRC-32 di tutto il file, quello di zlib |

**`0x08` FileData** — un pezzo del file annunciato.

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | u32 | posizione del primo byte nel file |
| 5 | … | i byte del file, fino alla fine del messaggio |

**`0x09` CardAsk** — una richiesta sulla scheda.

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | u8 | 0 = com'è la scheda (risponde CardInfo), 1 = interrompi il file in arrivo e butta via quanto ricevuto, 2 = cancella il file `nome`, 3 = formatta la scheda, 4 = smettila di usare (si può togliere), 5 = cerca di nuovo la scheda, 6 = installa il firmware che è sulla scheda (il dispositivo poi si riavvia), 7 = scarica sulla scheda, con il Wi-Fi del dispositivo, quello che l'elenco dei file ha di nuovo (vedi «I file che il dispositivo scarica») |
| 2 | 16 | nome del file, solo per 2 |

Dopo 2, 3, 4 e 5 il dispositivo manda CardInfo quando ha finito. Dopo 7 manda
FileState per ogni file che scarica.

**`0x0A` RouteAlertsSet** — le regole degli avvisi di tratta: il dispositivo
mostra un avviso quando un aereo in volo su una tratta che nominano arriva a
meno di 10 km dall'utente (il telefono, mentre la mappa lo segue; altrimenti il
centro della mappa), 15 km mentre il display è spento. Il dispositivo le salva
e risponde RouteAlerts.

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | u8 | bit 0 = gli avvisi di tratta sono accesi |
| 2 | u8 | quante regole seguono (al massimo 4) |
| 3 | 26 × n | per ciascuna: tipo (u8: 0 = una città, voli da o per `da`; 1 = una tratta, voli da `da` ad `a`), `da` (4: codice IATA, 3 lettere o cifre), `a` (4, vuoto per una città), icona (u8: 0 = mosca, 1 = aereo, 2 = cuore, 3 = stella, 4 = casa, 5 = valigia), etichetta (16: al massimo 8 caratteri, mostrata in maiuscolo) |

Una regola che non si legge (un codice che non lo è, una tratta senza il
secondo aeroporto) viene scartata; un tipo sconosciuto vale come città,
un'icona sconosciuta come la mosca.

### Dal dispositivo al telefono

**`0x81` Status**

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | u8 | versione del protocollo |
| 2 | 3 × u8 | versione del firmware: maggiore, minore, correzione |
| 5 | u8 | batteria in percentuale, 255 = sconosciuta |
| 6 | u8 | bit 0 = Wi-Fi collegato, bit 1 = in carica, bit 2 = mappa presente, bit 3 = scheda SD leggibile, bit 4 = la mappa in uso è quella della scheda, bit 5 = sulla scheda c'è un firmware da installare, bit 6 = il firmware sa suonare, bit 7 = il dispositivo sta per spegnere il Bluetooth perché il telefono non serve (vedi sotto) |

**`0x82` View** — che cosa serve al dispositivo in questo momento. Inviato dopo
Hello e a ogni cambiamento.

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | i32 | latitudine del centro |
| 5 | i32 | longitudine del centro |
| 9 | u16 | raggio da coprire, miglia nautiche |
| 11 | u8 | intervallo tra le fotografie, secondi; 0 = non inviare nulla (display spento); 120 = il display è spento ma gli avvisi di tratta guardano: il centro è l'utente, il raggio 15 km, e il ritmo vale anche quando la vista cambia |
| 12 | u8 | bit 0 = servono gli aerei dal telefono, bit 1 = il luogo è il telefono: al dispositivo serve la sua posizione (il centro è lì, a meno che la mappa non sia stata spostata con i tasti) |

Se il bit 0 è spento il dispositivo sta scaricando gli aerei da solo con il
Wi-Fi e il telefono non deve inviare Traffic.

**`0x83` RouteReq** — byte 1–8: nominativo di cui serve la tratta.

**`0x84` Config** — dal byte 1 in poi, tutte le impostazioni in formato TLV,
seguite dai nomi delle reti Wi-Fi salvate (le password non escono mai).
Inviato dopo Hello, ConfigGet e ConfigSet, e ogni volta che un'impostazione
cambia sul dispositivo (anche dal suo menu): l'app modifica sempre le ultime
impostazioni del dispositivo.

**`0x85` FileState** — come sta andando il file annunciato con FileBegin, o uno
che il dispositivo sta scaricando da solo.

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | 16 | nome del file |
| 17 | u32 | dimensione |
| 21 | u32 | il prossimo byte che il dispositivo aspetta |
| 25 | u32 | byte già scritti sulla scheda |
| 29 | u32 | finestra: il telefono può mandare fino a «scritti + finestra»; 0 = il dispositivo sta scaricando questo file da solo, il telefono non manda niente |
| 33 | u8 | 0 = ricevo, 1 = manca un pezzo: riprendi dal prossimo byte, 2 = fatto: il file è completo, controllato e al suo posto, 3 = il file arrivato non ha la somma annunciata (buttato), 4 = nessuna scheda, 5 = scheda piena, 6 = errore di scrittura, 7 = nome non valido, 8 = annullato, 9 = scheda occupata (un firmware in installazione, una formattazione, un altro scaricamento), 10 = nessun file in arrivo, 11 = il dispositivo non è riuscito a scaricarlo: l'elenco dei file, o il file, non è arrivato |

**`0x86` CardInfo** — la scheda SD.

| Offset | Tipo | Contenuto |
|---|---|---|
| 1 | u8 | 0 = assente, 1 = c'è ma non è FAT32 (si può formattare), 2 = pronta, 3 = smontata su richiesta |
| 2 | u32 | dimensione in MB (0 se non pronta) |
| 6 | u32 | spazio libero in MB, `0xFFFFFFFF` = non noto |
| 10 | 16 | versione del firmware che aspetta sulla scheda, vuoto se nessuno |
| 26 | u8 | quanti file seguono (al massimo 10) |
| 27 | 20 × n | file della cartella: nome (16), dimensione (u32) |
| 27 + 20 × n | u8 | quanti seguono dei file che questo firmware scarica (al massimo 6); un firmware più vecchio chiude il messaggio prima di questo byte |
| 28 + 20 × n | 27 × m | per ciascuno: nome sulla scheda (16), formato che questo firmware ne legge (u16), dimensione di quello sulla scheda (u32, 0 = non c'è), suo CRC-32 (u32), u8 con bit 0 = il CRC-32 è noto (il file ce l'ha messo il dispositivo) |

**`0x87` RouteAlerts** — le regole degli avvisi di tratta, come in
RouteAlertsSet. Mandato dopo Hello e RouteAlertsSet.

## Impostazioni (TLV)

Ogni voce è `etichetta (u8)`, `lunghezza (u8)`, `valore`. Le etichette
sconosciute si saltano. Lo stesso formato è usato per salvare le impostazioni
nella memoria del dispositivo.

| Etichetta | Valore | Significato |
|---|---|---|
| 1 | u8 | luminosità, 5–100 % |
| 2 | u16 | spegnimento del display dopo n secondi senza tasti, 0 = mai. Sempre prima che il dispositivo si spenga (tag 20): un tempo che non lo è viene accorciato dal dispositivo al più lungo tra le sue scelte che lo sia (60, 120, 300, 600, 1200), o a mai |
| 3 | u8 | intervallo di aggiornamento, 3–60 secondi |
| 4 | u8 | unità: 0 aeronautiche (km, nodi, piedi), 1 metriche, 2 nautiche |
| 5 | u8 | filtro: 0 tutti, 1 in volo, 2 sopra 20 000 piedi, 3 sotto 10 000 piedi o a terra |
| 6 | u8 | zoom, 0 (600 km) – 7 (5 km): 600, 300, 150, 75, 40, 20, 10, 5 km di larghezza. Un firmware più vecchio dei due più vicini li prende per 5 |
| 7 | u8 | luogo attivo: indice nella lista, 255 = segui il telefono |
| 8 | — | svuota la lista dei luoghi |
| 9 | i32, i32, testo | aggiunge un luogo: latitudine, longitudine, nome (1–22 byte di UTF-8, lungo quanto un nome sulla mappa). Due luoghi non tengono lo stesso nome: il dispositivo dà un numero al secondo («ROME 2»), accorciando il nome per fargli posto |
| 10 | testo | fuso orario come stringa POSIX, es. `CET-1CEST,M3.5.0,M10.5.0/3` |
| 11 | u8 | volume degli avvisi sonori in percento; 0 = muto |
| 12 | u8 | avvisi attivi, a bit: 1 = aereo che passa vicino, 2 = aereo in emergenza |
| 13 | u8 | Bluetooth: 0 = acceso solo quando il telefono serve, 1 = sempre acceso (come parte il dispositivo) |
| 14 | u16 | dopo quanti secondi senza tasti la luce del display scende a metà; 0 = mai. Sempre prima che il display si spenga (tag 2) o, con un display che non si spegne mai, che si spenga il dispositivo (tag 20): un tempo che non lo è viene accorciato dal dispositivo al più lungo tra le sue scelte che lo sia (30, 60, 120, 300), o a mai |
| 15 | u8 | lingua del dispositivo: 0 inglese, 1 italiano |
| 16 | — | svuota la lista delle reti Wi-Fi |
| 17 | u8, testo, testo | aggiunge una rete: lunghezza del nome, nome, password |
| 18 | testo | nome di una rete salvata (solo in Config) |
| 19 | testo | dimentica la rete con questo nome |
| 20 | u16 | il dispositivo si spegne da solo dopo n secondi senza tasti (il menu offre 300, 600, 900, 1200, 1800), 0 = mai. |
| 21 | u8 | di chi la mappa disegna il percorso: 0 = dell'aereo selezionato (come parte il dispositivo), 1 = quello e una scia corta per ogni altro aereo, 2 = quello e, per gli altri, punti dietro e una linea davanti (stile radar). Un valore sconosciuto vale 0 |
| 22 | u8 | le piste sulla mappa: 0 = nessuna, 1 = disegnate, 2 = disegnate, con una linea a puntini lunga 5 NM da ogni testata di quelle lunghe (come parte il dispositivo). Un valore sconosciuto vale 2 |
| 23 | u8 | la forma della terra sulla mappa, per un dispositivo che ha il rilievo sulla scheda SD: 0 = non disegnata, 1 = ombreggiata, come illuminata da nord-ovest (come parte il dispositivo), 2 = ombreggiata, e con le zone alte più chiare. Un valore sconosciuto vale 1. Un dispositivo senza il rilievo conserva il valore e disegna la terra uniforme |

L'ordine conta: per sostituire i luoghi si invia 8, poi un 9 per ogni luogo,
poi 7. Si possono salvare al massimo 6 luoghi e 5 reti.

## File per la scheda

Il telefono può scrivere un file nella cartella `pocket-radar/` della scheda:
la mappa dettagliata, un firmware nuovo. I nomi hanno da 1 a 16 caratteri tra
lettere, cifre, punto, trattino e trattino basso, e non cominciano con un punto:
nessun nome porta fuori dalla cartella.

1. Il telefono manda **FileBegin** e aspetta la risposta.
2. Il dispositivo prepara il file e risponde **FileState** «ricevo», con il
   prossimo byte che aspetta (0 per un file nuovo) e la finestra.
3. Il telefono manda **FileData** dal byte indicato in poi, senza mai superare
   «scritti + finestra». Conviene un FileData per pacchetto: MTU − 9 byte di
   file per pezzo.
4. Ogni volta che scrive un blocco sulla scheda il dispositivo manda FileState
   con i byte scritti: la finestra avanza.
5. Se arriva un pezzo che non segue l'ultimo ricevuto (uno si è perso), il
   dispositivo scarta quelli che seguono e manda **una volta** FileState
   «riprendi»: il telefono torna al prossimo byte indicato. I pezzi già
   ricevuti che arrivano di nuovo vengono ignorati.
6. Quando ha tutto il file, il dispositivo controlla il CRC-32 e solo allora gli
   dà il suo nome, sostituendo quello che c'era: FileState «fatto». Un file
   interrotto o sbagliato non tocca quello vecchio.

Se il collegamento cade, il telefono riannuncia lo stesso file (stesso nome,
dimensione e somma) e riparte dal byte che il dispositivo indica. Un file
diverso annunciato al suo posto lo sostituisce. Se il telefono non riceve
FileState per qualche secondo, riannuncia il file: il dispositivo risponde
dicendo dove è arrivato. Se il dispositivo si è riavviato risponde «nessun file
in arrivo» e il file ricomincia da capo; i pezzi rimasti a metà sulla scheda
vengono tolti all'accensione.

## I file che il dispositivo scarica

La mappa dettagliata non sta dentro l'app né dentro il firmware: è allegata
alle release del progetto, e un breve elenco dice quali file ci sono e dove
(`data/files.txt` del repository; il formato è descritto in
`firmware/components/core/include/pr/data_list.h`). Ogni riga ha il nome che il
file ha sulla scheda, la versione del suo formato, la dimensione, il CRC-32 e
l'indirizzo. Un file può esserci in più formati: ogni firmware prende quello
che legge.

CardInfo finisce con i file che questo firmware prende dall'elenco e quello che
la scheda ha di ciascuno. Un file è quello dell'elenco quando ha la stessa
dimensione e, se il dispositivo ne conosce il CRC-32, lo stesso CRC-32. Quando
non lo è, ci sono due modi di portarlo:

- **Il dispositivo ha il Wi-Fi** (Status, bit 0): il telefono manda CardAsk 7,
  e il dispositivo legge l'elenco e scarica quello che gli manca. Mentre un
  file arriva manda FileState una volta al secondo con finestra 0, stato
  «ricevo» e i byte scritti; alla fine, FileState con «fatto» o il motivo per
  cui non è riuscito. Se non c'è niente da scaricare manda un FileState con
  nome vuoto e «fatto»; se l'elenco non è arrivato, uno con nome vuoto e
  stato 11. Gli stessi messaggi partono quando lo scaricamento è chiesto dal
  menu del dispositivo.
- **Non ce l'ha**: il telefono scarica il file all'indirizzo dell'elenco, ne
  controlla dimensione e CRC-32 e lo manda come ogni altro file (qui sopra).

Il dispositivo annota dimensione e CRC-32 di ogni file che arriva intero, in
un modo o nell'altro, in `data.txt` nella sua cartella sulla scheda: è così
che distingue, e dice al telefono, un file dell'elenco da uno più vecchio
della stessa dimensione.

## Quando il Bluetooth riposa

Un collegamento aperto, anche fermo, raddoppia il consumo del dispositivo. Per
questo, se l'impostazione 13 vale 0, il dispositivo tiene il Bluetooth acceso
solo quando il telefono serve: quando il Wi-Fi non porta gli aerei, quando la
mappa segue il telefono e la sua posizione non è ancora arrivata da quando il
Wi-Fi si è collegato, mentre mostra un codice di abbinamento o ha il menu
aperto, per tre minuti dopo l'ultimo messaggio ricevuto e per cinque dopo
l'accensione.

Prima di chiudere il collegamento manda uno *Status* con il bit 7 acceso. Il
telefono non deve fare nulla: resta in attesa come quando il dispositivo è
fuori portata e si ricollega appena lo sente di nuovo. L'avviso serve solo a
dire all'utente «fa da solo» invece di «lo sto cercando».

## Chi scarica gli aerei

Il dispositivo usa il proprio Wi-Fi quando funziona, perché al telefono non
costa nulla; altrimenti chiede gli aerei al telefono accendendo il bit 0 di
View. Il telefono scarica i dati dagli stessi servizi del dispositivo, con le
stesse regole (`opendata.adsb.fi`, con `api.adsb.lol` come riserva: vedi
`firmware/components/core/include/pr/providers.h`) e le tratte da
`api.adsbdb.com/v0/callsign/{nominativo}`.
