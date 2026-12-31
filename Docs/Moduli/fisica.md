# physics

> **Stato: parziale (M10.4 in corso).** Ci sono il mondo, le forme, i corpi e le query, sopra Jolt Physics; `kay-cook` prepara le forme delle mesh. I corpi non sono ancora collegati alle entità della scena.

| | |
| --- | --- |
| Header | `kay/physics/` |
| Target | `kay::physics` |
| Usa | `core`, `math` |
| Librerie | Jolt Physics 5.7.0, che nessun altro modulo vede |

## A cosa serve

Fa cadere, urtare e fermare gli oggetti, e risponde alle domande sullo spazio: che cosa c'è in questa direzione, ci passo, chi c'è qui dentro. Non conosce né la scena né i file: riceve forme e pose, e restituisce pose.

## Come si usa

```cpp
#include "kay/physics/PhysicsLibrary.h"
#include "kay/physics/PhysicsWorld.h"

using namespace kay::physics;

const PhysicsLibrary library; // una per programma, prima di tutto il resto
PhysicsWorld world(jobs);     // il job system dell'engine

BodyDesc floor;
floor.shape = CollisionShape::box({10.0f, 0.5f, 10.0f}); // metà dei lati, in metri
floor.pose.position = {0.0f, -0.5f, 0.0f};
const BodyId floorBody = world.createBody(floor);

BodyDesc crate;
crate.shape = CollisionShape::box(kay::math::Vec3(0.5f));
crate.pose.position = {0.0f, 3.0f, 0.0f};
crate.motion = BodyMotion::Dynamic;
crate.layer = CollisionLayer::Dynamic;
crate.mass = 20.0f; // kg
const BodyId crateBody = world.createBody(crate);

world.step(1.0f / 60.0f);                      // a passo fisso
const BodyPose pose = world.pose(crateBody);   // dove disegnarla

if (const auto hit = world.castRay(eye, forward, 3.0f))
{
    // hit->body, hit->distance, hit->position, hit->normal, hit->userData
}
```

### Le forme

Una `CollisionShape` non cambia più dopo che è nata, e molti corpi possono usare la stessa: copiarla non copia i dati.

| Funzione | Forma | Per |
| --- | --- | --- |
| `box`, `sphere`, `capsule` | Un box, una sfera, una capsula in piedi | Tutto; costano meno delle altre |
| `convexHull(punti, tolleranza)` | L'involucro convesso, con al più 256 angoli | Oggetti che si muovono |
| `mesh(posizioni, indici)` | I triangoli così come sono | Solo ciò che sta fermo |
| `scaled(fattori)` | La stessa forma ingrandita, con gli stessi dati | Le copie di una mesh con scale diverse |

- `canMove()` è falso per una mesh: un corpo che si muove la rifiuta.
- Di una mesh, i corpi toccano solo la faccia davanti; raggi e sweep vedono tutte e due.
- `MeshShapes` tiene le due forme di una mesh disegnata, la superficie per chi sta fermo e il solido per chi si muove. Le calcola [`import::buildCollision`](import.md#le-forme-per-la-fisica).
- `save` e `load` scrivono e leggono una forma in byte, molto più in fretta che ricostruirla: le 64 mesh della stanza si leggono in 0,1 ms. Il formato è di Jolt e cambia con la sua versione, `formatVersion()`.

### I corpi

| `BodyMotion` | Chi lo muove |
| --- | --- |
| `Static` | Nessuno: muri, pavimenti, mobili |
| `Kinematic` | Il programma, con `moveKinematic` a ogni passo: porte, piattaforme. Spinge gli altri e niente lo ferma |
| `Dynamic` | La fisica: cade, urta, si addormenta quando è fermo |

### I layer

Un `CollisionLayer` dice con chi un corpo si urta: `Static`, `Dynamic`, `Character`, `Trigger` (si accorge di chi entra, ma non ferma nessuno) e `Query` (solo per raggi e sweep). `collide(a, b)` dà la regola, e una `LayerMask` sceglie chi può rispondere a una query: di default `kSolidLayers`.

### Le query

| Funzione | Risponde |
| --- | --- |
| `castRay` | Il primo corpo lungo un raggio |
| `sweep` | Il primo corpo che una forma incontra spostandosi |
| `overlap` | Tutti i corpi che una forma tocca |
| `collectTriangles` | I triangoli dei corpi in un box, per disegnarli |

## Regole

- **Una `PhysicsLibrary` alla volta**, creata prima della prima forma e distrutta dopo l'ultimo mondo: Jolt tiene uno stato globale, e lei ne è la proprietaria. Un assert lo controlla.
- **Il passo è fisso.** `step` va chiamata sempre con la stessa durata, quella di [game](game.md): così il risultato non dipende dagli fps.
- **I thread non cambiano il risultato:** con 1 o 4 thread, sulla stessa macchina, gli oggetti finiscono nello stesso punto fino all'ultimo bit. Tra macchine diverse non è garantito.
- A regime un passo non chiede memoria.
- Dopo aver creato i corpi fermi di un livello si chiama `optimize()` una volta.
- Massa, attrito e rimbalzo sono in `BodyDesc`; le unità sono metri, chilogrammi e secondi.

## Cosa manca

| Funzione | Quando |
| --- | --- |
| Il corpo come componente di un'entità, le forme nel disegno di debug, la scena di prova | M10.4 |
| Il personaggio, gli urti come eventi, i materiali del pavimento | M10.5 |
| Trigger e interazioni | M20.2 |
| Ragdoll e oggetti da lanciare | M27.3 (v0.6) |
| Giunti: cardini, molle, corde | Da pianificare |
