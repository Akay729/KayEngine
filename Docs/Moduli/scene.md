# scene

> **Stato: parziale.** Da M10.1 la scena è un mondo di entità con i loro componenti (`World`), un ECS scritto per l'engine: trasformazione, genitore, nome, mesh, luce e camera sono componenti, e un programma aggiunge i suoi. La `Scene` si costruisce da una scena glTF caricata con [assets](assets.md). La `Camera` ha apertura, tempo e ISO, da cui viene la sua esposizione (M5.4). Un livello ha celle e portali, la scena sa in quali celle sta ogni oggetto (M9.1), e `VisibleCells` dice quali celle si vedono da un punto (M9.2). Da M12.3 un livello è un file nostro, `.level.json` (`Level`).

| | |
| --- | --- |
| Target CMake | `kay::scene` (porta con sé `kay::assets`, `kay::math` e `kay::core`) |
| Header | `#include "kay/scene/Scene.h"`, che include anche `World.h`, `Components.h` e `Camera.h`; a parte, `Level.h`, `LevelProbes.h`, `LevelReflections.h`, `CommandBuffer.h`, `VisibleCells.h` e `Reflection.h`, con le [descrizioni](core.md#descrivere-un-tipo) |
| Namespace | `kay::scene` |
| Dipende da | `core`, `math`, `io`, `assets` |

## A cosa serve

Descrive il mondo del gioco:

- **Entità e componenti:** un'entità è un handle; ciò che è lo dicono i suoi componenti, semplici struct tenute in un array per tipo.
- **Gerarchia:** un'entità può dipendere da un'altra, la sua *genitrice*: si sposta con lei e viene distrutta con lei.
- **Istanze:** una mesh collocata da un'entità. I materiali stanno nelle parti della mesh ([assets](assets.md)), non nell'istanza.
- **Luci:** direzionali, puntiformi e spot collocate da un'entità, con l'intensità in unità fisiche: candele, e lux per quelle direzionali.
- **Camera:** la posizione, la direzione e l'esposizione, come in una macchina fotografica: apertura, tempo e ISO.
- **Celle e portali:** le stanze di un livello e le aperture tra loro, che dicono da dove si vede cosa.

A ogni frame [game](game.md#la-copia-per-render) copia da `scene` ciò che serve in una struttura semplice, `RenderView` (camera, istanze, luci), per [render](render.md), che non conosce `scene`. Così il renderer si può provare da solo, e in futuro potrà girare su un altro thread.

`scene` non conosce nemmeno `platform`, e non fa muovere niente: il passo fisso, il movimento degli oggetti e la camera libera sono in [game](game.md).

## Cosa fa già

- **`World`** (M10.1): crea e distrugge entità, dà e toglie componenti, tiene la gerarchia, e scorre le entità che hanno certi componenti, su un thread o su tutti quelli del job system. `CommandBuffer` raccoglie le modifiche chieste mentre una query gira.
- **`Scene`:** un `World` con i componenti di una scena, le celle del livello e il sistema che li tiene aggiornati, `updateTransforms`. `addAsset` crea le entità di una `SceneAsset`, una per nodo: dalla stanza di prova, 65 entità e 64 istanze, che la sandbox carica con `--scene` ([sandbox](sandbox.md#la-stanza-di-prova)).
- **`Camera`:** posizione, direzione data da yaw e pitch (senza roll), campo visivo verticale e piano vicino; dà la matrice di vista e quella di proiezione con la Z invertita. Da apertura, tempo e ISO dà l'esposizione in EV100.
- **`CellGraph`** (M9.1): le celle e i portali di un livello; in quale cella sta un punto, e quali celle toccano un box o una sfera. La `Scene` ne ha uno, che `addAsset` riempie.
- **`Level`** (M12.3): il livello come file, che l'editor scrive e il gioco legge: [qui sotto](#il-livello).
- **`VisibleCells`** (M9.2): le celle che si vedono da un punto attraverso i portali, e la parte dell'immagine in cui si vedono. Chi disegna lascia fuori il resto.

## Come si usa

### La scena

```cpp
#include "kay/scene/Scene.h"

kay::scene::Scene scene;
kay::scene::World& world = scene.world();

// Da un file glTF caricato con import::loadGltf: un'entità per nodo, con la sua mesh e la sua luce.
const std::vector<kay::scene::Entity> entities = scene.addAsset(*asset);

// O a mano.
kay::scene::EntityDesc desc;
desc.name = "Lampada";
desc.parent = entities[0]; // nessuna: non dipende da nulla
desc.transform = glm::translate(kay::math::Mat4(1.0f), kay::math::Vec3(0.0f, 2.5f, 0.0f));
const kay::scene::Entity lamp = scene.createEntity(desc);
kay::assets::Light light;
light.type = kay::assets::LightType::Point;
light.intensity = 200.0f; // candele
world.add(lamp, kay::scene::LightSource(light));

// A ogni frame: si spostano le entità, poi si calcola dove sono.
world.get<kay::scene::Transform>(lamp)->set(nuovaTrasformazione);
scene.updateTransforms();
```

La scena registra questi componenti:

| Componente | Cosa dice |
| --- | --- |
| `Name` | Un nome, per il log e gli strumenti. Due entità possono avere lo stesso |
| `Transform` | Dove sta l'entità rispetto alla genitrice, o alla scena se non ne ha: `matrix()` la legge, `set(matrice)` la cambia |
| `WorldTransform` | Dove sta nella scena: `matrix()`. La scrive solo `updateTransforms`, che la dà a chiunque abbia un `Transform` |
| `Hierarchy` | La genitrice, i figli e i fratelli, in sola lettura. La scrive `World::setParent` |
| `MeshInstance` | Una mesh disegnata dove sta l'entità |
| `LightSource` | Una luce nell'origine dell'entità, che illumina lungo il suo asse -Z |
| `Camera` | La [camera](#la-camera). La scena ne crea una, su un'entità sua: `scene.camera()` |

Un'entità ha al più un componente per tipo: per due mesh nello stesso punto servono due entità, una figlia dell'altra.

**Le trasformazioni.** `createEntity(desc)` crea un'entità con nome, genitrice e trasformazione, e calcola subito dove sta nella scena. Va bene anche un'entità fatta con `World::create` o da un `CommandBuffer`: avrà la sua `WorldTransform` alla prossima `updateTransforms`.

- `updateTransforms()` ricalcola solo le entità il cui `Transform` o la cui genitrice sono cambiati, e i loro discendenti. Si chiama una volta per frame, dopo aver spostato le entità e prima di leggere dove stanno.
- `WorldTransform::previous()` è la trasformazione di prima dell'ultima `updateTransforms()`, cioè quella del frame prima: dice quanto si è mossa l'entità, per la velocity della TAA ([render](render.md#il-jitter-e-la-velocity)). Un'entità nuova non si è mossa: la sua è uguale a `matrix()`. `moved()` dice se l'ultima `updateTransforms()` l'ha ricalcolata.
- `world.setParent(figlia, genitrice)` cambia da chi dipende un'entità, o la rende indipendente con un'entità non valida. Il suo `Transform` resta lo stesso valore, quindi l'entità si sposta.
- `world.destroy(entità)` distrugge l'entità, i suoi discendenti e tutti i loro componenti: i loro handle scadono.

Le matrici sono per colonne, con le convenzioni di [math](math.md): metri, sistema destrorso, Y in alto.

**Istanze di mesh.** `MeshInstance(mesh, box)`: `mesh` è un numero del programma, che la scena passa avanti senza interpretarlo; di solito è la posizione della mesh nell'elenco di quelle caricate sulla GPU. `box`, nello spazio dell'entità, è il box della mesh, da cui si sa in quali [celle](#celle-e-portali) sta l'istanza; senza, in nessuna. Per cambiarli si aggiunge un'altra `MeshInstance`, che prende il posto della prima.

**Luci.** `LightSource` tiene un `assets::Light` nel campo `light`: tipo, colore, intensità (candele, o lux per le direzionali), portata e coni degli spot. Si cambia quando si vuole, anche a ogni frame.

La sandbox mette ogni luce su un'entità sua, così spostarla non sposta altro: `sandbox::addLight` in `sandbox/src/SceneLights.cpp`, dove ci sono anche le conversioni tra una trasformazione e posizione, yaw e pitch. La finestra "Scene" ([sandbox](sandbox.md#la-finestra-scene)) è l'esempio completo di luci che cambiano mentre il programma gira.

**Da una scena glTF.** `addAsset(asset, placement)` crea un'entità per ogni nodo della `SceneAsset` e le restituisce nello stesso ordine; chi colloca una mesh ha una `MeshInstance`, chi colloca una luce una `LightSource`. Con `AssetPlacement`:

| Campo | Default | Significato |
| --- | --- | --- |
| `parent` | nessuna | L'entità da cui dipendono le radici della `SceneAsset` |
| `firstMesh` | 0 | Si somma ai numeri delle mesh della `SceneAsset`: quando il programma tiene in un solo elenco le mesh di più file, l'inizio di quelle di questo file |

**Ogni frame verso render.** Due query, una per le istanze e una per le luci, riempiono la `RenderView` di [render](render.md#renderview): lo fa `fillRenderView` di [game](game.md#la-copia-per-render).

### Entità, componenti e query

Un gioco descrive ciò che gli serve con componenti suoi, e lo fa muovere con *sistemi*: funzioni che scorrono le entità con certi componenti.

```cpp
struct Velocity // un componente: una struct qualsiasi, che si possa spostare
{
    kay::math::Vec3 value{0.0f};
};

world.registerComponent<Velocity>("Velocity"); // ogni tipo una volta, all'avvio
world.add(ball, Velocity{kay::math::Vec3(0.0f, 0.0f, 1.0f)});

// Un sistema: legge Velocity, scrive Transform.
world.each<const Velocity, kay::scene::Transform>(
    [step](const Velocity& velocity, kay::scene::Transform& transform)
    { transform.set(glm::translate(transform.matrix(), velocity.value * step)); });
```

- **`create`, `destroy`, `isAlive`, `entityCount`:** le entità. Un `Entity` è un indice e una generazione, 32 bit ciascuno: quello di un'entità distrutta non vale più, nemmeno quando un'altra prende il suo indice.
- **`add`, `remove`, `get`, `has`:** i componenti di un'entità. `add` su chi ne ha già uno di quel tipo lo sostituisce; `get` dà un puntatore, `nullptr` se manca. Il puntatore vale finché non si aggiunge o si toglie un componente dello stesso tipo.
- **`each<A, B>(fn)`** chiama `fn` per ogni entità che ha tutti i componenti chiesti. `const` davanti a un tipo dice che il sistema lo legge soltanto, e il compilatore lo controlla. `fn` può ricevere anche l'entità, per prima: `(Entity, const A&, B&)`.
- **L'ordine** è quello in cui le entità hanno ricevuto il componente più raro tra quelli chiesti, finché nessuno ne viene tolto: togliere un componente mette al suo posto l'ultimo dell'array.
- **`parallelEach<A, B>(jobs, minBatch, fn)`** fa lo stesso su tutti i thread del [job system](core.md#job-system), a gruppi di almeno `minBatch` entità, e torna quando ha finito. Lì `fn` scrive solo i componenti che riceve, e legge quelli di altre entità solo se la query non li scrive. Conviene quando il sistema fa conti veri: vedi le misure.
- **`store<T>()`** è l'array dei componenti di un tipo. `get` cerca il tipo a ogni chiamata: chi cerca entità per entità in un ciclo prende prima lo store e usa `find`. `version()` cambia quando un componente viene aggiunto o tolto.
- **L'ordine dei sistemi** è quello in cui il programma li chiama. Non c'è un pianificatore.

**Modifiche durante una query.** Mentre una query gira non si creano né si distruggono entità, e non si aggiungono né si tolgono componenti (assert). Si chiedono a un `CommandBuffer`, che le fa tutte insieme quando la query è finita:

```cpp
#include "kay/scene/CommandBuffer.h"

kay::scene::CommandBuffer commands(world); // si tiene da un frame all'altro, con la sua memoria
world.each<const Weapon>(
    [&](kay::scene::Entity entity, const Weapon& weapon)
    {
        const kay::scene::Entity bullet = commands.create(); // viva dopo apply()
        commands.add(bullet, kay::scene::Transform(weapon.muzzle));
        commands.add(bullet, Velocity{weapon.speed});
    });
commands.apply();
```

- Le modifiche avvengono nell'ordine in cui sono state chieste. Quelle su un'entità che nel frattempo è stata distrutta non fanno nulla.
- L'handle che dà `create()` è già quello vero: altri componenti possono nominarlo.
- Con `parallelEach` serve un `CommandBuffer` per thread, scelto con `jobs.threadIndex()`, e si applicano uno dopo l'altro. Quale thread visita quale entità cambia da una volta all'altra, e con lui l'ordine delle modifiche.

**Quanto costa** (Ryzen 3 5300U, `release`, 31 dicembre 2026; mediane). Le entità sono in gruppi di 30, una genitrice e 29 figlie, ognuna con una mesh. "Prima" è la scena di M9, con i nodi in un `HandlePool`:

| | 900 entità | 30.000 entità |
| --- | --- | --- |
| `updateTransforms`, scena ferma | 0,0007 ms (prima 0,0038) | 0,03 ms (prima 0,75) |
| `updateTransforms`, un oggetto si muove | 0,0008 ms (prima 0,0038) | 0,03 ms (prima 0,75) |
| `updateTransforms`, si muove tutto | 0,013 ms (prima 0,006) | 1,2 ms (prima 0,99) |
| Query su istanza e posizione | 0,0015 ms (prima 0,0026) | 0,12 ms (prima 0,41) |
| Un sistema da 4 prodotti di matrici: `each` | 0,05 ms | 1,8 ms |
| Lo stesso con `parallelEach`, 8 thread | 0,03 ms | 0,47 ms |
| Creare tutto con due componenti e distruggerlo | 0,04 ms | 1,5 ms |

Un frame che somiglia a quello prima non alloca memoria, nemmeno se crea e distrugge 100.000 entità.

### Il livello

```cpp
#include "kay/scene/Level.h"

// Il sorgente, per chi lo modifica...
std::optional<kay::scene::Level> level = kay::scene::levelFromText(testo, "hangar.level.json");
std::optional<std::string> dopo = kay::scene::levelToText(*level);

// ...o ciò che ne ha fatto kay-cook, per chi gioca.
level = kay::scene::openCookedLevel(files, "content:/.cooked", guid);
// Le mesh, i materiali e le luci di tutti i suoi modelli, e un nodo per ognuno di quelli del livello.
auto parti = kay::scene::openLevelParts(files, "content:/.cooked", *level, "hangar");
std::vector<kay::scene::Entity> entities = scene.addAsset(parti->asset);
```

Un livello dice **che cosa sta dove**. Le mesh, i materiali e le immagini restano nei file glTF, i suoi *modelli*: cambiare una mesh nel programma di grafica la cambia in ogni livello che la usa.

| In `Level` | Che cos'è |
| --- | --- |
| `models` | I file glTF da cui vengono le mesh: il GUID, che conta, e il percorso, per chi legge e per chi apre i sorgenti |
| `nodes` | Ciò che c'è: un numero (`id`) che non cambia mai, il genitore, il nome, posizione, rotazione e scala, e poi, se servono, una mesh, una luce, una massa, il segno di partenza (`start`) |
| `cells`, `portals` | Le stanze e le aperture ([qui sotto](#celle-e-portali)). Una cella che coincide con il suo box scrive solo quello |
| `settings` | Le [variabili](core.md#variabili-e-comandi) che il livello vuole diverse, come `r.exposure.ev100`. `applySettings` cambia solo quelle che nessuno ha già cambiato, e mai quelle che spettano all'utente (`Saved`) |

- **Una mesh si indica per GUID**, che `kay-cook` ricava dal GUID del suo glTF e dal nome della mesh: rinominare una mesh nel glTF la toglie al livello, e la cottura lo dice.
- **Genitori prima dei figli**, `id` diversi, rotazioni di lunghezza 1, portali tra celle che ci sono: `findProblem` dice che cosa non va, e un livello con un problema non si legge e non si scrive.
- **Lo stesso livello dà sempre lo stesso testo**, e riscrivere un livello appena letto non cambia nemmeno un byte: `git diff` mostra solo ciò che è stato cambiato.
- **Le luci seguono il loro nodo**: una lampada con dentro la sua luce si sposta tutta insieme.
- **Più scene dallo stesso livello** non si toccano tra loro: è ciò su cui conta l'editor, che ne tiene una per sé e ne dà un'altra al gioco.
- **Quanto costa** (Ryzen 3 5300U, `release`, 1º gennaio 2027): il livello di prova, 939 nodi, si legge in 1,2 ms dal JSON (210 KB) e in 0,5 ms cotto (100 KB), e si scrive in 2,4 ms.

Un livello si fa da un glTF con [`kay-cook import-level`](cook.md#i-livelli).

#### Le lightmap di un livello

Tutti gli oggetti fermi hanno una [lightmap](bake.md): chi ha una massa, e chi gli sta attaccato, no.

| Campo | Default | Che cosa dice |
| --- | --- | --- |
| `lightmaps.texelsPerMeter` | 20 | Quanto sono fini, da 1 a 200 |
| `lightmaps.pageSide` | 2048 | Il lato massimo delle loro texture: 2048 o 1024 |
| `lightmapDensity` di un nodo | 1 | Quante volte la densità del livello, da 0 a 8; 0 lo esclude |
| `bakeEmission` di un nodo | sì | La luce che le sue superfici emettono entra nelle lightmap. No per il pannello di una lampada: la sua luce la dà già la lampada, e conterebbe due volte |
| `light.bakeMode` di un nodo | `mixed` | Quanta della sua luce sta nelle lightmap |

Le lampade hanno tre modi (`assets::BakeMode`):

| Modo | Nelle lightmap | Nel gioco, a ogni frame | Per cosa |
| --- | --- | --- | --- |
| `mixed` | i rimbalzi | la luce diretta, con i riflessi e l'ombra | quasi tutte |
| `baked` | tutto | niente: non costa, ma non fa riflessi, e a ciò che si muove arriva solo dalle [sonde](#la-luce-in-un-punto), senza ombre | tante luci di contorno |
| `realtime` | niente | la luce diretta | ciò che si accende, si spegne o si sposta |

I campi di un nodo si cambiano dall'ispettore dell'[editor](editor.md); `lightmaps`, per ora, solo nel file. Chi non li tocca non li trova scritti nel livello.

In `kay/scene/LevelLightmaps.h`, `stillNodes(level)` dice quali nodi non si muovono mai, `lightmapNodes(level)` quali di loro hanno una lightmap, e `addLightmapNeeds` quanti texel servono a ogni mesh: la stessa risposta per `kay-cook` e per `bake`. Una mesh usata più volte ha un solo layout, fine quanto chiede il nodo più esigente.

#### La luce in un punto

Ciò che si muove non ha una lightmap: prende la luce da una griglia di *sonde*, punti in cui `kay-bake` calcola la luce che arriva da ogni parte. Il livello ne ha una griglia per cella, o una sola su tutto se non ha celle.

| Campo | Default | Che cosa dice |
| --- | --- | --- |
| `probes.spacing` | 0,5 | La distanza tra due sonde, in metri, da 0,1 a 10. È un massimo: una griglia la accorcia un poco, per riempire la sua cella con un numero intero di passi |
| `probeSpacing` di una cella | 0 | Una distanza sua; 0: quella del livello |

Anche questi campi, per ora, si cambiano solo nel file.

```cpp
#include "kay/scene/LevelProbes.h"

// Quanta luce arriva in quel punto, in lux, a un lato rivolto in ogni direzione.
const std::optional<kay::math::SphericalHarmonics> luce = kay::scene::probeLight(sonde, punto);
if (luce)
{
    const kay::math::Vec3 dallAlto = kay::math::valueAt(*luce, kay::math::Vec3(0.0f, 1.0f, 0.0f));
}
```

- **Mescola le otto sonde attorno al punto**, e cambia senza scatti mentre ci si sposta, anche da una cella all'altra.
- **Una sonda dietro un muro non conta:** ognuna sa quanto sono lontane le superfici attorno a lei. Se nessuna vede il punto, valgono quelle vicine, piuttosto che il buio.
- **Una sonda dentro un solido non conta mai.**
- Lontano da ogni griglia il risultato è `nullopt`.
- Le sonde (`assets::LightProbes`) si leggono con `assets::openCookedLightProbes`. Il gioco non lo fa da sé: c'è [`game::LevelLight`](game.md#la-luce-di-un-livello), che dà la luce agli oggetti.

`probeGrids(level, bounds)` dice dove stanno le griglie: la usa `kay-bake`.

#### I riflessi

Una superficie lucida riflette la *sonda di riflessione* della sua stanza, un'immagine di tutto ciò che c'è attorno a un punto, che [`kay-bake`](bake.md#le-sonde-di-riflessione) fa prima. Ogni sonda ha una scatola: ciò che sta dentro la riflette, e i lati della scatola dicono dove sono i muri, così il riflesso si sposta come deve quando ci si muove.

Un livello ne ha una per cella senza chiedere niente, grande come la cella; una sola su tutto, se non ha celle.

| Campo | Default | Che cosa dice |
| --- | --- | --- |
| `reflections.perCell` | sì | Una sonda per cella. No: solo quelle dei nodi |
| `reflections.side` | 512 | Il lato delle sei facce di ogni immagine, in texel: 128, 256, 512 o 1024. Il doppio pesa quattro volte tanto |
| `reflection` di un nodo | nessuna | Una sonda messa a mano |

**Una sonda a mano** serve dove quella della cella non basta: una stanza a L, una nicchia, un livello senza celle con più stanze. Si aggiunge dall'[editor](editor.md#aggiungere-e-cambiare-le-cose), e il nodo sta al centro della scatola:

```json
{
    "id": 73,
    "name": "Reflections of the living room",
    "position": [-1.81, 1.8, -2.305],
    "reflection": { "size": [8.34, 3.6, 8.81], "fade": 0.25 }
}
```

| Campo di `reflection` | Default | Che cosa dice |
| --- | --- | --- |
| `size` | 4, 3, 4 | I lati della scatola, in metri, lungo gli assi del nodo: fino ai muri della stanza, non oltre |
| `offset` | 0, 0, 0 | Da dove si fa l'immagine, rispetto al nodo: un punto libero, dentro la scatola |
| `fade` | 0,5 | In quanti metri, fuori dalla scatola, la sonda lascia il posto a quella accanto |
| `side` | 0 | Il lato delle facce; 0: quello del livello |

- **Dove due scatole si sovrappongono vince la più piccola.** Così una sonda a mano prende il posto di quella della cella.
- **Da una stanza all'altra** le due immagini si mescolano, senza scatti.
- **Un nodo che si può muovere** non può averne una: un avviso lo dice, e la sonda si salta.
- Quella di una cella si fa dal punto libero più vicino al centro, mai da dentro un mobile.

`reflectionPlaces(level, bounds, lightProbes)` (`kay/scene/LevelReflections.h`) dice dove stanno: la usa `kay-bake`.

### Celle e portali

Una **cella** è lo spazio dentro una stanza o un corridoio: un volume convesso, descritto dai suoi piani. Un **portale** è l'apertura tra due celle: un poligono convesso. Vengono dai nodi `cell.<nome>` e `portal.<cella>.<cella>` del file glTF ([import](import.md#celle-e-portali)), e `addAsset` li aggiunge a quelli della scena, spostati come l'entità `placement.parent` in quel momento. Da lì non si muovono più: un livello non si sposta.

```cpp
const kay::scene::CellGraph& level = scene.cells();
if (const kay::u32 cell = level.cellAt(scene.camera().position); cell != kay::scene::kNoCell)
{
    kay::logInfo("La camera è in {}, con {} porte", level.cells()[cell].name, level.portalsOf(cell).size());
}
for (const kay::u32 cell : world.get<kay::scene::MeshInstance>(oggetto)->cells()) { /* dove sta */ }
```

- `cellAt(punto)` dà il numero di una cella, da 0, o `kNoCell`. Sul confine tra due vale la prima; un millimetro di tolleranza chiude le fessure tra celle che si toccano.
- `cells()` e `portals()` danno gli elenchi, `portalsOf(cella)` i portali di una cella, `edgesOf(cella)` gli spigoli del suo volume, per disegnarli.
- `findCells(box, celle)` e `findCells(sfera, celle)` danno tutte le celle che il volume tocca.
- **`MeshInstance::cells()`:** le celle in cui il box dell'istanza entra per più di un centimetro. Una porta sta in entrambe le stanze; un muro appoggiato al confine solo nella sua.
- **`LightSource::cells()`:** le celle che la portata della luce raggiunge.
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
if (visible.isVisible(istanza.cells())) { /* da disegnare */ }
```

- **Non lascia mai fuori qualcosa che si vede.** Può tenere qualcosa in più, perché lavora con rettangoli attorno ai portali, allargati di circa due pixel per il jitter della TAA.
- **`isVisible(celle)`** accetta ciò che danno `MeshInstance::cells()` e `LightSource::cells()`: basta che una cella sia visibile, e un elenco vuoto, "dappertutto", lo è sempre.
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

È in [game](game.md#la-camera-libera), con `game::FlyCamera`.

## Regole

- Gli angoli sono in radianti; per scriverli in gradi usa `kay::math::radians`.
- `scene` non legge l'input e non conosce la GPU: riceve valori già tradotti e restituisce matrici.
- Dare un componente a un'entità non valida o distrutta è un errore di programmazione (assert). Distruggerla, cercarne i componenti o toglierli no: non succede nulla.
- L'entità della camera non si distrugge.
- Solo dal thread principale, tranne la funzione di `parallelEach` e i `CommandBuffer`, uno per thread.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Traslazione, rotazione e scala separate | Con l'editor | Oggi un `Transform` è una matrice, come nei nodi glTF che la danno così |
| Camere del glTF | Se servono | La scena ha una sola camera, quella libera; la sandbox la mette in una vista calcolata sul box della scena (`sandbox::startingView`), o nella prima cella (`sandbox::levelView`) |
| Portali chiusi | Quando il gioco avrà le porte | Oggi un portale è sempre aperto |
| Un pianificatore dei sistemi | Se serve | Oggi il programma li chiama nell'ordine che vuole, uno alla volta |
| Componenti salvati e modificati nell'editor | M20 | Oggi un livello salva mesh, luci, masse e punto di partenza |
| Modelli letti in parte | Se le misure lo chiedono | Un livello carica tutte le mesh dei suoi modelli, anche quelle che non usa ([ottimizzazioni](../ottimizzazioni.md#i-modelli-di-un-livello-letti-in-parte)) |
