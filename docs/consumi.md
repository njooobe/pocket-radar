# Consumi e batteria

**Sono stime, non misure di corrente.** Il firmware misura per quanta parte del
tempo il chip dorme, a che velocità lavora e per quanto restano sveglie le
radio; i milliampere escono moltiplicando quelle quote per i valori tipici del
datasheet dell'ESP32-S3. Retroilluminazione e resto della scheda non sono
misurati: sono ipotesi. Un misuratore USB, o un multimetro in serie sul filo
3V3, trasforma la stima in una misura.

## Il chip

Quote di tempo misurate sulla scheda con prove di 60–240 secondi
(`tools/dev/radarctl.py power test 90`, poi `power`), aerei aggiornati ogni 8
secondi:

| Situazione | Dorme | Stima |
|---|---|---|
| Com'era prima del risparmio (mai a riposo) | 0% | 49 mA |
| Wi-Fi, Bluetooth a riposo, display acceso | 86% | **11 mA** |
| Wi-Fi, Bluetooth a riposo, display a riposo | 90% | **9 mA** |
| Wi-Fi e telefono collegato in attesa, display acceso | 70–72% | 22–23 mA |
| Wi-Fi e telefono collegato in attesa, display a riposo | 73–75% | 21 mA |
| Solo telefono (fuori casa, senza Wi-Fi) | non misurato | attorno a 20–25 mA |
| Spento dal menu | — | microampere |

### Perché il Bluetooth pesa così tanto

Con un telefono collegato il chip fa 31 risvegli al secondo invece di 10: il
collegamento Bluetooth sveglia la radio a ogni appuntamento con il telefono
(e resta sveglia 20–60 ms ogni volta), e finché c'è un collegamento il Wi-Fi
deve svegliarsi a ogni segnale del router invece che a uno su tre. Allungare
l'intervallo tra gli appuntamenti (da 270 ms a 1 s) non cambia quasi nulla.

Per questo il Bluetooth è acceso **solo quando serve il telefono**:

- quando il Wi-Fi non porta gli aerei (fuori casa: li porta il telefono);
- quando la mappa segue la posizione del telefono;
- mentre sul display c'è un codice di abbinamento;
- mentre il menu del dispositivo è aperto: è il modo per far entrare l'app;
- per tre minuti dopo l'ultima di queste cose, o dopo l'ultimo messaggio del
  telefono;
- per cinque minuti dopo l'accensione.

Il telefono già abbinato aspetta in sottofondo e si ricollega da solo quando il
dispositivo torna a chiamare; può volerci da qualche secondo a un minuto. Chi
preferisce il collegamento sempre pronto mette *Telefono* su **Sempre** nel
menu (o *Bluetooth sempre acceso* nell'app): costa circa 11 mA in più.

### Le altre cose che contano

- **Ogni quanto si chiedono gli aerei** (*Dati ogni* nel menu): ogni richiesta
  tiene sveglio il Wi-Fi per qualche decimo di secondo.
- **Lo zoom**: nelle viste strette gli aerei si muovono di più sullo schermo e
  il display viene ridisegnato fino a cinque volte al secondo; nelle viste
  larghe, o con il cielo vuoto, una volta al secondo.
- **Il riposo del display** (*Riposo* nel menu): a display spento gli aerei
  non vengono più chiesti.

## Il resto (ipotesi)

| Parte | Corrente |
|---|---|
| Retroilluminazione del display al 100% | 20–40 mA (30 nei conti) |
| Controller del display, scheda SD a riposo | 1–2 mA |
| Regolatore e LED della scheda | 3–10 mA (6 nei conti) |
| Amplificatore dell'altoparlante | quasi nulla da spento; 2 mA senza il filo SD |

Oggi il pin LED del display è collegato fisso a 3V3: **la luce resta accesa
anche con il display a riposo e a dispositivo spento**. Con il transistor sul
GPIO 7 (vedi [hardware/wiring.md](../hardware/wiring.md)) il riposo e lo
spegnimento la tolgono davvero, e la luminosità al 70% dimezza il suo
consumo: è la modifica che conta di più.

## Quanto dura

Da una cella al litio si usa circa l'85% della capacità (sotto 3,4 V il
regolatore non tiene più i 3,3 V).

| Uso | Totale stimato | 1100 mAh | 2000 mAh | 3000 mAh |
|---|---|---|---|---|
| A casa con il Wi-Fi, display sempre acceso al 100% | 49 mA | 19 ore | 35 ore | 52 ore |
| Lo stesso al 70% (serve il transistor) | 33 mA | 28 ore | 51 ore | 77 ore |
| Fuori casa con il telefono, display acceso al 100% | 60 mA | 16 ore | 28 ore | 42 ore |
| Display a riposo, Wi-Fi (serve il transistor) | 17 mA | 55 ore | 100 ore | 150 ore |
| Display a riposo senza transistor (luce accesa) | 46 mA | 20 ore | 37 ore | 55 ore |

L'incertezza è del 30% in più o in meno, quasi tutta nella retroilluminazione
e nella scheda.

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
  funziona; il pin 5V di questa scheda non è affidabile.
- Niente schede «power bank» (IP5306 e simili): sotto 50 mA si spengono da
  sole, e questo dispositivo consuma meno.
- Un interruttore sul positivo della batteria, tra caricatore e regolatore.
- Due resistenze da 100 kΩ per la misura della carica sul GPIO 1.

Con la batteria collegata al pin 3V3, quando si attacca anche la USB i due
regolatori lavorano in parallelo: per programmare la scheda conviene spegnere
l'interruttore della batteria.

## Rifare le prove

```sh
tools/dev/radarctl.py power test 90   # la USB tace per 90 secondi: il chip dorme come a batteria
tools/dev/radarctl.py power           # quote di tempo, risvegli al secondo, stima, chi ha lavorato
tools/dev/radarctl.py power tasks 10  # chi tiene sveglio il processore (con la USB collegata)
```

Con un computer sulla porta USB il chip non dorme (la porta smetterebbe di
rispondere): per questo esiste `power test`.
