# Protocollo Bluetooth LE — versione 1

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
di lunghezza fissa, in UTF-8, riempiti con zeri (un carattere non va mai spezzato). Chi riceve un tipo che non conosce
lo ignora; chi riceve un messaggio più lungo del previsto ignora i byte in più:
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
| 11 | u8 | intervallo tra le fotografie, secondi; 0 = non inviare nulla (display spento) |
| 12 | u8 | bit 0 = servono gli aerei dal telefono, bit 1 = il centro segue il telefono |

Se il bit 0 è spento il dispositivo sta scaricando gli aerei da solo con il
Wi-Fi e il telefono non deve inviare Traffic.

**`0x83` RouteReq** — byte 1–8: nominativo di cui serve la tratta.

**`0x84` Config** — dal byte 1 in poi, tutte le impostazioni in formato TLV,
seguite dai nomi delle reti Wi-Fi salvate (le password non escono mai).

## Impostazioni (TLV)

Ogni voce è `etichetta (u8)`, `lunghezza (u8)`, `valore`. Le etichette
sconosciute si saltano. Lo stesso formato è usato per salvare le impostazioni
nella memoria del dispositivo.

| Etichetta | Valore | Significato |
|---|---|---|
| 1 | u8 | luminosità, 5–100 % |
| 2 | u16 | spegnimento del display dopo n secondi senza tasti, 0 = mai |
| 3 | u8 | intervallo di aggiornamento, 3–60 secondi |
| 4 | u8 | unità: 0 aeronautiche (km, nodi, piedi), 1 metriche, 2 nautiche |
| 5 | u8 | filtro: 0 tutti, 1 in volo, 2 sopra 20 000 piedi, 3 sotto 10 000 piedi o a terra |
| 6 | u8 | zoom, 0 (600 km) – 5 (20 km) |
| 7 | u8 | luogo attivo: indice nella lista, 255 = segui il telefono |
| 8 | — | svuota la lista dei luoghi |
| 9 | i32, i32, testo | aggiunge un luogo: latitudine, longitudine, nome (1–12 caratteri) |
| 10 | testo | fuso orario come stringa POSIX, es. `CET-1CEST,M3.5.0,M10.5.0/3` |
| 11 | u8 | volume degli avvisi sonori in percento; 0 = muto |
| 12 | u8 | avvisi attivi, a bit: 1 = aereo che passa vicino, 2 = aereo in emergenza |
| 13 | u8 | Bluetooth: 0 = acceso solo quando il telefono serve, 1 = sempre acceso |
| 14 | u8 | dopo quanti secondi senza tasti la luce del display scende a metà; 0 = mai |
| 16 | — | svuota la lista delle reti Wi-Fi |
| 17 | u8, testo, testo | aggiunge una rete: lunghezza del nome, nome, password |
| 18 | testo | nome di una rete salvata (solo in Config) |
| 19 | testo | dimentica la rete con questo nome |

L'ordine conta: per sostituire i luoghi si invia 8, poi un 9 per ogni luogo,
poi 7. Si possono salvare al massimo 6 luoghi e 5 reti.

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
