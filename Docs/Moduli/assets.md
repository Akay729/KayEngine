# assets

> **Stato: parziale.** Carica le immagini PNG e JPEG e ne genera le mipmap; crea il cubo di prova. Il caricamento dei modelli glTF arriva in M4.

| | |
| --- | --- |
| Target CMake | `kay::assets` (porta con sé `kay::core`) |
| Header | `#include "kay/assets/Image.h"`; `kay/assets/Mesh.h` per le mesh |
| Namespace | `kay::assets` |
| Dipende da | `core` |
| Librerie | stb_image 2.34 (commit `6b5799b`); cgltf 1.15 arriverà con il glTF |

## A cosa serve

Trasforma i file dei contenuti in dati pronti in memoria, senza toccare la GPU: il caricamento in memoria video spetta a [rhi](rhi.md) e, da M4, a [render](render.md), che caricherà mesh e materiali. Così il futuro cooker potrà usare questo modulo anche su una macchina senza GPU.

## Cosa fa già

- **Immagini PNG e JPEG**, i formati del glTF, convertite in pixel RGBA8 qualunque sia il formato del file (scala di grigi, palette, 16 bit per canale, senza alfa).
- **Mipmap generate sulla CPU**, con un filtro box. Per le immagini di colore (sRGB) la media si fa in spazio lineare, come la farebbe la GPU: la media di un pixel nero e uno bianco è 188, non 128.
- **Limite della v0.1:** un'immagine con un lato oltre 1024 pixel perde i livelli più grandi, con un avviso nel log. Nella v0.1 le texture non sono compresse, e 1024×1024 è il limite deciso per la memoria video della GPU minima ([ARCHITECTURE.md §5](../../ARCHITECTURE.md#5-rendering-della-v01)).
- **Errori:** un file mancante o rovinato dà un errore nel log e `std::nullopt`, mai un crash.
- **Mesh:** il formato dei vertici che gli shader leggono (`MeshVertex`) e un cubo generato dal codice (`makeCube`), per la sandbox e i test. Le mesh dei file glTF arrivano in M4.

## Come si usa

### Caricare un'immagine

```cpp
#include "kay/assets/Image.h"

std::optional<kay::assets::Image> image = kay::assets::loadImage(basePath / "content" / "textures" / "legno.png");
if (!image)
{
    return false; // il motivo è già nel log
}
kay::logInfo("{}x{}, {} livelli", image->width, image->height, image->levels.size());
```

Per caricarla sulla GPU, un livello alla volta (vedi [rhi](rhi.md#texture)):

```cpp
kay::rhi::TextureDesc desc;
desc.width = image->width;
desc.height = image->height;
desc.mipLevels = static_cast<kay::u32>(image->levels.size());
desc.format = kay::rhi::Format::Rgba8Srgb; // Rgba8Unorm per le immagini di dati
desc.debugName = "Legno";
const kay::rhi::TextureHandle texture = device->createTexture(desc);
for (kay::u32 level = 0; level < desc.mipLevels; ++level)
{
    if (!device->uploadTexture(texture, level, image->levelPixels(level)))
    {
        return false;
    }
}
```

### Opzioni

| Campo di `ImageLoadOptions` | Default | Significato |
| --- | --- | --- |
| `colorSpace` | `ColorSpace::Srgb` | `Srgb` per i colori (albedo, interfaccia); `Linear` per i dati (normal map, rugosità, maschere), che si mediano così come sono |
| `generateMips` | `true` | Genera tutti i livelli fino a 1×1; con `false` l'immagine ha solo il livello 0 |
| `maxSize` | `kMaxImageSize` (1024) | Lato massimo; oltre, si scartano i livelli più grandi |

Lo spazio colore va scelto in base al contenuto, non al file: una normal map salvata come PNG è `Linear`, e sulla GPU diventa una texture `Rgba8Unorm`.

### L'immagine in memoria

| Campo di `Image` | Contenuto |
| --- | --- |
| `width`, `height` | Dimensioni del livello 0 |
| `colorSpace` | Quello delle opzioni |
| `levels` | Un `ImageLevel` per livello, dal più grande: larghezza, altezza, posizione (`offset`) e dimensione (`size`) in byte dentro `pixels` |
| `pixels` | Tutti i livelli uno dopo l'altro, in RGBA8, righe dall'alto, senza spazi tra le righe |

`levelPixels(livello)` restituisce i byte di un livello. Ogni livello dimezza il precedente, arrotondando per difetto e mai sotto 1: un'immagine 16×8 ha i livelli 16×8, 8×4, 4×2, 2×1 e 1×1. `mipLevelCount(larghezza, altezza)` dice quanti sono.

### Altre funzioni

- `decodeImage(byte, nome, opzioni)` decodifica un file già in memoria; il nome serve solo al log.
- `imageFromPixels(larghezza, altezza, pixel, nome, opzioni)` costruisce un'immagine da pixel RGBA8 già pronti, per esempio generati dal programma, e applica le opzioni.
- `generateMips(image)` ricostruisce tutti i livelli a partire dal livello 0.

### Mesh

```cpp
#include "kay/assets/Mesh.h"

const kay::assets::Mesh cube = kay::assets::makeCube(1.0f); // lato di 1 m, centrato nell'origine
// cube.vertices: 24 MeshVertex; cube.indices: 36 indici a 16 bit
```

| Campo di `MeshVertex` | Contenuto |
| --- | --- |
| `position` | Metri, nello spazio dell'oggetto: destrorso, Y in alto |
| `normal` | Lunghezza 1 |
| `uv` | (0, 0) è l'angolo in alto a sinistra dell'immagine |

- Un vertice occupa 32 byte senza spazi, lo stesso layout che gli shader leggono dal buffer (`Vertex` in `shaders/mesh.slang`): il buffer dei vertici si carica così com'è, con `std::as_bytes(std::span(mesh.vertices))`.
- Le facce davanti sono in senso antiorario viste da fuori, come in glTF.
- Nel cubo ogni faccia ha i suoi quattro vertici, quindi la sua normale e l'intera texture, dritta vista da fuori. Le facce di sopra e di sotto sono dritte guardandole dal davanti (+Z).

## Regole

- `assets` non conosce la GPU: niente Vulkan, niente `rhi`.
- Le funzioni si possono chiamare da qualsiasi thread, su immagini diverse.
- stb_image decodifica dati non fidati con codice scritto in C: va bene per i contenuti del gioco, non per file scaricati da fonti sconosciute. Nella v0.2 il cooker lo toglie dal runtime.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Modelli glTF 2.0 | M4 | Mesh (posizioni, normali, tangenti, UV, indici), materiali PBR metallic-roughness, riferimenti alle texture, gerarchia dei nodi; con cgltf 1.15. Scheletri e animazioni restano fuori dalla v0.1: vedi [animazioni](animazioni.md) |
| Cooker | v0.2 | Texture compresse in BC7 dentro file KTX2, mesh ottimizzate con meshoptimizer. A runtime si caricano i dati già pronti, e stb_image esce dall'engine |

## Da decidere

- La scena di prova di M4: una stanza esportata da Blender in glTF.
