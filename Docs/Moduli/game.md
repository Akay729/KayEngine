# game

> **Stato: parziale.** È il modulo in cui si incontrano quelli che non si conoscono. Da M10.2 fa avanzare il gioco a passo fisso, disegna ciò che si muove tra un passo e l'altro, muove la camera libera e copia la scena per [render](render.md). Le azioni del giocatore arrivano con M10.3, la copia da e verso la fisica con M10.4, il personaggio con M10.5.

| | |
| --- | --- |
| Target CMake | `kay::game` (porta con sé `kay::render`, `kay::scene`, `kay::assets`, `kay::math` e `kay::core`) |
| Header | `kay/game/FixedStepClock.h`, `Motion.h`, `FlyCamera.h`, `SceneView.h`, `GameCVars.h` |
| Namespace | `kay::game` |
| Dipende da | tutti i moduli dell'engine, tranne `import` |

## A cosa serve

- **Lo stesso gioco a ogni frame rate.** La logica, e da M10.4 la fisica, avanzano sempre di 1/60 di secondo alla volta: gli stessi comandi danno lo stesso risultato a 30 come a 144 fps.
- **Un movimento fluido.** Lo schermo non mostra i passi, ma ciò che sta tra gli ultimi due.
- **Un collegamento.** `render` non conosce [scene](scene.md), e la fisica non conoscerà nessuna delle due: la copia dei dati da una parte all'altra sta qui.

## Cosa fa già

