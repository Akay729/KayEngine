# assets

> **Stato: parziale.** Carica le scene glTF 2.0 (da M4.1): mesh con tangenti, materiali PBR, immagini, nodi e luci. Calcola il box di ogni mesh e di ogni sua parte (M6.1). Salva le luci di una scena in un glTF di sole luci (M5.5). Carica le immagini PNG e JPEG e ne genera le mipmap; crea il cubo, la sfera e la griglia di sfere con cui si controllano i materiali. Manca il cooker, che arriva nella v0.2.

| | |
| --- | --- |
| Target CMake | `kay::assets` (porta con sé `kay::core` e `kay::math`) |
| Header | `#include "kay/assets/Image.h"`; `kay/assets/Mesh.h` per le mesh; `kay/assets/SceneAsset.h` per le scene glTF; `kay/assets/LightsFile.h` per salvare le luci; `kay/assets/SphereGrid.h` per la griglia di sfere |
| Namespace | `kay::assets` |
| Dipende da | `core`, `math` (i box delle mesh, da M6.1) |
| Librerie | stb_image 2.34 (commit `6b5799b`), cgltf 1.15 |

## A cosa serve

Trasforma i file dei contenuti in dati pronti in memoria, senza toccare la GPU: il caricamento in memoria video spetta a [rhi](rhi.md) e, da M4, a [render](render.md), che caricherà mesh e materiali. Così il futuro cooker potrà usare questo modulo anche su una macchina senza GPU.

## Cosa fa già

- **Immagini PNG e JPEG**, i formati del glTF, convertite in pixel RGBA8 qualunque sia il formato del file (scala di grigi, palette, 16 bit per canale, senza alfa).
- **Mipmap generate sulla CPU**, con un filtro box. Per le immagini di colore (sRGB) la media si fa in spazio lineare, come la farebbe la GPU: la media di un pixel nero e uno bianco è 188, non 128.
- **Limite della v0.1:** un'immagine con un lato oltre 1024 pixel perde i livelli più grandi, con un avviso nel log. Nella v0.1 le texture non sono compresse, e 1024×1024 è il limite deciso per la memoria video della GPU minima ([ARCHITECTURE.md §5](../../ARCHITECTURE.md#5-rendering-della-v01)).
- **Errori:** un file mancante o rovinato dà un errore nel log e `std::nullopt`, mai un crash.
- **Scene glTF 2.0** (`loadGltf`), da file `.gltf` con i buffer e le immagini accanto o da file `.glb`: le mesh con posizioni, normali, tangenti, uv e indici a 32 bit; i materiali PBR metallic-roughness con fattori e texture; le immagini, nello spazio colore che il loro uso chiede; i nodi con le trasformazioni; le luci di `KHR_lights_punctual`. Il risultato è una `SceneAsset`, tutta in memoria della CPU.
- **Il file delle luci** (`saveLights`): un glTF che contiene solo luci, con la loro posizione e direzione, da tenere accanto a una scena che non ne ha o le cui luci si vogliono cambiare senza esportarla di nuovo. Si rilegge con `loadGltf`.
- **Box delle mesh** (M6.1): `loadGltf` e le mesh generate dal codice portano con sé il box di ogni mesh e di ogni sua parte, con cui `render` scarta ciò che la camera non vede.
- **Mesh:** il formato dei vertici che gli shader leggono (`MeshVertex`, 48 byte, con la tangente), un cubo e una sfera generati dal codice (`makeCube`, `makeSphere`), per la sandbox e i test.
- **La griglia di sfere** (`makeSphereGrid`): 7 × 7 sfere con rugosità e metallo che cambiano, e due luci, come se venissero da un file glTF. È la scena con cui si controllano a occhio i materiali, e il test dell'illuminazione la confronta con la BRDF calcolata sulla CPU.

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
- `srgbToLinear(valore)` e `linearToSrgb(valore)` sono le curve sRGB (IEC 61966-2-1), le stesse che la GPU applica alle texture `*_SRGB`: servono quando un colore scelto a schermo diventa quello, lineare, di una luce o di un materiale, e viceversa.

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

