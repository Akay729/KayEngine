# render

> **Stato: parziale.** C'è il render graph (M3.2): i pass dichiarano quali texture leggono e scrivono, il grafo registra le barriere tra un pass e l'altro, dà le texture temporanee e misura il tempo della GPU di ogni pass. La sandbox disegna il cubo attraverso il grafo. Mancano ancora i pass del renderer: G-buffer, illuminazione, tonemapping e ImGui arrivano da M3.3 in poi.

| | |
| --- | --- |
| Target CMake | `kay::render` (porta con sé `kay::rhi`, `kay::platform` e `kay::core`) |
| Header | `#include "kay/render/RenderGraph.h"`, `#include "kay/render/TexturePool.h"` |
| Namespace | `kay::render` |
| Dipende da | `core`, `rhi` (e `assets`, quando servirà per caricare materiali e mesh) |

## A cosa serve

Trasformare ciò che il programma vuole vedere in un'immagine. A ogni frame riceverà una `RenderView` (camera, istanze, luci) e non conosce [scene](scene.md). Disegna solo attraverso [rhi](rhi.md): non usa Vulkan.

## Cosa fa già

- **Render graph** (`RenderGraph`): una lista di pass, che girano nell'ordine in cui sono dichiarati. Ogni pass dichiara le texture che usa e come. Il grafo ne ricava le barriere e l'apertura e la chiusura dei rendering, e dà a ogni pass un timer della GPU e un'etichetta di debug.
- **Texture temporanee** (`TexturePool`): esistono solo mentre il grafo esegue. Il pool le tiene tra un frame e l'altro e le riusa, e distrugge quelle che non servono più, per esempio dopo un resize.
- Il calcolo delle barriere è logica pura, provata senza GPU; l'esecuzione è provata sulla GPU con la sync validation attiva.

## Render graph

```cpp
#include "kay/render/RenderGraph.h"
#include "kay/render/TexturePool.h"

// Una volta: il grafo e il pool vivono tra un frame e l'altro. Il pool va distrutto prima del device.
kay::render::RenderGraph graph;
kay::render::TexturePool pool(*device);

// A ogni frame:
if (device->beginFrame(window->pixelSize()))
{
    const kay::platform::Extent2D size = device->backbufferSize();
    graph.clear();
    const kay::render::GraphTexture backbuffer =
        graph.importTexture(device->backbuffer(), kay::rhi::TextureState::ColorAttachment, "Backbuffer");
    const kay::render::GraphTexture depth =
        graph.createTexture({size.width, size.height, kay::rhi::Format::D32Float, {}, "Depth"});
    graph.addPass("Cube")
        .colorAttachment(backbuffer, kay::rhi::LoadOp::Clear, {0.02f, 0.02f, 0.04f, 1.0f})
        .depthAttachment(depth, kay::rhi::LoadOp::Clear)
        .execute(
            [&](kay::rhi::CommandList& commands)
            {
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.bindIndexBuffer(indices);
                commands.drawIndexed(36);
            });
    kay::rhi::CommandList commands = device->commandList();
    if (!graph.execute(pool, commands))
    {
        // una texture temporanea non si è potuta creare: il motivo è nel log
    }
    device->endFrame();
}
```

### Dichiarare le texture

- `importTexture(texture, stato, nome)` porta nel grafo una texture che vive fuori: l'immagine della swapchain, o una texture che resta tra un frame e l'altro (per esempio una shadow map in cache o la storia della TAA). Lo `stato` è quello in cui la texture si trova quando il grafo esegue (`CommandList::textureState`), e il grafo ve la riporta alla fine. L'immagine della swapchain è in `ColorAttachment` all'inizio del frame.
- Una texture appena creata non è in nessuno stato (contenuto indefinito): prima di importarla va portata nello stato dichiarato, per esempio con `commands.transition(texture, stato)`.
- `createTexture({larghezza, altezza, formato, usi in più, nome})` dichiara una texture temporanea, con un solo livello di mipmap. Gli usi (`Sampled`, `ColorAttachment`, ...) li ricava il grafo da come la usano i pass; gli usi in più servono per ciò che i pass non dichiarano, per esempio `CopySource` per rileggerla in un test.
- Il contenuto di una temporanea è indefinito finché un pass non la scrive: il primo pass che la usa deve scriverla. Una temporanea che nessun pass usa non riceve una texture.
- Una `GraphTexture` vale fino al prossimo `clear()` del grafo che l'ha data; usarla dopo è un assert.

### Dichiarare i pass

