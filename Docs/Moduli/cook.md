# cook

> **Stato: completo per scene, mesh e immagini (M8.2).** `kay-cook` trasforma i sorgenti di una cartella di contenuti nei file che l'engine legge, e rifà solo ciò che è cambiato. Le texture compresse arrivano in M8.3, i pacchetti in M8.4.

| | |
| --- | --- |
| Eseguibile | `build/<preset>/bin/kay-cook` |
| Sorgente | `tools/cook/` |
| Usa | `core`, `math`, `io`, `assets`, `import` |

## A cosa serve

I programmi di grafica esportano formati comodi per loro: un glTF con dentro JPEG e PNG va decodificato, le mipmap calcolate, i triangoli riordinati. Farlo a ogni avvio costa tempo e memoria. `kay-cook` lo fa una volta, sulla macchina di chi sviluppa.

Con la [stanza di prova](sandbox.md#la-stanza-di-prova), su un Ryzen 3 5300U con la Radeon integrata "Lucienne", build `release`, 31 dicembre 2026 (mediana di tre prove):

| | Dal `.glb` | Cotta |
| --- | --- | --- |
| Lettura della scena | 573 ms | 67 ms |
| Memoria di sistema a scena letta | 356 MiB | 181 MiB |
| Memoria di sistema dopo il caricamento | 229 MiB | 98 MiB |
| Memoria video | 259,9 MiB | 267,7 MiB |
| Su disco | 60 MiB | 140 MiB |

La memoria video in più sono gli indici dei livelli di dettaglio; il disco in più sono le immagini, che fino a M8.3 non sono compresse. Quanto si guadagna nel disegno è in [render](render.md#cosa-si-disegna). Cuocere la stanza richiede 2,4 s con 8 thread e 5,5 con uno; se nulla è cambiato, 0,06 s.

## Come si usa

La build lo lancia da sola: il target `kay-content` cuoce `content/` in `content/.cooked/`. A mano:

```sh
./build/release/bin/kay-cook CONTENUTI [COTTI] [--force] [--threads N]
```

| Argomento | Effetto |
| --- | --- |
| `CONTENUTI` | La cartella dei sorgenti |
| `COTTI` | Dove scrivere; senza, `CONTENUTI/.cooked` |
| `--force` | Rifà tutto, anche ciò che è aggiornato: serve dopo un file cotto rovinato |
| `--threads N` | Quanti thread usare, da 1 a 256; senza, uno per thread della CPU |
| `--version`, `--help` | Scrive la versione, o l'elenco delle opzioni, ed esce |

Esce con 0 se tutto è cotto, 1 se qualcosa non lo è, 2 se è chiamato male.

**Cosa cuoce:**

- ogni `.gltf` e `.glb` è una scena, con un file per ogni sua mesh e per ogni sua immagine;
- ogni `.png`, `.jpg` e `.jpeg` che nessuna scena usa è un'immagine;
- i file `<nome>.lights.gltf` ([le luci salvate](import.md#salvare-le-luci)), i nomi che iniziano con un punto e tutto il resto si lasciano stare.

Per leggere ciò che ha scritto: [assets](assets.md#leggere-i-file-cotti).

## Il file `.meta`

Accanto a ogni sorgente, `stanza.glb.meta` per `stanza.glb`. Nasce alla prima cottura, e da lì in poi è di chi fa i contenuti: `kay-cook` non lo riscrive mai.

```json
{
    "version": 1,
    "guid": "0f94beb8817c40c4a1f998db70650bf4",
    "import": {
        "levelsOfDetail": true,
        "closedParts": true
    }
}
```

| Impostazione | Per | Default | Significato |
| --- | --- | --- | --- |
| `levelsOfDetail` | scene | `true` | Calcola le versioni più semplici di ogni parte |
| `closedParts` | scene | `true` | Cerca le parti che sono solidi chiusi, di cui non si disegnano le facce interne. Si spegne se la camera deve entrare in uno di quei solidi e vederne l'interno |
| `colorSpace` | immagini | `"srgb"` | `"srgb"` per i colori, `"linear"` per i dati, come le normal map. Le immagini di una scena prendono quello che il loro uso chiede |

Regole:

- **Va nel repository insieme al sorgente.** Il GUID è il nome dell'asset per l'engine: senza il `.meta` l'asset ne riceve uno nuovo.
- **Si sposta e si rinomina insieme al sorgente**, e l'asset resta lo stesso.
- **Non si copia insieme al sorgente.** Due asset con lo stesso GUID sono un errore: si cancella il `.meta` della copia, e `kay-cook` gliene dà un altro.
- Un `.meta` con un errore non si sostituisce, perché il suo GUID andrebbe perso: `kay-cook` dice cosa non va, e resta ciò che era cotto prima.

## Cosa si rifà e cosa no

- Ogni sorgente ha una chiave: l'hash dei suoi byte, dei file da cui dipende, delle impostazioni e della versione del cooker. Se è la stessa, e i file cotti ci sono, il sorgente non si legge nemmeno.
- Se un sorgente cambia, si rifanno solo le mesh e le immagini che sono davvero diverse: ognuna porta la propria chiave nell'intestazione del file.
- I file cotti che nessun sorgente usa più si cancellano. Tutto il resto della cartella non si tocca.
- Se un sorgente non si riesce a cuocere, gli altri proseguono, e di lui resta la versione di prima.
- Due cotture della stessa cartella si aspettano: tutte le cartelle di build usano la stessa `content/.cooked/`.

`content/.cooked/` non va nel repository: si può cancellare quando si vuole, e la build dopo la ricrea.

## Cosa manca

| Funzione | Quando |
| --- | --- |
| Texture compresse BC7, BC5 e BC4 | M8.3 |
| Un pacchetto solo al posto di tanti file | M8.4 |
| Cuocere mentre la sandbox gira, e ricaricare | M8.6 |
| Il lucchetto sulla cartella anche su Windows | M18 |
