# math

> **Stato: pronto.** Vettori, matrici e quaternioni di GLM 1.0.3 con le convenzioni del progetto, più la proiezione con la Z invertita, la matrice di vista e la matrice delle normali. Coperto da test.

| | |
| --- | --- |
| Target CMake | `kay::math` (porta con sé `kay::core` e GLM) |
| Header | `#include "kay/math/Math.h"` |
| Namespace | `kay::math` |
| Dipende da | `core` |
| Librerie | GLM 1.0.3, solo header |

## A cosa serve

Dà a tutti i moduli gli stessi tipi matematici, con le stesse convenzioni della GPU: una matrice calcolata in C++ si copia così com'è nelle push constant o in un buffer, e lo shader la usa con `mul(M, v)`. Non usa né SDL né Vulkan.

## Cosa fa già

- **Tipi:** `Vec2`, `Vec3`, `Vec4`, `Mat3`, `Mat4`, `Quat`, cioè i tipi `float` di GLM. Non hanno spazi in memoria: `Vec3` occupa 12 byte, `Mat3` 36, `Mat4` 64, come nello scalar layout degli shader.
- **Proiezione:** `perspectiveReverseZ(fovY, aspect, nearPlane)`, con la Z invertita e il piano lontano all'infinito.
- **Vista:** `lookAt(eye, target, up)`, destrorsa.
- **Normali:** `normalMatrix(transform)`, l'inversa trasposta della parte 3×3 di una trasformazione. Porta le normali attraverso la trasformazione e le tiene perpendicolari alla superficie anche con una scala non uniforme; i risultati vanno normalizzati. Una trasformazione che schiaccia lo spazio (determinante 0) non ha inversa: torna la sua parte 3×3. Il G-buffer la usa per ogni istanza.
- **Matrici dai file:** `matrixFromColumns(valori)`, da 16 `f32` elencati colonna per colonna, come li scrive glTF e li tiene `assets::SceneAsset`, che non conosce questo modulo.
- **Angoli:** `radians` e `degrees` (anche in `constexpr`), e la costante `kPi`.
- **Mezza precisione:** `halfToFloat(u16)`, il valore di un float a 16 bit IEEE 754 come lo tengono le texture `RGBA16_SFLOAT`, esatto, infiniti e NaN compresi. Serve a rileggere `hdr`: la usano la cattura della sandbox (`--capture`) e i test.
- **Tutto GLM:** prodotti, normalizzazioni, trasformazioni, quaternioni si scrivono con le funzioni di GLM (`glm::dot`, `glm::normalize`, `glm::translate`, ...), che lavorano direttamente su questi tipi.

## Come si usa

```cpp
#include "kay/math/Math.h"

using kay::math::Mat4;
using kay::math::Vec3;

const Mat4 view = kay::math::lookAt(Vec3(1.6f, 1.3f, 2.4f), Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
const Mat4 projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 16.0f / 9.0f, 0.1f);
const Mat4 model = glm::translate(Mat4(1.0f), Vec3(0.0f, 0.5f, 0.0f));
const Mat4 clipFromObject = projection * view * model; // da copiare nelle push constant
```

### Convenzioni

Sono quelle di [ARCHITECTURE.md §4](../../ARCHITECTURE.md#4-fondamenta-vulkan):

- sistema destrorso, Y in alto, 1 unità = 1 metro; la camera guarda lungo la sua -Z;
- matrici per colonne, in memoria come negli shader: la traslazione sta negli elementi 12, 13 e 14;
- si moltiplica a sinistra: `projection * view * model * punto`, come `mul(M, v)` negli shader;
- angoli in radianti.

### La proiezione con la Z invertita

`perspectiveReverseZ(fovY, aspect, nearPlane)` vuole il campo visivo verticale in radianti, il rapporto larghezza/altezza e la distanza del piano vicino in metri. Un punto sul piano vicino ha profondità 1, la profondità scende verso 0 allontanandosi e non arriva mai a 0: non c'è un piano lontano. Per questo il buffer di profondità si pulisce a 0 e le pipeline confrontano con `GreaterOrEqual` (vedi [rhi](rhi.md#pipeline)). Con la Z invertita e i float a 32 bit la precisione resta buona anche lontano.

La matrice non capovolge la Y: ci pensa il viewport con altezza negativa che imposta `rhi`.

### Configurazione di GLM

Le macro di GLM sono fissate sul target CMake `kay-glm`, quindi valgono uguali in ogni file che include GLM:

| Macro | Effetto |
| --- | --- |
| `GLM_FORCE_DEPTH_ZERO_TO_ONE` | Le proiezioni di GLM (`glm::perspective`, `glm::ortho`, ...) danno la profondità da 0 a 1, come Vulkan |
| `GLM_FORCE_EXPLICIT_CTOR` | Le conversioni tra tipi diversi vanno scritte: `Vec3(v4)`, non un'assegnazione che perde la quarta componente |

Le estensioni sperimentali di GLM (`GLM_ENABLE_EXPERIMENTAL`, la cartella `gtx`) restano spente.

## Regole

- GLM si usa solo attraverso `kay::math`: collega il target `kay::math` e includi `kay/math/Math.h`, così arrivano anche le macro.
- I costruttori di default di GLM non inizializzano: scrivi sempre il valore, per esempio `Vec3 position{0.0f}` o `Mat4(1.0f)` per l'identità.
- Le proiezioni di GLM non hanno la Z invertita: per la camera usa `perspectiveReverseZ`.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Tipi per le trasformazioni della scena (posizione, rotazione, scala) | Con l'editor (v0.3, M13) | `scene` usa matrici, come i nodi glTF che le danno così; i tipi separati servono a un editor |
| Volumi e test di visibilità (frustum, sfere, AABB) | M6.1 | Per il frustum culling |
| Versioni SIMD | Se il profiler lo chiede | GLM resta in C++ semplice; si sostituisce solo se serve (ARCHITECTURE.md §2) |
