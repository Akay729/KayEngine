# assets

> **Stato: parziale.** Descrive in memoria scene, mesh, materiali e immagini, e legge i file che [kay-cook](cook.md) prepara (da M8.2). Genera le mipmap, il cubo, la sfera e la griglia di sfere con cui si controllano i materiali. La lettura di glTF, PNG e JPEG sta in [import](import.md). Le immagini cotte sono texture compresse in file KTX2 (da M8.3). Una scena si legge tutta insieme o un pezzo alla volta, mentre il programma va avanti (da M8.5).

| | |
| --- | --- |
| Target CMake | `kay::assets` (porta con sé `kay::core`, `kay::math` e `kay::io`) |
| Header | `kay/assets/SceneAsset.h` per le scene; `kay/assets/Image.h` per le immagini; `kay/assets/Mesh.h` per le mesh; `kay/assets/CookedAssets.h` e `kay/assets/CookedIndex.h` per i file cotti; `kay/assets/Lightmaps.h` e `kay/assets/LightProbes.h` per la luce di un livello; `kay/assets/SphereGrid.h` per la griglia di sfere; `kay/assets/Reflection.h` per le [descrizioni](core.md#descrivere-un-tipo) |
| Namespace | `kay::assets` |
| Dipende da | `core`, `math`, `io` |
| Librerie | meshoptimizer 1.0, solo per decodificare vertici e indici |

## A cosa serve

Tiene i contenuti in memoria della CPU, pronti per la GPU ma senza toccarla: il caricamento in memoria video spetta a [rhi](rhi.md) e a [render](render.md). Per questo gli strumenti possono usarlo anche su una macchina senza GPU.

## Come si usa

### Leggere i file cotti

```cpp
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedIndex.h"

// `files` ha la cartella dei contenuti montata come "content".
const std::optional<kay::assets::CookedIndex> index = kay::assets::CookedIndex::load(files, "content:/.cooked");
const kay::assets::CookedSource* source = index ? index->find("scenes/stanza.glb") : nullptr;
if (source == nullptr)
{
    return false; // non è stata cotta: si può leggere il sorgente con kay::import
}
std::optional<kay::assets::SceneAsset> scene =
    kay::assets::loadCookedScene(files, "content:/.cooked", source->guid, &jobs);
```

- `loadCookedScene` legge la scena, le sue mesh e le sue immagini, sui thread del job system se c'è, e dà la stessa `SceneAsset` che darebbe `import::loadGltf`, più ciò che il cooker ha migliorato. `loadCookedImage` legge un'immagine sola, e `streamCookedImage` la chiede a un `AsyncReader` senza aspettare: serve a [ricaricare](sandbox.md#la-ricarica-dei-contenuti) un'immagine cambiata.
- Per caricare mentre i frame continuano ci sono due passi. `openCookedScene` legge solo il file della scena: nodi, luci, materiali, e di ogni mesh il nome e il box, quanto basta per mettere ogni cosa al suo posto e la camera davanti. `streamCookedScene` chiede poi mesh e immagini a un [`AsyncReader`](io.md#leggere-senza-aspettare) e ritorna subito: ognuna arriva da sola a una funzione del programma, prima le mesh e poi le immagini, e chi la riceve di solito la dà a [`render::GpuAssets`](render.md#un-pezzo-alla-volta). Un file che non si legge arriva come `nullptr`, così chi conta i pezzi non resta ad aspettarlo.
- Ogni file si controlla prima dell'uso: versione, hash del contenuto, posizione e dimensione di ogni sezione, indici dentro le loro liste. Un file rovinato dà un errore nel log e `std::nullopt`, mai un crash; `kay-cook --force` lo rifà.
- Un file porta il nome del suo GUID: 32 cifre esadecimali e `.kscene`, `.kmesh`, `.kcollision`, `.klevel`, `.klightmaps`, `.klightprobes`, `.kreflections` o, per un'immagine, `.ktx2`.
- **Un livello** mette insieme più file: [`scene::openLevelParts`](scene.md#il-livello) dà una `CookedScene` sola, con le mesh di tutti i suoi modelli, e `loadCookedParts` o `streamCookedScene` la caricano come le altre. `cookedMeshGuids` dà i GUID delle mesh di una scena.
- **Le lightmap di un livello** si leggono con `openCookedLightmaps(files, cartella, guid del livello)` (`kay/assets/Lightmaps.h`): l'elenco delle pagine, ognuna con i GUID delle sue due immagini da dare a `loadCookedImage` o a `streamCookedImage`, e il rettangolo di ogni oggetto, che `find(id del nodo)` trova. Se nessuno le ha calcolate l'elenco è vuoto, e non è un errore. Le scrive [`kay-bake`](bake.md#calcolare-un-livello).
- **Le sonde di un livello** (`kay/assets/LightProbes.h`) si leggono con `openCookedLightProbes`, o con `streamCookedLightProbes` senza aspettare. Chi vuole la luce in un punto usa [`scene::probeLight`](scene.md#la-luce-in-un-punto). Un livello che non ne ha dà un elenco vuoto.
- **Le sonde di riflessione** (`kay/assets/ReflectionProbes.h`) si leggono con `openCookedReflections`: per ognuna il punto, la scatola e il GUID della sua immagine, sei facce una sotto l'altra, da dare a `loadCookedImage` o a `streamCookedImage`.
- `readCookedCollision` legge le forme di una mesh per la fisica: ogni mesh cotta ha un file con le sue, il cui GUID è `cookedCollisionGuid(guid della mesh)`. Qui sono solo byte, con la versione del loro formato: li capisce [physics](fisica.md#le-forme). `loadCookedScene` e `streamCookedScene` non li leggono, perché chi disegna soltanto non ne ha bisogno.
- L'ultimo parametro di `loadCookedScene` e di `loadCookedImage` è il lato massimo delle immagini: i livelli più grandi restano nel file, senza nemmeno decomprimerli. Serve alle GPU con poca memoria (`r.textureMaxSize` in [render](render.md)).
- **Un'immagine a pezzi:** `streamCookedImageStart` legge solo l'inizio del file, 32 KiB, e dà i livelli fino a 128 × 128 con la descrizione dell'immagine intera (`Ktx2Layout`: dimensioni, formato e dove finisce ogni livello). `streamCookedImageLevels` legge poi dal livello che si vuole in giù. Le usa [`game::TextureStreamer`](game.md#le-texture-che-servono). Di un file letto a metà non si può controllare l'hash del contenuto: un [pacchetto](cook.md#il-pacchetto) controlla i suoi blocchi, e per un file sciolto restano i controlli di zstd e delle dimensioni.
- `readKtx2` (`kay/assets/Ktx2.h`) legge un'immagine cotta già in memoria. Accetta solo i KTX2 di [kay-cook](cook.md): texture 2D nei formati di `PixelFormat`, con i livelli compressi da zstd e con l'hash del contenuto. Gli altri li rifiuta.

### L'immagine in memoria

| Campo di `Image` | Contenuto |
| --- | --- |
| `width`, `height` | Dimensioni del livello 0 |
| `format` | Come sono scritti i pixel (`PixelFormat`): `Rgba8`, o uno dei formati compressi a blocchi di 4 × 4 pixel che solo la GPU legge: `Bc4`, `Bc5` e `Bc7` ([quale per cosa](import.md#preparare-una-texture)), e `Bc6h` per la luce delle [lightmap](bake.md#comprimere-la-luce) |
| `colorSpace` | `Srgb` per i colori, `Linear` per i dati |
| `levels` | Un `ImageLevel` per livello, dal più grande: larghezza, altezza, posizione (`offset`) e dimensione (`size`) in byte dentro `pixels` |
| `pixels` | Tutti i livelli uno dopo l'altro, senza spazi: righe di pixel dall'alto, o righe di blocchi nei formati compressi |

`levelPixels(livello)` restituisce i byte di un livello. Ogni livello dimezza il precedente, arrotondando per difetto e mai sotto 1: un'immagine 16×8 ha i livelli 16×8, 8×4, 4×2, 2×1 e 1×1. `mipLevelCount(larghezza, altezza)` dice quanti sono, `imageLevels(formato, larghezza, altezza, quanti)` dove cominciano, e `pixelBytes(formato, larghezza, altezza)` quanti byte occupa un livello: nei formati compressi sempre blocchi interi, anche se l'immagine finisce a metà di uno.

### Altre funzioni per le immagini

- `imageFromPixels(larghezza, altezza, pixel, nome, opzioni)` costruisce un'immagine da pixel RGBA8 già pronti, per esempio generati dal programma, e applica le opzioni ([quali](import.md#opzioni)).
- `limitSize(image, lato)` toglie i livelli più grandi di `lato`, in qualsiasi formato; l'ultimo resta sempre.
- `generateMips(image)` ricostruisce tutti i livelli di un'immagine RGBA8 a partire dal livello 0. Il filtro è un box; per i colori la media si fa in spazio lineare, come la farebbe la GPU: la media di un pixel nero e uno bianco è 188, non 128.
- `srgbToLinear(valore)` e `linearToSrgb(valore)` sono le curve sRGB (IEC 61966-2-1), le stesse che la GPU applica alle texture `*_SRGB`: servono quando un colore scelto a schermo diventa quello, lineare, di una luce o di un materiale, e viceversa.

Un'immagine con un lato oltre 1024 pixel (`kMaxImageSize`) perde i livelli più grandi, con un avviso nel log: è il limite di ciò che non è compresso, deciso per la memoria video della GPU minima ([ARCHITECTURE.md §5](../../ARCHITECTURE.md#5-rendering-della-v01)). Le texture cotte arrivano a 2048 (`kMaxCompressedImageSize`).

### Una scena in memoria

Le parti di una `SceneAsset` si collegano con indici `u32`; `kNoIndex` vuol dire "nessuno".

| Campo di `SceneAsset` | Contenuto |
| --- | --- |
| `nodes` | I nodi della scena mostrata (quella di default del file, o la prima), in un ordine in cui ogni genitore viene prima dei figli: le trasformazioni nel mondo si calcolano in un solo passaggio. I nodi fuori dalla scena non ci sono |
| `meshes` | Tutte le mesh del file, nel loro ordine |
| `materials` | Tutti i materiali del file, nel loro ordine |
| `images` | Le immagini usate dai materiali, con le mipmap: una per ogni immagine del file e spazio colore. Dal sorgente sono RGBA8, dai file cotti compresse |
| `lights` | Tutte le luci di `KHR_lights_punctual`, nel loro ordine |
| `cells`, `portals` | Le stanze di un livello e le aperture tra loro ([come si scrivono](import.md#celle-e-portali)); vuoti in una scena che non le ha |

**Nodi** (`Node`): `name`, `parent` (un nodo precedente, o `kNoIndex` per le radici), `localTransform` e `worldTransform` (matrici 4×4 per colonne, rispetto al genitore e rispetto alla scena), `mesh` e `light` (gli indici di ciò che il nodo colloca, o `kNoIndex`), `mass` (i chilogrammi di ciò che la fisica può muovere, 0 per il resto; viene dal [`.meta`](cook.md#il-file-meta)). Una luce illumina lungo l'asse -Z del suo nodo.

**Celle e portali**, nello spazio della scena: una `Cell` ha `name`, `planes` (i piani del volume, con le normali verso l'interno) e `bounds`; un `Portal` ha `name`, `cells` (gli indici delle due celle che unisce) e `corners` (gli angoli del poligono, in ordine). Li usa [scene](scene.md#celle-e-portali).

**Mesh** (`SceneMesh`): `name`, `vertices` (`MeshVertex`), `indices` (a 32 bit, tre per triangolo, riferiti direttamente a `vertices`), `parts` e `bounds`. Una parte (`MeshPart`) è una primitiva del glTF: un intervallo di indici (`firstIndex`, `indexCount`) disegnato con un materiale (`material`, oppure `kNoIndex` per il materiale di default del glTF), con il suo box (`bounds`). Si disegna con `drawIndexed(part.indexCount, 1, part.firstIndex)`. Le mesh cotte hanno in più, per ogni parte, `closed` e i livelli di dettaglio: vedi [sotto](#livelli-di-dettaglio-e-solidi-chiusi).

- **I box** (`math::Aabb`, nello spazio della mesh) li calcola `computeBounds(mesh)` dai vertici che gli indici usano davvero: il `min` e il `max` scritti nel file non si leggono, perché possono essere sbagliati. `import::loadGltf` lo ha già chiamato, e nei file cotti ci sono già. Chi costruisce una `SceneMesh` a mano, o ne sposta i vertici, lo chiama da sé: una parte con il box vuoto si disegna sempre, anche fuori dall'inquadratura, mentre un box vecchio la farebbe sparire.
- **Il layout delle lightmap** (`lightmap`, un `LightmapLayout`) ce l'hanno solo le mesh che un livello illumina: i lati del rettangolo in texel, la densità e due numeri a 16 bit per vertice. Stanno in una lista a parte, 4 byte per vertice, perché li legge solo chi usa le lightmap. Lo fa [`import`](import.md#stendere-una-mesh-per-le-lightmap). `secondUvs` sono le `TEXCOORD_1` del glTF, e nei file cotti non ci sono.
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
| `surface` | vuoto | Di che cosa è fatto, per la fisica e i suoni: un nome come `wood`. glTF non ce l'ha: viene dal [`.meta`](cook.md#il-file-meta) |

Ogni fattore moltiplica la sua texture; una texture assente (`kNoIndex`) lascia solo il fattore. Le texture si leggono con le uv della mesh, il filtro lineare e la ripetizione.

**Immagini** (`SceneImage`): `name` (quello dell'immagine nel glTF, o il nome del file) e `image`, un'`Image` come quelle di `import::loadImage`. Il colore di base e l'emissivo sono sRGB, le altre texture lineari: un'immagine del file usata nei due modi compare due volte. Con `import::loadGltf`, un'immagine che non si carica (file mancante, formato non PNG né JPEG) dà un errore nel log e resta vuota, e la scena si carica comunque; `kay-cook` invece non cuoce quella scena.

**Luci** (`Light`): `name`, `type` (`Directional`, `Point`, `Spot`), `color` (RGB lineare), `intensity` (candele per le luci puntiformi e spot, lux per quelle direzionali), `range` (in metri; 0 vuol dire nessun limite) e, per gli spot, `innerConeAngle` e `outerConeAngle`, in radianti dall'asse. `castsShadow` (M6.3) dice se la luce fa ombra: glTF non lo prevede, quindi è un dato di KayEngine, letto da `"extras": {"castsShadow": true}` della luce, il posto che glTF lascia ai programmi. Senza, o con un altro valore, è falso.

Unità e assi sono quelli del glTF, gli stessi dell'engine: metri, sistema destrorso, Y in alto.

### Livelli di dettaglio e solidi chiusi

Le mesh cotte hanno per ogni parte (`MeshPart`):

- `lods`, i primi `lodCount` validi: versioni sempre più semplici della parte, ognuna con il suo intervallo di indici (`firstIndex`, `indexCount`) e il suo errore in metri (`error`), che cresce da un livello al successivo. Usano gli stessi vertici della parte intera, e i loro indici vengono dopo quelli di tutte le parti. Quale disegnare lo sceglie [render](render.md) a ogni frame;
- `closed`: la parte è la superficie di un solido, e da fuori le sue facce interne non si vedono mai;
- `uvDensity`: quante volte una texture intera entra in un metro della superficie, dove è stesa più larga. Serve a sapere quanti pixel copre una texture, e quindi [quali livelli tenere](render.md#i-livelli-che-servono). Con 0, che vuol dire che nessuno l'ha misurata, le sue texture si tengono intere.

Una mesh letta direttamente dal sorgente non ha niente di tutto questo, a meno di passarla a [`import::optimizeMesh`](import.md#ottimizzare-una-mesh).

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
- Le funzioni si possono chiamare da qualsiasi thread, su dati diversi.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Vertici più piccoli | Se le misure lo chiedono | Vedi [ottimizzazioni](../ottimizzazioni.md) |

## Da decidere

- Niente, per ora. La scena di prova con le normal map c'è da M9.1: il pavimento del [livello di prova](sandbox.md#il-livello-di-prova).