**Mesh** (`SceneMesh`): `name`, `vertices` (`MeshVertex`), `indices` (a 32 bit, tre per triangolo, riferiti direttamente a `vertices`), `parts` e `bounds`. Una parte (`MeshPart`) è una primitiva del glTF: un intervallo di indici (`firstIndex`, `indexCount`) disegnato con un materiale (`material`, oppure `kNoIndex` per il materiale di default del glTF), con il suo box (`bounds`). Si disegna con `drawIndexed(part.indexCount, 1, part.firstIndex)`.

- **I box** (`math::Aabb`, nello spazio della mesh) li calcola `computeBounds(mesh)` dai vertici che gli indici usano davvero: il `min` e il `max` scritti nel file non si leggono, perché possono essere sbagliati. `loadGltf` lo ha già chiamato. Chi costruisce una `SceneMesh` a mano, o ne sposta i vertici, lo chiama da sé: una parte con il box vuoto si disegna sempre, anche fuori dall'inquadratura, mentre un box vecchio la farebbe sparire.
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

**Luci** (`Light`): `name`, `type` (`Directional`, `Point`, `Spot`), `color` (RGB lineare), `intensity` (candele per le luci puntiformi e spot, lux per quelle direzionali), `range` (in metri; 0 vuol dire nessun limite) e, per gli spot, `innerConeAngle` e `outerConeAngle`, in radianti dall'asse. `castsShadow` (M6.3) dice se la luce fa ombra: glTF non lo prevede, quindi è un dato di KayEngine, letto da `"extras": {"castsShadow": true}` della luce, il posto che glTF lascia ai programmi. Senza, o con un altro valore, è falso.

I nomi e i percorsi delle immagini si leggono come testo anche quando il JSON li scrive con le sue sequenze (`\"`, `\u00e8`): fino a M5.4 restavano com'erano nel file.

Unità e assi sono quelli del glTF, gli stessi dell'engine: metri, sistema destrorso, Y in alto.

