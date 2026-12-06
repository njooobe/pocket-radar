# Consumi e batteria

**Sono stime, non misure di corrente.** Il firmware misura per quanta parte del
tempo il chip dorme, a che velocità lavora e per quanto restano sveglie le
radio (`tools/dev/radarctl.py power test 60`, poi `power`); i milliampere
escono moltiplicando quelle quote per i valori tipici del datasheet
dell'ESP32-S3. Retroilluminazione e resto della scheda non sono misurati: sono
ipotesi. Un misuratore USB o un multimetro in serie sul filo 3V3 trasforma la
stima in una misura.

## Il chip (misurato come quote di tempo)

| Situazione | Dorme | Stima |
|---|---|---|
| Senza risparmio (com'era prima) | 0% | 49 mA |
| Wi-Fi, telefono collegato in attesa, display acceso | 70–72% | 22–23 mA |
| Wi-Fi, telefono collegato in attesa, display a riposo | 73–75% | 21 mA |
| Wi-Fi, **Bluetooth spento**, display a riposo | 88% | 10 mA |
| Solo telefono (senza Wi-Fi) | non misurato | simile al Wi-Fi con telefono |
| Spento dal menu | — | microampere |

Il Bluetooth costa più di metà del consumo del chip: con un telefono collegato
il Wi-Fi si sveglia a ogni segnale del router (10 volte al secondo invece di
3) e il chip fa 31 risvegli al secondo invece di 10. Allungare il ritmo del
collegamento (da 270 ms a 1 s) non cambia quasi nulla. Una voce di menu per
tenere il Bluetooth spento quando basta il Wi-Fi è il prossimo passo.

## Il resto (ipotesi)

| Parte | Corrente |
|---|---|
| Retroilluminazione del display al 100% | 20–40 mA (30 nei conti) |
| Controller del display, scheda SD a riposo | 1–2 mA |
| Regolatore e LED della scheda | 3–10 mA |

Oggi il pin LED del display è collegato fisso a 3V3: la luce resta accesa
anche con il display a riposo e a dispositivo spento. Con il transistor sul
GPIO 7 (vedi [hardware/wiring.md](../hardware/wiring.md)) il riposo e lo
spegnimento la tolgono davvero, ed è la modifica che conta di più.

## Quanto dura

Totale con display acceso e Bluetooth: circa 22 + 30 + 8 = **60 mA**.
Da una cella al litio si usa circa l'85% della capacità.

| Batteria | Display sempre acceso | Display a riposo (con il transistor) |
|---|---|---|
| 1000–1200 mAh (603450) | 14–17 ore | circa 30 ore |
| 1800–2000 mAh (103450) | 25–28 ore | circa 55 ore |
| 3000 mAh (18650) | circa 42 ore | circa 85 ore |

## Cosa comprare

- **Cella LiPo 1S 3,7 V con protezione**, formato 103450 (10×34×50 mm,
  1800–2000 mAh); la 603450 se deve essere più sottile.
- **Caricatore TP4056 USB-C con protezione** (la versione con DW01).
- **Regolatore a 3,3 V a bassa caduta da almeno 600 mA** (il Wi-Fi ha picchi
  di 340 mA), collegato al pin 3V3 che funziona. Il pin 5V di questa scheda
  non è affidabile.
- Niente schede «power bank» (IP5306 e simili): sotto 50 mA si spengono da sole.
- Un interruttore sul positivo della batteria.
- Due resistenze da 100 kΩ per la misura della carica sul GPIO 1.
