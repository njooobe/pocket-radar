# La scheda SD

Lo slot sul retro del display è facoltativo: senza scheda il dispositivo
funziona uguale. Con una scheda **FAT32** inserita (collegamenti in
[hardware/wiring.md](../hardware/wiring.md)) usa quello che trova nella cartella
`pocket-radar/`:

| File | A cosa serve |
|---|---|
| `basemap.prmap` | una mappa al posto di quella interna (stesso formato, può essere più grande e più dettagliata) |
| `log.txt` | gli avvisi del firmware con data e ora: resta anche dopo lo spegnimento. Oltre 256 KB diventa `log.old` |

La cartella e il registro li crea il dispositivo. Nel menu, alla voce *Info*,
si legge se la scheda è vista e quale mappa è in uso.

Dal computer, con la scheda collegata via USB:

```sh
tools/dev/radarctl.py sd          # stato della scheda e mappa in uso
tools/dev/radarctl.py sd ls       # i file nella cartella
tools/dev/radarctl.py sd log      # le ultime righe del registro
tools/dev/radarctl.py sd eject    # prima di sfilare la scheda da acceso
```

Se la scheda viene tolta mentre il dispositivo è acceso, la mappa torna quella
interna; per riprenderla dopo averla rimessa: `sd mount`, o spegni e riaccendi.
