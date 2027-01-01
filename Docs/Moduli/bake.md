# bake

> **Stato: in costruzione (M14).** Oggi decide dove va la lightmap di ogni oggetto fermo di un livello, e quale punto della superficie sta sotto ogni suo texel. La luce non la calcola ancora: arriva con il path tracer di M14.2.

| | |
| --- | --- |
| Target CMake | `kay::bake` |
| Header | `#include "kay/bake/LightmapAtlas.h"`, `#include "kay/bake/LightmapGBuffer.h"` |
| Sorgente | `tools/bake/` |
| Dipende da | `core`, `math`, `assets`, `scene` |
| Dove gira | Solo negli strumenti, mai nel gioco |

## A cosa serve

Calcola prima, con calma, la luce che nel gioco costerebbe troppo: la luce che rimbalza tra le pareti diventa una texture, la *lightmap*, e il gioco la legge soltanto.

Il lavoro passa per tre posti:

1. [`kay-cook`](cook.md#le-uv-delle-lightmap) stende la superficie di ogni mesh su un rettangolo di texel, il suo *layout*. Nessun pezzo sta sopra un altro.
2. `bake` mette un rettangolo per ogni oggetto nelle pagine dell'*atlante*, e trova il punto della superficie sotto ogni texel (il *G-buffer* delle lightmap).
3. Il path tracer parte da quei punti (M14.2).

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

## Regole

- Solo i triangoli pieni contano, non quelli dei livelli di dettaglio.
- Il risultato è lo stesso con qualsiasi numero di thread.
- Una mesh senza layout dà un avviso e resta senza lightmap: di solito il livello non è ancora passato da `kay-cook`.

## Cosa manca

| Funzione | Quando |
| --- | --- |
| Il path tracer, con le ray query di Vulkan | M14.2 |
| Togliere il rumore e le cuciture, comprimere in BC6H | M14.3 |
| Le lightmap nel gioco, e il calcolo dall'editor | M14.4 |
| Le sonde di irradianza e di riflessione | M15 |
