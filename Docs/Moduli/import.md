# import

> **Stato: completo per la v0.2.** Nato in M8.2 dalla divisione di [assets](assets.md): legge i formati sorgente (glTF, PNG, JPEG), salva le luci di una scena, ottimizza le mesh, prepara e comprime le texture e scrive i formati cotti.

| | |
| --- | --- |
| Target CMake | `kay::import` (porta con sé `kay::assets` e `kay::scene`) |
| Header | `kay/import/Gltf.h` per le scene glTF; `kay/import/ImageFile.h` per PNG e JPEG; `kay/import/LightsFile.h` per salvare le luci; `kay/import/LevelImport.h` per fare un livello; `kay/import/MeshOptimizer.h` per le mesh; `kay/import/TextureBuilder.h` per le texture; `kay/import/CookedWriter.h` e `kay/import/Ktx2Writer.h` per scrivere i file cotti |
| Namespace | `kay::import` |
| Dipende da | `core`, `math`, `io`, `assets`, `scene`, `physics` |
| Librerie | stb_image 2.34 (commit `6b5799b`), stb_image_resize2 2.52, cgltf 1.15, meshoptimizer 1.0, bc7enc_rdo (commit `b943862`) |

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
| `maxSize` | `kMaxImageSize` (1024) | Lato massimo; oltre, si scartano i livelli più grandi. Le texture cotte arrivano a 2048, perché sono compresse ([Preparare una texture](#preparare-una-texture)) |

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

**I materiali `BLEND` che non sono trasparenti** (M9.4). Un materiale `BLEND` la cui alpha è 1 ovunque, nel fattore e nella texture, diventa `Opaque`: molti programmi scrivono `BLEND` senza che serva, e un pass trasparente costa di più e ordina peggio. Il log li elenca in una riga. Per saperlo `import::hasTransparency` guarda prima l'intestazione dell'immagine e la decodifica solo se può avere un'alpha.

I nomi e i percorsi delle immagini si leggono come testo anche quando il JSON li scrive con le sue sequenze (`\"`, `\u00e8`): fino a M5.4 restavano com'erano nel file.

Con la stanza di prova (M4.4: un `.glb` da 63 MB, 1,15 milioni di triangoli, 74 materiali, 31 immagini JPEG e PNG; vedi [sandbox](sandbox.md#la-stanza-di-prova)) `loadGltf` impiega circa 2 s in `release` e 7,5 in `debug`, quasi tutti per decodificare le immagini e generare le mipmap.

**In parallelo** (M7.2): `loadGltf(path, &jobs)` decodifica le immagini sui thread di un [`JobSystem`](core.md#job-system), un lavoro per immagine; senza job system, o con uno di un thread solo, una dopo l'altra. Il risultato è lo stesso byte per byte, con le immagini nello stesso ordine: i materiali chiedono le loro texture, poi le immagini si decodificano tutte insieme, poi gli indici dei materiali si sistemano, prima delle mesh, che guardano le normal map. La decodifica può girare su più thread perché stb_image tiene il motivo dell'errore in una variabile per thread (`STBI_THREAD_LOCAL`) e nient'altro di globale. Il caricamento sulla GPU resta sul thread principale (asincrono in M8.5). Sulla Ryzen 5 7520U (8 thread), il 17 dicembre 2026, build `release`, tre prove alternate: la stanza si legge in 2011–2035 ms in serie e in 562–578 ms con 8 thread, 3,5 volte più veloce; in `debug` in 2,2 s invece di 7,5. Il log ha un avviso per ognuna delle 17 immagini più grandi di 1024 pixel e una riga per i 9 materiali `BLEND` che diventano opachi; `KHR_materials_clearcoat`, usata senza essere richiesta, e il secondo set di uv si ignorano senza avvisi.

Il caricamento fallisce, con il motivo nel log, se il file o uno dei suoi buffer non si legge, se il file non è glTF 2.0 valido, o se richiede un'estensione che l'engine non legge, come la compressione Draco o meshopt. Le estensioni lette sono `KHR_lights_punctual`, `KHR_materials_emissive_strength` e `KHR_mesh_quantization`; le altre, se il file le usa senza richiederle, si ignorano, come glTF permette (`KHR_texture_transform` con un avviso).

### Celle e portali

I nodi di un livello con questi nomi non si disegnano: diventano le celle e i portali della `SceneAsset` ([a cosa servono](scene.md#celle-e-portali)). La convenzione vale per qualsiasi programma, Blender compreso.

| Nome del nodo | La sua mesh | Diventa |
| --- | --- | --- |
| `cell.<nome>` | Un solido convesso: di solito un box, grande come l'interno della stanza | Una cella |
| `portal.<cella>.<cella>` | Un poligono convesso e piatto: di solito un rettangolo, grande come l'apertura | Un portale tra le due celle, in qualunque ordine |
| `portal.<cella>.<cella>.<altro>` | Come sopra | Un altro portale tra le stesse celle: `portal.atrio.sala.2`, o il `.001` che Blender mette alle copie |

- Il nome di una cella non ha punti, e ogni cella ha il suo. Una stanza a L si divide in due celle, con un portale tra loro.
- Il verso delle facce e il materiale non contano. Nemmeno l'ordine dei nodi: un portale può venire prima delle sue celle.
- I nodi restano nella scena, senza mesh; le mesh che solo loro usavano spariscono.
- Un file con un portale verso una cella che non c'è, una cella non convessa, un portale non piatto o un nome sbagliato **non si carica**: il log dice quale nodo e perché, e `kay-cook` si ferma lì. Un livello con le celle sbagliate avrebbe stanze che spariscono, un errore molto più difficile da trovare.
- Un portale a più di mezzo metro da una delle sue celle dà un avviso: di solito è nel posto sbagliato.
- Un errore di 5 mm nella convessità e nella planarità si accetta.

### Forme di collisione fatte a mano

Le forme per la fisica si calcolano dalle mesh ([sotto](#le-forme-per-la-fisica)). Quando non vanno bene, chi modella ne disegna una e la chiama `<nome>.collision`:

| Nome del nodo | La sua mesh | Diventa |
| --- | --- | --- |
| `<nome>.collision` | I triangoli della forma, con le facce davanti all'esterno | La forma della mesh del nodo `<nome>`, o, se non c'è, della mesh `<nome>` |

- Si mette **sopra l'oggetto**, dove deve stare: conta la posizione nella scena, qualunque siano l'origine e la scala dei due nodi. Se gli oggetti con quella mesh sono tanti, basta metterla su uno, e vale per tutti.
- Non si disegna e non si semplifica. Ciò che si muove usa il suo involucro convesso.
- Una mesh ha una forma sola: più pezzi si uniscono in un oggetto. Un nome come `Tavolo.collision.001`, una forma senza oggetto o senza triangoli **non si carica**, e il log dice perché.

### Leggere un glTF senza decodificare le immagini

`readGltf(path)` dà un `GltfFile`: la scena (`asset`) con i soli nomi delle immagini, e in `images` i byte di ognuna come stanno nel loro file (`EncodedImage`), con ciò che i materiali ci leggono (`use`, [qui sotto](#preparare-una-texture)) e la soglia dell'alpha più alta tra quelle dei materiali che la ritagliano (`alphaCutoff`). Un'immagine usata in due modi nello stesso spazio colore tiene ciò che serve a entrambi: `ColorAndAlpha` o `Data`. `dependencies` elenca gli altri file della scena (il `.bin`, le immagini), rispetto alla cartella del glTF. `complete` è falso se un'immagine non si trova: a differenza di `loadGltf`, che la lascia vuota, chi cuoce la scena deve saperlo. Lo usa `kay-cook`, che decodifica solo le immagini cambiate.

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

### Fare un livello da un glTF

```cpp
#include "kay/import/LevelImport.h"

const std::optional<kay::import::GltfFile> file = kay::import::readGltf("stanza.glb");
kay::scene::Level level =
    kay::import::levelFromScene(file->asset, file->poses, {guid, "scenes/stanza.glb"});
```

Dà un [livello](scene.md#il-livello) con gli stessi nodi, mesh, luci, masse e celle del file, che diventa il suo solo modello. `replaceLights` ci mette le luci di un file di sole luci. Di solito basta [`kay-cook import-level`](cook.md#i-livelli).

- Posizione, rotazione e scala sono quelle scritte nel glTF (`GltfFile::poses`), e ne viene la stessa matrice, fino all'ultimo bit.
- I nodi `cell.*`, `portal.*` e `*.collision` hanno già dato la loro forma e non entrano nel livello.

### Stendere una mesh per le lightmap

```cpp
#include "kay/import/LightmapUnwrap.h"

// Prima di optimizeMesh: 20 texel per ogni unità della mesh, in un rettangolo di 2048 texel al massimo.
kay::import::LightmapLayoutSource source = kay::import::unwrapLightmap(mesh, {20.0f, 2048});
kay::import::LightmapLayoutReport report = kay::import::checkLightmapLayout(mesh);
```

`unwrapLightmap` riempie `SceneMesh::lightmap` con le seconde UV del file, se vanno bene, o con quelle di xatlas. I triangoli restano gli stessi, nello stesso ordine; lungo i tagli i vertici ci sono due volte.

- **Chi non ci sta** nel lato massimo riceve meno texel, con un avviso.
- **I triangoli quasi senza area** (meno di un centesimo di texel di lato) vanno in un punto solo: nella stanza sono lo 0,2% della superficie di una mesh, e quasi niente nelle altre.
- **`checkLightmapLayout`** conta i texel con due pezzi uno sopra l'altro (`folded`) e quelli che il filtro legge per due pezzi vicini (`shared`). Nei contenuti di prova, 67 mesh e 700.000 texel coperti, i primi sono 0 e i secondi 21.

### Ottimizzare una mesh

```cpp
#include "kay/import/MeshOptimizer.h"

kay::import::optimizeMesh(mesh); // una assets::SceneMesh
```

I triangoli e i loro vertici restano gli stessi. Cambiano l'ordine degli indici (prima per la cache dei vertici, poi per l'overdraw) e quello dei vertici, e i vertici uguali fino all'ultimo bit diventano uno. In più, ogni parte riceve:

- **fino a 4 livelli di dettaglio**, ognuno con circa il 40% dei triangoli di quello prima e con il suo errore in metri. L'errore conta anche quanto cambiano le normali, perché una luce che scorre male si vede prima di un bordo spostato. Una parte con meno di 160 triangoli non ne ha;
- **`closed`**, se è la superficie di uno o più solidi con le facce davanti all'esterno (`isClosedPart`): ogni spigolo appartiene a due triangoli che lo percorrono in versi opposti, e ogni pezzo racchiude un volume positivo;
- **`uvDensity`**, quanto fitta è stesa la texture (`measureUvDensity`): per ogni triangolo il rapporto tra il lato nella texture e quello nello spazio, e per la parte il valore sotto cui sta solo il 5% della superficie. Così pochi triangoli stirati non chiedono da soli la texture intera.

Una mesh con il layout delle lightmap lo conserva: due vertici che solo il layout distingue restano due. I livelli di dettaglio tolgono qualche triangolo in meno, perché i tagli sono bordi da rispettare.

`MeshOptimizerOptions` spegne i livelli (`levelsOfDetail`) o la ricerca dei solidi (`closedParts`).

### Le forme per la fisica

```cpp
#include "kay/import/CollisionBuilder.h"

// Serve una physics::PhysicsLibrary. `scales` dice di quanto la scena ingrandisce ogni mesh.
const std::vector<kay::f32> scales = kay::import::largestScales(asset);
// Di che cosa è fatta ogni parte: Material::surface.
const auto surfaces = kay::import::partSurfaces(asset.meshes[i], asset.materials);
kay::physics::MeshShapes shapes = kay::import::buildCollision(asset.meshes[i], scales[i], surfaces);
```

`buildCollision` ricava da una mesh due [forme](fisica.md#le-forme), e `kay-cook` la chiama per tutte:

- **`surface`**, per ciò che sta fermo: i triangoli semplificati, con le parti di materiali diversi unite, salvo dove cambia la [superficie](fisica.md#le-superfici): lì il confine resta. L'errore medio è al massimo 1 cm nella scena, o il 2% del lato più lungo se è meno;
- **`solid`**, per ciò che si muove: l'involucro convesso dei punti della mesh intera, con un errore di un quarto di quello della superficie, o un box se ne riempie almeno il 95%. Con meno precisione una sedia si inclina appena qualcuno la tocca. Una mesh piatta diventa una lastra di 5 mm. La sua superficie è quella che copre più area.

Una mesh senza superficie, come una di sole linee, non ha forme. Con la stanza di prova (31 dicembre 2026) 1.153.667 triangoli diventano 38.892, in 626 KiB, più 233 KiB di solidi; si calcolano in 1,1 s con un thread. Pareti e mobili restano entro 3 cm dappertutto; più lontano arrivano solo foglie e cavi.

`saveCollision` ne fa i byte da scrivere con `writeCookedCollision`.

### Preparare una texture

```cpp
#include "kay/import/TextureBuilder.h"

kay::import::TextureOptions options;
options.use = kay::import::TextureUse::Normals;
std::optional<kay::assets::Image> texture =
    kay::import::buildTexture(std::move(image), options, "muro_normal.png", &jobs); // un'Image RGBA8
```

`buildTexture` parte dal livello 0 di un'immagine RGBA8, rifà tutte le mipmap con cura e la comprime nel formato adatto a ciò che gli shader ci leggono:

| `TextureUse` | Nel `.meta` | Contenuto | Formato | Byte per pixel |
| --- | --- | --- | --- | --- |
| `Color` | `"color"` | Colori sRGB; l'alpha non la legge nessuno e diventa 1 | BC7 sRGB | 1 |
| `ColorAndAlpha` | `"colorAndAlpha"` | Colori sRGB e quanto sono opachi | BC7 sRGB | 1 |
| `Data` | `"data"` | Fino a quattro numeri senza legami, come rugosità e metallo | BC7 | 1 |
| `Normals` | `"normals"` | Una normal map: x e y, da cui lo shader calcola z | BC5 | 1 |
| `Mask` | `"mask"` | Un numero solo, nel rosso, come l'occlusione | BC4 | 0,5 |

**Le mipmap** si filtrano tutte dal livello 0 (filtro di Mitchell), e oltre un bordo c'è il bordo opposto, perché i sampler dell'engine ripetono le texture. In più:

- i colori si mediano in spazio lineare;
- con `ColorAndAlpha` un colore pesa quanto è opaco: il verde nascosto sotto un pixel trasparente non sporca i bordi delle foglie;
- con `alphaCutoff` sopra 0, per i materiali che ritagliano la superficie, ogni livello tiene la stessa parte di superficie del primo. Con la sola media le foglie e le reti spariscono in lontananza;
- le normali tornano lunghe 1.

**Il limite del lato** è 2048 pixel (`assets::kMaxCompressedImageSize`), e 1024 senza compressione (`kMaxImageSize`): una 2048 compressa occupa quanto una 1024 in RGBA8. Un'immagine più grande si dimezza finché ci sta.

| Campo di `TextureOptions` | Default | Significato |
| --- | --- | --- |
| `use` | `ColorAndAlpha` | La tabella qui sopra |
| `alphaCutoff` | `0` | La soglia del materiale `Mask` che la usa; 0 se nessuno la ritaglia |
| `compress` | `true` | Spenta, dà RGBA8: serve a confrontare |
| `mipmaps` | `true` | Spenta, resta il solo livello 0: serve alle [lightmap](bake.md#comprimere-la-luce), dove texel vicini possono essere di superfici diverse e una media li mescolerebbe |
| `reduction` | `0` | Rende uguali i blocchi che si somigliano, e zstd fa file più piccoli. La memoria video non cambia, la qualità scende: vedi le misure |

**Quanto si perde.** Misurato il 31 dicembre 2026 su 11 texture della stanza, 17,9 milioni di pixel, con 8 thread (Ryzen 3 5300U):

- BC7 dà in media 41,7 dB di PSNR rispetto all'originale, 35 nell'immagine peggiore, in 1,6 s. Con più impegno dell'encoder si arriva a 41,8 in 2,9 s: non ne vale la pena;
- `reduction` a 0,25, 0,5, 1 e 2 toglie dal disco l'8, il 14, il 20 e il 27%, e porta il PSNR a 40,9, 39,6, 36,9 e 32,9 dB. Il tempo si moltiplica per 15. Per questo di default è spenta.

Il risultato non cambia con il numero di thread.

### Scrivere i file cotti

`writeCookedMesh`, `writeCookedCollision`, `writeCookedScene`, `writeCookedLevel`, `writeCookedLightmaps`, `writeCookedLightProbes` e `writeCookedReflections` (`CookedWriter.h`) e `writeKtx2` (`Ktx2Writer.h`, per le immagini) danno i byte di un file cotto, che `assets` rilegge. Di solito li chiama solo `kay-cook`.

Le immagini sono file **KTX2**, un formato di Khronos che altri programmi sanno aprire. Si controllano con `ktx validate` di KTX-Software, se è installato: dà solo due avvisi, per le due voci nostre (`KayKey`, da cosa è stato fatto il file, e `KayHash`, l'hash del resto). Con l'opzione `-e` gli avvisi diventano errori.

### Il file delle lightmap

`writeLightmapFile` e `readLightmapFile` (`kay/import/LightmapFile.h`) scrivono e leggono il file che [`kay-bake`](bake.md#il-file-lightmaps) lascia accanto a un livello, con le sonde di luce e di riflessione. `lightmapLayoutHash(mesh)` dice se una mesh ha ancora il layout di quando la sua luce è stata calcolata: non dipende dall'ordine di vertici e triangoli, che una nuova versione di `kay-cook` può cambiare.

## Regole

- Le funzioni si possono chiamare da qualsiasi thread, su dati diversi.
- stb_image e cgltf leggono dati non fidati con codice scritto in C: vanno bene per i contenuti del gioco, non per file scaricati da fonti sconosciute.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Camere del glTF | Se servono | Oggi si ignorano: la sandbox usa la sua camera libera |
| Altre estensioni glTF | Quando i contenuti le chiedono | `KHR_texture_transform`, `KHR_materials_*` oltre all'emissivo, `TEXCOORD_1` per le texture (si legge solo per le lightmap), le immagini KTX2 e WebP, `EXT_mesh_gpu_instancing` |
| Scheletri, animazioni, morph target | Dopo la v0.1 | Vedi [animazioni](animazioni.md) |
