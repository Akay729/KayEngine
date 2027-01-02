# game

> **Stato: parziale.** È il modulo in cui si incontrano quelli che non si conoscono. Da M10.2 fa avanzare il gioco a passo fisso, disegna ciò che si muove tra un passo e l'altro, muove la camera libera e copia la scena per [render](render.md). Da M10.3 traduce tasti, mouse e gamepad nelle azioni del giocatore. Da M10.4 dà un corpo fisico alle entità. Da M10.5 fa camminare un personaggio, visto in prima o in terza persona. Da M11.3 fa sentire i passi, gli urti e le entità che suonano. Da M15.1 dà a ciò che si muove la luce delle sonde del livello. Da MR.4 fa camminare insieme chi gioca su computer diversi.

| | |
| --- | --- |
| Target CMake | `kay::game` (porta con sé `kay::render`, `kay::scene`, `kay::physics`, `kay::audio`, `kay::net`, `kay::assets`, `kay::io`, `kay::platform`, `kay::math` e `kay::core`) |
| Header | `kay/game/FixedStepClock.h`, `Motion.h`, `Body.h`, `SceneBodies.h`, `ActionMap.h`, `InputBinding.h`, `InputSettings.h`, `BindingsFile.h`, `FlyCamera.h`, `SharedMotion.h`, `HostClock.h`, `Character.h`, `SessionCharacters.h`, `CharacterSync.h`, `CharacterCameras.h`, `CharacterSettings.h`, `ContactSounds.h`, `SoundEmitter.h`, `SceneView.h`, `LevelLight.h`, `GameCVars.h` |
| Namespace | `kay::game` |
| Dipende da | tutti i moduli dell'engine, tranne `import` |

## A cosa serve

- **Lo stesso gioco a ogni frame rate.** La logica e la fisica avanzano sempre di 1/60 di secondo alla volta: gli stessi comandi danno lo stesso risultato a 30 come a 144 fps.
- **Un movimento fluido.** Lo schermo non mostra i passi, ma ciò che sta tra gli ultimi due.
- **Azioni, non tasti.** Il gioco chiede se il giocatore salta, non se preme la barra spaziatrice: quali tasti lo fanno è scritto in un file, e il giocatore può cambiarli.
- **Un collegamento.** `render` non conosce [scene](scene.md), e la [fisica](fisica.md) e l'[audio](audio.md) non conoscono nessuna delle due: la copia dei dati da una parte all'altra sta qui.

## Cosa fa già