| Metodo | Il pass... | Stato | Uso |
| --- | --- | --- | --- |
| `read(t)` | campiona la texture negli shader | `ShaderRead` | `Sampled` |
| `write(t)` | la scrive come texture storage, e può anche leggerla | `Storage` | `Storage` |
| `colorAttachment(t, load, colore)` | ci disegna: è il prossimo target di colore, fino a 4 | `ColorAttachment` | `ColorAttachment` |
| `depthAttachment(t, load, profondità)` | la usa come profondità, con test e scrittura | `DepthAttachment` | `DepthAttachment` |

- `load` è `Load` (di default: conserva il contenuto), `Clear` (pulisce al colore o alla profondità data) o `DontCare` (ogni pixel verrà ridisegnato). La profondità si pulisce di default a 0, il piano lontano con la Z invertita.
- `execute(funzione)` dà la funzione che registra i comandi del pass. Se il pass ha attachment, il grafo apre il rendering prima della funzione e lo chiude dopo; altrimenti la funzione gira fuori da un rendering, come serve ai compute shader. Un pass senza funzione si limita a pulire i suoi attachment.
- Dentro la funzione, `graph.texture(t)` dà la texture di `rhi` dietro una `GraphTexture`, per esempio per passarne l'indice bindless a uno shader: `device->textureIndex(graph.texture(t))`. Per una temporanea l'handle vale solo durante `execute`, perché dopo il pool può darla a un altro grafo.
- Ogni metodo restituisce il pass, quindi le chiamate si concatenano; si dichiara sempre l'ultimo pass aggiunto. La stessa texture può comparire una volta sola per pass: leggerla e disegnarci nello stesso pass sarebbe un ciclo, ed è un assert. Per leggere e scrivere una texture storage basta `write`.

### Le barriere

`execute` chiama `compile()` quando il grafo è cambiato; `compile()` si può anche chiamare da sé, per guardare il risultato con `barriersBefore(pass)`, `finalBarriers()` e `textureUsage(t)`. Le regole:

- Tra due letture nello stesso stato non serve nulla. In tutti gli altri casi il grafo mette una barriera prima del pass: cambio di stato, lettura dopo una scrittura, scrittura dopo una lettura, due scritture una dopo l'altra (anche nello stesso stato, perché i disegni non si sovrappongano).
- Al primo uso di una temporanea, e prima di un attachment con `Clear` o `DontCare`, la barriera scarta il contenuto (`discard`): la GPU non deve conservarlo.
- Un'importata in uno stato scrivibile (`ColorAttachment`, `DepthAttachment`, `Storage`) può essere stata scritta dal lavoro fatto prima del grafo: il suo primo uso ha sempre una barriera. Così l'immagine della swapchain riceve una barriera anche al primo pass, quello che la pulisce.
- Alla fine, le importate tornano nel loro stato di partenza.
- Le barriere di un pass si registrano tutte insieme, con un solo comando, e aspettano solo gli stadi della GPU che hanno usato la texture: i dettagli sono in [rhi](rhi.md#stati-delle-texture-e-barriere).

### Esecuzione

`execute(pool, commands)` registra il grafo in un frame (`device->commandList()`) o in `device->submitImmediate`, che i test usano senza finestra.

1. Controlla, con un assert, che ogni importata sia nello stato dichiarato.
2. Prende dal pool tutte le texture temporanee. Se una non si può creare, per esempio per mancanza di memoria, non registra nulla e restituisce `false` (con il motivo nel log).
3. Per ogni pass: apre un'etichetta di debug e un timer della GPU con il nome del pass, registra le barriere, apre il rendering se il pass ha attachment, chiama la funzione, chiude il rendering, il timer e l'etichetta.
4. Registra le barriere finali e restituisce le temporanee al pool.

I tempi dei pass arrivano con quelli del frame, in `Device::frameTimings().timers`, con il nome del pass ([rhi](rhi.md#tempi-della-cpu-e-della-gpu)). In `submitImmediate` i timer non registrano nulla. In RenderDoc i comandi di ogni pass sono raggruppati sotto il suo nome.

### Il pool delle texture temporanee

- Una texture si riusa per una temporanea con uguali dimensioni, formato e usi. Tra quelle adatte il pool preferisce la texture creata per una temporanea con lo stesso nome, così RenderDoc e la validation mostrano il nome giusto.
- Dentro un'esecuzione ogni temporanea ha una texture sua: in questa versione due temporanee non condividono la memoria, anche quando non servono mai nello stesso momento (aliasing).
- Le texture che le ultime 3 esecuzioni (`TexturePool::kMaxIdleExecutions`) non hanno usato vengono distrutte. Per esempio, dopo un resize la profondità della vecchia dimensione se ne va tre frame dopo; `rhi` aspetta che i frame in volo abbiano finito con lei.
- Un pool può servire più grafi, eseguiti uno dopo l'altro: una texture lasciata da un grafo può servire al successivo.
- Una temporanea del frame N può servire al frame N+1 mentre la GPU lavora ancora al frame N. È corretto, perché la barriera del primo uso aspetta il lavoro precedente sulla stessa coda; lo svantaggio è che i due frame non si sovrappongono sulla GPU per quella texture.
- `textureCount()` dice quante texture tiene il pool, in uso o no. Il pool va distrutto prima del device: il suo distruttore distrugge le sue texture.

## Regole

- Il grafo si riempie e si esegue dal thread principale, come `rhi`.
- Gli errori di chi dichiara sono assert:
  - leggere una temporanea, o caricarla con `Load`, prima che un pass l'abbia scritta;
  - la stessa texture due volte nello stesso pass;
  - più di 4 attachment di colore, o un secondo attachment di profondità;
  - una temporanea di profondità come attachment di colore, o il contrario;
  - una `GraphTexture` di prima di `clear()`;
  - la stessa texture importata due volte nello stesso grafo, o in uno stato diverso da quello dichiarato.
- Dentro la funzione di un pass con attachment non si aprono altri rendering e non si registrano barriere (`rhi` lo vieta dentro un rendering): i lavori di tipo diverso vanno in pass diversi.
- Al massimo 64 timer per frame (`rhi::kMaxGpuTimers`), contando quelli dei pass.

## Pass della v0.1

| # | Pass | Scrive |
| --- | --- | --- |
| 1 | Ombra di una luce spot | profondità `D32`, 2048×2048 |
| 2 | G-buffer | albedo, normale, materiale, profondità |
| 3 | Illuminazione deferred, fino a 32 luci | `hdr` |
| 4 | Esposizione e tonemapping | swapchain |
| 5 | Interfaccia di debug (ImGui) | swapchain |

Il renderer è deferred fin da subito, anche se per poche luci basterebbe un forward: passarci dopo vorrebbe dire riscrivere materiali e luci. Ogni pass ha un costo in millisecondi visibile a schermo (il timer del grafo), e si può spegnere: basta non aggiungerlo al grafo, e le impostazioni di M3.4 (`RenderSettings`) diranno quali pass aggiungere.

Oggi `shaders/fullscreen.slang` contiene il triangolo a schermo intero che diventerà il pass di tonemapping (vedi [shader](shader.md)).

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Pass ImGui sulla swapchain | M3.3 | Renderer nostro sopra `rhi` |
| Pannello di debug con i tempi dei pass, `RenderSettings` | M3.4 | |
| Aliasing della memoria delle temporanee | Quando la memoria lo chiede | Due temporanee che non servono mai insieme potrebbero condividere la memoria; conta sulla Radeon 610M |
| Riordino dei pass, async compute | Dopo la v0.1 | Oggi i pass girano nell'ordine di dichiarazione, su una sola coda |
| Texture temporanee con mipmap, buffer temporanei | Quando un pass li chiede | Oggi le temporanee sono texture 2D con un livello; i buffer si creano fuori dal grafo |
| Profondità in sola lettura, letture solo nel fragment shader | Quando un pass li chiede | Servono stati più fini in `rhi` |
| Pool più furbo | Se le misure lo chiedono | Un grafo eseguito di rado (per esempio una sonda ogni 10 frame) perde le sue texture dopo 3 esecuzioni di altri grafi, e le ricrea |

## Quando arriva

| Tappa | Contenuto | Fatto quando |
| --- | --- | --- |
| M2 | Ancora niente: il cubo con texture si disegna direttamente con `rhi` | fatto |
| M3 | Render graph (M3.2, fatto), tempi GPU (M3.1, in `rhi`), ImGui | Il cubo passa dal grafo e i ms di ogni pass sono a schermo |
| M4 | G-buffer | La stanza è visibile e ogni target si può ispezionare a schermo |
| M5 | PBR, luci, esposizione, tonemapping | Una griglia di sfere con rugosità e metallo variabili è corretta |
| M6 | Ombra spot, frustum culling | Da un clone pulito si compila e si esplora la stanza: v0.1 |
| v0.2 | Luci clustered, portali e celle | |
| v0.3 | Lightmap e sonde, calcolate da [bake](bake.md) | |
| v0.4 | TAA, velocity buffer, risoluzione dinamica | La stanza gira a 60 fps a 1440p su una RTX 4060 |