Con la stanza di prova (M4.4: un `.glb` da 63 MB, 1,15 milioni di triangoli, 74 materiali, 31 immagini JPEG e PNG; vedi [sandbox](sandbox.md#la-stanza-di-prova)) `loadGltf` impiega circa 2 s in `release` e 7,5 in `debug`, quasi tutti per decodificare le immagini e generare le mipmap.

**In parallelo** (M7.2): `loadGltf(path, &jobs)` decodifica le immagini sui thread di un [`JobSystem`](core.md#job-system), un lavoro per immagine; senza job system, o con uno di un thread solo, una dopo l'altra. Il risultato è lo stesso byte per byte, con le immagini nello stesso ordine: i materiali chiedono le loro texture, poi le immagini si decodificano tutte insieme, poi gli indici dei materiali si sistemano, prima delle mesh, che guardano le normal map. La decodifica può girare su più thread perché stb_image tiene il motivo dell'errore in una variabile per thread (`STBI_THREAD_LOCAL`) e nient'altro di globale. Il caricamento sulla GPU resta sul thread principale (asincrono in M8.5). Sulla Ryzen 5 7520U (8 thread), il 17 dicembre 2026, build `release`, tre prove alternate: la stanza si legge in 2011–2035 ms in serie e in 562–578 ms con 8 thread, 3,5 volte più veloce; in `debug` in 2,2 s invece di 7,5. Il log ha un avviso per ognuna delle 17 immagini più grandi di 1024 pixel e per ognuno dei 9 materiali `BLEND`; `KHR_materials_clearcoat`, usata senza essere richiesta, e il secondo set di uv si ignorano senza avvisi.

Il caricamento fallisce, con il motivo nel log, se il file o uno dei suoi buffer non si legge, se il file non è glTF 2.0 valido, o se richiede un'estensione che l'engine non legge, come la compressione Draco o meshopt. Le estensioni lette sono `KHR_lights_punctual`, `KHR_materials_emissive_strength` e `KHR_mesh_quantization`; le altre, se il file le usa senza richiederle, si ignorano, come glTF permette (`KHR_texture_transform` con un avviso).

### Salvare le luci

```cpp
#include "kay/assets/LightsFile.h"

std::vector<kay::assets::PlacedLight> lights(1);
lights[0].light.name = "Lampada";
lights[0].light.intensity = 64.0f; // candele: circa una lampadina da 800 lumen
lights[0].light.color = {1.0f, 0.78f, 0.55f};
lights[0].position = {-0.88f, 1.59f, 4.83f}; // metri
if (!kay::assets::saveLights(lights, "stanza.lights.gltf"))
{
    return false; // il motivo è già nel log, e il file di prima è ancora lì
}
```

Una `PlacedLight` è una luce (`Light`) con la sua posizione e, per le direzionali e le spot, la direzione (`direction`, di qualsiasi lunghezza tranne 0) in cui illumina.

- Il file è un `.gltf` di solo testo: un nodo per luce, con nome, posizione e rotazione, e le luci in `KHR_lights_punctual`. Qualsiasi programma che legge quell'estensione lo apre; `loadGltf` ne rilegge le luci uguali, con le direzioni esatte entro pochi milionesimi di radiante.
- Una luce con `castsShadow` porta in fondo alla sua riga `"extras": {"castsShadow": true}`, e `loadGltf` lo rilegge.
- Ogni luce ha la sua riga, e i numeri hanno solo le cifre che servono: il file si legge, si corregge a mano e si confronta con `git diff`. Salvarlo di nuovo senza aver cambiato niente dà gli stessi byte.
- Il file cambia tutto in una volta (`replaceBinaryFile` di [core](core.md#file)). Se un valore non è un numero, manca una direzione o il disco è pieno, resta quello di prima.
- Lo scrive codice nostro, non `cgltf_write`, che fa parte di cgltf: quello copia i nomi senza proteggere le virgolette e dà a ogni numero nove cifre (`0.779999971` per 0,78).

La sandbox tiene così le lampade della stanza di prova, in `shapespark-example-room.lights.gltf`, e le cambia dalla finestra "Scene" ([sandbox](sandbox.md#la-finestra-scene)).

### Mesh

```cpp
#include "kay/assets/Mesh.h"

const kay::assets::Mesh cube = kay::assets::makeCube(1.0f); // lato di 1 m, centrato nell'origine
// cube.vertices: 24 MeshVertex; cube.indices: 36 indici a 16 bit

const kay::assets::Mesh sphere = kay::assets::makeSphere(0.5f, 64, 32); // raggio, spicchi, fasce
// sphere.vertices: (64 + 1) * (32 + 1) MeshVertex
// cube.bounds, sphere.bounds: il box attorno ai vertici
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
- Nella sfera le normali sono quelle della sfera, cioè la direzione dal centro, e non quelle dei triangoli: la luce vi scorre sopra senza spigoli. La texture l'avvolge una volta, dritta, con il suo centro davanti (+Z) e i bordi che si incontrano dietro. Almeno 3 spicchi e 2 fasce, al massimo 65536 vertici, quanti ne contano gli indici a 16 bit.

### La griglia di sfere

`makeSphereGrid()` (`kay/assets/SphereGrid.h`) dà una `SceneAsset` con 7 righe di 7 sfere dello stesso arancio, nel piano z = 0 attorno all'origine, da guardare da +Z. Da sinistra a destra cresce la rugosità (`sphereGridRoughness`, da 0,2 a 1), dal basso in alto il metallo (`sphereGridMetallic`, da 0 a 1). Una luce direzionale illumina da dietro chi guarda e una puntiforme da destra. La sandbox la mostra con `--scene spheres` ([cosa guardare](sandbox.md#la-griglia-di-sfere)).

Le sfere hanno il raggio di 10 cm e i centri a 25 cm l'uno dall'altro. Il nodo, la mesh e il materiale di una sfera hanno lo stesso numero, `riga * kSphereGridSide + colonna`, contando le righe dal basso. I valori dei materiali sono multipli di 1/255, che il G-buffer conserva esattamente: per questo il test può chiedere che i pixel coincidano con la BRDF entro il 2%.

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

- Una scena di prova con le normal map: la [stanza di prova](sandbox.md#la-stanza-di-prova) non ne ha, quindi oggi le tangenti le provano solo i test.
