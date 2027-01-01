# math

> **Stato: pronto.** Vettori, matrici e quaternioni di GLM 1.0.3 con le convenzioni del progetto, più la proiezione con la Z invertita, la matrice di vista e la matrice delle normali. Da M6.1 anche i volumi con cui si decide cosa la camera può vedere: box, sfere, piani e frustum. Da M10.2 le pose, per ciò che si muove. Da M15.1 le armoniche sferiche, per la luce che arriva da ogni parte. Coperto da test.

| | |
| --- | --- |
| Target CMake | `kay::math` (porta con sé `kay::core` e GLM) |
| Header | `#include "kay/math/Math.h"`; `kay/math/Bounds.h` per i volumi; `kay/math/Pose.h` per le pose; `kay/math/SphericalHarmonics.h` per le armoniche sferiche; `kay/math/Reflection.h` per [descrivere](core.md#descrivere-un-tipo) i tipi che li contengono |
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
- **Matrici dai file:** `matrixFromColumns(valori)`, da 16 `f32` elencati colonna per colonna, come li scrive glTF e li tengono i nodi di `assets::SceneAsset`.
- **Volumi** (`Bounds.h`, M6.1): il box allineato agli assi (`Aabb`), la sfera, il piano e il `Frustum`, cioè lo spazio che una camera vede. Servono al [culling](render.md#cosa-si-disegna) e alla vista iniziale della sandbox.
- **Pose** (`Pose.h`, M10.2): posizione, rotazione e scala al posto di una matrice, e la strada tra due pose.
- **Angoli:** `radians` e `degrees` (anche in `constexpr`), e la costante `kPi`.
- **Sequenze di Halton:** `halton(indice, base)`, il numero `indice` della sequenza in quella base, in [0, 1): l'indice scritto nella base con le cifre specchiate dopo la virgola, così `halton(1, 2)` è 1/2, `halton(2, 2)` 1/4 e `halton(3, 2)` 3/4. I punti di due sequenze in basi prime diverse coprono un quadrato in modo uniforme, quanti che se ne prendano: il jitter della TAA usa le basi 2 e 3 ([render](render.md#il-jitter-e-la-velocity)).
- **Mezza precisione:** `halfToFloat(u16)`, il valore di un float a 16 bit IEEE 754 come lo tengono le texture `RGBA16_SFLOAT`, esatto, infiniti e NaN compresi. Serve a rileggere `hdr`: la usano la cattura della sandbox (`--capture`) e i test. `floatToHalf` fa il contrario, arrotondando al più vicino.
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

## Volumi e frustum

```cpp
#include "kay/math/Bounds.h"

using kay::math::Aabb;
using kay::math::Frustum;

Aabb box; // vuoto, finché non gli si aggiunge qualcosa
for (const Vec3& point : points)
{
    box.expand(point);
}
const Aabb world = kay::math::transform(model, box); // il box nel mondo

const Frustum frustum = Frustum::fromViewProjection(projection * view);
if (frustum.intersects(world))
{
    // la camera può vederlo: si disegna
}
```

| Tipo | Contenuto | Funzioni |
| --- | --- | --- |
| `Aabb` | `min` e `max`, in metri | `expand(punto)` e `merge(box)` lo allargano, `center()` e `size()`, `isEmpty()` |
| `Sphere` | `center` e `radius` | |
| `Plane` | `normal`, lunga 1, e `offset` | `distance(punto)`: metri dal piano, positivi dalla parte della normale |
| `Frustum` | `planes`: sinistra, destra, sotto, sopra, vicino, con le normali verso l'interno | `fromViewProjection(proiezione * vista)`, `contains(punto)`, `intersects(box)`, `intersects(sfera)` |

- **Un `Aabb` nasce vuoto:** il minimo sta sopra il massimo, e il primo punto aggiunto diventa entrambi. `center()` e `size()` hanno senso solo su un box non vuoto. Il box vuoto non è mai dentro un frustum.
- **`transform(matrice, box)`** dà il più piccolo box allineato agli assi che contiene quello trasformato, con il metodo di Arvo (1990), cioè senza calcolare gli otto spigoli. Vale per le trasformazioni affini, non per le proiezioni. Se la trasformazione gira il box, il risultato è più grande di quello di partenza.
- **I piani sono cinque, non sei:** con la Z invertita e il piano lontano all'infinito non c'è un limite in profondità.
- **Il test non scarta mai ciò che si vede.** Può dire di sì a un volume appena fuori da uno spigolo del frustum, e allora si disegna qualcosa in più: nella stanza di prova succede in media a 1,6 parti su 42 ([ottimizzazioni](../ottimizzazioni.md#provate-e-scartate)). Con una trasformazione che non è fatta di numeri il box diventa vuoto, e chi disegna tratta un box vuoto come visibile.
- I piani sono nello spazio da cui parte la matrice: con `proiezione * vista` nel mondo, con `proiezione * vista * modello` nello spazio dell'oggetto.

## Pose

```cpp
#include "kay/math/Pose.h"

const kay::math::Pose from = kay::math::poseFromMatrix(transform); // position, rotation, scale
kay::math::Pose to = from;
to.rotation = glm::angleAxis(kay::math::radians(90.0f), Vec3(0.0f, 1.0f, 0.0f)) * from.rotation;
const Mat4 halfway = kay::math::interpolate(from, to, 0.5f).matrix(); // girato di 45 gradi
```

- Ciò che si muove si descrive così e non con una matrice: la media di due matrici girate deforma l'oggetto. Posizione e scala vanno in linea retta, la rotazione a velocità costante lungo l'arco più corto.
- `poseFromMatrix` dà a una matrice specchiata una scala negativa lungo x. Un taglio (*shear*), che nasce girando dentro un genitore con una scala non uniforme, si perde.

## Cubemap

`kay/math/Cubemap.h` dice come sono girate le sei facce di una [cubemap](rhi.md): `cubeDirection(faccia, u, v)` è la direzione che un punto di una faccia mostra, `cubeTexelSolidAngle` quanta parte della sfera riempie un texel, `cubeFace` gli assi di una faccia. L'immagine di una faccia è lo specchio di ciò che vedrebbe una camera: chi la disegna la rovescia.

## Armoniche sferiche

Un colore diverso per ogni direzione, in nove coefficienti: quanto basta per la luce che una superficie opaca riceve da tutto ciò che ha attorno. Le usano le [sonde](bake.md#le-sonde).

```cpp
#include "kay/math/SphericalHarmonics.h"

kay::math::SphericalHarmonics luce;
// Una luce che viene dall'alto: la direzione è lunga 1, il colore è l'illuminamento di chi la guarda.
kay::math::addLight(luce, Vec3(0.0f, 1.0f, 0.0f), Vec3(300.0f));
// Quanta ne riceve un lato rivolto da una parte o dall'altra.
const kay::math::SphericalHarmonics ricevuta = kay::math::illuminanceFrom(luce);
const Vec3 sopra = kay::math::valueAt(ricevuta, Vec3(0.0f, 1.0f, 0.0f));
```

- Si sommano e si scalano: una media di più luci è la media dei coefficienti.
- Sono morbide: una lampada sola diventa una macchia larga. Per l'illuminamento va bene, per un riflesso no.
- Accanto a una luce forte il valore può scendere un poco sotto lo zero: chi disegna lo ferma a zero.

## Regole

- GLM si usa solo attraverso `kay::math`: collega il target `kay::math` e includi `kay/math/Math.h`, così arrivano anche le macro.
- I costruttori di default di GLM non inizializzano: scrivi sempre il valore, per esempio `Vec3 position{0.0f}` o `Mat4(1.0f)` per l'identità.
- Le proiezioni di GLM non hanno la Z invertita: per la camera usa `perspectiveReverseZ`.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Pose al posto delle matrici nel `Transform` della scena | Con l'editor (v0.3, M13) | `scene` usa matrici, come i nodi glTF che le danno così; le pose servono a un editor |
| Versioni SIMD, anche del test del frustum | Se il profiler lo chiede | GLM resta in C++ semplice; si sostituisce solo se serve (ARCHITECTURE.md §2). Oggi il culling di 140 parti costa un centesimo di millisecondo |
