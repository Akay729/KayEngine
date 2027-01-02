# physics

> **Stato: parziale.** Da M10.4 ci sono il mondo, le forme, i corpi e le query, sopra Jolt Physics; `kay-cook` prepara le forme delle mesh, e [game](game.md#qualcosa-di-solido) dà un corpo alle entità della scena. Si prova con la [scena della fisica](sandbox.md#la-scena-della-fisica) della sandbox. Da M10.5 ci sono anche il personaggio e gli urti di ogni passo.

| | |
| --- | --- |
| Header | `kay/physics/` |
| Target | `kay::physics` |
| Usa | `core`, `math` |
| Librerie | Jolt Physics 5.7.0, che nessun altro modulo vede |

## A cosa serve

Fa cadere, urtare e fermare gli oggetti, e risponde alle domande sullo spazio: che cosa c'è in questa direzione, ci passo, chi c'è qui dentro. Non conosce né la scena né i file: riceve forme e pose, e restituisce pose. In un gioco si usa quasi sempre attraverso [game](game.md#qualcosa-di-solido), che lega ogni corpo alla sua entità.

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
    // hit->body, hit->distance, hit->position, hit->normal, hit->surface, hit->userData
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

### Le superfici

Una `SurfaceId` dice di che cosa è fatta una cosa, per chi ci cammina e per chi la urta. È un numero che sta per un nome scelto dai contenuti: `surfaceId("wood")` dà lo stesso in ogni programma e nei file cotti; `SurfaceId::None` è di ciò di cui nessuno ha detto niente.

- `box`, `sphere`, `capsule` e `convexHull` ne prendono una; `mesh` una per triangolo, e costa un quarto di memoria in più.
- La restituiscono `castRay` e `sweep` (`QueryHit::surface`), il terreno di un personaggio (`Ground::surface`) e gli urti (`Impact::surfaces`).
- Nelle scene la dà il [`.meta`](cook.md#il-file-meta), con `surfaces`.

### I corpi

| `BodyMotion` | Chi lo muove |
| --- | --- |
| `Static` | Nessuno: muri, pavimenti, mobili |
| `Kinematic` | Il programma, con `moveKinematic` a ogni passo: porte, piattaforme. Spinge gli altri e niente lo ferma |
| `Dynamic` | La fisica: cade, urta, si addormenta quando è fermo |

`setMotion` passa un corpo da `Kinematic` a `Dynamic` e viceversa, senza ricrearlo: serve a chi è ospite in una [partita](game.md#ciò-che-si-muove-in-una-partita), dove a muovere le cose è il computer di chi ospita.

### I layer

Un `CollisionLayer` dice con chi un corpo si urta: `Static`, `Dynamic`, `Character`, `Trigger` (si accorge di chi entra, ma non ferma nessuno) e `Query` (solo per raggi e sweep). `collide(a, b)` dà la regola, e una `LayerMask` sceglie chi può rispondere a una query: di default `kSolidLayers`.

### Il personaggio

Un `Character` è una capsula in piedi che cammina. Non lo muove il passo del mondo, come un corpo: va subito dove gli si dice, scivola lungo i muri, sale i gradini e spinge ciò che pesa poco.

```cpp
#include "kay/physics/Character.h"

CharacterDesc desc;
desc.position = {0.0f, 0.0f, 0.0f}; // dei piedi
Character character(world, desc);

// A ogni passo, dopo i moveKinematic e prima di world.step:
character.move(velocity, seconds);
const Ground ground = character.ground();
if (ground.state == Ground::State::Walkable)
{
    // può saltare; ground.velocity è quella della piattaforma che lo porta
}
```

- Gravità, salto e velocità di cammino non sono suoi: li decide chi chiama `move`.
- `velocity()` è quella con cui si è mosso davvero: zero contro un muro.
- `setHeight` lo accovaccia o lo rialza, con i piedi fermi. Restituisce falso, e non cambia nulla, se sopra la testa non c'è posto.
- `CharacterDesc` ha le misure: raggio 0,3 m, altezza 1,8 m, gradini fino a 0,3 m, pendenze fino a 45°.
- `pushForce` è la forza con cui spinge ogni corpo che incontra: 300 N. Su un pavimento comune sposta una cassa fino a 60 kg, e contro una più pesante si ferma.
- Gli altri lo vedono come un corpo nel layer `Character`: lo trovano le query, e ciò che gli cade addosso si ferma. Un raggio che parte da lui deve quindi escludere quel layer.
- Dove due lastre dello stesso pavimento si toccano si alza di 4–5 mm, e scendendo un gradino resta in aria fino a tre passi: chi disegna la camera e chi decide se può saltare devono tollerarlo.

### Gli urti

`impacts()` dà gli urti dell'ultimo passo: i due corpi, il punto, di che cosa sono fatti lì, la velocità con cui si sono incontrati e l'impulso. Servono ai danni e ai suoni, che [`game`](game.md#i-suoni-del-gioco) fa sentire.

- Ce n'è uno per coppia di corpi, il più forte, e solo quando il contatto nasce: chi resta appoggiato non urta di nuovo.
- Sotto `PhysicsWorldDesc::minImpactImpulse` (0,5 N·s) non si contano.
- L'elenco vale fino al passo dopo, è in un ordine che non dipende dai thread e tiene al più `kMaxImpacts` urti.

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
- Quando tutto è fermo un passo non chiede memoria. Finché qualcosa si muove, Jolt ne chiede un po' due volte per passo, per rifare l'albero dei corpi. Muovere un `Character` non ne chiede.
- Dopo aver creato i corpi fermi di un livello si chiama `optimize()` una volta.
- Ciò che in un passo fa più strada di quanto è grande, come una palla lanciata, vuole `BodyDesc::fast`: senza, può attraversare una parete sottile. Costa di più, e serve a pochi.
- Un oggetto già appoggiato dov'è nasce con `BodyDesc::asleep`: non si muove e non costa niente finché qualcosa non lo tocca.
- Massa, attrito e rimbalzo sono in `BodyDesc`; le unità sono metri, chilogrammi e secondi.

## Quanto costa

In `release` sul Ryzen 3 5300U, il 31 dicembre 2026, per frame:

| Scena | Corpi | Passo | Memoria |
| --- | --- | --- | --- |
| Stanza, tutto fermo | 65 | 0,006 ms | 7,1 MiB |
| Livello, tutto fermo | 891 | 0,004 ms | 6,7 MiB |
| Livello, tutti gli oggetti mossi dal gioco | 891 | 0,58 ms | 7,0 MiB |
| [Scena della fisica](sandbox.md#la-scena-della-fisica), con 52 corpi liberi di muoversi | 61 | 0,16 ms, al più 0,33 | 6,6 MiB |

Con qualcuno che cammina, a 60 fps, cioè un passo per frame, sulla stessa macchina:

| Scena | Passo, in media | Al più |
| --- | --- | --- |
| Stanza, fermo in piedi | 0,11 ms | 0,22 |
| Stanza, camminando contro sedie e tavolo | 0,32 | 0,85 |
| Livello, camminando | 0,14 | 0,34 |
| Scena della fisica, camminando mentre la torre crolla | 0,24 | 0,85 |

Quasi tutto è il personaggio, che cerca attorno a sé i triangoli di muri, pavimenti e mobili: nella stanza sono più fitti che nel livello.

Della memoria, 4 MiB sono quella in cui lavora un passo (`PhysicsWorldDesc::stepMemoryBytes`). Il resto sono le forme e le tabelle dei corpi e dei contatti, grandi fin dall'inizio quanto i massimi di `PhysicsWorldDesc`.

## Cosa manca

| Funzione | Quando |
| --- | --- |
| Trigger e interazioni | M20.2 |
| Ragdoll e oggetti da lanciare | M27.3 (v0.6) |
| Giunti: cardini, molle, corde | Da pianificare |
