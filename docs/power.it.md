# Consumi e batteria

[English](power.md) · **Italiano**

**Sono stime, non misure di corrente.** Il firmware misura per quanta parte del
tempo il chip dorme, a che velocità lavora e per quanto restano sveglie le
radio; i milliampere escono moltiplicando quelle quote per i valori tipici del
datasheet dell'ESP32-S3. Retroilluminazione e resto della scheda non sono
misurati: sono ipotesi. Un misuratore USB, o un multimetro in serie sul filo
3V3, trasforma la stima in una misura.

Il tempo di sonno è la somma dei sonni, cronometrati uno per uno. Le
statistiche di ESP-IDF ne contano una parte come lavoro alla massima velocità:
un core svegliato proprio mentre l'altro va a dormire conta tutto il sonno come
suo. Con il menu aperto e il Bluetooth che chiama dicevano addormentato il 72%
dove i sonni sommano il 77% (il 75% senza l'entrata e l'uscita di ognuno), e la
stima scende da 22,0 a 19,6 mA. `power` mostra entrambe le cifre.

## Il chip

Quote di tempo misurate sulla scheda con prove di 90 secondi
(`tools/dev/radarctl.py power test 90`, poi `power`), aerei aggiornati ogni 8
secondi:

| Situazione | Dorme | Stima |
|---|---|---|
| Com'era prima del risparmio (mai a riposo) | 0% | 49 mA |
| Wi-Fi, Bluetooth a riposo, display acceso | 90% | **7,7 mA** |
| Wi-Fi, Bluetooth a riposo, display a riposo | 95% | **5,2 mA** |
| Wi-Fi, Bluetooth che chiama il telefono, display acceso | 80% | 16,6 mA |
| Wi-Fi e telefono collegato in attesa, display acceso | 77% | 18,1 mA |
| Wi-Fi e telefono collegato in attesa, display a riposo | 82% | 15,2 mA |
| Fuori casa: il telefono porta gli aerei, il Wi-Fi cerca le reti conosciute | 76–84% | 20 mA nei primi minuti, **12** poi |
| Spento, dal menu o da solo | — | microampere |

### Perché il Bluetooth pesa così tanto

Con il Bluetooth acceso, che chiami il telefono o sia collegato, il chip fa
circa 30 risvegli al secondo invece di 10:

- **Il Wi-Fi si sveglia a ogni segnale** del router invece che a uno su tre:
  la radio è divisa tra i due a turni che cominciano a ogni segnale. È il modo
  in cui Espressif divide la radio, e nessuna impostazione lo cambia.
- **Il Bluetooth sveglia il chip** per ogni chiamata al telefono (una al
  secondo) e per ogni turno di un collegamento. Una sveglia desta il chip in
  tempo per ognuno, in anticipo di quanto può sbagliare l'orologio lento che
  misura il sonno. Con l'oscillatore a 136 kHz del chip era il 7% del sonno:
  90 ms svegli per ogni chiamata, 23 per ogni turno di un collegamento, ed è
  per questo che allungare l'intervallo tra i turni (da 270 ms a 1 s) non
  cambiava quasi nulla. Con l'oscillatore interno a 17,5 MHz diviso per 256,
  più stabile, la sveglia arriva 2 ms prima: 8 ms per ogni chiamata, 6 per
  ogni turno.

