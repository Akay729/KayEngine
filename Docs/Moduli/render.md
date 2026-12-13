# render

> **Stato: parziale.** C'è il render graph (M3.2): i pass dichiarano quali texture leggono e scrivono, il grafo registra le barriere tra un pass e l'altro, dà le texture temporanee e misura il tempo della GPU di ogni pass. C'è Dear ImGui (M3.3), disegnata da un pass del grafo con un renderer nostro sopra `rhi`. La sandbox disegna il cubo e l'interfaccia attraverso il grafo. Mancano ancora i pass del renderer vero e proprio: G-buffer, illuminazione e tonemapping arrivano da M4 in poi.

| | |
| --- | --- |
| Target CMake | `kay::render` (porta con sé `kay::rhi`, `kay::platform`, `kay::core` e Dear ImGui) |
| Header | `#include "kay/render/RenderGraph.h"`, `#include "kay/render/TexturePool.h"`, `#include "kay/render/ImGuiRenderer.h"`; per le funzioni di ImGui `#include <imgui.h>` |
| Namespace | `kay::render` |
| Dipende da | `core`, `platform` (l'input per ImGui), `rhi`, e `assets` quando servirà per caricare materiali e mesh |

## A cosa serve

Trasformare ciò che il programma vuole vedere in un'immagine. A ogni frame riceverà una `RenderView` (camera, istanze, luci) e non conosce [scene](scene.md). Disegna solo attraverso [rhi](rhi.md): non usa Vulkan.

## Cosa fa già

- **Render graph** (`RenderGraph`): una lista di pass, che girano nell'ordine in cui sono dichiarati. Ogni pass dichiara le texture che usa e come. Il grafo ne ricava le barriere e l'apertura e la chiusura dei rendering, e dà a ogni pass un timer della GPU e un'etichetta di debug.
- **Texture temporanee** (`TexturePool`): esistono solo mentre il grafo esegue. Il pool le tiene tra un frame e l'altro e le riusa, e distrugge quelle che non servono più, per esempio dopo un resize.
- Il calcolo delle barriere è logica pura, provata senza GPU; l'esecuzione è provata sulla GPU con la sync validation attiva.
- **Dear ImGui** (`ImGuiRenderer`): passa a ImGui l'input di [platform](platform.md), crea e aggiorna le texture che ImGui chiede (l'atlante dei font) e disegna le sue finestre in un pass del grafo, di solito sulla swapchain. Il programma sa quando ImGui vuole per sé mouse, tastiera e testo.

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

## ImGui

