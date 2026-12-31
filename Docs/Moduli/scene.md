# scene

> **Stato: parziale.** La `Scene` (da M4.2) tiene i nodi con le trasformazioni in gerarchia, le mesh e le luci che i nodi collocano, e la camera; si costruisce da una scena glTF caricata con [assets](assets.md). La `Camera` e il suo movimento libero sono di M2; da M5.4 la camera ha apertura, tempo e ISO, da cui viene la sua esposizione. Da M9.1 un livello ha celle e portali, e la scena sa in quali celle sta ogni oggetto; da M9.2 `VisibleCells` dice quali celle si vedono da un punto.

| | |
| --- | --- |
| Target CMake | `kay::scene` (porta con sé `kay::assets`, `kay::math` e `kay::core`) |
| Header | `#include "kay/scene/Scene.h"`, che include anche `kay/scene/Camera.h` |
| Namespace | `kay::scene` |
| Dipende da | `core`, `math`, `assets` |

## A cosa serve

Descrive il mondo del gioco:

- **Nodi:** trasformazioni in una gerarchia, ognuna rispetto al nodo da cui il nodo dipende.
- **Istanze:** una mesh collocata da un nodo. I materiali stanno nelle parti della mesh ([assets](assets.md)), non nell'istanza.
- **Luci:** direzionali, puntiformi e spot collocate da un nodo, con l'intensità in unità fisiche: candele, e lux per quelle direzionali.
- **Camera:** la posizione, la direzione e l'esposizione, come in una macchina fotografica: apertura, tempo e ISO.
- **Celle e portali:** le stanze di un livello e le aperture tra loro, che dicono da dove si vede cosa.

A ogni frame il programma copia da `scene` ciò che serve in una struttura semplice, `RenderView` (camera, istanze, luci), e la passa a [render](render.md), che non conosce `scene`. Così il renderer si può provare da solo, e in futuro potrà girare su un altro thread.

`scene` non conosce nemmeno `platform`: tasti e mouse li traduce il programma (vedi sotto). Gli oggetti stanno in semplici array con handle (`HandlePool` di [core](core.md)): niente ECS, per ora. Il 16 dicembre 2026 il progetto ha deciso che in M10.1 la scena diventa un ECS scritto da noi (ARCHITECTURE.md §8): grazie alla `RenderView`, `render` non cambia.

## Cosa fa già

