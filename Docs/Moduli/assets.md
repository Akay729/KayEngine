# assets

> **Stato: parziale.** Carica le scene glTF 2.0 (da M4.1): mesh con tangenti, materiali PBR, immagini, nodi e luci. Carica le immagini PNG e JPEG e ne genera le mipmap; crea il cubo di prova. Manca il cooker, che arriva nella v0.2.

| | |
| --- | --- |
| Target CMake | `kay::assets` (porta con sé `kay::core`) |
| Header | `#include "kay/assets/Image.h"`; `kay/assets/Mesh.h` per le mesh; `kay/assets/SceneAsset.h` per le scene glTF |
| Namespace | `kay::assets` |
| Dipende da | `core` |
| Librerie | stb_image 2.34 (commit `6b5799b`), cgltf 1.15 |

## A cosa serve

Trasforma i file dei contenuti in dati pronti in memoria, senza toccare la GPU: il caricamento in memoria video spetta a [rhi](rhi.md) e, da M4, a [render](render.md), che caricherà mesh e materiali. Così il futuro cooker potrà usare questo modulo anche su una macchina senza GPU.

## Cosa fa già

- **Immagini PNG e JPEG**, i formati del glTF, convertite in pixel RGBA8 qualunque sia il formato del file (scala di grigi, palette, 16 bit per canale, senza alfa).
- **Mipmap generate sulla CPU**, con un filtro box. Per le immagini di colore (sRGB) la media si fa in spazio lineare, come la farebbe la GPU: la media di un pixel nero e uno bianco è 188, non 128.
- **Limite della v0.1:** un'immagine con un lato oltre 1024 pixel perde i livelli più grandi, con un avviso nel log. Nella v0.1 le texture non sono compresse, e 1024×1024 è il limite deciso per la memoria video della GPU minima ([ARCHITECTURE.md §5](../../ARCHITECTURE.md#5-rendering-della-v01)).
- **Errori:** un file mancante o rovinato dà un errore nel log e `std::nullopt`, mai un crash.
- **Scene glTF 2.0** (`loadGltf`), da file `.gltf` con i buffer e le immagini accanto o da file `.glb`: le mesh con posizioni, normali, tangenti, uv e indici a 32 bit; i materiali PBR metallic-roughness con fattori e texture; le immagini, nello spazio colore che il loro uso chiede; i nodi con le trasformazioni; le luci di `KHR_lights_punctual`. Il risultato è una `SceneAsset`, tutta in memoria della CPU.
- **Mesh:** il formato dei vertici che gli shader leggono (`MeshVertex`, 48 byte, con la tangente) e un cubo generato dal codice (`makeCube`), per la sandbox e i test.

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

### Caricare una scena glTF

```cpp
#include "kay/assets/SceneAsset.h"

std::optional<kay::assets::SceneAsset> scene = kay::assets::loadGltf(basePath / "content" / "scenes" / "stanza.glb");
if (!scene)
{
    return false; // il motivo è già nel log
}
for (const kay::assets::Node& node : scene->nodes)
{
    if (node.mesh != kay::assets::kNoIndex)
    {
        const kay::assets::SceneMesh& mesh = scene->meshes[node.mesh];
        // node.worldTransform dice dove sta la mesh; mesh.parts dice quali triangoli usano quale materiale
    }
}
```

`loadGltf` legge un file `.gltf`, con i buffer (`.bin`) e le immagini in file separati, oppure un file `.glb`, che contiene tutto. Il log dice cosa ha caricato e quanto ci ha messo; per la scena dei test: `Loaded scene.gltf in 0.5 ms: 5 nodes, 2 meshes (4 triangles), 2 materials, 3 images, 3 lights`.

Le parti di una `SceneAsset` si collegano con indici `u32`; `kNoIndex` vuol dire "nessuno".

| Campo di `SceneAsset` | Contenuto |
| --- | --- |
| `nodes` | I nodi della scena mostrata (quella di default del file, o la prima), in un ordine in cui ogni genitore viene prima dei figli: le trasformazioni nel mondo si calcolano in un solo passaggio. I nodi fuori dalla scena non ci sono |
| `meshes` | Tutte le mesh del file, nel loro ordine |
| `materials` | Tutti i materiali del file, nel loro ordine |
| `images` | Le immagini usate dai materiali, decodificate con le mipmap: una per ogni immagine del file e spazio colore |
| `lights` | Tutte le luci di `KHR_lights_punctual`, nel loro ordine |