Il Bluetooth parte **sempre acceso**: l'app trova il dispositivo ogni volta
che la si apre, e nessuno deve chiedersi perché non lo trova. Costa circa
10 mA, tra un quinto e un terzo delle ore di batteria (le tabelle più sotto).
Chi vuole quelle ore mette *Telefono* su **Se serve** nel menu (o toglie
*Bluetooth sempre acceso* nell'app), e allora il Bluetooth è acceso solo:

- quando il Wi-Fi non porta gli aerei (fuori casa: li porta il telefono);
- quando la mappa segue il telefono e la sua posizione non è nota per il posto
  in cui si è: appena acceso, o dopo che il Wi-Fi si è collegato di nuovo
  (finché si resta sulla stessa rete Wi-Fi il dispositivo non si è mosso, e la
  posizione ricevuta resta buona);
- mentre sul display c'è un codice di abbinamento;
- mentre il menu del dispositivo è aperto: è il modo per far entrare l'app;
- per tre minuti dopo l'ultima di queste cose, o dopo l'ultimo messaggio del
  telefono;
- per cinque minuti dopo l'accensione.

Il telefono già abbinato aspetta in sottofondo e si ricollega da solo quando il
dispositivo torna a chiamare; in sottofondo può volerci un minuto (con il
telefono vero, lontano, ne sono serviti 45 secondi). Per questo l'app, quando
viene aperta o si tocca *Collega adesso*, fa un tentativo diretto: con il
telefono vero (Android 17, vicino al dispositivo) il collegamento era pronto un
secondo e mezzo dopo l'apertura dell'app.

Prima di spegnere il Bluetooth il dispositivo lo dice all'app, che scrive «Il
dispositivo fa da solo» invece di cercarlo.

### Fuori casa

Senza Wi-Fi il conto è diverso, perché la radio Wi-Fi non è collegata a
niente: il telefono porta gli aerei con un appuntamento ogni 100 ms (a 50 ms il chip
consumava 2 mA in più senza che i dati arrivassero prima), e il Wi-Fi si
accende solo per cercare le reti conosciute: spesso nei primi minuti, poi
una volta ogni tre minuti, per due secondi e mezzo. Queste prove sono fatte
con il computer al posto del telefono, a un metro: con un telefono lontano
le ripetizioni costano qualcosa in più.

### Le altre cose che contano

- **Ogni quanto si chiedono gli aerei** (*Dati ogni* nel menu): ogni richiesta
  tiene sveglio il Wi-Fi per circa un quinto di secondo (la risposta arriva
  compressa, un quarto della sua dimensione).
- **La rete**: tra una richiesta e l'altra il Wi-Fi si sveglia comunque per i
  beacon del router e per quello che gli altri dispositivi della rete mandano
  a tutti. La notte del 7 dicembre «Wi-Fi, Bluetooth a riposo, display acceso»
  ha misurato 10,4 mA invece di 7,7: il Wi-Fi è rimasto sveglio il 6% del
  tempo anche senza richieste (8,5% con una ogni 8 secondi, 6,8% ogni 30,
  sempre un quinto di secondo ciascuna). Una rete più tranquilla vale qualche
  milliampere.
- **Quanti beacon il Wi-Fi lascia passare dormendo**: oggi ne ascolta uno su
  tre. Ascoltandone uno su dieci (`try listen 10`, che non resta dopo un
  riavvio) il Wi-Fi è passato dal 4,3–4,9% del tempo sveglio al 3,3%, circa
  1 mA in meno, in tre prove da 90 secondi la notte del 7 dicembre, senza
  aerei in giro; solo con il Bluetooth a riposo, perché con il Bluetooth
  acceso il Wi-Fi si sveglia comunque a ogni beacon. Non è ancora il
  predefinito: un router può scollegare un dispositivo che ascolta troppo di
  rado, e per accorgersene servono ore.
- **Lo zoom**: nelle viste strette gli aerei si muovono di più sullo schermo e
  il display viene ridisegnato fino a cinque volte al secondo; nelle viste
  larghe, o con il cielo vuoto, una volta al secondo.
- **Il riposo del display** (*Riposo* nel menu: dopo 1, 2, 5, 10 o 20 minuti
  senza tasti, oppure mai, che è come parte): a display spento gli aerei non
  vengono più chiesti.
- **La luce abbassata** (*Attenua* nel menu: dopo 30 secondi, come parte, 1, 2
  o 5 minuti, oppure mai): dopo un po' senza toccare i tasti la
  retroilluminazione scende a metà luminosità, che per l'occhio è la metà ma
  per la batteria è un quarto della corrente. Qualsiasi tasto la riporta su (e
  fa comunque il suo lavoro); un codice di abbinamento o un aereo in emergenza
  anche.
- **Lo spegnimento da solo** (*Spegni dopo* nel menu: dopo 5, 10, 15, 20 o 30
  minuti senza tasti, oppure mai, che è come parte): un dispositivo
  dimenticato acceso in una borsa si spegne come con il tasto tenuto per tre
  secondi, e ● lo riaccende. Aspetta un firmware in installazione, un file in
  arrivo sulla scheda e un codice di abbinamento sul display. Il tempo si
  conta dall'ultimo tasto: quello che fa l'app non è un tasto.
- **Una cosa dopo l'altra**: la luce si abbassa, poi il display va a riposo,
  poi il dispositivo si spegne. L'ultima resta com'è stata scelta; una che
  viene prima si può mettere solo sui tempi più brevi (l'app mostra gli altri
  in grigio), e scegliere più breve una che viene dopo accorcia quelle prima:
  con *Spegni dopo* a 5 minuti, un *Riposo* di 10 diventa 2 e un *Attenua* di
  5 diventa 1.

## Il resto (ipotesi)

| Parte | Corrente |
|---|---|
| Retroilluminazione del display al 100% | 20–40 mA (30 nei conti) |
| Controller del display, scheda SD a riposo | 1–2 mA |
| Regolatore e LED della scheda | 3–10 mA (6 nei conti) |
| Amplificatore dell'altoparlante | quasi nulla da spento; 2 mA senza il filo SD |

La luce è comandata da un transistor sul GPIO 7 (vedi
[hardware/wiring.it.md](../hardware/wiring.it.md)): il riposo e lo spegnimento
la tolgono davvero, la luminosità al 70% dimezza il suo consumo e la luce
abbassata lo porta a un quarto. La corrente segue il quadrato della luminosità
scelta, perché l'occhio non è lineare: al 50% la luce consuma un quarto, al 70%
la metà.

## Quanto dura

Da una cella al litio si usa circa l'85% della capacità (sotto 3,4 V il
regolatore non tiene più i 3,3 V).

