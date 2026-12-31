# import

> **Stato: completo per la v0.1.2.** Nato in M8.2 dalla divisione di [assets](assets.md): legge i formati sorgente (glTF, PNG, JPEG), salva le luci di una scena, ottimizza le mesh e scrive i formati cotti. In M8.3 arrivano le texture compresse.

| | |
| --- | --- |
| Target CMake | `kay::import` (porta con sé `kay::assets`) |
| Header | `kay/import/Gltf.h` per le scene glTF; `kay/import/ImageFile.h` per PNG e JPEG; `kay/import/LightsFile.h` per salvare le luci; `kay/import/MeshOptimizer.h` per le mesh; `kay/import/CookedWriter.h` per scrivere i file cotti |
| Namespace | `kay::import` |
| Dipende da | `core`, `math`, `io`, `assets` |
| Librerie | stb_image 2.34 (commit `6b5799b`), cgltf 1.15, meshoptimizer 1.0 |

## A cosa serve

Porta nell'engine ciò che esce dai programmi di grafica. Nessun modulo dell'engine lo usa: lo collegano gli strumenti, come [kay-cook](cook.md), e i programmi che vogliono aprire un glTF direttamente. Un gioco distribuito può farne a meno: legge i file cotti con [assets](assets.md#leggere-i-file-cotti), e così stb_image e cgltf restano fuori dal suo eseguibile.

## Come si usa

### Caricare un'immagine

```cpp
#include "kay/import/ImageFile.h"

std::optional<kay::assets::Image> image = kay::import::loadImage(basePath / "content" / "textures" / "legno.png");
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

### Caricare una scena glTF

```cpp
#include "kay/import/Gltf.h"

std::optional<kay::assets::SceneAsset> scene = kay::import::loadGltf(basePath / "content" / "scenes" / "stanza.glb");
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

Che cosa c'è in una `SceneAsset`, campo per campo, è nella scheda di [assets](assets.md#una-scena-in-memoria).

**Che cosa fa il caricatore con le mesh:**

- Si tengono solo i triangoli: punti, linee e strisce si scartano, con un avviso.
- Se mancano le normali, il caricatore calcola quelle piatte, come chiede glTF: ogni triangolo riceve tre vertici suoi, con la normale del suo piano.
- Se mancano le tangenti, restano a zero (`tangent.w == 0`), e il log avvisa se un materiale della primitiva ha una normal map, che senza tangenti non si può usare. Le tangenti si esportano con la mesh: l'esportatore glTF di Blender ha l'opzione Tangents. Il caricatore non le calcola, perché il calcolo standard (MikkTSpace) sarebbe una dipendenza in più.
- Se mancano le uv, sono zero. Si legge solo `TEXCOORD_0`.

I nomi e i percorsi delle immagini si leggono come testo anche quando il JSON li scrive con le sue sequenze (`\"`, `\u00e8`): fino a M5.4 restavano com'erano nel file.

Con la stanza di prova (M4.4: un `.glb` da 63 MB, 1,15 milioni di triangoli, 74 materiali, 31 immagini JPEG e PNG; vedi [sandbox](sandbox.md#la-stanza-di-prova)) `loadGltf` impiega circa 2 s in `release` e 7,5 in `debug`, quasi tutti per decodificare le immagini e generare le mipmap.

**In parallelo** (M7.2): `loadGltf(path, &jobs)` decodifica le immagini sui thread di un [`JobSystem`](core.md#job-system), un lavoro per immagine; senza job system, o con uno di un thread solo, una dopo l'altra. Il risultato è lo stesso byte per byte, con le immagini nello stesso ordine: i materiali chiedono le loro texture, poi le immagini si decodificano tutte insieme, poi gli indici dei materiali si sistemano, prima delle mesh, che guardano le normal map. La decodifica può girare su più thread perché stb_image tiene il motivo dell'errore in una variabile per thread (`STBI_THREAD_LOCAL`) e nient'altro di globale. Il caricamento sulla GPU resta sul thread principale (asincrono in M8.5). Sulla Ryzen 5 7520U (8 thread), il 17 dicembre 2026, build `release`, tre prove alternate: la stanza si legge in 2011–2035 ms in serie e in 562–578 ms con 8 thread, 3,5 volte più veloce; in `debug` in 2,2 s invece di 7,5. Il log ha un avviso per ognuna delle 17 immagini più grandi di 1024 pixel e per ognuno dei 9 materiali `BLEND`; `KHR_materials_clearcoat`, usata senza essere richiesta, e il secondo set di uv si ignorano senza avvisi.

Il caricamento fallisce, con il motivo nel log, se il file o uno dei suoi buffer non si legge, se il file non è glTF 2.0 valido, o se richiede un'estensione che l'engine non legge, come la compressione Draco o meshopt. Le estensioni lette sono `KHR_lights_punctual`, `KHR_materials_emissive_strength` e `KHR_mesh_quantization`; le altre, se il file le usa senza richiederle, si ignorano, come glTF permette (`KHR_texture_transform` con un avviso).

### Leggere un glTF senza decodificare le immagini

`readGltf(path)` dà un `GltfFile`: la scena (`asset`) con i soli nomi delle immagini, e in `images` i byte di ognuna come stanno nel loro file (`EncodedImage`), con lo spazio colore che il loro uso chiede. `dependencies` elenca gli altri file della scena (il `.bin`, le immagini), rispetto alla cartella del glTF. `complete` è falso se un'immagine non si trova: a differenza di `loadGltf`, che la lascia vuota, chi cuoce la scena deve saperlo. Lo usa `kay-cook`, che decodifica solo le immagini cambiate.

### Salvare le luci

```cpp
#include "kay/import/LightsFile.h"

std::vector<kay::import::PlacedLight> lights(1);
lights[0].light.name = "Lampada";
lights[0].light.intensity = 64.0f; // candele: circa una lampadina da 800 lumen
lights[0].light.color = {1.0f, 0.78f, 0.55f};
lights[0].position = {-0.88f, 1.59f, 4.83f}; // metri
if (!kay::import::saveLights(lights, "stanza.lights.gltf"))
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

### Ottimizzare una mesh

```cpp
#include "kay/import/MeshOptimizer.h"

kay::import::optimizeMesh(mesh); // una assets::SceneMesh
```

I triangoli e i loro vertici restano gli stessi. Cambiano l'ordine degli indici (prima per la cache dei vertici, poi per l'overdraw) e quello dei vertici, e i vertici uguali fino all'ultimo bit diventano uno. In più, ogni parte riceve:

- **fino a 4 livelli di dettaglio**, ognuno con circa il 40% dei triangoli di quello prima e con il suo errore in metri. L'errore conta anche quanto cambiano le normali, perché una luce che scorre male si vede prima di un bordo spostato. Una parte con meno di 160 triangoli non ne ha;
- **`closed`**, se è la superficie di uno o più solidi con le facce davanti all'esterno (`isClosedPart`): ogni spigolo appartiene a due triangoli che lo percorrono in versi opposti, e ogni pezzo racchiude un volume positivo.

`MeshOptimizerOptions` spegne i livelli (`levelsOfDetail`) o la ricerca dei solidi (`closedParts`).

### Scrivere i file cotti

`writeCookedMesh`, `writeCookedImage` e `writeCookedScene` (`CookedWriter.h`) danno i byte di un file cotto, che `assets` rilegge. Di solito li chiama solo `kay-cook`.

## Regole

- Le funzioni si possono chiamare da qualsiasi thread, su dati diversi.
- stb_image e cgltf leggono dati non fidati con codice scritto in C: vanno bene per i contenuti del gioco, non per file scaricati da fonti sconosciute.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Texture compresse (BC in KTX2) | M8.3 | Oggi le immagini cotte sono RGBA8 con le mipmap |
| Camere del glTF | Se servono | Oggi si ignorano: la sandbox usa la sua camera libera |
| Altre estensioni glTF | Quando i contenuti le chiedono | `KHR_texture_transform`, `KHR_materials_*` oltre all'emissivo, `TEXCOORD_1`, le immagini KTX2 e WebP, `EXT_mesh_gpu_instancing` |
| Scheletri, animazioni, morph target | Dopo la v0.1 | Vedi [animazioni](animazioni.md) |