- **`FixedStepClock`:** trasforma la durata di ogni frame in un numero intero di passi, e dice quanto manca al prossimo (`alpha`). `TimeControl` ferma il tempo, lo rallenta o lo fa avanzare di un passo.
- **`Motion`:** il componente di ciò che si muove, con la posa prima e dopo l'ultimo passo. `beginStep` e `interpolateMotion` sono i due sistemi che lo usano.
- **`Body`:** il componente di ciò che è solido, con il suo corpo nella fisica. `stepPhysics` è il sistema che lo usa; `addMeshBodies` lo dà alle mesh di una scena, con le forme di `loadCollision`.
- **`ActionMap`:** le azioni del giocatore, in contesti che si accendono e si spengono, da tastiera, mouse e gamepad.
- **`BindingsFile`:** i collegamenti tra tasti e azioni, quelli del gioco e quelli cambiati dal giocatore, in JSON.
- **`InputSettings`:** sensibilità, inversione, zona morta e curva degli stick.
- **`FlyCamera`:** la camera libera, per gli strumenti e il debug.
- **`Character`:** il componente di chi cammina: velocità, corsa, salto, accovacciamento, e i suoi passi. Lo muove `stepPhysics`.
- **`SessionCharacters`:** i personaggi di chi gioca nella stessa partita. Il proprio si muove subito, gli altri in modo continuo.
- **`ThirdPersonCamera`:** la camera dietro il personaggio, che i muri avvicinano. In prima persona basta `Character::eyes`.
- **`ContactSounds`:** i suoni di ciò che si tocca, cioè passi, atterraggi e urti, scelti dalla superficie.
- **`SoundEmitter`:** il componente di ciò che suona, con il sistema `updateSounds`.
- **`fillRenderView`:** la copia della scena nella `RenderView`.
- **`LevelLight`:** la [luce calcolata](bake.md) di un livello, cioè le lightmap sulla GPU, le sonde per chi non ne ha e quelle per i riflessi.
- **`TextureStreamer`:** tiene sulla GPU solo i livelli delle texture che l'immagine usa, e legge gli altri quando la camera si avvicina.
- **`QualityControl`:** sceglie il [preset di qualità](render.md#i-preset-di-qualità) per la GPU al primo avvio, e ricorda quello del giocatore.
- **`registerCVars` e `registerCommands`:** `game.paused`, `game.speed`, `game.step`, le variabili e i comandi `input.*`, le variabili `player.*`, per la [console](render.md#la-console) e `--set`.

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
    kay::game::stepPhysics(scene.world(), physics); // per ultimo, se c'è la fisica
}
kay::game::interpolateMotion(scene.world(), clock.alpha());
scene.updateTransforms();
kay::game::fillRenderView(scene, aspect, view); // poi Renderer::addFrame
```

L'ordine conta: eventi, passi, interpolazione, `updateTransforms`, copia, frame.

Scena, fisica e orologio appartengono al programma, e `game` non tiene niente di suo fuori da loro: più giochi possono stare insieme nello stesso processo. Lo fa [kay-editor](editor.md#giocare-il-livello), che gioca una copia del livello accanto a quello che si modifica; `PlaySession`, in `tools/editor/src/`, è anche l'esempio più corto di un gioco intero costruito da un livello.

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

### Qualcosa di solido

```cpp
#include "kay/game/Body.h"
#include "kay/game/SceneBodies.h"

kay::physics::PhysicsWorld physics(jobs); // nato prima della scena, che lo usa fino alla fine

// La stanza: le forme cotte da kay-cook, un corpo libero per ciò che ha un peso, e uno fermo per il resto.
const auto shapes = kay::game::loadCollision(files, "content:/.cooked", cookedScene);
kay::game::addMovableBodies(scene.world(), physics, cookedScene.asset.nodes, entities, shapes);
kay::game::addMeshBodies(scene.world(), physics, shapes, firstMesh);

// Una cassa che cade.
kay::physics::BodyDesc desc;
desc.shape = kay::physics::CollisionShape::box(kay::math::Vec3(0.5f));
desc.motion = kay::physics::BodyMotion::Dynamic;
desc.layer = kay::physics::CollisionLayer::Dynamic;
desc.mass = 20.0f;
if (!kay::game::addBody(scene.world(), physics, crate, desc)) { /* il log dice perché */ }

// Che cosa c'è davanti?
if (const auto hit = physics.castRay(eye, forward, 3.0f))
{
    const kay::scene::Entity seen = kay::game::entityOf(hit->userData);
}
```

| Corpo | Chi muove l'entità | Che cosa fa `stepPhysics` |
| --- | --- | --- |
| `Static` | Nessuno | Niente: il corpo resta dov'era l'entità quando l'ha ricevuto |
| `Kinematic` | Il gioco, con `Motion::move`: porte, piattaforme | Porta il corpo dove dice il `Motion`; spinge e trasporta gli altri |
| `Dynamic` | La fisica | Scrive nel `Motion` dov'è arrivato il corpo |

- `addBody` mette il corpo dov'è l'entità, con la sua scala, e le dà un `Motion` se si muove e non ne ha uno.
- Il corpo se ne va con il componente, e quindi con l'entità: `world.destroy(crate)` basta.
- Un corpo `Dynamic` si muove nel mondo, non dentro un altro oggetto: la sua entità lascia il genitore, restando dov'è.
- `addMovableBodies` dà un corpo `Dynamic` ai nodi con un peso (`assets::Node::mass`, dal [`.meta`](cook.md#il-file-meta) della scena). `entities` è ciò che ha restituito `Scene::addAsset`. Nascono addormentati: restano dove li ha messi la scena finché qualcosa non li tocca.
- `addMeshBodies` dà la superficie, ferma, alle mesh senza `Motion`, e il solido, `Kinematic`, a quelle che ne hanno uno. Ciò che segue un oggetto mosso dalla fisica, come la pianta di un vaso, resta senza corpo.
- Uno `Static` si sposta togliendogli il corpo e ridandoglielo. Se deve muoversi spesso è un `Kinematic`.
- `worldMatrix` dice dov'è un'entità nel gioco adesso, senza aspettare `updateTransforms`.

### Ciò che si muove in una partita

```cpp
#include "kay/game/HostClock.h"
#include "kay/game/SharedMotion.h"

net::SharedTypes types;
game::shareMotion(types); // su ogni computer: i Motion viaggiano, al millimetro
game::HostClock clock;    // su ogni ospite, uno per partita

// Chi è ospite, per ogni evento della partita (worldGuest è un net::WorldGuest):
if (worldGuest.take(*event) && worldGuest.takenMoment()) { clock.arrived(*worldGuest.takenMoment()); }
// e a ogni passo, dopo beginStep e al posto dei sistemi che muovono ciò che è condiviso:
clock.step();
game::followHost(world, physics, clock.shown());
// quando la partita è finita:
game::stopFollowing(world);
```

Su chi ospita non cambia niente: la fisica e i sistemi muovono le entità come sempre. Su un ospite la fisica di chi ospita decide anche per i suoi corpi: quelli dinamici diventano cinematici (`Body::setLed`), seguono la loro entità e non cadono. Con `stopFollowing` tornano com'erano.

**Un ospite vede il mondo com'era poco prima.** Gli stati arrivano 30 volte al secondo, e non a intervalli regolari. `HostClock` sceglie un momento un po' indietro, così c'è quasi sempre uno stato prima e uno dopo, e `followHost` mette ogni cosa tra i due. Il margine è di circa 70 ms su una rete regolare: cresce da solo quando gli stati arrivano tardi o si perdono, e torna piccolo piano, senza scatti.

`teleport(world, physics, entity, place)` mette un'entità e il suo corpo in un posto senza farceli passare. Anche gli ospiti la vedono sparire da una parte e comparire dall'altra.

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

### Le azioni

```cpp
#include "kay/game/ActionMap.h"
#include "kay/game/BindingsFile.h"

using namespace kay::game;

ActionMap actions;
ActionContextDesc desc;
desc.name = "game";
const ActionContextId gameContext = actions.addContext(desc);
const ActionId jump = actions.addAction(gameContext, "Jump", ActionType::Button);
const ActionId move = actions.addAction(gameContext, "Move", ActionType::Axis2D);
const ActionId look = actions.addAction(gameContext, "Look", ActionType::Look);

BindingsFile bindings(files, actions, {"content:/input/default.json", "user:/input.json"});
if (!bindings.load())
{
    return 1; // gli errori sono nel log
}

// A ogni frame, dopo Platform::pumpEvents.
actions.update(input, inputSettings, seconds);
// In ogni passo.
actions.beginStep();
if (actions.stepState(jump).pressed)
{
    // salta
}
```

Il programma dichiara contesti e azioni; quali tasti le muovono sta nel file.

| Tipo | Cosa dà | Cosa accetta |
| --- | --- | --- |
| `Button` | `down`, `pressed`, `released` | un tasto, un pulsante, un grilletto, uno scatto della rotellina |
| `Axis1D` | `value.x`, da -1 a 1 | due tasti, il negativo e il positivo |
| `Axis2D` | `value`, lungo al massimo 1: x a destra, y in alto | uno stick, o quattro tasti: sinistra, destra, giù, su |
| `Look` | `value`, in radianti: di quanto girare a destra e in alto | il movimento del mouse, uno stick, o quattro tasti |

- **Per frame o per passo.** Una camera legge `state`, che vale per il frame. Ciò che avanza a passo fisso legge `stepState`, dopo `beginStep`: un frame può non avere passi o averne più d'uno, e lì una pressione arriva a un passo solo, il primo che viene. Lo stesso vale per la strada di un `Look`.
- **Più collegamenti, un'azione.** Un secondo tasto premuto mentre il primo è tenuto non è una seconda pressione. Gli assi si sommano, senza superare 1.
- **I contesti.** Quello con la priorità più alta legge per primo e toglie agli altri ciò che usa: `InputConsumption::Bound`, il default, toglie i tasti collegati alle sue azioni; `All` tutto, per un menu; `None` niente. `setEnabled` li accende e li spegne, dall'`update` che segue. Spegnerne uno rilascia le sue azioni.
- **Il tasto che chiude un menu non fa anche saltare.** Un `Button` parte da una pressione, non da un tasto già tenuto quando il contesto si accende. Gli assi invece seguono subito i tasti.
- **Una combinazione** (`LeftCtrl+S`) vale solo mentre il modificatore è tenuto, e in quel momento il suo tasto è solo suo: `S` da sola non cammina.
- **Il mouse.** Finché `isMouseFollowed()` è vero, un'azione segue il movimento del mouse: il programma nasconde il cursore con `Window::setRelativeMouseMode`.
- **`InputAccess`** dice se tastiera e mouse sono del gioco. Quando non lo sono, per esempio perché si scrive in un pannello, contano come rilasciati; il gamepad resta.
- Un grilletto usato come pulsante scatta a metà corsa e si rilascia un po' prima, così non trema. Uno scatto della rotellina è una pressione; più scatti in un frame arrivano uno per frame, al massimo quattro.
- `update` non alloca memoria.

### Il file dei collegamenti

```json
{
    "version": 1,
    "contexts": {
        "camera": {
            "Move": ["A,D,S,W", "Gamepad.LeftStick"],
            "Look": ["Mouse.Right+Mouse.Motion", "Gamepad.RightStick"],
            "Fast": ["LeftShift", "RightShift", "Gamepad.LeftStickPress"]
        }
    }
}
```

| | |
| --- | --- |
| Tasti | I nomi di `platform::Key`, che sono posizioni sulla tastiera americana: `Space`, `W`, `Num1`, `LeftCtrl`, `Keypad5` |
| Mouse | `Mouse.Left`, `Mouse.Middle`, `Mouse.Right`, `Mouse.X1`, `Mouse.X2`, `Mouse.WheelUp`, `Mouse.WheelDown`, `Mouse.Motion` |
| Pulsanti del gamepad | `Gamepad.South`, `East`, `West`, `North`, `Back`, `Guide`, `Start`, `LeftShoulder`, `RightShoulder`, `LeftStickPress`, `RightStickPress`, `DpadUp`, `DpadDown`, `DpadLeft`, `DpadRight` |
| Stick e grilletti | `Gamepad.LeftStick`, `Gamepad.RightStick`, `Gamepad.LeftTrigger`, `Gamepad.RightTrigger` |
| Più tasti per un asse | separati da virgole, senza spazi: `Q,E` o `A,D,S,W` |
| Un modificatore | uno solo, con `+`: `LeftCtrl+S` |

- Le maiuscole non contano. Un'azione ha al massimo 16 collegamenti.
- **I collegamenti del gioco** stanno in `content/input/default.json` e devono avere ogni azione, con una lista vuota per quelle che niente muove. Un nome sbagliato o un'azione che manca è un errore di chi fa il gioco: `load` scrive nel log tutti quelli che trova e restituisce `false`.
- **Quelli del giocatore** stanno in `user:/input.json`, che contiene solo le azioni cambiate: le altre seguono il gioco quando cambia i suoi. Lì un errore è un avviso, e quell'azione tiene il default. Un file illeggibile resta accanto con `.bad` in fondo al nome.
- Finché non c'è una schermata per cambiarli (v0.5), si usa la console:

| Comando | Cosa fa |
| --- | --- |
| `input.list [CONTESTO]` | Le azioni e ciò che le muove |
| `input.bind camera.Fast LeftShift Gamepad.South` | Cambia i collegamenti di un'azione, e lo ricorda; `none` li toglie. Se un tasto muove già un'altra azione dello stesso contesto lo dice, ma lo accetta |
| `input.reset [CONTESTO.AZIONE]` | Rimette quelli del gioco, a un'azione o a tutte |

### Sensibilità e stick

Sono variabili della console, ricordate da un avvio all'altro.

| Variabile | Default | |
| --- | --- | --- |
| `input.mouseSensitivity` | 1 | Da 0,1 a 10. 1 gira di 0,0025 radianti (0,14°) per pixel |
| `input.stickSensitivity` | 1 | Da 0,1 a 10. 1 gira di 180° al secondo con lo stick a fondo |
| `input.invertMouseY`, `input.invertStickY` | `off` | Spingere avanti guarda in basso |
| `input.stickDeadZone` | 0,15 | Da 0 a 0,5: la parte di corsa, dal centro, che non conta |
| `input.stickCurve` | 2 | Da 1 a 4: sopra 1 lo stick gira piano all'inizio, per mirare, e veloce in fondo. Vale solo per lo sguardo |

- La zona morta è un cerchio, non una per asse: così un piccolo movimento di lato, con lo stick quasi a fondo in avanti, non si perde. Appena fuori dal cerchio il valore riparte da 0, senza scatti, e arriva a 1 poco prima del bordo, perché pochi stick ci arrivano in ogni direzione.
- Uno stick gira per il tempo passato, il mouse per la strada fatta: il mouse non dipende dalla durata del frame. Dopo un blocco lungo lo stick conta al massimo un decimo di secondo.

### La camera libera

```cpp
#include "kay/game/FlyCamera.h"

const kay::game::FlyCameraActions camera = kay::game::addFlyCameraActions(actions); // prima di BindingsFile::load
kay::game::FlyCamera flyCamera;

// A ogni frame, dopo ActionMap::update.
flyCamera.update(scene.camera(), kay::game::flyCameraInput(actions, camera), nanoseconds);
```

- Le sue azioni sono nel contesto `camera`, con una priorità bassa: `Move`, `Ascend`, `Look` e `Fast`. Un programma senza azioni riempie da sé un `FlyCameraInput`.
- Si sposta a passo fisso, come il gioco, ma con un orologio suo: si può girare attorno a un gioco in pausa o al rallentatore.
- Lo sguardo gira subito, con tutto il movimento del mouse di quel frame. Aspettare il passo darebbe una vista che segue la mano in ritardo.
- `move.z` sposta lungo la direzione dello sguardo, quindi anche in alto o in basso se la camera è inclinata; `move.x` va a destra, in orizzontale; `move.y` sale e scende lungo la Y del mondo. Un `move` più lungo di 1 viene accorciato: in diagonale non si va più veloci.
- Il pitch si ferma a ±89°, così la vista non si capovolge mai; lo yaw resta tra -π e π.
- Tiene la sua velocità fino a 10 fps. Dopo un blocco più lungo, per esempio trascinando la finestra, si sposta al massimo di un decimo di secondo di movimento.
- Il programma può spostare la camera quando vuole: il volo riparte da lì.
- I tasti della sandbox sono nella sua [scheda](sandbox.md#comandi).

### Il personaggio

```cpp
#include "kay/game/Character.h"
#include "kay/game/CharacterCameras.h"

const kay::game::CharacterActions player = kay::game::addCharacterActions(actions); // prima di BindingsFile::load

// Un'entità senza genitore, con i piedi dov'è il suo Transform.
kay::game::addCharacter(scene.world(), physics, entity);

// A ogni frame, dopo ActionMap::update e prima dei passi:
kay::game::turnCamera(camera, actions.state(player.look).value);

// In ogni passo, tra beginStep e stepPhysics:
auto& character = *scene.world().get<kay::game::Character>(entity);
character.setInput(kay::game::characterInput(actions, player, camera.yaw));

// Dopo i passi del frame, in prima persona:
camera.position = character.eyes(clock.alpha());
// oppure in terza, con una ThirdPersonCamera che resta da un frame all'altro:
behind.update(camera, character.eyes(clock.alpha()), physics, view, seconds);
```

- **Il personaggio e le camere non si conoscono.** Un gioco usa la prima persona, la terza o entrambe; un nemico è un `Character` a cui le azioni le dà un programma. La camera in terza persona segue un punto, non un personaggio.
- `CharacterDesc` ha le misure: 1,8 m in piedi e 1,1 accovacciato, occhi 15 cm sotto la testa, gradini fino a 30 cm, pendenze fino a 45° ([physics](fisica.md#il-personaggio)).
- `CharacterMovement` ha le velocità, che si cambiano in ogni momento: 3 m/s al passo, 5,5 di corsa, 1,5 accovacciato, salti di 1 m.
- **Salta anche un attimo dopo il bordo**, e un salto chiesto un attimo prima di atterrare aspetta il terreno: un decimo di secondo in tutti e due i casi.
- **Chi è accovacciato si rialza quando c'è posto.** Sotto un soffitto basso resta giù, e riprova a ogni passo.
- **Gli occhi salgono con dolcezza** quando i piedi salgono un gradino di colpo. Non oscillano camminando.
- L'entità gira verso dove va. Con `CharacterInput::faceForward` gira dove guarda, anche da ferma: per chi gioca in prima persona, così gli altri vedono dove guarda. Il suo `Motion` ha i piedi.
- **I suoi passi sono eventi.** Dopo ogni passo del gioco `character.footstep()` dice se ha messo giù un piede: dove, su quale [superficie](fisica.md#le-superfici) e a che velocità. Il tratto tra un piede e l'altro cresce con la velocità: 1,3 m camminando, 2 di corsa. Dopo un salto o una caduta di almeno 11 cm è un atterraggio (`landing`), con la velocità della caduta; scendendo le scale no.
- `findStandingPlace` cerca dove può stare in piedi sotto un punto, o lì vicino.
- **In terza persona** una sfera va dagli occhi indietro: se incontra qualcosa la camera si avvicina subito, e quando la strada è libera torna indietro piano. `restart` la mette alla distanza giusta quando la vista cambia.
- `CharacterSettings` riunisce ciò che si regola, con i suoi limiti: `registerCVars` ne fa le variabili `player.*`. Il campo visivo e la posizione della camera si ricordano, le velocità no.

### I personaggi in una partita

```cpp
#include "kay/game/SessionCharacters.h"

// Su ogni computer, con gli altri tipi condivisi:
game::SessionCharacters characters(world, physics, types);

characters.begin(&session);     // quando si ospita o si entra; nullptr quando la partita è finita
characters.add(player, entity); // chi ospita dà un personaggio a un giocatore; l'entità è da condividere
characters.take(*event);        // per ogni evento della partita

// In ogni passo, tra beginStep e stepPhysics, e su un ospite dopo followHost:
characters.setInput(localPlayer, game::characterInput(actions, player, camera.yaw));
characters.beginStep();
game::stepPhysics(world, physics);
characters.endStep();

characters.send(); // a ogni frame, dopo i passi
// Dove disegnare il proprio: dov'è la sua entità, più questo.
const math::Vec3 shown = position + characters.offset(localPlayer);
```

- **Il proprio personaggio non aspetta.** Su un ospite fa subito ciò che gli si chiede, e manda gli stessi comandi a chi ospita, che li rifà uno per uno e risponde dov'è arrivato. Se il posto è un altro, l'ospite riparte da lì e rifà i comandi a cui manca la risposta. Nel gioco non cambia niente: il codice è uguale per chi ospita, per un ospite e per chi è solo.
- **Una correzione non si vede di colpo.** `offset` è la distanza tra dove il personaggio era disegnato e dov'è: scende a zero in circa un decimo di secondo. Oltre i 2 m è un salto.
- **Quando succede:** non camminando in un posto in cui niente si muove, neanche con una rete lenta. Succede quando si tocca ciò che muove un altro, come una cassa spinta o una porta, perché l'ospite la vede com'era poco prima.
- **Un comando perso non ferma nessuno.** Ogni pacchetto porta tutti quelli ancora senza risposta, fino a 32, cioè mezzo secondo.
- **Chi ne manda troppi non corre di più:** chi ospita fa un comando per passo, e recupera solo quelli arrivati in ritardo.
- **Gli altri** su un ospite sono entità con `FollowedCharacter`: un corpo solido che segue la rete, senza comandi.
- **Come si vede un personaggio** lo decide il gioco: `PlayerCharacter` dice di chi è e quanto è alto adesso. La sandbox disegna una capsula.
- `find` dà l'entità di un giocatore. `give` la passa a un altro numero, quando la stessa persona cambia partita.

`CharacterSync.h` ha le due metà, `CharacterPrediction` e `CharacterCommands`, per chi vuole collegarle in un altro modo.

### I suoni del gioco

```cpp
#include "kay/game/ContactSounds.h"
#include "kay/game/SoundEmitter.h"

kay::game::ContactSounds contacts(player); // un audio::SoundPlayer che ha già letto i suoi eventi

// Una macchina che ronza, finché esiste:
scene.world().add(machine, kay::game::SoundEmitter(player, *player.find("Ambience.Machine")));

// Dopo ogni passo, cioè dopo stepPhysics:
contacts.play(scene.world(), physics);

// A ogni frame, dopo i passi, con la camera che ascolta:
kay::game::updateSounds(scene.world(), player, camera);
player.update();
mixer.update();
```

**Passi, atterraggi e urti** suonano da soli, se il [file degli eventi](audio.md#il-file-degli-eventi) ha quelli giusti. Il nome finisce con la [superficie](fisica.md#le-superfici), scritta come nel [`.meta`](cook.md#il-file-meta):

| Evento | Quando | Più forte quando | Al massimo da |
| --- | --- | --- | --- |
| `Footstep.wood` | Un piede si posa sul legno | Si va più veloci | 5,5 m/s, la corsa |
| `Landing.wood` | Si atterra sul legno | Si cade da più in alto | 6 m/s, circa 2 m |
| `Hit.wood` | Un oggetto urta, e uno dei due è di legno | L'urto è più forte | 20 N·s, una sedia che cade |

- **Senza il nome della superficie** (`Footstep`, `Landing`, `Hit`) un evento vale per tutte quelle che non hanno il loro. Se manca anche questo, silenzio.
- **Un urto suona due volte** quando i due oggetti sono di cose diverse: una pentola sul legno fa `Hit.metal` e `Hit.wood`.
- **Gli urti insieme possono essere centinaia:** dai a quegli eventi un `maxInstances` e `"whenFull": "stop-quietest"`.
- `ContactSounds` trova gli eventi quando nasce: crealo dopo `SoundPlayer::load`.

**Un `SoundEmitter`** suona dov'è la sua entità, la segue e tace quando il componente o l'entità non ci sono più. Un evento che non si ripete suona una volta sola. Il punto da cui esce il suono si può spostare dall'origine dell'entità (`offset`): l'origine di una mesh può essere ovunque.

- **Con molte macchine uguali** basta la `distance` dell'evento: quelle lontane sono [virtuali](audio.md#le-voci-virtuali) e non costano quasi nulla. Se vuoi anche un `maxInstances`, usa `stop-quietest`: si sentono le più vicine, e cambiano mentre cammini.
- Il `SoundPlayer` nasce prima della scena, muore dopo e non si sposta, come il `PhysicsWorld`.
- **I muri non fermano i suoni:** una ventola si sente anche dalla stanza accanto, entro la sua distanza.

### La copia per render

`fillRenderView(scene, aspect, view, &visibili)` svuota la `RenderView` e vi copia la camera, le luci e le istanze, nel mondo, come le ha lasciate l'ultimo `updateTransforms`.

- Con le [celle visibili](scene.md#cosa-si-vede-da-qui), che si possono omettere, lascia fuori ciò che sta solo in quelle che non si vedono. Restano gli oggetti che la luce con l'ombra raggiunge, segnati `shadowOnly`. Il risultato, `HiddenFromView`, dice quanti ne ha tolti.
- Ogni istanza porta anche dov'era disegnata nel frame prima. La camera del frame prima la ricorda il programma (`RenderCamera::previousClipFromWorld`), come lo sfondo e i secondi passati.
- `renderLight` traduce una luce sola.

### La luce di un livello

```cpp
#include "kay/game/LevelLight.h"

kay::game::LevelLight luce(*device); // dopo il device, e distrutta prima di lui

// Mentre i frame vanno avanti: i file arrivano uno alla volta.
luce.stream(lettore, files, "content:/.cooked", guidDelLivello);
// Oppure tutti subito, prima del primo frame.
luce.load(files, "content:/.cooked", guidDelLivello);

// A ogni frame, dopo Device::beginFrame.
luce.update();
kay::game::fillRenderView(scene, aspect, view);
luce.lightInstances(view, gpuAssets);
renderer->addFrame(graph, uscita, view, gpuAssets, settings, &debugDraw, luce.bakedLight());
```

`LevelLight` tiene ciò che [`kay-bake`](bake.md) ha calcolato per un livello: le lightmap, che vanno a [`render::GpuLightmaps`](render.md#le-lightmap), le sonde di riflessione, che vanno a [`render::GpuReflections`](render.md#i-riflessi-della-stanza), e le [sonde di luce](scene.md#la-luce-in-un-punto), che restano in memoria perché le legge la CPU. `bakedLight()` dà al `Renderer` le prime due.

- **`lightInstances` dà la luce delle sonde a chi non ha una lightmap:** ciò che si muove, gli oggetti esclusi dal calcolo e quelli aggiunti dopo. Ogni oggetto ne prende una sola, quella del centro della sua scatola, diversa per ogni lato.
- **Anche i vetri fermi la prendono**, perché una parte trasparente non legge la lightmap, neanche quando il resto della mesh ce l'ha.
- **Chi è lontano da ogni sonda** resta con la luce uniforme. Lo stesso vale per tutti, se il livello non ha lightmap: le sonde contengono anche le lampade `Baked`, che in quel caso illuminano da sole.
- Un livello mai passato da `kay-bake` non ha niente, e non è un errore. Se un file è rovinato, `load` e `stream` lo dicono nel log e restituiscono `false`.
- Un livello nuovo prende il posto di quello di prima quando è pronto. `clear` toglie tutto.

**Per vedere le sonde**, `kay/game/ProbeSpheres.h` le aggiunge all'immagine come sfere bianche, ognuna illuminata dalla sua:

```cpp
#include "kay/game/ProbeSpheres.h"

const std::optional<u32> sfera = gpuAssets.addAsset(kay::game::makeProbeSphere()); // una volta sola
...
luce.lightInstances(view, gpuAssets);
kay::game::addProbeSpheres(view, debugDraw, luce.probes(), *sfera); // dopo lightInstances
```

- Una sfera mostra come apparirebbe lì un oggetto piccolo e bianco: la luce della sonda, più quella delle lampade del frame. Con la vista [`lightmap`](render.md#le-lightmap) resta solo la prima.
- Si vedono quelle entro dodici passi dalla camera, sei metri con le sonde ogni mezzo metro. Non fanno ombra.
- Una croce rossa è una sonda dentro un solido, che nessuno usa.
- Sono nella [sandbox](sandbox.md#il-disegno-di-debug) (`--debug-draw probes`) e nell'[editor](editor.md) (`Window > Light probes`).

Allo stesso modo `makeMirrorSphere` e `addReflectionSpheres` mostrano le sonde di riflessione: una sfera a specchio, 20 cm di raggio, nel punto da cui ognuna è stata fatta, e la sua scatola in azzurro (`--debug-draw reflections`, `Window > Reflection probes`).

### Le texture che servono

```cpp
#include "kay/game/TextureStreamer.h"

kay::game::TextureStreamer texture(*device, files, jobs, gpuAssets); // distrutto prima di gpuAssets

// La scena si apre con assets::openCookedScene, e le mesh arrivano come al solito.
const kay::render::LoadingAsset caricamento = gpuAssets.beginAsset(scena.asset);
texture.addScene("content:/.cooked", scena, caricamento); // le immagini le legge lui

// A ogni frame, dopo Device::beginFrame.
texture.update();
kay::game::fillRenderView(scene, aspect, view, &visibili);
texture.follow(scene, view.camera, altezzaImmagine3D, settings, &visibili);
```

`TextureStreamer` mette insieme tre cose: la scena, che dice dove sono gli oggetti; [`render::TextureResidency`](render.md#i-livelli-che-servono), che decide quali livelli tenere; e i [file cotti](assets.md#leggere-i-file-cotti), da cui li legge.

- **All'inizio arrivano i livelli piccoli** di ogni immagine, con una lettura di 32 KiB per file: la scena compare subito, un po' sfocata. Gli altri seguono in una frazione di secondo.
- **`follow` guarda 512 oggetti per frame**, e ricomincia dal primo al massimo dieci volte al secondo. Per ogni oggetto calcola quanti pixel copre una sua texture, dalla distanza del punto più vicino e da quanto la texture è stesa fitta (`MeshPart::uvDensity`, che misura il [cooker](import.md#ottimizzare-una-mesh)).
- **Chi non si vede** conta lo stesso, alla sua distanza, ma viene dopo: così, girandosi, di solito la texture c'è già.
- **Il budget** è quello di [`r.textureBudgetMiB`](render.md#le-impostazioni). Con 0 segue la memoria della GPU, e lascia libero almeno un decimo, e mai meno di 64 MiB. Con `r.textureStreaming` spento i livelli ci sono tutti.
- **`reloadImage` e `setMaterials`** servono a chi [ricarica i contenuti](sandbox.md#la-ricarica-dei-contenuti) mentre si lavora.
- **`isSettled`** dice che non c'è più niente da leggere, `stats` e `residentLevel` a che punto sono le texture.
- **Un file che non si legge** lascia la texture che c'è, e il log dice quale. Dopo che un file è cambiato, i livelli nuovi si leggono solo passando da `reloadImage`: quelli di un file diverso da quello aperto si rifiutano.

### La qualità dell'immagine

```cpp
#include "kay/game/QualityControl.h"

kay::game::QualityControl qualita(files, variabili);
if (!qualita.load()) // presets.json, gpus.json e la scelta degli avvii prima
{
    return 1;
}
const auto applica = [&]
{
    qualita.apply();       // i default del preset
    impostazioni.load();   // poi ciò che il giocatore ha cambiato
};
applica();

// Quando il device c'è:
if (!qualita.chooseFor(device->gpuInfo()))
{
    qualita.startMeasure(device->gpuInfo()); // una GPU che nessuno ha ancora provato
}
applica();

// A ogni frame, finché misura:
if (qualita.measuring() && !qualita.addFrame(device->frameTimings()))
{
    applica(); // la misura è finita, e il preset è scelto
}
```

- **Nell'ordine, decide:** la scelta degli avvii prima, in `user:/quality.json`; l'elenco delle GPU; la misura, che dura due o tre secondi.
- **`choose`** è la scelta del giocatore, dal menu delle opzioni: mette tutte le variabili del preset, anche quelle che aveva cambiato, e vale anche con un'altra GPU. `forget`, e poi `chooseFor`, torna a quella del programma.
- **`use`** è lo stesso per un avvio solo, e non scrive niente.
- **`customized`** dice se il giocatore ha poi cambiato qualcosa del preset.
- **Mentre misura** niente vsync, limite agli fps o risoluzione dinamica, e niente scritto in `settings.json`: i valori di quei frame non sono del giocatore.

## Regole

- `registerComponents` si chiama una volta, prima di aggiungere un `Motion`.
- Contesti e azioni si dichiarano prima di `BindingsFile::load`. Un nome doppio o non valido è un errore di programmazione.
- I sistemi di un passo usano `kStepSeconds`, mai la durata del frame.
- `beginStep` di `Motion` è il primo sistema di ogni passo: senza, i frame mostrerebbero la strada di due passi insieme. `stepPhysics` è l'ultimo, dopo ciò che muove le entità e dopo i `setInput` dei personaggi.
- Il `PhysicsWorld` nasce prima della scena, muore dopo e non si sposta: i componenti `Body` ne tengono l'indirizzo.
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

I suoni (Ryzen 3 5300U, `release`, tempi per frame):

| Caso | Thread principale | Thread dell'audio |
| --- | --- | --- |
| Camminare | 0,7 µs | 11 µs, lo 0,07% di un core |
| Camminare in mezzo a 41 entità che suonano | 4 µs | 31 µs, lo 0,2% di un core |
| 200 casse che cadono insieme | 5 µs | 80 µs, lo 0,5% di un core |

Le texture in streaming (Ryzen 3 5300U, `release`, 1280×720, tempi del thread principale per frame, 2 gennaio 2027):

| Caso | In media | Il frame peggiore |
| --- | --- | --- |
| La stanza, 31 texture, camera ferma o che gira | 7 µs | 2 ms, mentre le texture arrivano all'inizio |
| Il livello di prova, 841 oggetti, camminando | 8 µs | 0,5 ms |

Nella stanza le texture passano da 98,9 a 23,5 MiB di memoria video. Sono al livello giusto 0,3 s dopo l'avvio.

I personaggi in una partita (Ryzen 3 5300U, `release`, 2 gennaio 2027, due sandbox che camminano per 15 secondi):

| Caso | Correzioni | Quanto costa una | Di quanto sposta |
| --- | --- | --- | --- |
| La stanza, in rete locale o con 150 ms di andata e ritorno e il 2% di perdita | nessuna | | |
| La scena della fisica, contro le casse, in rete locale | 22 | 0,03 ms | 3 cm in media |
| La scena della fisica, con 150 ms e il 2% di perdita, 12 passi da rifare | 22 | 0,07 ms, al più 0,09 | 8 cm in media |

Il gioco intero costa in media da 0,2 a 0,4 ms per frame, a chi ospita e a un ospite.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Un personaggio animato | v0.6 | Oggi una capsula |
| Spingere gli oggetti senza ritardo, da ospiti | Non pianificato | Li muove chi ospita: la cassa parte dopo un'andata e ritorno, e il personaggio viene corretto di qualche centimetro |
| Il suono di ciò che striscia o rotola | Non pianificato | Un urto suona solo quando due oggetti si incontrano |
| Suoni che si fermano con la pausa e rallentano con il tempo | v0.5 *(proposta)* | Oggi in pausa non ne nascono di nuovi, e quelli che ci sono continuano |
| Usare ciò che si ha davanti | M20.2 | L'azione `Interact` c'è; oggi la [sandbox](sandbox.md#la-sezione-player) mostra soltanto che cosa si toccherebbe |
| Schermata per cambiare i tasti | v0.5 | Con l'interfaccia di gioco; oggi file e console |