**Nodi** (`Node`): `name`, `parent` (un nodo precedente, o `kNoIndex` per le radici), `localTransform` e `worldTransform` (matrici 4×4 per colonne, rispetto al genitore e rispetto alla scena), `mesh` e `light` (gli indici di ciò che il nodo colloca, o `kNoIndex`). Una luce illumina lungo l'asse -Z del suo nodo.

**Mesh** (`SceneMesh`): `name`, `vertices` (`MeshVertex`), `indices` (a 32 bit, tre per triangolo, riferiti direttamente a `vertices`) e `parts`. Una parte (`MeshPart`) è una primitiva del glTF: un intervallo di indici (`firstIndex`, `indexCount`) disegnato con un materiale (`material`, oppure `kNoIndex` per il materiale di default del glTF). Si disegna con `drawIndexed(part.indexCount, 1, part.firstIndex)`.

- Si tengono solo i triangoli: punti, linee e strisce si scartano, con un avviso.
- Se mancano le normali, il caricatore calcola quelle piatte, come chiede glTF: ogni triangolo riceve tre vertici suoi, con la normale del suo piano.
- Se mancano le tangenti, restano a zero (`tangent.w == 0`), e il log avvisa se un materiale della primitiva ha una normal map, che senza tangenti non si può usare. Le tangenti si esportano con la mesh: l'esportatore glTF di Blender ha l'opzione Tangents. Il caricatore non le calcola, perché il calcolo standard (MikkTSpace) sarebbe una dipendenza in più.
- Se mancano le uv, sono zero. Si legge solo `TEXCOORD_0`.
- Le facce davanti sono in senso antiorario, come in glTF, salvo dove il nodo le specchia: una `worldTransform` con il determinante negativo le rende orarie.

**Materiali** (`Material`), come in glTF:

| Campo | Default | Contenuto |
| --- | --- | --- |
| `baseColorFactor`, `baseColorTexture` | 1, 1, 1, 1; nessuna | Colore di base RGBA, lineare; la texture è sRGB |
| `metallicFactor`, `roughnessFactor`, `metallicRoughnessTexture` | 1; 1; nessuna | Metallo e rugosità; nella texture, lineare, la rugosità è nel verde e il metallo nel blu |
| `normalTexture`, `normalScale` | nessuna; 1 | Normal map in spazio tangente, lineare; la scala moltiplica x e y |
| `occlusionTexture`, `occlusionStrength` | nessuna; 1 | Occlusione della mappa, cioè l'occlusione ambientale cotta dall'artista, nel rosso, lineare |
| `emissiveFactor`, `emissiveStrength`, `emissiveTexture` | 0, 0, 0; 1; nessuna | Luce emessa, lineare; `emissiveStrength` viene da `KHR_materials_emissive_strength`; la texture è sRGB |
| `alphaMode`, `alphaCutoff` | `Opaque`; 0,5 | `Opaque`, `Mask` (si scarta sotto la soglia) o `Blend` |
| `doubleSided` | `false` | Si disegnano anche le facce dietro |

Ogni fattore moltiplica la sua texture; una texture assente (`kNoIndex`) lascia solo il fattore. Le texture si leggono con le uv della mesh, il filtro lineare e la ripetizione.

