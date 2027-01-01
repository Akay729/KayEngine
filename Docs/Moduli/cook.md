# cook

> **Stato: completo per scene, mesh e texture (M8.2, M8.3), con il pacchetto (M8.4) e la ricarica mentre la sandbox gira (M8.6), e per i livelli (M12.3).** `kay-cook` trasforma i sorgenti di una cartella di contenuti nei file che l'engine legge, e rifà solo ciò che è cambiato.

| | |
| --- | --- |
| Eseguibile | `build/<preset>/bin/kay-cook` |
| Sorgente | `tools/cook/` |
| Usa | `core`, `math`, `io`, `assets`, `scene`, `physics`, `import` |

## A cosa serve

I programmi di grafica esportano formati comodi per loro: un glTF con dentro JPEG e PNG va decodificato, le mipmap calcolate, le texture compresse, i triangoli riordinati. Farlo a ogni avvio costa tempo e memoria. `kay-cook` lo fa una volta, sulla macchina di chi sviluppa.

Con la [stanza di prova](sandbox.md#la-stanza-di-prova), su un Ryzen 3 5300U con la Radeon integrata "Lucienne", build `release`, 31 dicembre 2026 (mediana di tre prove):

| | Dal `.glb` | Cotta |
| --- | --- | --- |
| Lettura della scena | 573 ms | 57 ms |
| Copia sulla GPU | 66 ms | 52 ms |
| Memoria di sistema a scena letta | 356 MiB | 132 MiB |
| Memoria di sistema dopo il caricamento | 229 MiB | 93 MiB |
| Memoria video | 259,9 MiB | 210,7 MiB |
| di cui le texture | 144 MiB | 88 MiB |
| Lato massimo delle texture | 1024 pixel | 2048 pixel |
| Su disco | 60 MiB | 67 MiB |

Le texture cotte hanno fino a quattro volte i pixel di quelle lette dal `.glb`, e occupano meno. L'immagine ha un PSNR di 49 dB rispetto a quella letta dal `.glb`. Quanto si guadagna nel disegno con i livelli di dettaglio è in [render](render.md#cosa-si-disegna).

Cuocere la stanza richiede 9,3 s con 8 thread, quasi tutti per comprimere in BC7 (3,4 s con `compressTextures` spenta); se nulla è cambiato, 0,06 s. Le forme per la fisica, arrivate dopo queste misure, aggiungono 0,4 s di un thread e meno di 1 MiB.

**Le stesse immagini, con e senza compressione** (stessa macchina e stesso giorno, tre prove alternate da due camere, 1280×720):

| | RGBA8, lato 1024 | BC, lato 2048 | BC, `r.textureMaxSize=1024` |
| --- | --- | --- | --- |
| Lettura | 94 ms | 57 ms | 44 ms |
| Copia sulla GPU | 68–84 ms | 52–54 ms | 33–36 ms |
| Memoria delle texture | 144 MiB | 88 MiB | 38 MiB |
| Frame della GPU | 7,70 e 7,90 ms | 7,64 e 7,68 ms | 7,57 e 7,68 ms |
| Su disco | 65 MiB | 67 MiB | 67 MiB |

## Come si usa

La build lo lancia da sola: il target `kay-content` cuoce `content/` in `content/.cooked/` e ne fa il pacchetto `content/.cooked/content.kpak`. A mano:

```sh
./build/release/bin/kay-cook CONTENUTI [COTTI] [--package FILE] [--force] [--threads N]
./build/release/bin/kay-cook import-level CONTENUTI SCENA [LIVELLO] [--force]
```

Il secondo fa [un livello da un glTF](#i-livelli). Del primo:

| Argomento | Effetto |
| --- | --- |
| `CONTENUTI` | La cartella dei sorgenti |
| `COTTI` | Dove scrivere; senza, `CONTENUTI/.cooked` |
| `--package FILE` | Mette tutto anche in un [pacchetto](#il-pacchetto) |
| `--force` | Rifà tutto, anche ciò che è aggiornato: serve dopo un file cotto rovinato |
| `--threads N` | Quanti thread usare, da 1 a 256; senza, uno per thread della CPU |
| `--version`, `--help` | Scrive la versione, o l'elenco delle opzioni, ed esce |

Esce con 0 se tutto è cotto, 1 se qualcosa non lo è, 2 se è chiamato male.

**Cosa cuoce:**

- ogni `.gltf` e `.glb` è una scena, con un file per ogni sua immagine e due per ogni sua mesh: ciò che si disegna e [le sue forme per la fisica](import.md#le-forme-per-la-fisica). Le [celle e i portali](import.md#celle-e-portali) di un livello stanno nel file della scena; se uno è sbagliato, per esempio un portale verso una cella che non c'è, la scena non si cuoce. Lo stesso per una [forma di collisione fatta a mano](import.md#forme-di-collisione-fatte-a-mano);
- ogni `.level.json` è un [livello](#i-livelli);
- ogni `.png`, `.jpg` e `.jpeg` che nessuna scena usa è un'immagine;
- ogni `.wav` e ogni `.ogg` è un [suono](audio.md#i-suoni), che l'engine legge com'è. Va nel pacchetto come i `.json` qui sotto. `kay-cook` lo decodifica fino in fondo, e se l'engine non lo può suonare (il file è rovinato, ha più di due canali, dura più di un'ora) conta tra i falliti e resta fuori: l'errore si vede nella build e non nel gioco;
- ogni `.sounds.json` è un file di [eventi sonori](audio.md#il-file-degli-eventi), che va nel pacchetto com'è. Se ha un errore, se uno dei suoi suoni non c'è, o se dura più di 60 secondi e l'evento non ha `"streams": true`, conta tra i falliti e resta fuori;
- ogni altro `.json` è un file di dati, che l'engine legge com'è: per esempio [i collegamenti dei tasti](game.md#il-file-dei-collegamenti). Va nel pacchetto al suo percorso, senza `.meta` e senza un posto nell'indice. Se non è JSON valido conta tra i falliti e resta fuori;
- i file `<nome>.lights.gltf` ([le luci salvate](import.md#salvare-le-luci)), i nomi che iniziano con un punto e tutto il resto si lasciano stare.

Per leggere ciò che ha scritto: [assets](assets.md#leggere-i-file-cotti).

## I livelli

Un [livello](scene.md#il-livello) dice dove stanno le mesh dei suoi glTF. La prima volta si fa da uno di questi:

```sh
./build/release/bin/kay-cook import-level content scenes/shapespark-example-room.glb levels/room.level.json
```

- Prende i nodi del glTF, con ciò che dice il suo `.meta` (che cosa si può spostare, e quanto pesa) e con le luci del file `<nome>.lights.gltf` accanto, se c'è. Senza il terzo argomento scrive in `levels/<nome>.level.json`.
- **Da lì in poi la disposizione sta nel livello.** Le modifiche alle mesh e ai materiali del glTF arrivano ancora; quelle ai suoi nodi no. Con `--force` il livello si rifà da capo, e ciò che qualcuno ci ha cambiato si perde: senza, `kay-cook` si rifiuta.
- **Cuocerlo** è rapido, perché non contiene mesh: un file `.klevel` da 98 KiB per i 939 nodi del livello di prova. Si rifà quando cambia lui o uno dei suoi modelli.
- **Se un suo modello non c'è**, per esempio perché la stanza non è stata scaricata, il livello resta fuori con un avviso, e la cottura riesce lo stesso. Se invece il modello c'è ma non ha più una delle mesh, è un errore, e il log dice quale nodo la usa.
- Il suo `.meta` contiene solo il GUID.

## Le UV delle lightmap

Gli oggetti fermi di un livello prendono la luce da una [lightmap](bake.md), e per questo ogni loro mesh deve avere un posto per ogni punto della sua superficie. `kay-cook` lo prepara mentre cuoce la scena:

- **Legge prima i livelli**, e prepara solo le mesh che uno di loro illumina, alla densità più fine che qualcuno chiede ([come la decide il livello](scene.md#le-lightmap-di-un-livello)).
- **Cambiare la densità di un oggetto rifà solo la sua mesh.** Spostarlo o girarlo non rifà niente.
- **Le seconde UV del glTF** (`TEXCOORD_1`) si usano se sono buone: dentro il quadrato, senza pezzi uno sopra l'altro e con abbastanza spazio tra loro. Altrimenti il log dice perché no, e le UV le fa [xatlas](import.md#stendere-una-mesh-per-le-lightmap). Nella stanza di prova nessuna mesh le ha buone.
- **Quanto costa:** rifare da zero tutti i contenuti dura 23 s in `release` (Ryzen 3 5300U), quasi tutti per la stanza. Poi ogni mesh si rifà solo se cambia.

## Le lightmap

Se accanto a un livello c'è il file `.lightmaps` che ha scritto [`kay-bake`](bake.md#calcolare-un-livello), `kay-cook` lo mette tra i file cotti del livello: un elenco (`.klightmaps`) che dice dove sta la luce di ogni oggetto, e due immagini per pagina. Le sonde vanno in due file a parte (`.klightprobes` per la luce, `.kreflections` per i riflessi, con un'immagine per sonda), che si riscrivono solo se cambiano. Senza quel file il livello si cuoce lo stesso.

- **Un oggetto la cui mesh è cambiata dopo il calcolo resta senza lightmap**, e così uno nuovo: un avviso dice quanti sono.
- Un file `.lightmaps` rovinato è un errore, e del livello resta la versione di prima.

## Mentre la sandbox gira

Con `--content cooked`, il default in `debug` e `profile`, la sandbox osserva `content/`: quando si salva un sorgente lancia `kay-cook` e mostra ciò che è cambiato, senza riavviarsi ([come funziona](sandbox.md#la-ricarica-dei-contenuti)). Lancia `kay-cook` su tutta la cartella, non sul solo file salvato: ciò che non è cambiato costa 0,06 s in tutto, e un'immagine 2048×2048 della stanza 1,2 s in `release` e 1,8 in `debug` (Ryzen 3 5300U).

Il pacchetto non si rifà: lo fa la build, quando la si lancia.

## Il pacchetto

Con `--package FILE` l'indice e tutti i file cotti finiscono anche in un file solo, un [pacchetto](io.md#i-pacchetti) da montare al posto della cartella dei contenuti:

- I percorsi sono gli stessi della cartella (`.cooked/index.json`, `.cooked/<guid>.kmesh`), quindi il codice che carica non cambia.
- I file stanno nell'ordine in cui una scena li legge: la scena, le sue mesh, le loro forme, le sue immagini.
- I file di dati (`.json`) e i suoni (`.wav`, `.ogg`) sono al loro percorso, come `input/default.json` e `sounds/bell.wav`.
- Si rifà solo se l'indice o i file di dati sono cambiati, o con `--force`.
- Con il pacchetto un programma non ha bisogno dei sorgenti, né del modulo `import`: lo prova [kay-package-check](io.md#misurare-la-lettura).

Per la stanza sono 98 file in 64,0 MiB, contro i 66,8 della cartella, scritti in circa 4 secondi. Leggerla dal pacchetto o dalla cartella richiede lo stesso tempo (`release`, 31 dicembre 2026): 58 e 56 ms con i file già in memoria (mediana di 15), 73 e 73 ms dal disco, un SSD NVMe (mediana di 8). Il pacchetto conviene con la [lettura asincrona](io.md#leggere-senza-aspettare), che dal disco impiega 72 ms invece dei 110 della cartella.

## Il file `.meta`

Accanto a ogni sorgente, `stanza.glb.meta` per `stanza.glb`. Nasce alla prima cottura, e da lì in poi è di chi fa i contenuti: `kay-cook` non lo riscrive mai.

```json
{
    "version": 1,
    "guid": "0f94beb8817c40c4a1f998db70650bf4",
    "import": {
        "levelsOfDetail": true,
        "closedParts": true,
        "compressTextures": true,
        "textureReduction": 0.0
    }
}
```

| Impostazione | Per | Default | Significato |
| --- | --- | --- | --- |
| `levelsOfDetail` | scene | `true` | Calcola le versioni più semplici di ogni parte |
| `closedParts` | scene | `true` | Cerca le parti che sono solidi chiusi, di cui non si disegnano le facce interne. Si spegne se la camera deve entrare in uno di quei solidi e vederne l'interno |
| `use` | immagini | `"colorAndAlpha"` | Ciò che gli shader leggono nell'immagine: `"color"`, `"colorAndAlpha"`, `"data"`, `"normals"` o `"mask"`. Decide il formato e come si fanno le mipmap ([tabella](import.md#preparare-una-texture)). Per le immagini di una scena lo dicono i materiali |
| `compressTextures` | scene e immagini | `true` | Comprime le texture nei formati BC. Spenta, restano RGBA8 con il lato fino a 1024: serve a confrontare |
| `textureReduction` | scene e immagini | `0` | Da 0 a 10: file più piccoli in cambio di qualità, e una cottura 15 volte più lunga ([quanto](import.md#preparare-una-texture)) |
| `transparentMaterials` | scene | assente | Materiali da rendere trasparenti anche se il file li dichiara opachi: il nome e l'alpha, da 0 a 1. Per i file che non si possono correggere alla fonte |
| `movableObjects` | scene | assente | Gli oggetti che la fisica può muovere: il nome del nodo e il peso in chilogrammi, da 0,01 a 50.000. Vale per tutti i nodi con quel nome |
| `attachedObjects` | scene | assente | I nodi che seguono un altro nodo, come una pianta il suo vaso: il nome dell'uno e dell'altro, ciascuno di un nodo solo |
| `surfaces` | scene | assente | Di che cosa sono fatti i materiali, per i passi e gli urti: il nome del materiale e quello della [superficie](fisica.md#le-superfici), come `"wood"` |

Le ultime quattro si scrivono a mano, e `kay-cook` si ferma con un errore se la scena non ha un nodo o un materiale con quel nome. La stanza di prova le usa tutte, il livello le ultime:

```json
"transparentMaterials": { "Window glass": 0.1, "Glass table": 0.42 },
"movableObjects": { "__chair01__01": 7, "Pot": 12 },
"attachedObjects": { "Plant_01": "Pot" },
"surfaces": { "Floor": "wood", "Rug": "carpet" }
```

Valgono per i file cotti: letta dal sorgente (`--content source`, o una scena data per percorso), la stanza ha i vetri opachi e le sedie ferme.

Regole:

- **Va nel repository insieme al sorgente.** Il GUID è il nome dell'asset per l'engine: senza il `.meta` l'asset ne riceve uno nuovo.
- **Si sposta e si rinomina insieme al sorgente**, e l'asset resta lo stesso.
- **Non si copia insieme al sorgente.** Due asset con lo stesso GUID sono un errore: si cancella il `.meta` della copia, e `kay-cook` gliene dà un altro.
- Un `.meta` con un errore non si sostituisce, perché il suo GUID andrebbe perso: `kay-cook` dice cosa non va, e resta ciò che era cotto prima.

## Cosa si rifà e cosa no

- Ogni sorgente ha una chiave: l'hash dei suoi byte, dei file da cui dipende, delle impostazioni e della versione del cooker. Se è la stessa, e i file cotti ci sono, il sorgente non si legge nemmeno.
- La chiave di una scena comprende ciò che i livelli chiedono alle sue mesh per le lightmap: se un livello cambia solo in altro, la scena resta com'è.
- Se un sorgente cambia, si rifanno solo le mesh e le immagini che sono davvero diverse: ognuna porta la propria chiave nel file, tra i primi byte.
- I file cotti che nessun sorgente usa più si cancellano. Tutto il resto della cartella non si tocca.
- Se un sorgente non si riesce a cuocere, gli altri proseguono, e di lui resta la versione di prima.
- Due cotture della stessa cartella si aspettano: tutte le cartelle di build usano la stessa `content/.cooked/`.

`content/.cooked/` non va nel repository: si può cancellare quando si vuole, e la build dopo la ricrea.

## Cosa manca

| Funzione | Quando |
| --- | --- |
| Il lucchetto sulla cartella anche su Windows | M18 |