- **`Scene`:** nodi con la trasformazione locale e quella nel mondo, aggiornata solo dove qualcosa è cambiato; istanze di mesh e luci collocate dai nodi; la camera della scena. Distruggere un nodo distrugge tutto ciò che ne dipende. `addAsset` aggiunge i nodi, le istanze e le luci di una `SceneAsset`: dalla stanza di prova di M4.4, 65 nodi e 64 istanze, che la sandbox carica con `--scene` ([sandbox](sandbox.md#la-stanza-di-prova)).
- **`Camera`:** posizione, direzione data da yaw e pitch (senza roll), campo visivo verticale e piano vicino; dà la matrice di vista e quella di proiezione con la Z invertita. Da apertura, tempo e ISO dà l'esposizione in EV100.
- **`CellGraph`** (M9.1): le celle e i portali di un livello; in quale cella sta un punto, e quali celle toccano un box o una sfera. La `Scene` ne ha uno, che `addAsset` riempie.
- **`VisibleCells`** (M9.2): le celle che si vedono da un punto attraverso i portali, e la parte dell'immagine in cui si vedono. Chi disegna lascia fuori il resto.
- **Movimento libero:** `applyFlyInput` gira e sposta la camera a partire da un `FlyCameraInput`, cioè da ciò che il giocatore chiede in un frame.

## Come si usa

### La scena

```cpp
#include "kay/scene/Scene.h"

kay::scene::Scene scene;

// Da un file glTF caricato con assets::loadGltf: nodi, istanze e luci.
const std::vector<kay::scene::NodeHandle> nodes = scene.addAsset(*asset);

// O a mano.
kay::scene::NodeDesc desc;
desc.name = "Lampada";
desc.parent = nodes[0]; // nessuno: un nodo radice
desc.localTransform = glm::translate(kay::math::Mat4(1.0f), kay::math::Vec3(0.0f, 2.5f, 0.0f));
const kay::scene::NodeHandle lamp = scene.createNode(desc);
kay::assets::Light light;
light.type = kay::assets::LightType::Point;
light.intensity = 200.0f; // candele
static_cast<void>(scene.createLight(lamp, light));

// A ogni frame: si spostano i nodi, poi si aggiornano le trasformazioni nel mondo.
scene.setLocalTransform(lamp, nuovaTrasformazione);
scene.updateTransforms();
```

**Nodi.** `createNode(desc)` crea un nodo con un nome, il nodo da cui dipende (`parent`, che deve essere vivo; nessuno per una radice) e la trasformazione locale, rispetto al genitore. Il genitore non cambia più dopo la creazione.

- `worldTransform(nodo)` è la trasformazione rispetto alla scena. Un nodo nuovo la ha subito, calcolata da quella del genitore.
- `setLocalTransform(nodo, matrice)` cambia la trasformazione locale; le trasformazioni nel mondo del nodo e dei suoi discendenti si aggiornano alla prossima `updateTransforms()`.
- `updateTransforms()` ricalcola solo ciò che è cambiato dall'ultima chiamata: i nodi spostati e i loro discendenti. Si chiama una volta per frame, dopo aver spostato i nodi e prima di leggere le trasformazioni.
- `previousWorldTransform(nodo)` è la trasformazione nel mondo prima dell'ultima `updateTransforms()`, cioè quella del frame prima: dice quanto si è mosso il nodo in un frame, per la velocity della TAA ([render](render.md#il-jitter-e-la-velocity)). Un nodo creato dopo la penultima chiamata non si è mosso: la sua è uguale a `worldTransform` (M6.4).
- `destroyNode(nodo)` distrugge il nodo, i suoi discendenti e le istanze e le luci che collocano: tutti i loro handle scadono.
- `localTransform`, `parent`, `name`, `nodeCount`, `isAlive` dicono il resto.

Le matrici sono per colonne, con le convenzioni di [math](math.md): metri, sistema destrorso, Y in alto.

**Istanze di mesh.** `createMeshInstance(nodo, mesh, box)` colloca una mesh nel punto del nodo. `mesh` è un numero del programma: la scena lo passa avanti senza interpretarlo, e di solito è la posizione della mesh nell'elenco di quelle caricate sulla GPU. `box`, nello spazio del nodo, è il box della mesh, da cui si sa in quali [celle](#celle-e-portali) sta l'istanza; senza, in nessuna. `destroyMeshInstance`, `node(istanza)`, `mesh(istanza)` e `meshInstanceCount()` completano l'insieme.

**Luci.** `createLight(nodo, luce)` colloca una luce, descritta da un `assets::Light`: tipo, colore, intensità (candele, o lux per le direzionali), portata e coni degli spot. La luce sta nell'origine del nodo e illumina lungo il suo asse -Z. `light(handle)` la restituisce modificabile, per cambiarne colore o intensità mentre il programma gira; `node(handle)` dà il nodo che la colloca, da spostare o girare con `setLocalTransform`. Distruggere quel nodo toglie anche la luce.

La sandbox aggiunge ogni luce su un nodo radice suo, così spostarla non sposta altro: `sandbox::addLight` in `sandbox/src/SceneLights.cpp`, dove ci sono anche le conversioni tra la trasformazione di un nodo e posizione, yaw e pitch. La finestra "Scene" ([sandbox](sandbox.md#la-finestra-scene)) è l'esempio completo di luci che cambiano mentre il programma gira.

**Da una scena glTF.** `addAsset(asset, placement)` crea un nodo per ogni nodo della `SceneAsset`, nello stesso ordine, e restituisce i loro handle in quell'ordine; per ogni nodo che colloca una mesh crea un'istanza, e per ogni nodo che colloca una luce crea la luce. Con `AssetPlacement`:

| Campo | Default | Significato |
| --- | --- | --- |
| `parent` | nessuno | Il nodo da cui dipendono le radici della `SceneAsset`; nessuno: diventano radici della scena |
| `firstMesh` | 0 | Si somma ai numeri delle mesh della `SceneAsset`: quando il programma tiene in un solo elenco le mesh di più file, l'inizio di quelle di questo file |

**Ogni frame verso render.** `forEachMeshInstance(fn)` e `forEachLight(fn)` chiamano `fn` per ogni istanza e ogni luce, insieme alla trasformazione nel mondo del loro nodo. Con queste il programma riempie la `RenderView` di [render](render.md#renderview); la sandbox lo fa in `sandbox/src/SceneView.cpp`, un esempio da copiare.

**La camera della scena.** `scene.camera()` restituisce la `Camera` da cui si guarda il frame, descritta qui sotto.

### Celle e portali

Una **cella** è lo spazio dentro una stanza o un corridoio: un volume convesso, descritto dai suoi piani. Un **portale** è l'apertura tra due celle: un poligono convesso. Vengono dai nodi `cell.<nome>` e `portal.<cella>.<cella>` del file glTF ([import](import.md#celle-e-portali)), e `addAsset` li aggiunge a quelli della scena, spostati come il nodo `placement.parent` in quel momento. Da lì non si muovono più: un livello non si sposta.

```cpp
const kay::scene::CellGraph& level = scene.cells();
if (const kay::u32 cell = level.cellAt(scene.camera().position); cell != kay::scene::kNoCell)
{
    kay::logInfo("La camera è in {}, con {} porte", level.cells()[cell].name, level.portalsOf(cell).size());
}
for (const kay::u32 cell : scene.cellsOf(istanza)) { /* le celle in cui sta un oggetto */ }
```

- `cellAt(punto)` dà il numero di una cella, da 0, o `kNoCell`. Sul confine tra due vale la prima; un millimetro di tolleranza chiude le fessure tra celle che si toccano.
- `cells()` e `portals()` danno gli elenchi, `portalsOf(cella)` i portali di una cella, `edgesOf(cella)` gli spigoli del suo volume, per disegnarli.
- `findCells(box, celle)` e `findCells(sfera, celle)` danno tutte le celle che il volume tocca.
- **`cellsOf(istanza)`:** le celle in cui il box dell'istanza entra per più di un centimetro. Una porta sta in entrambe le stanze; un muro appoggiato al confine solo nella sua.
- **`cellsOf(luce)`:** le celle che la portata della luce raggiunge.
- **Un elenco vuoto vuol dire "dappertutto"**, non "da nessuna parte": un oggetto fuori da ogni cella, come i muri esterni, una luce senza portata o una direzionale. Va sempre disegnato.

Gli elenchi li aggiorna `updateTransforms()`, solo per ciò che si è mosso, per gli oggetti nuovi e per le luci la cui portata è cambiata: a scena ferma non costano nulla. Nel livello di prova (891 istanze, 25 celle) trovarli tutti richiede 0,1 ms, e `cellAt` 0,03 µs (Ryzen 3 5300U, `release`, 31 dicembre 2026).

### Cosa si vede da qui

Da una stanza chiusa si vede solo ciò che le sue porte mostrano. `VisibleCells` parte dalla cella in cui sta l'occhio e attraversa i portali che cadono nell'immagine; attraverso ognuno vede solo il rettangolo che lo contiene, e da lì cerca i portali della cella dopo (Luebke e Georges, 1995).

```cpp
#include "kay/scene/VisibleCells.h"

kay::scene::VisibleCells visible; // tiene la memoria da un frame all'altro

// A ogni frame, dopo updateTransforms.
const kay::scene::Camera& camera = scene.camera();
visible.update(scene.cells(), camera.position, camera.projectionMatrix(aspect) * camera.viewMatrix());
if (visible.isVisible(scene.cellsOf(istanza))) { /* da disegnare */ }
```

- **Non lascia mai fuori qualcosa che si vede.** Può tenere qualcosa in più, perché lavora con rettangoli attorno ai portali, allargati di circa due pixel per il jitter della TAA.
- **`isVisible(celle)`** accetta ciò che danno `cellsOf(istanza)` e `cellsOf(luce)`: basta che una cella sia visibile, e un elenco vuoto, "dappertutto", lo è sempre.
- **Fuori da ogni cella**, e in una scena che non ne ha, si vede tutto: `showsEverything()` lo dice. `showEverything()` lo impone, per spegnere questo culling e misurarlo.
- **Su una soglia** l'occhio sta in entrambe le stanze: vale per 5 cm attorno a ogni cella (`kEyeMargin`). Senza, il portale visto di taglio nasconderebbe la stanza dopo.
- **`rectOf(cella)`** è la parte dell'immagine in cui la cella si vede, da -1 a 1; `portals()` sono i portali attraversati, ognuno con il suo rettangolo, per il disegno di debug. `count()` è il numero di celle visibili.
- Le stanze disposte ad anello non sono un problema: il rettangolo di una cella può solo crescere, e la visita finisce.
- I portali sono tutti aperti: una porta che si chiude arriverà con il gioco.

**Quanto costa e quanto rende** (Ryzen 3 5300U con la Radeon "Lucienne", `release`, 1280×720, 31 dicembre 2026). La visita richiede 0,3 µs nel livello di prova da 25 celle e 3 µs in uno da 938, dove il caso peggiore è 5. Il frame:

| Livello e vista | Celle visibili | Parti disegnate | "GBuffer" | Frame della GPU | Frame della CPU |
| --- | --- | --- | --- | --- | --- |
| 25 celle, dalla prima stanza | 2 | 269 → 80 | 1,9 → 1,9 ms | 6,9 → 5,2 ms | 0,8 → 0,6 ms |
| 15 celle, attraverso più porte | 4 | 1.042 → 259 | 2,8 → 2,2 ms | 7,8 → 6,1 ms | 0,9 → 0,6 ms |
| 938 celle, dalla prima stanza | 2 | 26.448 → 26 | 1,5 → 0,6 ms | 6,6 → 4,0 ms | 7,1 → 2,3 ms |

Una parte del guadagno della GPU viene da "Lighting", che riceve solo le luci che raggiungono le celle visibili.

**Le ombre.** Un oggetto in una stanza che non si vede può fare ombra in una che si vede. Chi disegna deve quindi tenerlo per la shadow map, se la luce che fa ombra raggiunge la sua cella: la sandbox lo fa in [`fillRenderView`](sandbox.md#aggiungere-un-programma-tuo).

### La camera

```cpp
#include "kay/scene/Camera.h"

kay::scene::Camera camera;
camera.position = kay::math::Vec3(1.6f, 1.3f, 2.4f);
camera.lookAt(kay::math::Vec3(0.0f)); // gira la camera verso l'origine

const kay::math::Mat4 clipFromWorld = camera.projectionMatrix(aspect) * camera.viewMatrix();
```

| Campo di `Camera` | Default | Significato |
| --- | --- | --- |
| `position` | (0, 0, 0) | Posizione in metri |
| `yaw` | 0 | Rotazione attorno a +Y, in radianti. Con 0 la camera guarda lungo -Z; un valore positivo gira a sinistra (in senso antiorario visto dall'alto) |
| `pitch` | 0 | Inclinazione in radianti: positivo guarda in alto. Resta entro ±89° (`kMaxPitch`) |
| `verticalFov` | 60° | Campo visivo verticale, in radianti |
| `nearPlane` | 0,1 m | Distanza del piano vicino; il piano lontano è all'infinito |
| `aperture` | 2,8 | L'apertura, come numero f: f/2,8. Un numero doppio fa passare un quarto della luce |
| `shutterTime` | 1/60 s | Il tempo di posa, in secondi |
| `iso` | 800 | La sensibilità del sensore |

- `forward()` è la direzione in cui guarda la camera, `right()` quella alla sua destra: sempre orizzontale, perché la camera non ruota su sé stessa.
- `lookAt(punto)` calcola yaw e pitch per guardare il punto.
- `viewMatrix()` porta dal mondo allo spazio della camera; `projectionMatrix(aspect)` vuole il rapporto larghezza/altezza del target, per esempio quello di `Device::backbufferSize()`. Le convenzioni delle matrici sono in [math](math.md).

#### L'esposizione della camera

`ev100()` dà l'esposizione di apertura, tempo e ISO nell'unità dei fotografi, l'EV a ISO 100: log2(N² / t × 100 / S). Un EV in più dimezza la luminosità dell'immagine.

```cpp
camera.aperture = 4.0f;            // f/4
camera.shutterTime = 1.0f / 30.0f; // un trentesimo di secondo
camera.iso = 1600.0f;
const kay::f32 ev100 = camera.ev100(); // 4,9
```

- I default danno 5,9, quanto serve in una stanza di sera con le lampade accese; f/16, 1/125 s e ISO 100 danno 15, una giornata di sole.
- Conta solo con l'esposizione della camera (`render::ExposureMode::Camera`, [render](render.md#lesposizione)): il programma copia `ev100()` in `RenderView::camera.ev100`. Con quella automatica, il default, la camera non c'entra.
- I tre valori cambiano solo la luminosità: l'apertura non sfoca ciò che è fuori fuoco, né il tempo ciò che si muove. Devono essere maggiori di 0.
- La compensazione non è qui: è una sola, nelle impostazioni di `render`, e vale in ogni modo.

### Il movimento libero

```cpp
kay::scene::FlyCameraInput fly;
fly.move = kay::math::Vec3(right, up, forward); // ogni componente da -1 a 1
fly.yawDelta = -mouseDeltaX * 0.0025f;          // radianti: il mouse a destra gira a destra
fly.pitchDelta = -mouseDeltaY * 0.0025f;        // il mouse in basso guarda in basso
fly.speed = fast ? 12.0f : 3.0f;                // metri al secondo
kay::scene::applyFlyInput(camera, fly, deltaSeconds); // secondi dal frame precedente
```

- `move.z` sposta lungo la direzione dello sguardo, quindi anche in alto o in basso se la camera è inclinata; `move.x` va a destra, in orizzontale; `move.y` sale e scende lungo la Y del mondo.
- Un `move` più lungo di 1 viene accorciato: in diagonale non si va più veloci.
- Prima si gira, poi ci si sposta. Il pitch si ferma a ±89°, così la vista non si capovolge mai; lo yaw resta tra -π e π anche dopo molti giri.
- Come la sandbox traduce tasti e mouse in un `FlyCameraInput` è descritto nella sua [scheda](sandbox.md#comandi).

## Regole

- Gli angoli sono in radianti; per scriverli in gradi usa `kay::math::radians`.
- `scene` non legge l'input e non conosce la GPU: riceve valori già tradotti e restituisce matrici.
- Un handle non valido o scaduto è un errore di programmazione (assert), tranne in `destroyNode`, `destroyMeshInstance`, `destroyLight` e `isAlive`, che lo accettano.
- Solo dal thread principale, per ora.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Spostare un nodo sotto un altro genitore | Quando serve | Oggi il genitore si sceglie alla creazione; per cambiarlo si ricrea il nodo |
| Traslazione, rotazione e scala separate | Con l'editor | Oggi la trasformazione locale è una matrice, come nei nodi glTF che la danno così |
| Camere del glTF | Se servono | La scena ha una sola camera, quella libera; la sandbox la mette in una vista calcolata sul box della scena (`sandbox::startingView`), o nella prima cella (`sandbox::levelView`) |
| Le celle che si vedono | M9.2 | Dalla cella della camera, attraverso i portali inquadrati: il resto non si disegna |
| Portali chiusi | Quando il gioco avrà le porte | Oggi un portale è sempre aperto |
| ECS | M10.1 | Deciso il 16 dicembre 2026: la scena diventa un ECS scritto da noi. Entità con handle, componenti in array compatti per tipo (trasformazione, genitore, mesh, luce, camera), query eseguite nei lavori del job system, gerarchia come sistema. Il nucleo sta qui; `game` aggiunge i suoi componenti |
