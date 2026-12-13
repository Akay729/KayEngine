# assets

> **Stato: assente.** Non c'è ancora codice. Il caricamento dei modelli glTF arriva in M4.

| | |
| --- | --- |
| Target CMake | `kay::assets` (previsto) |
| Dipende da | `core` |
| Librerie previste | cgltf 1.15 per il glTF, stb_image per le immagini |

## Cosa dovrà fare

Trasformare i file dei contenuti in dati pronti in memoria, senza toccare la GPU: il caricamento in memoria video spetta a [render](render.md). Così il futuro cooker potrà usare questo modulo anche su una macchina senza GPU.

- **Modelli glTF 2.0:** mesh (posizioni, normali, tangenti, coordinate UV, indici), materiali PBR metallic-roughness, riferimenti alle texture, gerarchia dei nodi.
- **Immagini:** PNG e JPEG convertite in pixel RGBA8. Nella v0.1 le texture non sono compresse, quindi il limite è 1024×1024.
- **Errori:** un file rovinato o mancante dà un errore nel log e un risultato vuoto, mai un crash.

Scheletri e animazioni del glTF restano fuori dalla v0.1: vedi [animazioni](animazioni.md).

## Cosa c'è già

Solo la lettura dei file di [core](core.md) (`kay::readBinaryFile`), su cui il modulo si appoggerà.

## Quando arriva

| Tappa | Contenuto |
| --- | --- |
| M2 (sotto-tappa M2.2) | Caricamento di PNG e JPEG con stb_image e mipmap generate sulla CPU: lo usa già il cubo con texture. Deciso il 13 dicembre 2026 |
| M4 | Caricamento glTF della stanza di prova |
| v0.2 | Cooker: texture compresse in BC7 dentro file KTX2 e mesh ottimizzate con meshoptimizer. A runtime si caricano i dati già pronti, e stb_image esce dall'engine |

## Da decidere

- La scena di prova: una stanza esportata da Blender in glTF.