| Uso | Totale stimato | 1100 mAh | 2000 mAh | 3000 mAh |
|---|---|---|---|---|
| A casa con il Wi-Fi, display sempre acceso al 100% | 56 mA | 17 ore | 30 ore | 45 ore |
| Lo stesso al 70% | 41 mA | 23 ore | 42 ore | 62 ore |
| A casa, luce abbassata quasi sempre | 34 mA | 27 ore | **50 ore** | 75 ore |
| Fuori casa con il telefono, display acceso al 100% | 50 mA | 19 ore | 34 ore | 51 ore |
| Fuori casa, luce abbassata quasi sempre | 28 mA | 33 ore | 61 ore | 91 ore |
| Display a riposo, Wi-Fi | 23 mA | 40 ore | 73 ore | 110 ore |

Questo con il Bluetooth sempre acceso, come parte il dispositivo, e il
telefono collegato in attesa. Con *Telefono* su **Se serve** le righe di casa
diventano queste (fuori casa il Bluetooth è acceso comunque):

| Uso | Totale stimato | 1100 mAh | 2000 mAh | 3000 mAh |
|---|---|---|---|---|
| A casa con il Wi-Fi, display sempre acceso al 100% | 46 mA | 20 ore | 37 ore | 56 ore |
| Lo stesso al 70% | 30 mA | 31 ore | 56 ore | 84 ore |
| A casa, luce abbassata quasi sempre | 24 mA | 39 ore | **72 ore** | 108 ore |
| Display a riposo, Wi-Fi | 13 mA | 71 ore | 129 ore | 193 ore |

«Luce abbassata quasi sempre» è il dispositivo appoggiato che si guarda senza
toccarlo: la luce torna piena per mezzo minuto a ogni tasto. L'incertezza è
del 30% in più o in meno, quasi tutta nella retroilluminazione e nella
scheda.

## Cosa comprare

- **Cella LiPo 1S 3,7 V con circuito di protezione**, formato **103450**
  (10 × 34 × 50 mm, 1800–2000 mAh): sta dietro al display. La 603450
  (6 mm, 1000–1200 mAh) se deve essere più sottile; una 18650 da 3000 mAh se
  lo spessore non conta.
- **Caricatore TP4056 USB-C con protezione** (la versione con DW01 e due
  integrati, uscite `OUT+`/`OUT-`).
- **Regolatore a 3,3 V a bassa caduta, da almeno 600 mA**: il Wi-Fi ha picchi
  di 340 mA. Va bene una schedina con AP2112K-3.3, ME6211 o RT9080; non va
  bene l'AMS1117 (gli servono 4,4 V in ingresso). L'uscita va al pin 3V3 che
  funziona; il pin 5V di questa scheda non è affidabile. Per l'interruttore
  sul tasto ● serve un pin di abilitazione non collegato all'ingresso:
  l'AP2112K ce l'ha.
- Niente schede «power bank» (IP5306 e simili): sotto 50 mA si spengono da
  sole, e questo dispositivo consuma meno.
- Nessun interruttore a slitta: il tasto ● accende e spegne il regolatore, con
  un piccolo transistor PNP, tre diodi e tre resistenze.
- Due resistenze da 1 MΩ e un condensatore da 100 nF per la misura della carica
  sul GPIO 1.

Il circuito, disegnato e spiegato pezzo per pezzo, è in
[hardware/wiring.it.md](../hardware/wiring.it.md), con quello che succede
quando è collegata anche la USB. È costruito e accende il dispositivo; lo
spegnimento e la misura della batteria sono ancora da provare.

## Rifare le prove

```sh
tools/dev/radarctl.py try away on     # come fuori casa: il Wi-Fi cerca le reti e non le trova (off per tornare)
tools/dev/radarctl.py try listen 10   # il Wi-Fi ascolta un beacon su dieci invece che su tre, fino a un riavvio
tools/dev/radarctl.py power test 90   # la USB tace per 90 secondi: il chip dorme come a batteria
tools/dev/radarctl.py power           # quote di tempo, risvegli al secondo, stima, chi ha lavorato
tools/dev/radarctl.py power tasks 10  # chi tiene sveglio il processore (con la USB collegata)
tools/dev/radarctl.py power stacks    # quanta pila ogni attività non ha mai usato
```

Con un computer sulla porta USB il chip non dorme (la porta smetterebbe di
rispondere): per questo esiste `power test`.
