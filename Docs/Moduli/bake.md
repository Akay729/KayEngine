# bake

> **Stato: in costruzione (M14).** Decide dove va la lightmap di ogni oggetto fermo di un livello, trova il punto della superficie sotto ogni suo texel, calcola sulla GPU la luce che vi arriva, ne toglie il rumore e le cuciture e la comprime. Il salvataggio arriva con il resto di M14.3; nel gioco le lightmap si vedono da M14.4.

| | |
| --- | --- |
| Target CMake | `kay::bake` |
| Header | `#include "kay/bake/LightmapAtlas.h"`, `#include "kay/bake/LightmapGBuffer.h"`, `#include "kay/bake/PathTracer.h"`, `#include "kay/bake/LightmapImage.h"`, `#include "kay/bake/Denoiser.h"`, `#include "kay/bake/LightmapSeams.h"`, `#include "kay/bake/Bc6hEncoder.h"` |
| Shader | `bin/shaders/path_tracer.spv` e `bc6h_encoder.spv`, da `tools/bake/shaders/` |
| Sorgente | `tools/bake/` |
| Dipende da | `core`, `math`, `assets`, `rhi`, `render`, `scene`, `game`; Open Image Denoise |
| Dove gira | Solo negli strumenti, mai nel gioco. Il path tracer vuole una GPU con le [ray query](rhi.md#ray-query) |

## A cosa serve

Calcola prima, con calma, la luce che nel gioco costerebbe troppo: la luce che rimbalza tra le pareti diventa una texture, la *lightmap*, e il gioco la legge soltanto.

Il lavoro passa per cinque posti:

1. [`kay-cook`](cook.md#le-uv-delle-lightmap) stende la superficie di ogni mesh su un rettangolo di texel, il suo *layout*. Nessun pezzo sta sopra un altro.
2. `bake` mette un rettangolo per ogni oggetto nelle pagine dell'*atlante*, e trova il punto della superficie sotto ogni texel (il *G-buffer* delle lightmap).
3. Il *path tracer* parte da quei punti: segue la luce a ritroso, di superficie in superficie, fino alle lampade.
4. Il risultato diventa un'immagine: il *denoiser* toglie il rumore, e le *cuciture* tra i pezzi di una stessa superficie si chiudono.
5. Il *codificatore* la comprime in BC6H, un byte per texel invece di dodici.

## Come si usa

```cpp
#include "kay/bake/LightmapAtlas.h"
#include "kay/bake/LightmapGBuffer.h"

// Il livello e le sue parti, con le mesh cotte (scene::openLevelParts, assets::loadCookedParts).
std::optional<kay::bake::LightmapAtlas> atlas = kay::bake::buildLightmapAtlas(level, asset);
kay::bake::LightmapGBuffer gbuffer = kay::bake::buildLightmapGBuffer(*atlas, asset, &jobs);

for (const kay::bake::LightmapTexel& texel : gbuffer.texels)
{
    // texel.position e le normali sono nel mondo; page, x e y dicono dove scrivere il risultato.
}
```

**L'atlante** ha una regione per ogni nodo del livello, nello stesso ordine. Quelli senza lightmap hanno una regione non valida (`isValid()`).

- Le pagine hanno al massimo il lato che dice il livello, 2048 o 1024, e sono grandi solo quanto serve.
- Gli angoli delle regioni stanno su blocchi di 4 texel, perché la compressione lavora a blocchi e un blocco non deve mescolare la luce di due oggetti.
- Lo stesso livello dà sempre lo stesso atlante.

**Il G-buffer** contiene ogni texel toccato da una superficie, anche appena: un pezzo più stretto di un texel ha comunque la sua luce.

| Campo di `LightmapTexel` | Contenuto |
| --- | --- |
| `position` | Il punto sotto il centro del texel o, se lì la superficie non arriva, il centro del pezzo più grande che c'è dentro |
| `node` | Il nodo del livello |
| `normal`, `geometricNormal` | La normale dei vertici e quella del triangolo, in 4 byte l'una (`unpackNormal`) |
| `page`, `x`, `y` | Dove sta nell'atlante |
| `coverage` | Quanta parte del texel è coperta, mai 0 |

## Calcolare la luce

```cpp
#include "kay/bake/PathTracer.h"

kay::rhi::DeviceDesc deviceDesc;
deviceDesc.rayQueries = true; // e poi si controlla device->rayQueriesSupported()

kay::render::GpuAssetsDesc assetsDesc;
assetsDesc.rayGeometry = true; // i raggi leggono gli stessi vertici e gli stessi materiali del gioco
kay::render::GpuAssets gpuAssets(*device, assetsDesc);
const std::optional<kay::u32> firstMesh = gpuAssets.addAsset(asset);

const kay::bake::StillScene still = kay::bake::stillScene(level, asset, *firstMesh);
kay::bake::PathTracerDesc desc;
desc.shader = shader; // bin/shaders/path_tracer.spv
auto tracer = kay::bake::PathTracer::create(*device, desc, gpuAssets, still);

// Una pagina alla volta, un po' di raggi per volta: tra un invio e l'altro il programma può fare altro.
bool ok = tracer->begin(pageTexels);
while (ok && !tracer->isDone(256))
{
    ok = device->submitImmediate([&](kay::rhi::CommandList& commands)
                                 { tracer->record(commands, 256, 1 << 20); });
}
const auto light = tracer->readLight(); // un TexelLight per ogni texel
```

**Cosa dà**, per ogni texel (`TexelLight`), in lux:

| Campo | Contenuto |
| --- | --- |
| `direct` | La luce che arriva dritta dalle lampade. Si calcola una volta sola e non ha rumore |
| `indirect` | Tutto il resto: i rimbalzi, le superfici che emettono, il cielo. È una media di campioni, con un rumore che si dimezza ogni volta che i campioni quadruplicano |
| `directDirection`, `indirectDirection` | Da dove arriva in media ognuna delle due; il vettore è corto quando la luce viene da tutte le parti |
| `insideFraction` | Quanti raggi vedono per primo il retro di un solido. Vicino a 1, il texel è dentro un muro o sotto un mobile e la sua luce non vale niente |

**Le impostazioni** (`PathTracerSettings`):

| Campo | Default | A cosa serve |
| --- | --- | --- |
| `bounces` | 64 | Le superfici che un cammino incontra al massimo |
| `sureBounces` | 3 | Dopo queste, un cammino può finire a caso, e più è buio prima finisce. In media la luce è quella giusta |
| `sky` | nero | La luce di fuori, per le finestre: un colore uniforme in cd/m² |
| `emissiveScale` | 1 | Come `r.emissiveScale` nel gioco |
| `seed` | 1 | Lo stesso numero dà sempre la stessa luce, anche se il lavoro si divide in un altro modo |

Cosa vedono i raggi:

- **Bloccano e riflettono la luce** tutti gli oggetti fermi, anche quelli senza lightmap. Ciò che si può muovere non c'è (`stillScene`).
- **I buchi** di un materiale con la maschera lasciano passare la luce, e il vetro (`Blend`) la lascia passare tutta, senza colorarla.
- **Le superfici** mandano la luce in tutte le direzioni allo stesso modo, con il loro colore di base; anche i metalli, come se fossero ruvidi.
- **Le lampade** seguono le stesse formule del gioco. Ciò che sta a meno di 5 cm da una lampada non la copre, come nelle shadow map: di solito è il suo paralume.
- **Le normal map** non contano: la luce si calcola sulla superficie liscia.

## Dal rumore all'immagine

```cpp
#include "kay/bake/Denoiser.h"
#include "kay/bake/LightmapImage.h"
#include "kay/bake/LightmapSeams.h"

auto denoiser = kay::bake::Denoiser::create();
const auto seams = kay::bake::findLightmapSeams(*atlas, asset); // un elenco per ogni pagina

kay::bake::LightmapImage image = kay::bake::buildLightmapImage(atlas->pages[page], pageTexels, *light);
if (denoiser->denoise(image)) // la sola luce indiretta: quella delle lampade non ha rumore
{
    kay::bake::addDirectLight(image, pageTexels, *light);
    kay::bake::fillLightmap(image);
    kay::bake::closeLightmapSeams(image, seams[page]);
}
```

**L'immagine** (`LightmapImage`) ha per ogni texel la luce, la direzione e uno stato:

| Stato | Cosa vuol dire |
| --- | --- |
| `Lit` | Il texel ha una luce sua |
| `Hidden` | La superficie è dentro qualcos'altro (`insideFraction` oltre 0,5), e la sua luce non vale niente |
| `Free` | Nessuna superficie lo tocca |

**Il riempimento** (`fillLightmap`) dà una luce a chi non ne ha. Un texel nascosto la prende dal pezzo di superficie a cui appartiene, così un muro resta chiaro fino al piede del mobile che ha davanti. I texel liberi la prendono dai vicini, fino a 4 texel di distanza: il filtro della GPU legge anche loro.

**Il denoiser** è la rete di Open Image Denoise fatta per le lightmap. Lavora sulla CPU, con thread suoi. I pezzi di superficie (*chart*) stanno a due o tre texel l'uno dall'altro, e da sola la rete porta la luce di uno chiaro in quello scuro accanto: per questo ogni pezzo si divide prima per la sua luce media, e si rimoltiplica dopo.

**Le cuciture** sono i bordi che il layout ha tagliato: la superficie è intera, ma i due lati stanno in due posti della pagina, con due luci un po' diverse. `closeLightmapSeams` cambia i texel lungo il taglio quel tanto che basta perché il filtro legga la stessa luce sui due lati. Uno spigolo vero, come quello di una scatola, non è una cucitura: lì la luce cambia davvero.

## Comprimere la luce

```cpp
#include "kay/bake/Bc6hEncoder.h"

auto encoder = kay::bake::Bc6hEncoder::create(*device, shader); // bin/shaders/bc6h_encoder.spv
const std::optional<kay::bake::Bc6hImage> page = encoder->encode(image.light, image.width, image.height);
// page->blocks va in una texture Format::Bc6hUfloat; page->decoded è ciò che la GPU ne leggerà
```

BC6H è il formato compresso per la luce: numeri con la virgola, da 0 a 65.504, in blocchi di 4 × 4 texel da 16 byte. Il codificatore è un nostro compute shader, e prova tutti e 14 i modi del formato: un blocco ha una o due sfumature, con più o meno precisione.

- I lati dell'immagine sono multipli di 4, come quelli delle pagine dell'atlante.
- Ciò che supera 65.504 lx diventa 65.504. Nella stanza sono 99 texel, dentro i paralumi, attaccati alla lampadina.
- Ogni texel conta in proporzione alla sua luce: un errore di 1 lx si vede nel buio, non sotto una lampada.
- `decoded` serve a misurare cosa si è perso senza rileggere la texture.

La **direzione** della luce va in BC7, con il codificatore delle altre texture ([import](import.md#preparare-una-texture)): `TextureUse::Data`, senza mipmap.

## Chi ha una lightmap

Lo decide il [livello](scene.md#le-lightmap-di-un-livello): tutti gli oggetti fermi, tranne quelli esclusi. Ciò che ha una massa, e ciò che gli sta attaccato, prenderà la luce dalle sonde (M15.1).

## Vedere i texel

```sh
./build/release/bin/kay-sandbox --level room --view lightmap-uv
```

Ogni quadrato della scacchiera è un texel, e ogni oggetto ha la sua tinta. Ciò che non ha una lightmap è rosso scuro. La vista costa 0,97 ms nella stanza e 0,57 nel livello di prova, a 1280×720 sulla Radeon del Ryzen 3 5300U; quando non si guarda, il pass non c'è.

## Quanto costa

Ryzen 3 5300U, 8 thread, `release`, 1º gennaio 2027, a 20 texel per metro:

| | Stanza | Livello di prova |
| --- | --- | --- |
| Oggetti con una lightmap | 50 su 65 | 841 su 891 |
| Pagine | 1, da 2048×932 | 3, fino a 2048×2048 |
| Texel delle pagine | 1,9 milioni | 12,1 milioni |
| Texel da illuminare | 0,79 milioni | 7,2 milioni |
| Fare l'atlante | 0,1 ms | 2,9 ms |
| Fare il G-buffer | 39 ms | 182 ms |

Il path tracer, sulla Radeon dello stesso processore con le ray query emulate dal driver, per la prima pagina:

| | Stanza | Livello di prova |
| --- | --- | --- |
| Texel | 0,79 milioni | 2,39 milioni |
| Lampade | 7 | 48 |
| Preparare le strutture per i raggi | 0,11 s, 112 MiB | 8 ms, 0,7 MiB |
| Luce diretta | 59 ms | 115 ms |
| Un campione per ogni texel | 700 ms | 473 ms |

Nella stanza 256 campioni sono quindi circa 3 minuti. La RTX 4060 ha l'hardware per i raggi ed è da misurare, non prima del 6 gennaio 2027.

La stanza ha le pareti chiare, e la luce vi rimbalza a lungo. Con i rimbalzi fissi bisogna scegliere tra buio e lentezza; con `sureBounces` no:

| Rimbalzi | Luce oltre quella diretta | Un campione |
| --- | --- | --- |
| 1 | 1,96 lx | 120 ms |
| 6 | 5,75 lx | 764 ms |
| 16 | 6,92 lx | 2.080 ms |
| Fino a 64, 3 sicuri | 7,08 lx | 700 ms |

Il denoiser e le cuciture, sulla pagina della stanza, contro un riferimento di 1.024 campioni:

| Campioni | Errore mediano, con il rumore | Dopo il denoiser | Differenza tra i due lati delle cuciture, prima | Dopo |
| --- | --- | --- | --- | --- |
| 16 | 33,4% | 16,7% | 16,7% | 1,7% |
| 64 | 23,0% | 13,0% | 13,4% | 1,2% |
| 256 | 15,9% | 11,0% | 11,4% | 1,0% |

- Il riferimento ha anche lui un rumore, metà di quello di 256 campioni: gli errori veri sono un po' più bassi di così.
- Senza dividere ogni pezzo per la sua luce media, con 64 campioni i texel ai bordi sbaglierebbero del 27% invece che del 10%.
- Anche nel riferimento i due lati delle cuciture differiscono dell'11%. Sono quasi tutti pezzi minuscoli, dove un texel copre mezza superficie.
- Tempi: 3 s il denoiser, 1,7 s chiudere le 71.883 cuciture, 0,3 s cercarle. Il riempimento è sotto il decimo di secondo.

La compressione della stessa pagina, con 256 campioni:

| | Luce in BC6H | Direzione in BC7 |
| --- | --- | --- |
| Byte | 1,9 MB | 1,9 MB |
| Tempo | 1,55 s sulla GPU | 0,2 s, con 8 thread |
| Errore mediano | 0,14% | 0,009 (la lunghezza del vettore è al massimo 1) |
| Errore del texel peggiore su 20 | 5,9% | |
| Errore del texel peggiore su 100 | 16,3% | 0,23 |

Con i soli modi a una sfumatura il tempo scende a 0,26 s, ma il texel peggiore su 20 sbaglia dell'8,2%. Dopo la compressione i due lati delle cuciture differiscono dell'1,8%.

## Come si controlla

`tests/bake/PathTracerTests.cpp` confronta il path tracer con luce che si conosce:

- **la fornace:** una scatola chiusa, tutta uguale, dove una formula dice la luce dopo ogni rimbalzo;
- una lampada puntiforme, una spot e una direzionale su un pavimento, e l'ombra di uno schermo;
- un quadrato luminoso visto da sotto, e il rumore che si dimezza con il quadruplo dei campioni;
- due lampade che illuminano un pavimento, visto da chi dà loro le spalle;
- maschere, vetro, texel dentro un solido, oggetti che si muovono.

`tests/bake/LightmapImageTests.cpp`, `DenoiserTests.cpp` e `LightmapSeamsTests.cpp` controllano il resto su pagine piccole: un rumore noto, un pezzo cento volte più chiaro di quello accanto, una cucitura tra due quadrati. La luce del path tracer con 16 campioni, dopo il denoiser, sta entro l'8% da quella con 1.024.

`tests/bake/Bc6hEncoderTests.cpp` confronta i texel che la GPU legge dalla texture con quelli che il codificatore ha previsto, modo per modo, e misura l'errore su un'immagine con una lampada, un'ombra e un bordo netto: in media sotto lo 0,6%.

Su una GPU AMD senza l'hardware per i raggi servono le ray query emulate: `ctest --preset debug -R ray-queries`.

## Regole

- Le strutture per i raggi si fanno una volta: se il livello cambia, si crea un altro `PathTracer`.
- `record` non deve tenere occupata la GPU per secondi, o il sistema la toglie al programma: un milione di raggi per volta (`1 << 20`) sono al massimo 126 ms sulla Radeon emulata.
- Solo i triangoli pieni contano, non quelli dei livelli di dettaglio.
- Il risultato è lo stesso con qualsiasi numero di thread.
- Una mesh senza layout dà un avviso e resta senza lightmap: di solito il livello non è ancora passato da `kay-cook`.

## Cosa manca

| Funzione | Quando |
| --- | --- |
| La prova sulla RTX 4060 | Non prima del 6 gennaio 2027 |
| Salvare le lightmap come asset del livello | Il resto di M14.3 |
| Le lightmap nel gioco, e il calcolo dall'editor | M14.4 |
| Le sonde di irradianza e di riflessione | M15 |
