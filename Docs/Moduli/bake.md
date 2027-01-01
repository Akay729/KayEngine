# bake

> **Stato: parziale.** `kay-bake` calcola le lightmap di un livello e le salva accanto a lui; `kay-cook` le mette tra i contenuti del gioco, che le mostra ([render](render.md#le-lightmap)). Lo si lancia da riga di comando o [dall'editor](editor.md#calcolare-le-lightmap) (M14). Da M15.1 calcola anche le [sonde di luce](#le-sonde), per ciò che si muove, e da M15.2 quelle [di riflessione](#le-sonde-di-riflessione), per ciò che è lucido.

| | |
| --- | --- |
| Eseguibile | `build/<preset>/bin/kay-bake` |
| Target CMake | `kay::bake`, la libreria che fa il lavoro |
| Header | `#include "kay/bake/LightmapAtlas.h"`, `#include "kay/bake/LightmapGBuffer.h"`, `#include "kay/bake/PathTracer.h"`, `#include "kay/bake/LightmapImage.h"`, `#include "kay/bake/LightmapFilter.h"`, `#include "kay/bake/Denoiser.h"`, `#include "kay/bake/LightmapSeams.h"`, `#include "kay/bake/Bc6hEncoder.h"`, `#include "kay/bake/ProbeBuilder.h"`, `#include "kay/bake/ReflectionCapture.h"`, `#include "kay/bake/ReflectionFilter.h"`, `#include "kay/bake/ReflectionBaker.h"`, `#include "kay/bake/LevelBaker.h"` |
| Shader | `bin/shaders/path_tracer.spv`, `bc6h_encoder.spv` e `reflection_filter.spv`, da `tools/bake/shaders/`; per le sonde di riflessione anche quelli del gioco |
| Sorgente | `tools/bake/` |
| Dipende da | `core`, `math`, `assets`, `import`, `rhi`, `render`, `scene`, `game`; Open Image Denoise |
| Dove gira | Solo negli strumenti, mai nel gioco. Il path tracer vuole una GPU con le [ray query](rhi.md#ray-query) |

## A cosa serve

Calcola prima, con calma, la luce che nel gioco costerebbe troppo: la luce che rimbalza tra le pareti diventa una texture, la *lightmap*, e il gioco la legge soltanto. Per ciò che si muove, la stessa luce sta in una griglia di punti, le *sonde*. Ciò che è lucido riflette un'immagine della stanza, fatta prima anche quella.

## Calcolare un livello

```sh
./build/release/bin/kay-bake content levels/room.level.json                 # scrive content/levels/room.lightmaps
./build/release/bin/kay-bake content levels/room.level.json --samples 1024  # il risultato finale: il quadruplo del tempo
./build/release/bin/kay-cook content                                        # le mette nel gioco; lo fa anche la build
```

Sulle GPU AMD senza l'hardware per i raggi serve `RADV_EXPERIMENTAL=emulate_rt` davanti al comando: senza, `kay-bake` si ferma e lo dice.

| Argomento | Default | Effetto |
| --- | --- | --- |
| `CONTENUTI LIVELLO` | | La cartella dei contenuti, già cotta, e il percorso del livello al suo interno |
| `--samples N` | 256 | I campioni di ogni texel. Il quadruplo dura il quadruplo, e dimezza il rumore. Con 256 resta qualche alone appena visibile sulle superfici strette, come gli stipiti; con 1.024, nella stanza, ne resta uno sotto un mobile |
| `--bounces N` | 64 | Le superfici che la luce incontra al massimo |
| `--sky R,G,B` | 0,0,0 | La luce di fuori, in cd/m², per ciò che entra dalle finestre |
| `--emissive N` | 1 | Quanto contano le superfici luminose, come `r.emissiveScale` nel gioco |
| `--seed N` | 1 | Un altro numero dà un altro rumore |
| `--force` | | Ricalcola anche se non è cambiato niente |
| `--background` | | Lascia la GPU agli altri programmi più spesso: passi di 25 ms invece di 100. Il risultato è identico e ci mette un quinto di più |
| `--progress` | | Scrive a che punto è, per un programma che lo legge: qualche riga al secondo, `progress 0.4250 31.5`, cioè la parte fatta e i secondi che mancano |
| `--threads N` | uno per thread della CPU | Quanti thread usare, da 1 a 256 |

Esce con 0 se le lightmap ci sono, 1 se non si possono calcolare, 2 se è chiamato male.

- **Parte da ciò che `kay-cook` ha preparato.** Se il livello è cambiato dopo l'ultima cottura, si ferma e lo dice.
- **Se non è cambiato niente, non ricalcola:** né il livello, né i suoi modelli, né le impostazioni.
- **Il file si scrive solo alla fine, tutto insieme.** Se il calcolo si interrompe, anche con Ctrl+C, resta quello di prima.
- **C'è la luce che rimbalza**, più quella delle superfici luminose e del cielo. Quella che arriva dritta da una lampada c'è solo se il suo [modo](scene.md#le-lightmap-di-un-livello) è `baked`; delle altre la calcola il gioco. Le ombre di una lampada `baked` sono fini quanto i texel: 5 cm, di solito.
- **Un pannello luminoso con la sua lampada** conterebbe due volte: `bakeEmission` a `false` sul suo nodo lo toglie dal calcolo. Così sono le plafoniere e i corridoi del livello di prova.

### Il file `.lightmaps`

- Sta accanto al livello, `room.lightmaps` per `room.level.json`. È un [pacchetto](io.md#i-pacchetti) con una tabella in JSON, due immagini KTX2 per pagina, le sonde di luce e, per ogni sonda di riflessione, un'immagine.
- **È un sorgente:** `kay-cook` non lo rifà, e cancellarlo vuol dire ricalcolare. Non va nel repository di questo progetto (`.gitignore`), perché pesa megabyte e ognuno lo può rifare.
- **Se una mesh cambia dopo il calcolo**, o cambia la densità di un oggetto, la sua luce non sta più al posto giusto: `kay-cook` lascia quell'oggetto senza lightmap, con un avviso, e tiene le altre. Un oggetto spostato tiene la sua, che però ha la luce del posto di prima.

## Come funziona

Il lavoro passa per cinque posti:

1. [`kay-cook`](cook.md#le-uv-delle-lightmap) stende la superficie di ogni mesh su un rettangolo di texel, il suo *layout*. Nessun pezzo sta sopra un altro.
2. `bake` mette un rettangolo per ogni oggetto nelle pagine dell'*atlante*, e trova il punto della superficie sotto ogni texel (il *G-buffer* delle lightmap).
3. Il *path tracer* parte da quei punti: segue la luce a ritroso, di superficie in superficie, fino alle lampade.
4. Il risultato diventa un'immagine: il *denoiser* e un *filtro* tolgono il rumore, e le *cuciture* tra i pezzi di una stessa superficie si chiudono.
5. Il *codificatore* la comprime in BC6H, un byte per texel invece di dodici.

## Usare la libreria

`LevelBaker` mette in fila tutto il resto di questa scheda, un pezzo di lavoro alla volta: un programma può mostrare a che punto è, e fermarsi.

```cpp
#include "kay/bake/LevelBaker.h"

// gpuAssets ha le mesh del livello, da firstMesh in poi, ed è nato con rayGeometry (più sotto).
kay::bake::LevelBakerDesc desc;
desc.pathTracer = pathTracerShader; // bin/shaders/path_tracer.spv
desc.encoder = encoderShader;       // bin/shaders/bc6h_encoder.spv
desc.samples = 256;
auto baker = kay::bake::LevelBaker::create(*device, gpuAssets, *firstMesh, level, asset, desc, jobs);
while (baker && !baker->isDone())
{
    if (!baker->step()) // un decimo di secondo di raggi (stepSeconds), o i secondi che servono a finire una pagina
    {
        return false; // il log dice perché
    }
    showProgress(baker->progress().done);
}
kay::import::BakedLightmaps lightmaps = baker->takeResult(); // import::writeLightmapFile le salva
```

Quanti raggi entrano in un passo lo decide da sé, misurando i passi prima: così un passo dura lo stesso su una GPU lenta e su una veloce. Un esempio completo, dalla cartella dei contenuti al file, è `tools/bake/program/BakeCommand.cpp`.

## L'atlante e i texel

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
| `direct` | La luce che arriva dritta dalle lampade `baked`. Si calcola una volta sola e non ha rumore |
| `indirect` | I rimbalzi della luce di tutte le lampade, le superfici che emettono, il cielo. È una media di campioni, con un rumore che si dimezza ogni volta che i campioni quadruplicano |
| `directDirection`, `indirectDirection` | Da dove arriva in media ognuna delle due; il vettore è corto quando la luce viene da tutte le parti |
| `insideFraction` | Quanti raggi vedono per primo il retro di un solido, o qualcosa a meno di `gap`. Vicino a 1, il texel è dentro un muro, sotto un mobile o in una fessura: nessuno lo può vedere, e la sua luce non vale niente |
| `litPaths` | Quanti campioni hanno trovato una luce. Se sono pochi, un texel accanto può non averne trovata per caso: lo usa `buildLightmapImage` |

**Le impostazioni** (`PathTracerSettings`):

| Campo | Default | A cosa serve |
| --- | --- | --- |
| `bounces` | 64 | Le superfici che un cammino incontra al massimo |
| `sureBounces` | 3 | Dopo queste, un cammino può finire a caso, e più è buio prima finisce. In media la luce è quella giusta |
| `sky` | nero | La luce di fuori, per le finestre: un colore uniforme in cd/m² |
| `emissiveScale` | 1 | Come `r.emissiveScale` nel gioco |
| `gap` | 2 cm | Una superficie che ha qualcosa davanti così vicino è in una fessura: conta in `insideFraction`. Con 0 contano solo i solidi |
| `seed` | 1 | Lo stesso numero dà sempre la stessa luce, anche se il lavoro si divide in un altro modo |

Cosa vedono i raggi:

- **Bloccano e riflettono la luce** tutti gli oggetti fermi, anche quelli senza lightmap. Ciò che si può muovere non c'è, e nemmeno le lampade `realtime` (`stillScene`).
- **I buchi** di un materiale con la maschera lasciano passare la luce, e il vetro (`Blend`) la lascia passare tutta, senza colorarla.
- **Le superfici** mandano la luce in tutte le direzioni allo stesso modo, con il loro colore di base; anche i metalli, come se fossero ruvidi.
- **Le lampade** seguono le stesse formule del gioco. Ciò che sta a meno di 5 cm da una lampada non la copre, come nelle shadow map: di solito è il suo paralume. Per questo non ne riflette nemmeno la luce: la lampada la dà già tutta.
- **Le normal map** non contano: la luce si calcola sulla superficie liscia.

## Dal rumore all'immagine

```cpp
#include "kay/bake/Denoiser.h"
#include "kay/bake/LightmapFilter.h"
#include "kay/bake/LightmapImage.h"
#include "kay/bake/LightmapSeams.h"

auto denoiser = kay::bake::Denoiser::create();
const auto seams = kay::bake::findLightmapSeams(*atlas, asset); // un elenco per ogni pagina

kay::bake::LightmapImage image = kay::bake::buildLightmapImage(atlas->pages[page], pageTexels, *light);
const kay::bake::LightmapFilter filter(atlas->pages[page], pageTexels, texelSize, &jobs); // in metri
filter.spreadFireflies(image);
if (denoiser->denoise(image)) // la sola luce indiretta: quella delle lampade non ha rumore
{
    filter.smooth(image);
    kay::bake::addDirectLight(image, pageTexels, *light);
    filter.lightDarkCharts(image);
    kay::bake::fillLightmap(image);
    kay::bake::closeLightmapSeams(image, seams[page]);
}
```

**L'immagine** (`LightmapImage`) ha per ogni texel la luce, la direzione e uno stato:

| Stato | Cosa vuol dire |
| --- | --- |
| `Lit` | Il texel ha una luce sua, che può essere zero per caso |
| `Dark` | Il texel ha una superficie, e non ci arriva nessuna luce |
| `Hidden` | La superficie è dentro qualcos'altro o in una fessura (`insideFraction` oltre 0,5), e la sua luce non vale niente |
| `Free` | Nessuna superficie lo tocca |

**Zero per caso, o buio davvero?** Un pannello piccolo lo trova un raggio ogni tanto: con pochi campioni molti texel non lo incontrano mai, e altri lo incontrano più del dovuto. La media è giusta solo se si contano tutti, anche gli zeri. `buildLightmapImage` guarda quindi i texel attorno, entro 4 e sullo stesso pezzo: se hanno trovato luce con pochi campioni, in media non più di 6 (`litPaths`), lo zero è un caso e il texel è `Lit`. Se l'hanno trovata con molti, o con nessuno, lì la luce non arriva: il texel è `Dark`.

**Il denoiser** è la rete di Open Image Denoise fatta per le lightmap. Lavora sulla CPU, con thread suoi. I pezzi di superficie (*chart*) stanno a due o tre texel l'uno dall'altro, e da sola la rete porterebbe la luce di uno molto chiaro in quello buio accanto: per questo ogni pezzo si divide prima per la sua luce media, e si rimoltiplica dopo.

**Il filtro** (`LightmapFilter`) fa ciò che la rete da sola non può. Lei vede la pagina, dove una porta è fatta di tanti pezzi stretti, e in un pezzo di pochi texel non distingue il rumore dalla luce. Il filtro confronta invece i texel che sono vicini *nel livello*, di qualsiasi pezzo siano, purché stiano sullo stesso piano e guardino dalla stessa parte:

| Funzione | Quando | Cosa fa |
| --- | --- | --- |
| `spreadFireflies` | Prima della rete | Un texel molto più chiaro di quelli attorno (una *lucciola*: un cammino finito per caso accanto a una lampada) dà a loro la luce che ha in più. La luce in tutto resta la stessa |
| `smooth` | Dopo la rete | Ogni texel diventa la media dei vicini che hanno una luce simile alla sua. Ciò che cambia di colpo, come il piede di un mobile, resta netto |
| `lightDarkCharts` | Dopo `smooth` | Un pezzo dove nessun texel ha luce, come il fianco di un'asse in una fessura, la prende dai texel illuminati dello stesso oggetto, entro 2 texel |

**Il riempimento** (`fillLightmap`) dà una luce a chi non ne ha:

- un texel nascosto la prende dal pezzo di superficie a cui appartiene, così un muro resta chiaro fino al piede del mobile che ha davanti;
- uno buio la prende solo entro 4 texel da uno illuminato. Il pavimento di una stanza senza lampade resta nero, anche se è lo stesso della stanza accanto;
- uno libero la prende dai vicini, fino a 4 texel di distanza: il filtro della GPU legge anche loro.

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
- Ciò che supera 65.504 lx diventa 65.504. Nella stanza non succede a nessun texel.
- Ogni texel conta in proporzione alla sua luce: un errore di 1 lx si vede nel buio, non sotto una lampada.
- `decoded` serve a misurare cosa si è perso senza rileggere la texture.

La **direzione** della luce va in BC7, con il codificatore delle altre texture ([import](import.md#preparare-una-texture)): `TextureUse::Data`, senza mipmap.

## Chi ha una lightmap

Lo decide il [livello](scene.md#le-lightmap-di-un-livello): tutti gli oggetti fermi, tranne quelli esclusi. Ciò che ha una massa, e ciò che gli sta attaccato, prende la luce dalle sonde.

## Le sonde

Dopo le pagine, `LevelBaker` calcola le sonde: la luce che arriva in un punto da ogni parte, per gli oggetti che non hanno una lightmap. Dove stanno lo decide il [livello](scene.md#la-luce-in-un-punto).

Una sonda (`assets::LightProbe`, 82 byte) contiene:

- **l'illuminamento** di una superficie rivolta in ogni direzione, in lux: nove colori, le armoniche sferiche fino al grado 2 ([`math::SphericalHarmonics`](math.md#armoniche-sferiche)). Ci sono gli stessi contributi di una lightmap: i rimbalzi, le superfici luminose, il cielo e le lampade `baked`;
- **quanto sono lontane le superfici** in 26 direzioni, fino a due passi della griglia: così il gioco sa quali sonde stanno dietro un muro;
- **se sta dentro un solido**, e allora non la usa nessuno.

Il calcolo:

- **Lo stesso path tracer dei texel** segue i raggi, che però partono in ogni direzione. I campioni sono otto volte quelli di un texel (`LevelBaker::kProbeSamples`), perché nessuna rete toglie poi il rumore.
- **Il rumore** lo riduce `buildLightProbes`: mescola ogni sonda con quelle accanto che vede, sempre a coppie opposte, così una luce che cresce da un lato all'altro resta com'è. La luce diretta delle lampade `baked` non ha rumore e non si tocca.

Nella stanza, a mezzo metro l'una dall'altra, sono 7.500: 600 KiB. L'errore della luce media di una sonda tipica (la mediana) è del 6,5% con 512 campioni, del 2,3% con 4.096. Una su cento sbaglia ancora del 18%: di solito è vicina a un pannello piccolo e molto chiaro, che pochi raggi trovano.

Si [guardano nel gioco](game.md#la-luce-di-un-livello) come sfere bianche: `--debug-draw probes` nella sandbox, "Light probes" nel menu Window dell'editor.

## Le sonde di riflessione

Per ultime, `LevelBaker` fa le sonde di riflessione (`ReflectionBaker`): immagini di ciò che c'è attorno a un punto, in tutte le direzioni, che vetri, metalli e pavimenti lucidi riflettono. Dove stanno lo decide il [livello](scene.md#i-riflessi): una per cella, più quelle messe a mano.

Ogni sonda passa per tre mani:

1. **`ReflectionCapture`** disegna le sei facce con il renderer del gioco, dopo che le lightmap sono pronte: uno specchio mostra la stanza come la vede chi gioca. Ogni faccia si disegna al doppio della misura e si riduce.
2. **`ReflectionFilter`** ne fa le versioni sfocate, una per ogni rugosità: la prima è uno specchio, l'ultima è per una superficie ruvida del tutto.
3. **`Bc6hEncoder`** le comprime, come le pagine.

- **Le lampade `mixed` ci sono tutte**, con i riflessi e l'ombra; quelle `realtime` no, perché nel gioco possono essere spente.
- **Nelle immagini niente riflette le altre sonde**: uno specchio visto in uno specchio mostra solo la luce della sua lightmap.
- **Quanto pesano:** con le facce da 512 texel, una sonda occupa 2 MiB di memoria video e circa 1,8 su disco. Sulla Radeon del Ryzen 3 5300U si fa in due o tre secondi.

Si [guardano nel gioco](game.md#la-luce-di-un-livello) come sfere a specchio: `--debug-draw reflections` nella sandbox, "Reflection probes" nel menu Window dell'editor.

## Vederle nel gioco

```sh
./build/release/bin/kay-sandbox --level room                            # con le lightmap, se ci sono
./build/release/bin/kay-sandbox --level room --set r.lightmaps=off      # senza
./build/release/bin/kay-sandbox --level room --view lightmap            # la loro luce da sola
```

L'[editor](editor.md#calcolare-le-lightmap) le mostra e le ricalcola. Con `--content cooked` la sandbox aspetta quelle nuove: si lancia `kay-bake`, e quando finisce la stanza cambia luce da sola. Come entrano nell'immagine, e quanto costano, è in [render](render.md#le-lightmap).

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
| Un campione per ogni texel | 764 ms | 599 ms |

Nella stanza `kay-bake` finisce in 194 secondi con 256 campioni, circa 13 minuti con 1.024. Per il livello di prova, tutte e tre le pagine, con 256 bastano 7 minuti (425 secondi), e il file è di 19 MB senza le sonde di riflessione. Le [sonde](#le-sonde) vanno aggiunte: nella stanza, con 1.024 campioni, allungano il calcolo di poco più di un minuto. Con tutto, anche le 3 sonde di riflessione, la stanza chiede 839 secondi e il livello di prova, che ne ha 25, 514 con 256 campioni (2 gennaio 2027). La RTX 4060 ha l'hardware per i raggi ed è da misurare, non prima del 6 gennaio 2027.

La stanza ha le pareti chiare, e la luce vi rimbalza a lungo. Con i rimbalzi fissi bisogna scegliere tra buio e lentezza; con `sureBounces` no:

| Rimbalzi | Luce oltre quella diretta | Un campione |
| --- | --- | --- |
| 1 | 1,15 lx | 135 ms |
| 6 | 2,70 lx | 819 ms |
| 16 | 2,86 lx | 2.234 ms |
| Fino a 64, 3 sicuri | 2,87 lx | 764 ms |

Il rumore e le cuciture, sulla pagina della stanza, con la sola luce che va nella lightmap. L'errore è quello di un texel tipico (la mediana), contro un riferimento di 1.024 campioni:

| Campioni | Errore, con il rumore | Dopo la rete | Dopo il filtro | Differenza tra i due lati di una cucitura tipica, prima | Dopo |
| --- | --- | --- | --- | --- | --- |
| 16 | 34,3% | 17,2% | 13,9% | 19,7% | 0,7% |
| 64 | 23,4% | 13,2% | 11,3% | 14,9% | 0,6% |
| 256 | 16,2% | 11,0% | 10,6% | 12,1% | 0,5% |

- **Il riferimento ha anche lui un rumore**, metà di quello di 256 campioni: gli errori veri sono più bassi di così, e l'ultima riga è quasi tutta rumore suo.
- **Sono misure di M14.3**, fatte prima di contare anche i texel che non hanno trovato luce per caso ([Dal rumore all'immagine](#dal-rumore-allimmagine)). Nella stanza la differenza si vede solo con pochi campioni: con 16 la luce media era più alta del 17%, con 1.024 l'immagine è la stessa.
- **Il filtro conta sui pezzi piccoli.** Con 256 campioni, contro un riferimento di 4.096, quelli fino a 128 texel passano da un errore dell'11–13% a uno del 9–10%. Sulle pareti non cambia quasi niente: lì basta la rete.
- **Una cucitura su quattro** differisce di più della metà anche nel riferimento: sono pezzi minuscoli, o accanto a una lampada, dove un texel copre mezza superficie. Chiuderle cambia quei texel, e solo loro: la mediana resta all'11%.
- **Dividere ogni pezzo per la sua luce media** nella stanza conta poco: con 64 campioni l'errore ai bordi scende dal 24,2% al 23,6%. Serve dove un pezzo molto chiaro sta accanto a uno buio.

**Un pannello luminoso chiede più campioni di una lampada.** I raggi puntano dritti alle lampade, mentre un pannello lo trovano per caso. Nella scatola di Cornell, illuminata solo da un pannello di 50×40 cm, l'immagine si allontana così da quella con 4.096 campioni, in livelli su 255:

| Campioni | Differenza media |
| --- | --- |
| 16 | 16,3 |
| 64 | 5,7 |
| 256 | 3,2 |
| 1.024 | 1,6 |

Con pochi campioni restano macchie larghe, ma la luce in tutto è quella giusta. Dove si può, conviene che la luce di un pannello la dia una lampada, e che l'oggetto abbia `bakeEmission` spento: è ciò che fanno le plafoniere del livello di prova.

Tempi per quella pagina, dopo i raggi:

| | |
| --- | --- |
| Ordinare i texel per posizione | 0,1 s |
| Le lucciole | 1,2 s |
| La rete | 3,1 s |
| Il filtro | 1,3 s |
| I pezzi senza luce | 0,3 s |
| Il riempimento | 0,1 s |
| Chiudere le 71.883 cuciture | 2,3 s, più 0,4 per cercarle |

La compressione della stessa pagina, con 256 campioni:

| | Luce in BC6H | Direzione in BC7 |
| --- | --- | --- |
| Byte | 1,9 MB | 1,9 MB |
| Tempo | 1,5 s sulla GPU | 0,25 s, con 8 thread |
| Errore mediano | 0,19% | 0,007 (la lunghezza del vettore è al massimo 1) |
| Errore del texel peggiore su 20 | 3,0% | |
| Errore del texel peggiore su 100 | 6,8% | 0,19 |

Con i soli modi a una sfumatura il tempo scende a 0,25 s, ma il texel peggiore su 100 sbaglia del 9,3%. Dopo la compressione i due lati delle cuciture differiscono in media del 4,2%, contro il 2,0% di prima.

## Come si controlla

`tests/bake/PathTracerTests.cpp` confronta il path tracer con luce che si conosce:

- **la fornace:** una scatola chiusa, tutta uguale, dove una formula dice la luce dopo ogni rimbalzo;
- una lampada puntiforme, una spot e una direzionale su un pavimento, e l'ombra di uno schermo;
- un quadrato luminoso visto da sotto, e il rumore che si dimezza con il quadruplo dei campioni;
- un quadrato piccolo, che pochi raggi trovano: con 16 campioni la luce media è quella di 256;
- due lampade che illuminano un pavimento, visto da chi dà loro le spalle;
- una lampada con e senza paralume: la luce della stanza deve essere la stessa;
- i modi delle lampade, e un oggetto luminoso che non conta;
- maschere, vetro, texel dentro un solido o in una fessura, oggetti che si muovono.

`tests/bake/LightmapImageTests.cpp`, `DenoiserTests.cpp` e `LightmapSeamsTests.cpp` controllano il resto su pagine piccole: un rumore noto, un pezzo cento volte più chiaro di quello accanto, una cucitura tra due quadrati. La luce del path tracer con 16 campioni, dopo il denoiser, sta entro l'8% da quella con 1.024.

`tests/bake/BakeCommandTests.cpp` fa il giro intero su un livello piccolo: lo cuoce, ne calcola le lightmap, lo ricuoce e le legge come farà il gioco. Controlla anche che con `--background` il file sia identico. `tests/editor/LevelBakeTests.cpp` fa lo stesso giro dall'editor, con i programmi veri.

`tests/bake/CornellTests.cpp` confronta con un'immagine salvata tutto il percorso, dal file glTF al disegno del gioco. La scena è la scatola di Cornell, che `tests/bake/data/make_cornell.py` genera: una parete rossa, una verde, due blocchi e un pannello luminoso, senza lampade. Il test la calcola con 1.024 campioni e la confronta con `cornell.png`, fatta con 4.096: in media può differire di meno di 2 livelli su 255, e un pixel su 200 di più di 16. Oggi differisce di 1,6, sulla Radeon emulata come su llvmpipe. Chi cambia la luce di proposito rifà l'immagine con i comandi scritti in cima al test, e la guarda prima di accettarla.

`tests/bake/LightmapFilterTests.cpp` prova il filtro su una parete fatta di assi larghe due texel, sparse sulla pagina: il rumore scende a un sesto, un confine netto resta, e una lucciola non perde luce né la fa passare dall'altra parte del muro.

`tests/bake/Bc6hEncoderTests.cpp` confronta i texel che la GPU legge dalla texture con quelli che il codificatore ha previsto, modo per modo, e misura l'errore su un'immagine con una lampada, un'ombra e un bordo netto: in media sotto lo 0,6%.

Su una GPU AMD senza l'hardware per i raggi servono le ray query emulate: `ctest --preset debug -R ray-queries`.

## Regole

- Le strutture per i raggi si fanno una volta: se il livello cambia, si crea un altro `PathTracer`.
- `record` non deve tenere occupata la GPU per secondi, o il sistema la toglie al programma: un milione di raggi per volta (`1 << 20`) sono al massimo 126 ms sulla Radeon emulata. `LevelBaker` ci pensa da sé.
- Solo i triangoli pieni contano, non quelli dei livelli di dettaglio.
- Il risultato è lo stesso con qualsiasi numero di thread.
- Una mesh senza layout dà un avviso e resta senza lightmap: di solito il livello non è ancora passato da `kay-cook`.

## Cosa manca

| Funzione | Quando |
| --- | --- |
| La prova sulla RTX 4060 | Non prima del 6 gennaio 2027 |