[Dear ImGui](https://github.com/ocornut/imgui) 1.93.1 serve per le interfacce di debug e, più avanti, per l'editor. Non usiamo i backend ufficiali: `ImGuiRenderer` è un renderer nostro sopra [rhi](rhi.md), e l'input arriva da `platform::Input`.

```cpp
#include <imgui.h>

#include "kay/core/File.h"
#include "kay/render/ImGuiRenderer.h"

// Una volta, dopo il device. Lo shader è quello della build, come per le altre pipeline.
const std::optional<std::vector<std::byte>> imguiShader =
    kay::readBinaryFile(platform->basePath() / "shaders" / "imgui.spv");
if (!imguiShader)
{
    return 1; // il motivo è già nel log
}
kay::render::ImGuiRendererDesc imguiDesc;
imguiDesc.shader = *imguiShader;
imguiDesc.targetFormat = device->backbufferFormat();
if (const std::optional<std::filesystem::path> folder = platform->userDataPath())
{
    imguiDesc.settingsPath = *folder / "imgui.ini"; // facoltativo: senza, le finestre non si ricordano
}
std::optional<kay::render::ImGuiRenderer> imgui = kay::render::ImGuiRenderer::create(*device, imguiDesc);
if (!imgui)
{
    return 1;
}

// A ogni frame, dopo device->beginFrame:
imgui->beginFrame(input, {window->size(), window->pixelSize(), secondiDalFramePrima, !cameraUsaIlMouse});
ImGui::Begin("Statistiche");
ImGui::Text("%.0f fps", fps);
ImGui::End();
graph.clear();
// ... import della backbuffer e pass del frame ...
imgui->addPass(graph, backbuffer); // dopo i pass sopra cui ImGui disegna
graph.execute(pool, commands);
device->endFrame();
window->setTextInput(imgui->wantsTextInput());
```

- `create(device, desc)` crea il contesto di ImGui e la pipeline; se la pipeline non si crea restituisce `nullopt`, con il motivo nel log. `settingsPath` è il file in cui ImGui salva posizione e dimensione delle finestre tra un avvio e l'altro; vuoto vuol dire nessun file. Il distruttore salva il file e distrugge texture, buffer e pipeline (la GPU li lascia andare quando ha finito).
- `beginFrame(input, frame)` passa a ImGui l'input del frame e chiama `ImGui::NewFrame`. Da qui fino ad `addPass` si possono usare tutte le funzioni di ImGui. I campi di `ImGuiFrameDesc`:

  | Campo | Significato |
  | --- | --- |
  | `displaySize` | L'area di ImGui in coordinate della finestra, quelle del mouse (`Window::size`) |
  | `pixelSize` | La stessa area in pixel del target (`Window::pixelSize`): su uno schermo HiDPI è più grande, e ImGui disegna in proporzione |
  | `deltaSeconds` | Secondi dal frame precedente: ImGui ci anima e ripete i tasti tenuti premuti |
  | `mouseAvailable` | `false` mentre il programma usa il mouse per sé, per esempio per girare la camera: ImGui non vede né il cursore né i pulsanti |

- `addPass(graph, target)` chiude il frame di ImGui (`ImGui::Render`), crea e aggiorna le texture di ImGui, copia vertici e indici nel buffer del frame e aggiunge al grafo il pass "ImGui", che disegna sopra `target` conservandone il contenuto (`Load`). Il target ha il formato dato a `create`. Se ImGui non ha niente da disegnare, non aggiunge nessun pass. Un frame di ImGui iniziato e mai disegnato, per esempio con la finestra ridotta a icona, si chiude da solo al `beginFrame` successivo.
- `wantsMouse()`, `wantsKeyboard()` e `wantsTextInput()` dicono che cosa ImGui vuole per sé: il programma non reagisce al mouse mentre il cursore è su una finestra di ImGui, non reagisce ai tasti mentre un campo di testo è attivo, e accende l'input di testo della finestra solo quando ImGui lo chiede. ImGui li calcola in `beginFrame`, dalle finestre del frame precedente.

### Input

- I tasti arrivano per posizione fisica e si traducono negli `ImGuiKey`; le scorciatoie di ImGui (Ctrl+A, C, V, X, Z) seguono quindi la posizione, che sulle tastiere QWERTY, compresa l'italiana, coincide con la lettera. Il testo arriva a parte, da `Input::text()`.
- Una pressione e un rilascio nello stesso frame arrivano entrambi, e ImGui li distribuisce su due frame: un clic veloce non si perde.
- ImGui elabora i suoi eventi in ordine e rimanda al frame dopo quelli che seguono certi cambiamenti, per esempio il cursore dopo un tasto. `Input` non conserva l'ordine tra mouse e tastiera, quindi il renderer manda gli eventi nell'ordine che ne rimanda di meno: testo, cursore, modificatori e tasti, pulsanti, rotellina.
- Con `mouseAvailable` falso ImGui non vede il cursore, e i pulsanti che credeva premuti vengono rilasciati. Un pulsante ancora premuto quando il mouse torna disponibile resta del programma finché non viene rilasciato: ImGui non riceve clic iniziati mentre il mouse non era suo.
- Una finestra di ImGui appena comparsa riceve l'input come le altre dal suo terzo frame. Nel primo, ImGui decide chi ha il mouse in base alle finestre del frame precedente, dove non c'era ancora. Nel secondo, sposta la navigazione da tastiera sul primo elemento della finestra, e un clic su quell'elemento verrebbe preso per un'attivazione da tastiera. Conta per i test, che simulano l'input frame per frame.
- Gli appunti sono quelli interni di ImGui: copiare e incollare con altri programmi non funziona ancora.

### Texture

- ImGui chiede da sé di creare, aggiornare e distruggere le sue texture (`ImGuiBackendFlags_RendererHasTextures`): l'atlante dei font cresce con i glifi e le dimensioni usati, e il renderer lo segue. Le texture sono `Rgba8Srgb`, al massimo 4096×4096.
- Un aggiornamento ricarica tutta la texture con `uploadTexture`, e il caricamento ferma la CPU finché la GPU non ha finito il frame precedente. Succede solo quando compaiono glifi nuovi, per esempio al primo uso di una dimensione di carattere.
- `ImGui::Image(ImTextureRef(kay::render::imguiTextureId(texture)), dimensione)` mostra una texture del device. La texture deve avere l'uso `Sampled` ed essere nello stato `ShaderRead` quando il pass "ImGui" gira. Le temporanee del grafo non si possono ancora mostrare: esistono solo durante `execute`.

### Disegno

- Ogni frame in volo ha il suo buffer `Upload`, con i vertici all'inizio e gli indici a 16 bit dopo. Il buffer cresce alla potenza di 2 che basta (almeno 256 KiB) e non torna più piccolo.
- Lo shader `shaders/imgui.slang` legge i vertici di ImGui (`ImDrawVert`, 20 byte) tramite l'indirizzo del buffer. Quando una lista supera i 65536 vertici, ImGui la divide con un offset sui vertici (`ImGuiBackendFlags_RendererHasVtxOffset`), che il renderer somma all'indirizzo.
- Ogni comando di ImGui diventa uno scissor e un disegno indicizzato, con la texture passata per indice bindless nelle push constant.
- I colori di ImGui sono sRGB: lo shader li converte in lineare, e la fusione con l'alpha avviene in spazio lineare sulla swapchain sRGB. Bordi sfumati e trasparenze vengono un po' diversi da come li disegnano i backend ufficiali, che fondono i valori sRGB; per un'interfaccia di debug va bene.
- Le callback di disegno di ImGui non sono supportate, tranne `ImDrawCallback_ResetRenderState`, che non serve: lo stato non cambia tra un disegno e l'altro.

### Costo

Misurato nella sandbox con la sola finestra "KayEngine" (cinque righe di testo e una casella), confrontando prove con e senza interfaccia (`--no-interface`), il 13 dicembre 2026:

| Dove | GPU, pass "ImGui" | CPU in più per frame |
| --- | --- | --- |
| RTX 4060, `release` | 0,004 ms | 0,02 ms |
| RTX 4060, `debug` | 0,004 ms | 0,12 ms |
| llvmpipe, `debug` | 0,58 ms | circa 0,2 ms |

La memoria video usata cresce di 0,7 MiB: i due buffer dei vertici, da 256 KiB l'uno, e l'atlante dei font. La pipeline si crea in 30 ms la prima volta e in 0,2 ms con la cache delle pipeline. Con la demo di ImGui aperta i costi crescono, perché finestre e vertici sono molti di più. Il pass si spegne non chiamando `beginFrame` e `addPass`: nella sandbox, con F1.

### Regole di ImGui

- **Un solo `ImGuiRenderer` per processo alla volta**, perché ImGui tiene il contesto corrente in una sua variabile globale. Si crea dopo il device e si distrugge prima.
- `addPass` si chiama una volta per frame, dopo `beginFrame`: i buffer dei vertici si alternano tra i `rhi::kFramesInFlight` frame in volo.
- `addPass` può caricare texture, cosa vietata dentro `Device::submitImmediate`: senza finestra, si chiama `addPass` prima e si esegue il grafo dentro `submitImmediate`, come fanno i test.
- Le funzioni di ImGui si chiamano tra `beginFrame` e `addPass`, dal thread principale.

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

Oggi esiste il pass 5, "ImGui" (M3.3). Il renderer è deferred fin da subito, anche se per poche luci basterebbe un forward: passarci dopo vorrebbe dire riscrivere materiali e luci. Ogni pass ha un costo in millisecondi visibile a schermo (il timer del grafo), e si può spegnere: basta non aggiungerlo al grafo, e le impostazioni di M3.4 (`RenderSettings`) diranno quali pass aggiungere.

Oggi `shaders/fullscreen.slang` contiene il triangolo a schermo intero che diventerà il pass di tonemapping (vedi [shader](shader.md)).

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Pannello di debug con i tempi dei pass, `RenderSettings` | M3.4 | |
| Aliasing della memoria delle temporanee | Quando la memoria lo chiede | Due temporanee che non servono mai insieme potrebbero condividere la memoria; conta sulla Radeon 610M |
| Riordino dei pass, async compute | Dopo la v0.1 | Oggi i pass girano nell'ordine di dichiarazione, su una sola coda |
| Texture temporanee con mipmap, buffer temporanei | Quando un pass li chiede | Oggi le temporanee sono texture 2D con un livello; i buffer si creano fuori dal grafo |
| Profondità in sola lettura, letture solo nel fragment shader | Quando un pass li chiede | Servono stati più fini in `rhi` |
| ImGui: appunti del sistema | Quando servono | Oggi si copia e incolla solo dentro ImGui; vanno collegati a quelli di SDL in [platform](platform.md) |
| ImGui: aggiornamenti parziali delle texture | Se le misure lo chiedono | Oggi si ricarica tutto l'atlante e la CPU aspetta la GPU; basterebbe copiare il rettangolo cambiato, con un buffer per frame |
| ImGui: temporanee del grafo in `ImGui::Image` | Con l'ispezione dei target (M4.4) | Serve un modo per dire al grafo che il pass "ImGui" legge quella texture |
| ImGui: forme del cursore, gamepad, composizione del testo (IME) | Quando servono | ImGui le supporta, il renderer non ancora |
| Pool più furbo | Se le misure lo chiedono | Un grafo eseguito di rado (per esempio una sonda ogni 10 frame) perde le sue texture dopo 3 esecuzioni di altri grafi, e le ricrea |

## Quando arriva

| Tappa | Contenuto | Fatto quando |
| --- | --- | --- |
| M2 | Ancora niente: il cubo con texture si disegna direttamente con `rhi` | fatto |
| M3 | Render graph (M3.2, fatto), tempi GPU (M3.1, in `rhi`), ImGui (M3.3, fatto), pannello di debug (M3.4) | Il cubo passa dal grafo e i ms di ogni pass sono a schermo |
| M4 | G-buffer | La stanza è visibile e ogni target si può ispezionare a schermo |
| M5 | PBR, luci, esposizione, tonemapping | Una griglia di sfere con rugosità e metallo variabili è corretta |
| M6 | Ombra spot, frustum culling | Da un clone pulito si compila e si esplora la stanza: v0.1 |
| v0.2 | Luci clustered, portali e celle | |
| v0.3 | Lightmap e sonde, calcolate da [bake](bake.md) | |
| v0.4 | TAA, velocity buffer, risoluzione dinamica | La stanza gira a 60 fps a 1440p su una RTX 4060 |