**Immagini** (`SceneImage`): `name` (quello dell'immagine nel glTF, o il nome del file) e `image`, un'`Image` come quelle di `loadImage`. Il colore di base e l'emissivo sono sRGB, le altre texture lineari: un'immagine del file usata nei due modi compare due volte. Un'immagine che non si carica (file mancante, formato non PNG né JPEG) dà un errore nel log, e le texture che la usano restano vuote: la scena si carica comunque.

**Luci** (`Light`): `name`, `type` (`Directional`, `Point`, `Spot`), `color` (RGB lineare), `intensity` (candele per le luci puntiformi e spot, lux per quelle direzionali), `range` (in metri; 0 vuol dire nessun limite) e, per gli spot, `innerConeAngle` e `outerConeAngle`, in radianti dall'asse.

Unità e assi sono quelli del glTF, gli stessi dell'engine: metri, sistema destrorso, Y in alto.

Con la stanza di prova (M4.4: un `.glb` da 63 MB, 1,15 milioni di triangoli, 74 materiali, 31 immagini JPEG e PNG; vedi [sandbox](sandbox.md#la-stanza-di-prova)) `loadGltf` impiega circa 2 s in `release` e 7,5 in `debug`, quasi tutti per decodificare le immagini e generare le mipmap. Il log ha un avviso per ognuna delle 17 immagini più grandi di 1024 pixel e per ognuno dei 9 materiali `BLEND`; `KHR_materials_clearcoat`, usata senza essere richiesta, e il secondo set di uv si ignorano senza avvisi.

Il caricamento fallisce, con il motivo nel log, se il file o uno dei suoi buffer non si legge, se il file non è glTF 2.0 valido, o se richiede un'estensione che l'engine non legge, come la compressione Draco o meshopt. Le estensioni lette sono `KHR_lights_punctual`, `KHR_materials_emissive_strength` e `KHR_mesh_quantization`; le altre, se il file le usa senza richiederle, si ignorano, come glTF permette (`KHR_texture_transform` con un avviso).

### Mesh

```cpp
#include "kay/assets/Mesh.h"

const kay::assets::Mesh cube = kay::assets::makeCube(1.0f); // lato di 1 m, centrato nell'origine
// cube.vertices: 24 MeshVertex; cube.indices: 36 indici a 16 bit
```

| Campo di `MeshVertex` | Byte | Contenuto |
| --- | --- | --- |
| `position` | 0 | Metri, nello spazio dell'oggetto: destrorso, Y in alto |
| `normal` | 12 | Lunghezza 1 |
| `uv` | 24 | (0, 0) è l'angolo in alto a sinistra dell'immagine |
| `tangent` | 32 | Lo spazio tangente delle normal map, come in glTF: in x, y e z la direzione in cui cresce u, lunga 1; in w (+1 o -1) l'orientamento, tale che `cross(normal, tangent.xyz) * w` punti verso l'alto dell'immagine. Tutta a zero quando la mesh non ha tangenti |

- Un vertice occupa 48 byte senza spazi, lo stesso layout che gli shader leggono dal buffer (`Vertex` in `shaders/gbuffer.slang`): il buffer dei vertici si carica così com'è, con `std::as_bytes(std::span(mesh.vertices))`. Fino a M4.1 i vertici erano di 32 byte, senza la tangente.
- Le facce davanti sono in senso antiorario viste da fuori, come in glTF.
- Nel cubo ogni faccia ha i suoi quattro vertici, quindi la sua normale, la sua tangente e l'intera texture, dritta vista da fuori. Le facce di sopra e di sotto sono dritte guardandole dal davanti (+Z).

## Regole

- `assets` non conosce la GPU: niente Vulkan, niente `rhi`.
- Le funzioni si possono chiamare da qualsiasi thread, su immagini diverse.
- stb_image e cgltf leggono dati non fidati con codice scritto in C: vanno bene per i contenuti del gioco, non per file scaricati da fonti sconosciute. Nella v0.2 il cooker li toglie dal runtime.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Camere del glTF | Se servono | Oggi si ignorano: la sandbox usa la sua camera libera |
| Altre estensioni glTF | Quando i contenuti le chiedono | `KHR_texture_transform`, `KHR_materials_*` oltre all'emissivo, `TEXCOORD_1`, le immagini KTX2 e WebP, le immagini dentro un `.gltf` come URI `data:`, `EXT_mesh_gpu_instancing` |
| Scheletri, animazioni, morph target | Dopo la v0.1 | Vedi [animazioni](animazioni.md) |
| Cooker | M8 | Texture compresse in BC7 dentro file KTX2, mesh ottimizzate con meshoptimizer. A runtime si caricano i dati già pronti, e stb_image esce dall'engine |

## Da decidere

- La scena di prova di M4: una stanza esportata da Blender in glTF, con le tangenti.
