# scene

> **Stato: parziale.** La `Scene` (da M4.2) tiene i nodi con le trasformazioni in gerarchia, le mesh e le luci che i nodi collocano, e la camera; si costruisce da una scena glTF caricata con [assets](assets.md). La `Camera` e il suo movimento libero sono di M2; da M5.4 la camera ha apertura, tempo e ISO, da cui viene la sua esposizione. Mancano portali e celle (v0.2).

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

A ogni frame il programma copia da `scene` ciò che serve in una struttura semplice, `RenderView` (camera, istanze, luci), e la passa a [render](render.md), che non conosce `scene`. Così il renderer si può provare da solo, e in futuro potrà girare su un altro thread.

`scene` non conosce nemmeno `platform`: tasti e mouse li traduce il programma (vedi sotto). Gli oggetti stanno in semplici array con handle (`HandlePool` di [core](core.md)): niente ECS, per ora. Il 16 dicembre 2026 il progetto ha deciso che in M10.1 la scena diventa un ECS scritto da noi (ARCHITECTURE.md §8): grazie alla `RenderView`, `render` non cambia.

## Cosa fa già

- **`Scene`:** nodi con la trasformazione locale e quella nel mondo, aggiornata solo dove qualcosa è cambiato; istanze di mesh e luci collocate dai nodi; la camera della scena. Distruggere un nodo distrugge tutto ciò che ne dipende. `addAsset` aggiunge i nodi, le istanze e le luci di una `SceneAsset`: dalla stanza di prova di M4.4, 65 nodi e 64 istanze, che la sandbox carica con `--scene` ([sandbox](sandbox.md#la-stanza-di-prova)).
- **`Camera`:** posizione, direzione data da yaw e pitch (senza roll), campo visivo verticale e piano vicino; dà la matrice di vista e quella di proiezione con la Z invertita. Da apertura, tempo e ISO dà l'esposizione in EV100.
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

**Istanze di mesh.** `createMeshInstance(nodo, mesh)` colloca una mesh nel punto del nodo. `mesh` è un numero del programma: la scena lo passa avanti senza interpretarlo, e di solito è la posizione della mesh nell'elenco di quelle caricate sulla GPU. `destroyMeshInstance`, `node(istanza)`, `mesh(istanza)` e `meshInstanceCount()` completano l'insieme.

**Luci.** `createLight(nodo, luce)` colloca una luce, descritta da un `assets::Light`: tipo, colore, intensità (candele, o lux per le direzionali), portata e coni degli spot. La luce sta nell'origine del nodo e illumina lungo il suo asse -Z. `light(handle)` la restituisce modificabile, per cambiarne colore o intensità mentre il programma gira; `node(handle)` dà il nodo che la colloca, da spostare o girare con `setLocalTransform`. Distruggere quel nodo toglie anche la luce.

La sandbox aggiunge ogni luce su un nodo radice suo, così spostarla non sposta altro: `sandbox::addLight` in `sandbox/src/SceneLights.cpp`, dove ci sono anche le conversioni tra la trasformazione di un nodo e posizione, yaw e pitch. La finestra "Scene" ([sandbox](sandbox.md#la-finestra-scene)) è l'esempio completo di luci che cambiano mentre il programma gira.

**Da una scena glTF.** `addAsset(asset, placement)` crea un nodo per ogni nodo della `SceneAsset`, nello stesso ordine, e restituisce i loro handle in quell'ordine; per ogni nodo che colloca una mesh crea un'istanza, e per ogni nodo che colloca una luce crea la luce. Con `AssetPlacement`:

| Campo | Default | Significato |
| --- | --- | --- |
| `parent` | nessuno | Il nodo da cui dipendono le radici della `SceneAsset`; nessuno: diventano radici della scena |
| `firstMesh` | 0 | Si somma ai numeri delle mesh della `SceneAsset`: quando il programma tiene in un solo elenco le mesh di più file, l'inizio di quelle di questo file |

**Ogni frame verso render.** `forEachMeshInstance(fn)` e `forEachLight(fn)` chiamano `fn` per ogni istanza e ogni luce, insieme alla trasformazione nel mondo del loro nodo. Con queste il programma riempie la `RenderView` di [render](render.md#renderview); la sandbox lo fa in `sandbox/src/SceneView.cpp`, un esempio da copiare.

**La camera della scena.** `scene.camera()` restituisce la `Camera` da cui si guarda il frame, descritta qui sotto.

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
| Camere del glTF | Se servono | La scena ha una sola camera, quella libera; la sandbox la mette in una vista calcolata sul box della scena (`sandbox::startingView`) |
| Portali e celle | M9 | Le stanze che non si vedono vengono scartate prima del rendering |
| ECS | M10.1 | Deciso il 16 dicembre 2026: la scena diventa un ECS scritto da noi. Entità con handle, componenti in array compatti per tipo (trasformazione, genitore, mesh, luce, camera), query eseguite nei lavori del job system, gerarchia come sistema. Il nucleo sta qui; `game` aggiunge i suoi componenti |