- **`FixedStepClock`:** trasforma la durata di ogni frame in un numero intero di passi, e dice quanto manca al prossimo (`alpha`). `TimeControl` ferma il tempo, lo rallenta o lo fa avanzare di un passo.
- **`Motion`:** il componente di ciò che si muove, con la posa prima e dopo l'ultimo passo. `beginStep` e `interpolateMotion` sono i due sistemi che lo usano.
- **`FlyCamera`:** la camera libera, per gli strumenti e il debug.
- **`fillRenderView`:** la copia della scena nella `RenderView`.
- **`registerCVars`:** `game.paused`, `game.speed` e `game.step`, per la [console](render.md#la-console) e `--set`.

## Come si usa

### Il ciclo di un frame

```cpp
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/game/SceneView.h"

kay::scene::Scene scene;
kay::game::registerComponents(scene.world()); // una volta, prima di aggiungere componenti
kay::game::FixedStepClock clock;
kay::game::TimeControl time;
kay::Stopwatch stopwatch; // kay/core/Time.h

// A ogni frame, dopo gli eventi.
const kay::u64 nanoseconds = stopwatch.elapsedNanoseconds();
stopwatch.reset();
for (kay::u32 step = clock.advance(nanoseconds, time); step > 0; --step)
{
    kay::game::beginStep(scene.world());
    moveThings(scene.world()); // i sistemi del gioco, ognuno per kStepSeconds
}
kay::game::interpolateMotion(scene.world(), clock.alpha());
scene.updateTransforms();
kay::game::fillRenderView(scene, aspect, view); // poi Renderer::addFrame
```

L'ordine conta: eventi, passi, interpolazione, `updateTransforms`, copia, frame.

### Qualcosa che si muove

```cpp
struct Velocity // un componente del gioco
{
    kay::math::Vec3 value{0.0f}; // metri al secondo
};
scene.world().registerComponent<Velocity>("Velocity");

const kay::scene::Entity ball = scene.createEntity(desc);
scene.world().add(ball, kay::game::Motion(desc.transform)); // parte da dov'è
scene.world().add(ball, Velocity{{1.0f, 0.0f, 0.0f}});

void moveThings(kay::scene::World& world)
{
    world.each<const Velocity, kay::game::Motion>(
        [](const Velocity& velocity, kay::game::Motion& motion)
        {
            kay::math::Pose next = motion.current();
            next.position += velocity.value * kay::game::kStepSeconds;
            motion.move(next);
        });
}
```

- **Chi ha un `Motion` non scrive il suo `Transform`:** lo scrive `interpolateMotion`. I sistemi leggono `current()`, lo stato del gioco, non il `Transform`, che è quello disegnato.
- **`move`** va da una posa all'altra, e i frame mostrano la strada. **`place`** mette l'entità altrove senza strada, come un teletrasporto.
- La posa è relativa al genitore, come il `Transform`. I figli di chi si muove lo seguono, e non hanno bisogno di un `Motion`.
- Chi sta fermo costa un confronto per frame, e la scena non lo ricalcola. Senza `Motion`, come i mobili, non costa niente.
- La [velocity](render.md#il-jitter-e-la-velocity) è già giusta: `updateTransforms` ricorda la trasformazione disegnata nel frame prima.

### L'orologio

| | |
| --- | --- |
| `kStepsPerSecond`, `kStepSeconds`, `kStepNanoseconds` | 60 passi al secondo |
| `kMaxStepsPerFrame` | 4: sotto i 15 fps il gioco rallenta, invece di fare sempre più passi in frame sempre più lunghi. Un altro limite si dà al costruttore |
| `advance(nanosecondi, time)` | I passi da fare in questo frame |
| `alpha()` | Da 0, lo stato prima dell'ultimo passo, a 1 escluso, quello dopo |
| `stepCount()` | I passi fatti da quando è nato: è il tempo del gioco |
| `lostNanoseconds()` | Il tempo perso nei frame troppo lunghi |

- Ciò che si vede è indietro di un passo al massimo, cioè 17 ms: è il prezzo del movimento fluido.
- L'orologio conta nanosecondi interi. Con i numeri in virgola mobile, frame lunghi esattamente un passo ne farebbero ogni tanto due e ogni tanto nessuno.
- **`TimeControl`** è del programma, che lo cambia tra un frame e l'altro: `paused`; `speed`, da 0,05 a 2; `singleSteps`, i passi da fare anche in pausa.

### La camera libera

```cpp
#include "kay/game/FlyCamera.h"

kay::game::FlyCamera flyCamera;

// A ogni frame.
kay::game::FlyCameraInput fly;
fly.move = kay::math::Vec3(right, up, forward); // ogni componente da -1 a 1
fly.yawDelta = -mouseDeltaX * 0.0025f;          // radianti: il mouse a destra gira a destra
fly.pitchDelta = -mouseDeltaY * 0.0025f;        // il mouse in basso guarda in basso
fly.speed = fast ? 12.0f : 3.0f;                // metri al secondo
flyCamera.update(scene.camera(), fly, nanoseconds);
```

- Si sposta a passo fisso, come il gioco, ma con un orologio suo: si può girare attorno a un gioco in pausa o al rallentatore.
- Lo sguardo gira subito, con tutto il movimento del mouse di quel frame. Aspettare il passo darebbe una vista che segue la mano in ritardo.
- `move.z` sposta lungo la direzione dello sguardo, quindi anche in alto o in basso se la camera è inclinata; `move.x` va a destra, in orizzontale; `move.y` sale e scende lungo la Y del mondo. Un `move` più lungo di 1 viene accorciato: in diagonale non si va più veloci.
- Il pitch si ferma a ±89°, così la vista non si capovolge mai; lo yaw resta tra -π e π.
- Tiene la sua velocità fino a 10 fps. Dopo un blocco più lungo, per esempio trascinando la finestra, si sposta al massimo di un decimo di secondo di movimento.
- Il programma può spostare la camera quando vuole: il volo riparte da lì.
- Come la sandbox traduce tasti e mouse è nella sua [scheda](sandbox.md#comandi).

### La copia per render

`fillRenderView(scene, aspect, view, &visibili)` svuota la `RenderView` e vi copia la camera, le luci e le istanze, nel mondo, come le ha lasciate l'ultimo `updateTransforms`.

- Con le [celle visibili](scene.md#cosa-si-vede-da-qui), che si possono omettere, lascia fuori ciò che sta solo in quelle che non si vedono. Restano gli oggetti che la luce con l'ombra raggiunge, segnati `shadowOnly`. Il risultato, `HiddenFromView`, dice quanti ne ha tolti.
- Ogni istanza porta anche dov'era disegnata nel frame prima. La camera del frame prima la ricorda il programma (`RenderCamera::previousClipFromWorld`), come lo sfondo e i secondi passati.
- `renderLight` traduce una luce sola.

## Regole

- `registerComponents` si chiama una volta, prima di aggiungere un `Motion`.
- I sistemi di un passo usano `kStepSeconds`, mai la durata del frame.
- `beginStep` è il primo sistema di ogni passo: senza, i frame mostrerebbero la strada di due passi insieme.
- Una posa non può contenere un taglio (*shear*): un nodo che ne ha uno lo perde quando riceve un `Motion` ([math](math.md#pose)).
- Solo dal thread principale, come la scena.

## Quanto costa

Un frame del gioco, con tutti gli oggetti che girano su sé stessi (`--spin 90`), mediana su 300 frame in `release`, Ryzen 3 5300U, 31 dicembre 2026:

| Oggetti in movimento | Passi e interpolazione |
| --- | --- |
| nessuno | 0,001 ms |
| 1.000 | 0,07 ms |
| 20.000 | 1,3 ms |

Quasi tutto è l'interpolazione delle rotazioni, a ogni frame. Come ridurla è in [ottimizzazioni](../ottimizzazioni.md#linterpolazione-di-ciò-che-si-muove). Un frame non alloca memoria.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Azioni al posto dei tasti, gamepad | M10.3 | `ActionMap`, con contesti e priorità |
| Copia da e verso la fisica | M10.4 | I corpi scrivono la loro posa nel `Motion` |
| Personaggio e oggetti dinamici | M10.5 | |
| Suono delle entità | M11 | |
