# render

> **Stato: parziale.** C'è il render graph (M3.2): i pass dichiarano quali texture leggono e scrivono, il grafo registra le barriere tra un pass e l'altro, dà le texture temporanee e misura il tempo della GPU e della CPU di ogni pass. C'è Dear ImGui (M3.3), disegnata da un pass del grafo con un renderer nostro sopra `rhi`. Ci sono le impostazioni del renderer (`RenderSettings`) e il pannello di debug che le cambia e mostra i tempi di ogni pass (M3.4), con il limite agli fps (M3.5). Da M4.2 c'è la `RenderView`, ciò che il programma copia dalla sua scena a ogni frame: camera, istanze e luci. Da M4.3 `GpuAssets` porta sulla GPU mesh, materiali e immagini delle scene glTF, e il pass "GBuffer" (`GBufferPass`) disegna la `RenderView` nel G-buffer con i materiali PBR. Da M4.4 il pass di debug "GBufferView" (`GBufferViewPass`) mostra al posto dell'immagine uno dei target del G-buffer, scelto nel pannello. Da M5.1 il frame standard lo costruisce il `Renderer`, non più la sandbox: possiede i pass e li aggiunge al grafo a partire da una `RenderView`; i pass leggono la camera dalle costanti del frame (`FrameConstantsBuffer`). Da M5.2 il pass "Lighting" (`LightingPass`) somma all'immagine la luce delle luci della `RenderView` e di una luce ambiente uniforme, con la BRDF di glTF. Da M5.3 i pass "AmbientOcclusion" e "AmbientOcclusionFilter" (`AmbientOcclusionPass`) calcolano a ogni frame, dalla profondità e dalle normali, quanta luce ambiente arriva a ogni punto (GTAO). Da M5.4 il pass "Tonemap" (`TonemapPass`) porta l'immagine sull'uscita con l'esposizione, la curva di tonemapping e il dithering; l'esposizione viene dalla camera, da un valore fissato o dal pass "Exposure" (`ExposurePass`), che la misura sull'immagine e la adatta nel tempo. Da M5.5 una griglia di sfere con rugosità e metallo variabili controlla tutto il percorso, dalla mesh a `hdr`, contro la BRDF calcolata sulla CPU. Da M6.1 un frame disegna solo le parti delle mesh che la camera può vedere: le elenca `FrameGeometry` e le sceglie il frustum culling. Da M6.2 il disegno di debug (`DebugDraw`) mostra sopra l'immagine linee, box, sfere, coni, frecce, frustum ed etichette, chiamati da qualunque punto del programma. Da M6.3 la spot scelta a mano fa ombra: il pass "Shadow" (`ShadowPass`) disegna la profondità della scena vista dalla luce in una shadow map, che "Lighting" confronta con un filtro PCF. Da M6.4 il frame può spostare la proiezione di una frazione di pixel a ogni frame (il jitter) e il pass "GBuffer" può scrivere in un target in più quanto si è mosso ogni pixel dal frame prima (la velocity). Da M6.5 la TAA (`TaaPass`), l'antialiasing di default, usa le due cose per costruire ogni pixel da più frame: i bordi non sono più seghettati. Da M6.6 c'è l'alternativa, l'MSAA: il G-buffer ha 2, 4 o 8 campioni per pixel, e il pass "Lighting" calcola uno per uno i campioni dei soli pixel sui bordi. Da M9.3 le luci sono fino a 1024: il pass "LightClusters" (`LightClustersPass`) elenca quelle che arrivano in ogni blocco della vista, e un pixel calcola solo le sue. Da M9.4 il pass "Transparent" (`TransparentPass`) disegna sopra l'immagine illuminata le superfici trasparenti, come i vetri. Da M14.4 gli oggetti fermi di un livello prendono la luce dalle loro lightmap (`GpuLightmaps`).

| | |
| --- | --- |
| Target CMake | `kay::render` (porta con sé `kay::rhi`, `kay::platform`, `kay::assets`, `kay::math`, `kay::core` e Dear ImGui) |
| Header | `#include "kay/render/Renderer.h"`, `#include "kay/render/FrameConstantsBuffer.h"`, `#include "kay/render/RenderGraph.h"`, `#include "kay/render/TexturePool.h"`, `#include "kay/render/ImGuiRenderer.h"`, `#include "kay/render/RenderSettings.h"`, `#include "kay/render/DebugPanel.h"` (che include `kay/render/TimingAverages.h` e `kay/render/FrameHistory.h`), `#include "kay/render/RenderView.h"`, `#include "kay/render/GpuAssets.h"`, `#include "kay/render/GpuLightmaps.h"`, `#include "kay/render/FrameGeometry.h"`, `#include "kay/render/GBufferPass.h"`, `#include "kay/render/ShadowPass.h"`, `#include "kay/render/AmbientOcclusionPass.h"`, `#include "kay/render/LightClustersPass.h"`, `#include "kay/render/LightingPass.h"`, `#include "kay/render/TransparentPass.h"`, `#include "kay/render/ExposurePass.h"`, `#include "kay/render/TonemapPass.h"`, `#include "kay/render/GBufferViewPass.h"`, `#include "kay/render/DebugDraw.h"`, `#include "kay/render/DebugDrawPass.h"`; per le funzioni di ImGui `#include <imgui.h>` |
| Namespace | `kay::render` |
| Dipende da | `core`, `math` (le matrici della `RenderView`), `platform` (l'input per ImGui), `rhi`, `assets` (mesh, materiali, immagini e tipi delle luci) |

## A cosa serve

Trasformare ciò che il programma vuole vedere in un'immagine. A ogni frame il `Renderer` riceve una `RenderView` (camera, istanze, luci): `render` non conosce [scene](scene.md). Disegna solo attraverso [rhi](rhi.md): non usa Vulkan.

## Cosa fa già

- **Render graph** (`RenderGraph`): una lista di pass, che girano nell'ordine in cui sono dichiarati. Ogni pass dichiara le texture che usa e come. Il grafo ne ricava le barriere e l'apertura e la chiusura dei rendering, e dà a ogni pass un timer della GPU e un'etichetta di debug.
- **Texture temporanee** (`TexturePool`): esistono solo mentre il grafo esegue. Il pool le tiene tra un frame e l'altro e le riusa, e distrugge quelle che non servono più, per esempio dopo un resize.
- Il calcolo delle barriere è logica pura, provata senza GPU; l'esecuzione è provata sulla GPU con la sync validation attiva.
- **Dear ImGui** (`ImGuiRenderer`): passa a ImGui l'input di [platform](platform.md), crea e aggiorna le texture che ImGui chiede (l'atlante dei font) e disegna le sue finestre in un pass del grafo, di solito sulla swapchain. Il programma sa quando ImGui vuole per sé mouse, tastiera e testo.
- **Impostazioni** (`RenderSettings`): vsync, anisotropia, risoluzione dell'immagine 3D e interruttori dei pass, dati semplici che il codice del frame legge. Vsync e anisotropia arrivano al device con `applyDeviceSettings`.
- **Pannello di debug** (`DebugPanel`): una finestra ImGui con gli fps a schermo e quelli possibili, i grafici degli ultimi 600 frame, i tempi di CPU e GPU del frame e di ogni pass, la memoria video, la GPU e il driver; i suoi controlli cambiano le impostazioni. Le medie al secondo le calcola `TimingAverages`, gli ultimi frame li tiene `FrameHistory`: logica pura, provata senza GPU.
- **Variabili e console** (`registerCVars`, `Console`): ogni impostazione ha un nome, come `r.resolutionScale`; una finestra ImGui con le ultime righe del log le legge e le cambia (M7.5).
- **Preset di qualità** (`QualityPresets`): Low, Medium, High e Ultra regolano insieme le variabili, e [l'engine sceglie](#i-preset-di-qualità) quello giusto per la GPU.
- **Mesh e materiali sulla GPU** (`GpuAssets`): le mesh, i materiali e le immagini di una `assets::SceneAsset` in buffer e texture della GPU, con le mesh numerate come le istanze della scena.
- **Solo i livelli di mipmap che servono** (`TextureResidency`): decide quali livelli di ogni texture tenere sulla GPU, da quanto sono grandi gli oggetti nell'immagine e da quanta memoria c'è. Chi guarda la scena e legge i file è [game](game.md#le-texture-che-servono).
- **Lightmap sulla GPU** (`GpuLightmaps`): le pagine delle [lightmap](bake.md) di un livello, e dove ogni oggetto ha la sua. Arrivano mentre i frame vanno avanti, e si possono cambiare con altre.
- **Cosa si disegna** (`FrameGeometry`): l'elenco di ciò che un frame può disegnare, una parte di mesh alla volta, con il suo box nel mondo, e il frustum culling, che lascia fuori le parti che la camera non può vedere.
- **G-buffer** (`GBufferPass`): il pass "GBuffer" disegna le parti visibili nei cinque target di ARCHITECTURE.md §5, con i materiali PBR metallic-roughness: texture, normal map, alpha mask, materiali a doppia faccia, istanze specchiate. Quando serve scrive anche la velocity, quanto si è mosso ogni pixel dal frame prima, per la camera e per gli oggetti.
- **Ombra della spot** (`ShadowPass`): il pass "Shadow" disegna la profondità della scena vista dalla spot che fa ombra in una shadow map, che il pass "Lighting" confronta con un filtro PCF: gli oggetti fanno ombra su ciò che sta dietro di loro rispetto alla luce. La luce la sceglie il programma (`RenderLight::castsShadow`).
- **Occlusione ambientale** (`AmbientOcclusionPass`): due pass calcolano a ogni frame, dalla profondità e dalle normali del G-buffer, quanta luce ambiente le superfici vicine nascondono a ogni punto, con il GTAO. Negli angoli, sotto i mobili e dietro i quadri la luce ambiente si scurisce.
- **Luci per cluster** (`LightClustersPass`): il pass "LightClusters" divide la vista in blocchi ed elenca le luci che arrivano in ognuno, così centinaia di luci costano a ogni pixel solo quelle vicine.
- **Illuminazione** (`LightingPass`): il pass "Lighting" somma a `hdr` la luce che le superfici del G-buffer riflettono verso la camera, dalle luci della `RenderView` (puntiformi, spot e direzionali, fino a 1024) e da una luce ambiente, che è quella della lightmap per chi ne ha una e uniforme per gli altri, con la BRDF metallic-roughness di glTF.
- **Trasparenti** (`TransparentPass`): il pass "Transparent" disegna i materiali `BLEND`, dal più lontano al più vicino, sopra l'immagine illuminata, con le stesse luci, la stessa BRDF e la stessa ombra delle superfici opache.
- **Antialiasing temporale** (`TaaPass`): il pass "TAA" fonde l'immagine di ogni frame, disegnata con il jitter, con quella dei frame prima, ripresa dove ogni superficie stava e riportata entro i colori attorno al pixel: i bordi si ammorbidiscono e ciò che si muove non lascia scie. È l'antialiasing di default; il selettore `RenderSettings::antiAliasing` lo spegne.
- **Antialiasing a campioni multipli** (MSAA): il G-buffer ha 2, 4 o 8 campioni per pixel, e il pass "Lighting" calcola la luce di ogni campione solo nei pixel sui bordi delle superfici. Bordi morbidi dal primo frame, senza storia e senza scie, al prezzo di memoria e banda. È l'alternativa alla TAA, nello stesso selettore.
- **FXAA** (`FxaaPass`): il pass "FXAA" trova i bordi a scalini nell'immagine finita, dopo il tonemapping, e li ammorbidisce. Guarda solo l'immagine: niente storia, niente memoria del G-buffer, niente scie. È l'antialiasing più economico.
- **SMAA** (`SmaaPass`): fa lo stesso lavoro in tre pass, "SmaaEdges", "SmaaWeights" e "SMAA". Riconosce la forma dei bordi, diagonali comprese, e lascia le texture più nitide di FXAA; costa circa il doppio.
- **Esposizione** (`ExposurePass`): con l'esposizione automatica il pass "Exposure" misura la luminanza dell'immagine e ne ricava quanta luce far passare, adattandosi nel tempo come fa l'occhio. In alternativa l'esposizione è quella della camera (apertura, tempo e ISO) o un valore fissato.
- **Tonemapping** (`TonemapPass`): il pass "Tonemap" porta l'immagine sull'uscita: la moltiplica per l'esposizione, comprime le luci con la curva scelta (Khronos PBR Neutral, ACES o nessuna) e aggiunge un rumore invisibile contro le bande nelle sfumature scure. Dopo la TAA rende di nuovo nitida l'immagine (lo sharpening).
- **Vista del G-buffer** (`GBufferViewPass`): il pass "GBufferView" disegna uno dei target (albedo, occlusione della mappa, normale, rugosità, metallo, profondità) o l'occlusione ambientale, la shadow map, la velocity, i bordi dell'MSAA, il numero di luci di ogni pixel o la luce delle lightmap in un'immagine che il programma mostra al posto di quella finale, per controllare a occhio cosa hanno scritto i pass prima di "Lighting".
- **Upscaler** (`Upscaler`): [dietro un'interfaccia sola](#gli-upscaler) ci sono la TAA, FSR 3.1 di AMD (`Fsr3Upscaler`) e SGSR 2 di Qualcomm (`Sgsr2Upscaler`), che riportano alla misura dello schermo un'immagine 3D più piccola.
- **Risoluzione dinamica** (`DynamicResolution`): quando la GPU non tiene i 60 fps l'immagine 3D diventa più piccola, e la TAA la riporta alla misura dello schermo; quando c'è di nuovo margine risale. È accesa di partenza.
- **Disegno di debug** (`DebugDraw`, `DebugDrawPass`): linee di un pixel sopra l'immagine, nascoste da ciò che sta davanti, per vedere box, raggi, coni e frustum; le etichette di testo le disegna ImGui.
- **Scelta con il puntatore** (`PickingPass`): dice quale istanza si vede in un punto dell'immagine. C'è solo per chi la chiede, come l'[editor](editor.md).
- **Frame standard** (`Renderer`): possiede i pass del frame e a ogni frame li aggiunge al grafo, a partire da una `RenderView`, dalle `GpuAssets` e dalle `RenderSettings`. Oggi sono "GBuffer", "Shadow" quando una spot fa ombra, "AmbientOcclusion", "AmbientOcclusionFilter", "LightClusters" quando ci sono luci, "Lighting", "LightingEdges" con l'MSAA, "Transparent" quando si vede qualcosa di trasparente, "TAA" con la TAA, "Exposure" con l'esposizione automatica, "GBufferView" quando una vista è scelta, "DebugDraw" quando ci sono linee da disegnare, "Tonemap" e, con FXAA, "FXAA", o con SMAA i suoi tre; il programma aggiunge i suoi, come ImGui.
- **Costanti del frame** (`FrameConstantsBuffer`): la camera (vista, proiezione, le loro inverse, posizione e piano vicino), la dimensione dell'immagine 3D, il numero del frame, il jitter della proiezione e la camera del frame prima, scritte una volta per frame in un buffer che i pass leggono tramite il suo indirizzo.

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
- Una texture appena creata non è in nessuno stato: il grafo la porta nello stato dichiarato prima del primo pass, con il contenuto indefinito. Così la storia della TAA nasce dentro il frame, dove `submitImmediate` non si può chiamare (la prova è in `tests/render/RenderGraphGpuTests.cpp`). Una texture che uno stato ce l'ha deve essere in quello dichiarato.
- `createTexture({larghezza, altezza, formato, usi in più, nome, campioni})` dichiara una texture temporanea, con un solo livello di mipmap. Con `TransientTextureDesc::reservedWidth` e `reservedHeight` la texture è più grande di ciò che i pass usano, che sta nell'angolo in alto a sinistra: un'immagine che cambia misura a ogni frame non crea così texture nuove. `usedPart(texture)` dice agli shader quale frazione leggere (`samplePart` in `common/bindless.slang`). Con più di un campione (`TransientTextureDesc::samples`, 2, 4 o 8) è un target dell'MSAA: si disegna e si legge negli shader con `Texture2DMS`, e un pass la risolve in una texture a un campione con `resolve`. Gli usi (`Sampled`, `ColorAttachment`, ...) li ricava il grafo da come la usano i pass; gli usi in più servono per ciò che i pass non dichiarano, per esempio `CopySource` per rileggerla in un test.
- Il contenuto di una temporanea è indefinito finché un pass non la scrive: il primo pass che la usa deve scriverla. Una temporanea che nessun pass usa non riceve una texture.
- Una `GraphTexture` vale fino al prossimo `clear()` del grafo che l'ha data; usarla dopo è un assert.

### Dichiarare i pass

| Metodo | Il pass... | Stato | Uso |
| --- | --- | --- | --- |
| `read(t)` | campiona la texture negli shader | `ShaderRead` | `Sampled` |
| `write(t)` | la scrive come texture storage, e può anche leggerla | `Storage` | `Storage` |
| `colorAttachment(t, load, colore)` | ci disegna: è il prossimo target di colore, fino a 4 | `ColorAttachment` | `ColorAttachment` |
| `depthAttachment(t, load, profondità)` | la usa come profondità, con test e scrittura | `DepthAttachment` | `DepthAttachment` |
| `resolve(attachment, t)` | a fine pass risolve un suo attachment a più campioni, dichiarato prima, in `t`, a un campione: la media per il colore, il campione 0 per la profondità | quello dell'attachment | quello dell'attachment |

- `load` è `Load` (di default: conserva il contenuto), `Clear` (pulisce al colore o alla profondità data) o `DontCare` (ogni pixel verrà ridisegnato). La profondità si pulisce di default a 0, il piano lontano con la Z invertita.
- `execute(funzione)` dà la funzione che registra i comandi del pass. Se il pass ha attachment, il grafo apre il rendering prima della funzione e lo chiude dopo; altrimenti la funzione gira fuori da un rendering, come serve ai compute shader. Un pass senza funzione si limita a pulire i suoi attachment.
- `executeDraws(quanti, funzione)` serve ai pass con molti disegni, numerati da 0: la funzione riceve i comandi e l'intervallo da registrare, `begin` ed `end` (escluso), e il grafo può dividerla fra più thread ([sotto](#disegni-su-più-thread)).
- La funzione può catturare valori, puntatori e riferimenti, non tipi con un distruttore come `std::vector`, `std::string` o `std::function`: è un errore di compilazione. Il grafo la tiene, con ciò che cattura, in una `LinearArena` che riusa a ogni frame, e nessuno la distrugge.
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

`execute(pool, commands)` registra il grafo in un frame (`device->commandList()`) o in `device->submitImmediate`, che i test usano senza finestra. Un terzo parametro facoltativo, `GraphRecording`, gli dà il job system con cui [dividere i disegni](#disegni-su-più-thread).

1. Controlla, con un assert, che ogni importata sia nello stato dichiarato.
2. Prende dal pool tutte le texture temporanee. Se una non si può creare, per esempio per mancanza di memoria, non registra nulla e restituisce `false` (con il motivo nel log).
3. Per ogni pass: apre un'etichetta di debug, un [marcatore](rhi.md#marcatori-della-gpu) e un timer della GPU con il nome del pass, registra le barriere, apre il rendering se il pass ha attachment, chiama la funzione, chiude il rendering, il timer, il marcatore e l'etichetta. Misura il tempo della CPU di tutto questo.
4. Registra le barriere finali e restituisce le temporanee al pool.

I tempi della GPU dei pass arrivano con quelli del frame, in `Device::frameTimings().timers`, con il nome del pass ([rhi](rhi.md#tempi-della-cpu-e-della-gpu)). In `submitImmediate` i timer non registrano nulla. In RenderDoc i comandi di ogni pass sono raggruppati sotto il suo nome.

I tempi della CPU si leggono subito dopo `execute`: `passCpuMilliseconds(i)` per il pass `i` (contati da 0 nell'ordine di `addPass`), con il suo nome in `passName(i)`; `passCount()` dice quanti sono. Sono il costo di registrare il pass, non di eseguirlo: la GPU lo esegue dopo. Valgono 0 prima di `execute`, e dopo un `execute` fallito.

### Disegni su più thread

Da M7.7 i pass con molti disegni, "GBuffer" e "Shadow", si registrano su più thread. L'immagine è la stessa, byte per byte: cambia solo il tempo della CPU.

```cpp
kay::render::GraphRecording recording;
recording.jobs = &*jobs;                                              // senza, registra tutto il thread chiamante
recording.minDrawsPerPart = settings.recording.minDrawsPerPart;       // il minimo di disegni per thread
graph.execute(pool, commands, recording);
```

```cpp
graph.addPass("GBuffer").colorAttachment(albedo, kay::rhi::LoadOp::Clear)
    .executeDraws(drawCount, [=](kay::rhi::CommandList& commands, kay::u32 begin, kay::u32 end)
    {
        commands.bindPipeline(pipeline); // ogni chiamata dà tutto ciò che le serve, come se fosse la prima
        for (kay::u32 i = begin; i < end; ++i) { /* il disegno i */ }
    });
```

- Il grafo divide i disegni in parti uguali, ognuna di almeno `minDrawsPerPart`, e al massimo una per thread. Un pass con meno del doppio della soglia lo registra il thread chiamante, come prima. `passParts(i)` dice in quante parti è andato il pass `i`, e la sandbox lo scrive nelle statistiche.
- La funzione gira su più thread insieme: legge ciò che ha catturato e non cambia nulla che le altre chiamate leggano. Una lambda `mutable` non compila.
- Barriere, timer, marcatori e tutti gli altri pass restano sul thread che chiama `execute`: nella stanza un pass senza molti disegni si registra in 0,004–0,026 ms, meno di quanto costa affidarlo a un altro thread.
- Le impostazioni sono in `RenderSettings::recording`: `parallel` (variabile `r.recording.parallel`) e `minDrawsPerPart` (`r.recording.minDraws`, 512 di default). Le passa al grafo chi lo esegue; nella sandbox, `main.cpp`.

Misurato il 31 dicembre 2026 in `release` sulla Ryzen 3 5300U (4 core, 8 thread) con la Radeon "Lucienne", finestra `offscreen`, senza vsync e senza pannello: per ogni riga la mediana della migliore di tre prove alternate, in millisecondi, con 1 e con 8 thread.

| Scena | CPU del frame | CPU di "GBuffer" | GPU di "GBuffer" |
| --- | --- | --- | --- |
| 10.000 cubi, 1280×720 | 3,26 → 2,83 (−13%) | 1,09 → 0,70 (−36%) | 0,75 → 0,75 |
| 10.000 cubi, 1920×1080 | 3,69 → 3,16 (−14%) | 1,16 → 0,62 (−47%) | 1,68 → 1,71 |
| 9800 sfere, 1280×720 | 3,60 → 3,13 (−13%) | 1,29 → 0,67 (−48%) | 19,1 → 19,1 |
| 2048 cubi, 1280×720 | 0,96 → 0,75 (−21%) | 0,28 → 0,20 (−29%) | 0,48 → 0,48 |
| La stanza con 64 luci (56 disegni, sotto la soglia), 1280×720 | 0,43 → 0,43 | 0,08 → 0,08 | 2,5 → 2,5 |

- Il guadagno si ferma presto: 4 thread fanno quasi quanto 8, e il resto del frame, dal culling alla copia della scena nella `RenderView`, resta sul thread principale ([ottimizzazioni](../ottimizzazioni.md#cpu)).
- La soglia di 512 disegni per thread viene da qui: con 1024 cubi in due parti la CPU del frame passa da 0,67 a 0,58 ms, mentre con 512 e 256 il guadagno è nullo o negativo. Dividere a forza i 56 disegni della stanza in 8 parti costa 0,16 ms di CPU in più.
- Con la validation accesa, cioè in `debug`, dividere rallenta: con 5000 cubi "GBuffer" passa da 19,4 a 24,9 ms.
- Sulla RTX 4060 è da misurare.

### Il pool delle texture temporanee

- Una texture si riusa per una temporanea con uguali dimensioni, formato e usi. Tra quelle adatte il pool preferisce la texture creata per una temporanea con lo stesso nome, così RenderDoc e la validation mostrano il nome giusto.
- Dentro un'esecuzione ogni temporanea ha una texture sua: in questa versione due temporanee non condividono la memoria, anche quando non servono mai nello stesso momento (aliasing).
- Le texture che le ultime 3 esecuzioni (`TexturePool::kMaxIdleExecutions`) non hanno usato vengono distrutte. Per esempio, dopo un resize la profondità della vecchia dimensione se ne va tre frame dopo; `rhi` aspetta che i frame in volo abbiano finito con lei.
- Un pool può servire più grafi, eseguiti uno dopo l'altro: una texture lasciata da un grafo può servire al successivo.
- Una temporanea del frame N può servire al frame N+1 mentre la GPU lavora ancora al frame N. È corretto, perché la barriera del primo uso aspetta il lavoro precedente sulla stessa coda; lo svantaggio è che i due frame non si sovrappongono sulla GPU per quella texture.
- `textureCount()` dice quante texture tiene il pool, in uso o no, e `pixelBytes()` quanta memoria occupano i loro pixel (larghezza × altezza × byte per pixel × campioni, senza l'allineamento della GPU). Il pool va distrutto prima del device: il suo distruttore distrugge le sue texture.

## ImGui

[Dear ImGui](https://github.com/ocornut/imgui) 1.93.1 serve per le interfacce di debug e per l'[editor](editor.md). È la variante *docking*, lo stesso codice con in più le finestre che si agganciano tra loro: le ha solo chi accende `ImGuiConfigFlags_DockingEnable`, come fa `kay-editor`, e la sandbox resta com'era. Le finestre di ImGui fuori da quella del programma restano spente. Non usiamo i backend ufficiali: `ImGuiRenderer` è un renderer nostro sopra [rhi](rhi.md), e l'input arriva da `platform::Input`.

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
imguiDesc.shaderPath = platform->basePath() / "shaders" / "imgui.spv"; // facoltativo: per F5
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

- `create(device, desc)` crea il contesto di ImGui e la pipeline; se la pipeline non si crea restituisce `nullopt`, con il motivo nel log. `settingsPath` è il file in cui ImGui salva posizione e dimensione delle finestre tra un avvio e l'altro; vuoto vuol dire nessun file. `shaderPath` è il file da cui viene `shader`: con questo, `Device::reloadShaders` ricostruisce anche la pipeline di ImGui quando il file cambia ([rhi](rhi.md#ricaricare-gli-shader)); vuoto, la pipeline non si ricarica. Il distruttore salva il file e distrugge texture, buffer e pipeline (la GPU li lascia andare quando ha finito).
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
- `ImGui::Image(ImTextureRef(kay::render::imguiTextureId(texture)), dimensione)` mostra una texture del device. La texture deve avere l'uso `Sampled` ed essere nello stato `ShaderRead` quando il pass "ImGui" gira. Se l'ha scritta un pass dello stesso grafo, come la vista 3D di `kay-editor`, si dà anche ad `addPass`, nel terzo argomento: così il pass dichiara che la legge, e il grafo mette la barriera. Le temporanee del grafo non si possono ancora mostrare: esistono solo durante `execute`.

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

## Impostazioni e pannello di debug

```cpp
#include "kay/render/DebugPanel.h"
#include "kay/render/RenderSettings.h"

// Una volta. Il device nasce con le impostazioni iniziali.
kay::render::RenderSettings settings;
settings.declarePass("Cube"); // un pass che il pannello può spegnere
deviceDesc.vsync = settings.vsync;
deviceDesc.lowLatency = settings.lowLatency;
deviceDesc.anisotropy = settings.anisotropy;
deviceDesc.frameRateLimit = settings.frameRateLimitFor(window->displayRefreshRate());
kay::render::DebugPanel panel;

// A ogni giro del ciclo:
device->waitForNextFrame(); // prima di leggere l'input
platform->pumpEvents(*window, input);
// vsync, anisotropia e limite agli fps, se sono cambiati
kay::render::applyDeviceSettings(*device, settings, window->displayRefreshRate());
const bool drawing = device->beginFrame(window->pixelSize());
if (drawing)
{
    imgui->beginFrame(input, frameDesc);
    // I controlli scrivono in settings; del Renderer serve l'esposizione, che il pannello mostra.
    panel.draw(*device, settings, renderer->exposure());
    // il grafo, con l'immagine 3D di dimensione settings.sceneExtent(device->backbufferSize())
    // e il pass "Cube" solo se settings.isPassEnabled("Cube"); poi imgui->addPass, execute, endFrame
}
if (panel.update(*device, drawing ? &graph : nullptr))
{
    window->setTitle(std::format("{:.0f} fps", panel.figures().framesPerSecond)); // una volta al secondo
}
```

### Le impostazioni

`RenderSettings` è una struttura di dati semplici: il pannello la cambia, il codice che costruisce il frame la legge.

| Campo | Default | Significato |
| --- | --- | --- |
| `vsync` | `true` | `rhi::Device::setVsync` |
| `lowLatency` | `true` | `rhi::Device::setLowLatency`: [meno tempo tra l'input e l'immagine](rhi.md#latenza) |
| `anisotropy` | `8` | `rhi::Device::setAnisotropy`: 1 la spegne, il limite della GPU la ferma |
| `textureMaxSize` | `2048` | Il lato massimo delle texture: 256, 512, 1024 o 2048 (`kTextureSizes`). I livelli più grandi restano su disco. Lo applica il programma, che lo passa a chi legge i file ([assets](assets.md#leggere-i-file-cotti)). Con le [texture in streaming](#i-livelli-che-servono) vale subito. Senza, la sandbox [rilegge le immagini](sandbox.md#la-ricarica-dei-contenuti); un programma che non lo fa le cambia alla scena dopo |
| `textureStreaming` | `true` | Tiene sulla GPU solo i [livelli che l'immagine usa](#i-livelli-che-servono); spento, tutti. Lo applica `game::TextureStreamer`, dove il programma ne ha uno |
| `textureBudgetMiB` | `0` | Quanta memoria video possono occupare le texture in streaming, in MiB. Con 0 il limite è automatico: ciò che la GPU ha, meno ciò che usa il resto dell'engine e un margine |
| `uploadMiBPerFrame` | `8` | Quanti MiB al massimo ogni frame copia sulla GPU mentre una scena si carica, da 1 a 256: di più accorcia il caricamento e allunga i suoi frame ([un pezzo alla volta](#un-pezzo-alla-volta)) |
| `frameRateLimit` | `FrameRateLimit::Off` | Il limite agli fps: `Off`, nessuno; `Display`, la frequenza del monitor su cui sta la finestra; `Custom`, il valore di `customFrameRate` |
| `customFrameRate` | `60` | Fps per `Custom`, da `kMinFrameRate` (10) a `kMaxFrameRate` (1000) |
| `resolutionScale` | `1.0` | Frazione di ogni lato dell'uscita a cui si disegna l'immagine 3D, da `kMinResolutionScale` (0,25) a `kMaxResolutionScale` (2). Sopra 1 è [SSAA](#ssaa) |
| `passes` | vuoto | Gli interruttori dei pass (`PassSwitch`: nome e acceso), nell'ordine in cui sono dichiarati |
| `frustumCulling` | `true` | Lascia fuori le parti delle mesh che la camera non può vedere ([Cosa si disegna](#cosa-si-disegna)). L'immagine è la stessa anche senza: spegnerlo serve a misurare quanto fa risparmiare |
| `freezeCulling` | `false` | Ferma l'inquadratura del culling dov'è la camera, mentre la camera continua a muoversi: da fuori si vede che cosa resta della scena |
| `levelsOfDetail` | `true` | Disegna le parti lontane o piccole con meno triangoli ([Livelli di dettaglio](#livelli-di-dettaglio)). Spegnerlo serve a misurare quanto fa risparmiare |
| `maxDetailError` | `1` | Di quanti pixel dell'immagine 3D una superficie più semplice può stare lontana da dove dovrebbe, da `kMinDetailError` (0,1) a `kMaxDetailError` (50). Alzarlo rende i livelli visibili, per controllarli |
| `gbufferView` | `GBufferView::Final` | Cosa mostra il frame: la sua immagine o un target del G-buffer ([vista del G-buffer](#la-vista-del-g-buffer)) |
| `depthViewRange` | `20` | Distanza in metri che la vista `Depth` mostra bianca, da `kMinDepthViewRange` (1) a `kMaxDepthViewRange` (1000) |
| `ambientLuminance` | `5` | Luminanza della luce ambiente uniforme del pass "Lighting", in cd/m², da 0 a `kMaxAmbientLuminance` (10000, un cielo coperto luminoso). Fa le veci della luce che rimbalza nella stanza, per chi non ha una lightmap. Il default è circa quella che le lampade di un soggiorno lasciano sulle pareti la sera: con molta di più, gli aloni attorno alle lampade spariscono. Fino a M5.4 era 20 |
| `lightmaps` | `true` | Chi ha una [lightmap](#le-lightmap) ne prende la luce al posto di quella uniforme, e le lampade `Baked` non si calcolano. Spento, o senza lightmap, l'immagine è quella di un livello mai passato da `kay-bake` |
| `lightProbes` | `true` | Nei frame che mostrano le lightmap, chi non ne ha prende la [luce delle sonde](#la-luce-di-chi-non-ha-una-lightmap) al posto di quella uniforme. Spento, perde anche quella delle lampade `Baked` |
| `reflectionProbes` | `true` | Nei frame che mostrano le lightmap, le superfici lucide riflettono la [loro stanza](#i-riflessi-della-stanza). Spento, riflettono solo la luce che hanno attorno, uguale da ogni parte |
| `emissiveScale` | `1` | Moltiplica la luce emessa dai materiali, da 0 a `kMaxEmissiveScale` (10000). A 1 un colore emissivo di 1 vale 1 cd/m², l'unità di glTF: vedi [L'unità dell'emissivo](#lunità-dellemissivo) |
| `ambientOcclusion` | vedi sotto | Le impostazioni dell'[occlusione ambientale](#locclusione-ambientale) (`AmbientOcclusionSettings`) |
| `shadow` | vedi sotto | Le impostazioni dell'[ombra della spot](#lombra-della-spot) (`ShadowSettings`) |
| `lightClusters.maxLights` | `64` | Quante luci tiene un [cluster](#le-luci-per-cluster), da `LightClusterSettings::kMinLights` (4) a `kMaxLights` (256) |
| `exposure` | vedi sotto | Le impostazioni dell'[esposizione](#lesposizione-e-il-tonemapping) (`ExposureSettings`) |
| `tonemapper` | `Tonemapper::PbrNeutral` | La curva del pass "Tonemap": `PbrNeutral`, `Aces` o `None` |
| `dithering` | `true` | Il rumore del pass "Tonemap" contro le bande nelle sfumature |
| `antiAliasing` | `AntiAliasing::Taa` | L'antialiasing: `Taa`, l'[antialiasing temporale](#lantialiasing-temporale), `Msaa`, quello a [campioni multipli](#lantialiasing-a-campioni-multipli), `Fxaa` e `Smaa`, quelli sull'immagine finita ([FXAA](#fxaa), [SMAA](#smaa)), `Fsr3` e `Sgsr2`, gli [upscaler](#gli-upscaler) di AMD e di Qualcomm, o `None`, l'immagine grezza, per il debug e i test |
| `taa` | vedi sotto | Le impostazioni della TAA (`TaaSettings`) |
| `msaa` | vedi sotto | Le impostazioni dell'MSAA (`MsaaSettings`): `samples`, 2, 4 (il default) o 8, e `everySample`, che fa calcolare ogni campione di ogni pixel, per i test e le misure |
| `fxaa` | vedi sotto | Le impostazioni di [FXAA](#fxaa) (`FxaaSettings`): `quality`, `Low`, `Medium` o `High` (il default) |
| `smaa` | vedi sotto | Le impostazioni di [SMAA](#smaa) (`SmaaSettings`): `quality`, `Low`, `Medium`, `High` (il default) o `Ultra` |
| `jitter` | `false` | Sposta la proiezione di una frazione di pixel a ogni frame e fa calcolare la velocity anche senza la TAA, che lo fa da sé ([Il jitter e la velocity](#il-jitter-e-la-velocity)): serve ai test, per guardare i frame grezzi. Da solo fa tremare l'immagine. Non vale mentre una vista del G-buffer è mostrata |

I campi di `AmbientOcclusionSettings`:

| Campo | Default | Significato |
| --- | --- | --- |
| `radius` | `0.5` | Distanza in metri entro cui una superficie può nascondere la luce ambiente a un punto, da `kMinRadius` (0,05) a `kMaxRadius` (5) |
| `intensity` | `1.0` | Esponente sul risultato, da 0 (nessuna occlusione) a `kMaxIntensity` (4): 1 è il valore calcolato |
| `quality` | `AmbientOcclusionQuality::High` | Quanti punti guarda attorno a ogni pixel: `Low` 4, `Medium` 8, `High` 18, `Ultra` 54. Fino a M7.0 il default era `Medium` a piena risoluzione |
| `halfResolution` | `true` | La calcola per un blocco di 2 × 2 pixel, sulla superficie che ne copre di più, e la riporta a piena risoluzione seguendo i bordi degli oggetti. Alta a mezza risoluzione costa la metà di Media a piena e si avvicina a Ultra più di lei ([L'occlusione ambientale](#locclusione-ambientale)); i dettagli più sottili di due pixel, come la fessura tra due ante, prendono l'occlusione della superficie attorno |
| `multipleBounces` | `true` | Il pass "Lighting" restituisce alle superfici occluse la luce che rimbalza tra quelle attorno: negli angoli i materiali chiari restano più chiari. Vale anche per l'occlusione della mappa |

I campi di `ShadowSettings`. Un valore fuori dal suo intervallo viene riportato dentro:

| Campo | Default | Significato |
| --- | --- | --- |
| `resolution` | `2048` | Il lato della shadow map in texel: 512, 1024 o 2048 (`kResolutions`); un altro valore vale il più vicino dei tre (`side()`) |
| `filter` | `ShadowFilter::Pcf3x3` | `Pcf3x3`: 9 confronti, un texel l'uno dall'altro, ognuno già interpolato tra 4 texel dalla GPU. `Single`: un confronto solo, più economico, con i bordi a scalini |
| `depthBias` | `2000` | Il bias di profondità costante, da 0 a `kMaxDepthBias` (100.000), nell'unità della GPU: allontana dalla luce la profondità scritta, contro l'acne. Con la profondità in float e la Z invertita vale tra lo 0,012% e lo 0,024% della distanza dalla luce ogni 2000 |
| `slopeBias` | `2` | Il bias proporzionale alla pendenza della superficie vista dalla luce, da 0 a `kMaxSlopeBias` (10) |
| `normalOffset` | `1.5` | Di quanti texel della shadow map il pass "Lighting" sposta il punto lungo la normale prima del confronto, da 0 a `kMaxNormalOffset` (10) |

I campi di `ExposureSettings`. Un valore fuori dal suo intervallo viene riportato dentro:

| Campo | Default | Significato |
| --- | --- | --- |
| `mode` | `ExposureMode::Automatic` | Da dove viene l'esposizione: `Automatic`, misurata sull'immagine; `Camera`, l'EV100 di `RenderView::camera`; `Manual`, il campo `ev100` |
| `ev100` | `6` | L'esposizione di `Manual`, da `kMinEv100` (−8) a `kMaxEv100` (17,5). 6 è una stanza di sera con le lampade accese |
| `compensation` | `0` | Schiarisce l'immagine in ogni modo, in EV, fino a ±`kMaxCompensation` (8): +1 la raddoppia |
| `minEv100`, `maxEv100` | `0`, `16` | Solo per `Automatic`, come i campi che seguono: i limiti dell'esposizione. Sotto il primo ciò che è buio resta buio |
| `lowPercentile`, `highPercentile` | `0.1`, `0.9` | La media lascia fuori i pixel più scuri del primo e quelli più chiari del secondo: una lampada inquadrata non scurisce il resto |
| `speedToLight`, `speedToDark` | `3`, `1` | Quanto in fretta l'esposizione segue la scena, da 0 a `kMaxSpeed` (20): una velocità v copre la parte 1 − exp(−v t) della strada in t secondi. Verso il chiaro è più rapida che verso lo scuro, come l'occhio |

I campi di `TaaSettings`:

| Campo | Default | Significato |
| --- | --- | --- |
| `sharpness` | `0.25` | Quanto il pass "Tonemap" rende di nuovo nitida l'immagine della TAA, da 0 (niente) a `kMaxSharpness` (1); il valore viene riportato nell'intervallo. Senza la TAA non conta |

- `applyDeviceSettings(device, settings, frequenzaDelMonitor)` passa vsync, latenza bassa, anisotropia e limite agli fps al device; la frequenza è quella di `platform::Window::displayRefreshRate`, chiesta a ogni giro perché la finestra può cambiare monitor. Se nulla è cambiato non fa nulla, quindi si chiama a ogni giro, prima di `beginFrame`: un cambio di vsync vale da quel `beginFrame`, un limite nuovo dall'attesa successiva, un cambio di anisotropia aspetta prima che la GPU finisca.
- `frameRateLimitFor(frequenzaDelMonitor)` dà il limite da passare a `rhi::Device::setFrameRateLimit`: 0 con `Off`, e anche con `Display` se la frequenza non si conosce (0); `customFrameRate` portato tra 10 e 1000 con `Custom`. Il default è `Off`, così senza vsync gli fps dicono quanto può la macchina. Con il vsync spento e `Display` i frame seguono il monitor anche dove il sistema delle finestre rallenta il vsync, come KWin mentre cattura lo schermo ([rhi](rhi.md#limite-agli-fps)).
- `sceneExtent(uscita)` dà la dimensione dell'immagine 3D: ogni lato per `resolutionScale` (portato tra 0,25 e 2), arrotondato, almeno 1 pixel. Sotto 1 la GPU colora meno pixel e l'immagine si stira sull'uscita con un filtro bilineare; sopra 1 ne colora di più, e "Tonemap" ne fa la media ([SSAA](#ssaa)).
- `declarePass(nome)` aggiunge un pass che si può spegnere, acceso; dichiararlo di nuovo non cambia nulla. `isPassEnabled(nome)` è falso solo per un pass dichiarato e spento: un pass mai dichiarato è sempre acceso. `setPassEnabled(nome, acceso)` lo cambia; con un nome mai dichiarato è un assert.
- Spegnere un pass vuol dire non aggiungerlo al grafo, o aggiungerlo senza funzione se un pass dopo ha bisogno di ciò che scrive: "GBuffer", spento, pulisce soltanto il G-buffer, perché "Tonemap" legge comunque `hdr`; "AmbientOcclusion", spento, non c'è, né c'è il suo filtro, e la luce ambiente la scurisce solo l'occlusione della mappa; "Shadow", spento, non c'è, e la spot che fa ombra illumina senza; "LightClusters", spento, non c'è, e ogni pixel calcola tutte le luci; "Lighting", spento, non c'è, e in `hdr` resta solo la luce emessa.
- `GBufferView` ha i valori `Final`, `Albedo`, `MapOcclusion`, `AmbientOcclusion`, `Normal`, `Roughness`, `Metallic`, `Depth`, `ShadowMap`, `Velocity`, `MsaaEdges`, `LightCount`, `LightmapUv` e `Lightmap`; `kGBufferViews` li elenca tutti, nell'ordine. `toString(vista)` dà il nome ("Map occlusion"), `gbufferViewFromString("map-occlusion")` la vista di un nome, senza distinguere maiuscole e minuscole e con il trattino al posto dello spazio (`nullopt` per un nome sconosciuto): la sandbox lo usa per `--view`. Fino a M5.2 `MapOcclusion` si chiamava `Occlusion`, e il nome vecchio non vale più.
- `AmbientOcclusionQuality` e `Tonemapper` hanno le stesse funzioni: `kAmbientOcclusionQualities` e `kTonemappers`, `toString`, `ambientOcclusionQualityFromString` e `tonemapperFromString` ("pbr-neutral"), che la sandbox usa per `--ambient-occlusion` e `--tonemapper`. `ExposureMode` ha `kExposureModes` e `toString`; `ShadowFilter` ha `kShadowFilters`, `toString` ("PCF 3x3", "Single") e `shadowFilterFromString`; `AntiAliasing` ha `kAntiAliasings`, `toString` ("None", "TAA", "MSAA", "FXAA", "SMAA") e `antiAliasingFromString`, che la sandbox usa per `--aa`. `FxaaQuality` ha `kFxaaQualities` e `toString`, `SmaaQuality` `kSmaaQualities` e `toString`.
- `FrameRateLimit` ha `kFrameRateLimits` e `toString` ("Off", "Display", "Custom").
- `RenderSettings` vive solo in memoria. Da M8.1 un programma può ricordare tra un avvio e l'altro le [variabili](#le-variabili) con il flag `Saved`, con [`io::SettingsFile`](io.md#le-impostazioni-salvate), come fa la sandbox.

### Le variabili

```cpp
#include "kay/core/CVar.h"
#include "kay/render/RenderCVars.h"

kay::render::RenderSettings settings;
kay::render::Renderer::declarePasses(settings); // prima: ogni pass dichiarato ha la sua variabile
kay::CVarRegistry registry;
kay::render::registerCVars(registry, settings);
registry.execute("r.antiAliasing msaa"); // settings.antiAliasing è Msaa, e il pannello lo mostra
```

`registerCVars` dà un nome a ogni campo di `RenderSettings` nel [registro](core.md#variabili-e-comandi): `r.` e il nome del campo, e per gli interruttori dei pass `r.pass.` e il nome del pass. Le variabili leggono e scrivono `settings` stessa, che deve restare ferma in memoria e vivere più del registro.

| Variabili | Flag |
| --- | --- |
| `r.vsync`, `r.lowLatency`, `r.frameRateLimit`, `r.customFrameRate`, `r.resolutionScale`, `r.anisotropy`, `r.textureMaxSize`, `r.textureStreaming`, `r.textureBudgetMiB` | `Saved` |
| `r.dynamicResolution.enabled`, `.minScale`, `.targetFrameRate` | `Saved` |
| `r.antiAliasing`, `r.taa.sharpness`, `r.msaa.samples`, `r.fxaa.quality`, `r.smaa.quality` | `Saved` |
| `r.ambientOcclusion.quality`, `.halfResolution`, `.multipleBounces`, `.radius`, `.intensity`; `r.pass.AmbientOcclusion` | `Saved` |
| `r.shadow.resolution`, `.filter`; `r.pass.Shadow` | `Saved` |
| `r.exposure.mode`, `.ev100`, `.compensation`, `.minEv100`, `.maxEv100`, `.lowPercentile`, `.highPercentile`, `.speedToLight`, `.speedToDark`; `r.tonemapper`, `r.dithering` | `Saved` |
| `r.ambientLuminance`, `r.emissiveScale` | nessuno: dipendono dalla scena |
| `r.lightmaps` | nessuno: serve a confrontare |
| `r.lightProbes` | nessuno: serve a confrontare |
| `r.reflectionProbes` | nessuno: serve a confrontare |
| `r.frustumCulling`, `r.freezeCulling`, `r.gbufferView`, `r.depthViewRange`, `r.jitter`, `r.msaa.everySample`, `r.shadow.depthBias`, `.slopeBias`, `.normalOffset`, `r.recording.parallel`, `.minDraws`, `r.uploadMiBPerFrame`; `r.pass.GBuffer`, `r.pass.Lighting`, `r.pass.DebugDraw` | `Development` |

- Un campo nuovo di `RenderSettings` va [descritto](core.md#descrivere-un-tipo) in `engine/render/src/Reflection.cpp`, con nome, intervallo e una frase: la variabile nasce da lì.
- `r.anisotropy`, `r.textureMaxSize`, `r.msaa.samples` e `r.shadow.resolution` accettano solo i numeri della loro lista (`help NOME` la mostra).

### I preset di qualità

Un preset è un elenco di variabili con il loro valore. Ce ne sono quattro, e sono dati: stanno in `content/settings/presets.json`, e un gioco ne scrive di suoi senza toccare il codice.

| Variabile | Low | Medium | High | Ultra |
| --- | --- | --- | --- | --- |
| `r.antiAliasing` | `taa` | `taa` | `taa` | `taa` |
| `r.resolutionScale` | `0.67` | `0.85` | `1` | `1` |
| `r.dynamicResolution.enabled` | `on` | `on` | `on` | `on` |
| `r.dynamicResolution.minScale` | `0.5` | `0.5` | `0.5` | `0.67` |
| `r.pass.AmbientOcclusion` | `off` | `on` | `on` | `on` |
| `r.ambientOcclusion.quality` | `low` | `medium` | `high` | `ultra` |
| `r.ambientOcclusion.halfResolution` | `on` | `on` | `on` | `off` |
| `r.shadow.resolution` | `512` | `1024` | `2048` | `2048` |
| `r.shadow.filter` | `single` | `pcf-3x3` | `pcf-3x3` | `pcf-3x3` |
| `r.anisotropy` | `2` | `4` | `8` | `16` |
| `r.textureMaxSize` | `1024` | `2048` | `2048` | `2048` |

- **High è ciò che l'engine fa da solo**, con i default di `RenderSettings`. Un test lo controlla.
- **Low e Medium disegnano l'immagine 3D più piccola**, e la TAA la riporta alla misura dello schermo ([la risoluzione dinamica](#la-risoluzione-dinamica) può scendere ancora).
- **Un preset cambia i default** delle sue variabili (`applyPreset`, con [`CVarRegistry::setDefault`](core.md#variabili-e-comandi)). Così `settings.json` continua a ricordare solo ciò che il giocatore ha cambiato, e `reset NOME` torna al valore del preset.
- **Tutti hanno le stesse variabili**, e solo variabili `Saved`: passando da uno all'altro non resta niente del primo. `problemsIn` lo controlla, e dice cosa non va.

Quanto costa un frame della GPU, nel livello `room` sulla Radeon di workstation1 (2 gennaio 2027, build release, mediana di 30 frame, in ms):

| | Low | Medium | High | Ultra |
| --- | --- | --- | --- | --- |
| 1280×720 | 4,8 | 6,9 | 9,5 | 15,8 |
| 1920×1080 | 9,2 | 13,7 | 17,2 | 31,2 |

Ultra costa tanto qui per l'occlusione ambientale a piena risoluzione, 15 ms da sola: è fatto per le GPU dedicate.

**Quale preset per quale GPU.** Lo sceglie [`game::QualityControl`](game.md#la-qualità-dellimmagine), che mette insieme tre pezzi di `render`:

- `KnownGpus` è l'elenco delle GPU provate, in `content/settings/gpus.json`. Riconosce una GPU dagli identificatori PCI, oppure, se non ci sono, da una parte del nome.
- `QualityMeter` prova i preset dal più leggero, 20 frame per scaldare la GPU e 30 da misurare, e tiene l'ultimo che sta in 14,2 ms: i 60 fps con il 15% di margine, perché la scena della prova non è la più pesante del gioco. Con una GPU lentissima si ferma prima, dopo un secondo e mezzo per parte.
- `QualityChoice` è la scelta fatta, da ricordare. Vale finché non cambiano la GPU o il driver; quella del giocatore vale sempre.

L'elenco dice il preset a 1920×1080, qualunque sia la finestra. A 1280×720 la Radeon di workstation1 terrebbe anche High: chi vuole lo sceglie dal pannello.

L'elenco cresce con ogni macchina provata: [come si aggiunge la tua](sandbox.md#provare-i-preset-sulla-tua-gpu).

### La console

```cpp
#include "kay/render/Console.h"

kay::render::Console console(registry, *logHistory); // kay::LogHistory, creata all'avvio

if (input.wasKeyPressed(Key::F2))
{
    console.setShown(!console.isShown());
}
// tra imgui->beginFrame e imgui->addPass:
console.draw();
```

Una finestra di ImGui, chiusa all'inizio: sopra le [ultime righe del log](core.md#ultime-righe-del-log), colorate secondo il livello, sotto la riga in cui scrivere. Quando appare, la tastiera è sua.

- **Invio** esegue la riga nel registro. La riga e la risposta vanno nel log, quindi anche nel file: si vede cosa è stato cambiato. Un errore è un avviso (`warn`).
- **Tab** completa la parola fin dove i nomi concordano; se sono più di uno li mostra sopra la riga.
- **Su e giù** richiamano le ultime 100 righe scritte.
- **Esc** svuota la riga; se è già vuota chiude la console.
- **`clear`**, un comando che la console aggiunge al registro, nasconde le righe fino a quel momento.
- L'elenco segue il log finché è in fondo; se si scorre indietro resta fermo.
- Il registro e la storia del log devono vivere più della console.

**Costo.** Nascosta, nulla. Aperta, con l'elenco pieno, aggiunge al pannello circa 0,05 ms di CPU e 0,06 ms di GPU per frame: misurato il 30 dicembre 2026 sulla Radeon "Lucienne", in `release`, con il cubo a 1280×720, tre prove alternate da 1300 frame a 250 fps.

### Il pannello

`DebugPanel` disegna la finestra "KayEngine" (`DebugPanel::kWindowName`), in alto a sinistra la prima volta:

- gli fps a schermo, quelli possibili e chi limita, tra CPU e GPU; i tempi di CPU e GPU del frame;
- la sezione "Last frames": i grafici degli [ultimi frame](#gli-ultimi-frame), dove si vedono gli scatti;
- la tabella dei pass: ms della GPU, ms della CPU e, per i pass dichiarati in `RenderSettings`, la casella che li accende e spegne. Un timer annidato dentro un altro è rientrato. Un pass che non gira ha "-" al posto dei tempi, ma resta in tabella al suo posto, così si può riaccendere;
- le impostazioni: vsync con il modo di presentazione in uso; il limite agli fps ("Frame limit": Off, Display, 30, 60, 120 o 240, con accanto il limite che il device sta usando; un altro valore, scelto per esempio dalle opzioni della sandbox, compare come scelta corrente); anisotropia (da "Off" al limite della GPU); risoluzione dal 25% al 200%, con i pulsanti "100%", "SSAA 2x" e "SSAA 4x", la casella "Dynamic resolution" con l'obiettivo in fps ("Target"), il minimo ("Minimum") e il grafico della scala negli ultimi 240 frame ("Scale"), e le dimensioni dell'immagine 3D e dell'uscita; la vista ("View": Final, un target del G-buffer o l'occlusione ambientale) e, per la profondità, l'intervallo ("Depth range", da 1 a 1000 m, su una scala logaritmica); l'antialiasing ("Antialiasing": None, TAA, MSAA, FXAA o SMAA) e, con FXAA e SMAA, la qualità ("Quality"), con la TAA, la nitidezza ("Sharpness", da 0 a 1), con l'MSAA i campioni ("Samples", solo i conteggi che la GPU supporta per tutto il G-buffer), la casella "Every sample" e la memoria del G-buffer, con quella a un campione accanto; il culling ("Frustum culling") e la casella che ne ferma l'inquadratura ("Freeze its view"); la luce ambiente ("Ambient", da 0 a 10000 cd/m²), la casella delle lightmap ("Lightmaps") e il fattore della luce emessa ("Emissive"), su scale logaritmiche;
- la sezione "Ambient occlusion": qualità ("Quality"), raggio ("Radius"), intensità ("Intensity") e mezza risoluzione ("Half resolution"), grigie quando il pass è spento, e i rimbalzi multipli ("Multiple bounces"), che restano attivi perché valgono anche per l'occlusione della mappa. L'interruttore è la casella della riga "AmbientOcclusion" nella tabella dei pass;
- la sezione "Exposure": il modo ("Mode"), l'EV100 in uso e, con l'esposizione automatica, quello che l'immagine chiede; la compensazione ("Compensation"); l'EV100 di `Manual`; i limiti, la parte dei pixel che conta ("Pixels counted") e le due velocità di `Automatic`; la curva ("Tonemapper") e il dithering. L'EV100 arriva dal terzo parametro di `draw`, `Renderer::exposure()`: senza, la riga mostra "-";
- la sezione "Memory": la memoria di sistema del processo con le parti che il programma ha dichiarato con `setSystemMemory`; la memoria video usata e riservata, quella usata divisa per [categoria](rhi.md#memoria-video), il budget, e quanti buffer e texture sono vivi;
- la GPU, il driver, la versione di Vulkan e se la validation è attiva (sezione chiusa all'inizio);
- la casella della demo di ImGui.

`update(device, graph)` va chiamato a ogni giro, anche quando il frame è saltato (`nullptr` al posto del grafo) e con l'interfaccia nascosta: prende i tempi del frame finito ([rhi](rhi.md#tempi-della-cpu-e-della-gpu)) e quelli della CPU dei pass del grafo appena eseguito, e conta i frame disegnati. Una volta al secondo calcola le medie, legge di nuovo la memoria e restituisce `true`; `figures()` dà le medie dell'ultimo secondo intero (`FrameFigures`). Il primo secondo parte dalla prima chiamata, non dalla creazione del pannello.

`setSystemMemory(parti)` dà al pannello quanta memoria di sistema tengono i sistemi del programma: `render` non conosce la scena, quindi non può chiederglielo. Si chiama quando `update` ha restituito `true`. Ciò che nessuno dichiara va nella riga "libraries, driver and the rest". Senza parti si vede solo il totale.

```cpp
if (panel.update(*device, &graph))
{
    const std::array parts = {
        kay::render::SystemMemoryPart{"scene", scene.systemMemoryBytes()},
        kay::render::SystemMemoryPart{"render", renderer->systemMemoryBytes() + graph.systemMemoryBytes()}};
    panel.setSystemMemory(parts);
}
```

Un programma aggiunge righe sue al pannello aprendo, dopo `draw`, una finestra con lo stesso nome: ImGui le accoda. La sandbox ci mette la posizione della camera:

```cpp
if (ImGui::Begin(kay::render::DebugPanel::kWindowName))
{
    ImGui::Text("Camera %.1f %.1f %.1f", x, y, z);
}
ImGui::End();
```

### Le medie

`TimingAverages` fa i conti del pannello, ed è usabile da sola:

- `addFrameTimings(tempi)` aggiunge i tempi di un frame finito. Il device dà lo stesso frame finché non ne finisce un altro: un frame già aggiunto, e il frame 0 (nessuno finito), non contano.
- `addPassCpuTimes(tempi)` aggiunge i tempi della CPU dei pass di un frame; `addDrawnFrame()` conta un frame disegnato.
- `takeAverages(secondi)` dà le medie e riparte da zero. Un pass ha la media dei frame in cui ha girato; se in un frame compare due volte, i suoi tempi si sommano. Il tempo della GPU viene solo dai frame che la GPU ha misurato.
- I pass restano nella lista anche quando smettono di girare, nell'ordine del frame: uno che compare dopo prende il suo posto dopo il pass che lo precede, invece di finire in fondo.
- Gli fps possibili sono `1000 / max(ms CPU, ms GPU)`, come nel titolo della sandbox (vedi [rhi](rhi.md#tempi-della-cpu-e-della-gpu) per i limiti della stima).

### Gli ultimi frame

Una media nasconde il singolo frame lento, quello che l'occhio vede come uno scatto. La sezione "Last frames" del pannello mostra gli ultimi 600 frame uno per uno, in tre grafici: l'intervallo tra i frame, il tempo della CPU e quello della GPU ([rhi](rhi.md#tempi-della-cpu-e-della-gpu)).

- I tre grafici hanno la stessa scala, fissa, da 0 a 50 ms: le altezze si possono confrontare. Un tempo più lungo riempie la colonna, e il suo valore è nel massimo scritto sopra. Il frame più nuovo è a destra.
- Ogni colonna vale due frame e mostra il più lento dei due: nessuno scatto va perso. Le due linee sono i budget di 60 e 30 fps, 16,7 e 33,3 ms.
- Sopra ogni grafico, aggiornati una volta al secondo, la mediana, il 99° percentile ("p99": l'1% dei frame più lenti dura almeno così) e il massimo.
- "Late for 60 fps" e "for 30 fps" contano i frame il cui intervallo supera il budget di più del 20%, cioè 20 e 40 ms. Il margine serve: con il vsync a 60 Hz gli intervalli oscillano attorno a 16,7 ms (fino a 18,7 misurati su Wayland, senza scatti), e contando dal budget esatto metà dei frame risulterebbe in ritardo.
- Passando il mouse su un grafico si legge il valore di una colonna.

`FrameHistory` tiene i dati, ed è usabile da sola; quella del pannello è `panel.history()`:

- `addFrameTimings(tempi)` aggiunge un frame finito, con le stesse regole di `TimingAverages`; quando è piena (`kFrameCount`, 600) il nuovo prende il posto del più vecchio.
- `figures(FrameTime::Interval)`, o `Cpu` o `Gpu`, dà mediana, 99° percentile e massimo; `framesOver(tempo, limite)` conta i frame oltre un limite in millisecondi; `milliseconds(tempo, frame)` dà il valore di un frame, dal più vecchio. Un tempo che il frame non ha, come l'intervallo dopo un frame saltato, resta fuori dai conti.
- `columnMaxima(tempo, colonne)` riempie le colonne di un grafico, ciascuna con il massimo dei suoi frame. Un frame resta sempre con gli stessi vicini, quindi le colonne non cambiano altezza mentre scorrono.

### Costo del pannello

Misurato il 14 dicembre 2026 nella sandbox, confrontando prove con e senza interfaccia (`--no-interface`), senza vsync, a 1280×720:

| Dove | GPU, pass "ImGui" | CPU in più per frame |
| --- | --- | --- |
| RTX 4060, `release` | 0,005 ms | 0,045 ms |
| RTX 4060, `debug` | 0,005 ms | 0,22 ms |
| Radeon 610M, `release` | 0,033 ms | 0,07 ms |
| llvmpipe, `release` | 1,3 ms | 0,1 ms |

Il pannello costa circa il doppio della piccola finestra di M3.3, per il testo e la tabella in più. La CPU va quasi tutta nel costruire l'interfaccia con le funzioni di ImGui; il pass "ImGui" registra i suoi comandi in 0,004 ms (`release`). Con F1 il pannello sparisce, e con lui il suo costo, ma `update` continua a misurare per il titolo.

I grafici degli ultimi frame aggiungono circa 0,05 ms di CPU e 0,01 ms di GPU per frame: misurato il 30 dicembre 2026 sulla Radeon "Lucienne", in `release`, con la stanza di prova a 1280×720 e l'immagine 3D al 25%, tre prove alternate da 700 frame. L'intero pannello costa lì 0,27–0,32 ms di CPU e 0,09–0,10 ms di GPU. Con la sezione chiusa i grafici non si disegnano.

## Il frame standard

```cpp
#include "kay/render/Renderer.h"

// Alla partenza, dopo il device.
kay::render::RendererDesc desc;
desc.shaderFolder = platform->basePath() / "shaders"; // bin/shaders/, dove la build mette gli SPIR-V
desc.outputFormat = device->backbufferFormat();
std::optional<kay::render::Renderer> renderer = kay::render::Renderer::create(*device, desc);
if (!renderer)
{
    return false; // il motivo è già nel log
}
renderer->declarePasses(settings); // gli interruttori dei pass, per il pannello di debug

// A ogni frame, dopo beginFrame e dopo aver riempito la RenderView.
graph.clear();
const kay::render::GraphTexture backbuffer =
    graph.importTexture(device->backbuffer(), kay::rhi::TextureState::ColorAttachment, "Backbuffer");
const std::optional<kay::render::FrameResult> frame =
    renderer->addFrame(graph, {backbuffer, device->backbufferSize()}, renderView, gpuAssets, settings);
if (!frame)
{
    return false; // il motivo è già nel log; il grafo è incompleto e non va eseguito
}
imgui->addPass(graph, backbuffer); // i pass del programma, sopra il frame
kay::rhi::CommandList commands = device->commandList();
graph.execute(pool, commands);
device->endFrame();
```

Il `Renderer` costruisce il frame standard (ARCHITECTURE.md §5, e la tabella [Pass della v0.1](#pass-della-v01) qui sotto): possiede i pass e le loro pipeline, e a ogni frame li aggiunge al grafo a partire da una `RenderView`, dalle `GpuAssets` e dalle `RenderSettings`. Il programma tiene la finestra, l'input, la scena, l'interfaccia e la cattura: riempie la `RenderView`, importa nel grafo l'immagine in cui il frame finisce, chiama `addFrame`, aggiunge i suoi pass, come ImGui, ed esegue il grafo.

- `create` legge dalla cartella `shaderFolder` gli SPIR-V dei pass (`gbuffer.spv`, `gbuffer_lightmaps.spv`, `shadow.spv`, `ambient_occlusion.spv`, `light_clusters.spv`, `lighting.spv`, `lighting_vertex.spv`, `forward.spv`, `taa.spv`, `exposure.spv`, `gbuffer_view.spv`, `tonemap.spv`, `fxaa.spv`, `smaa.spv` e `debug_draw.spv`) e crea pipeline e buffer. Le pipeline ricordano i loro file, così F5 (`Device::reloadShaders`) le ricostruisce quando cambiano. Se manca uno shader, o una pipeline o un buffer non si crea, restituisce `nullopt` e il motivo è nel log.
- `outputFormat` è il formato dell'immagine in cui il frame finisce: quello della swapchain, o quello di un'immagine di prova nei test.
- `extraUsage` si aggiunge agli usi del G-buffer, dell'immagine della vista e delle due immagini della storia della TAA, per esempio `CopySource` per rileggere `hdr`: lo usano i test.
- `capture` aggiunge un ultimo pass, "Capture", che disegna l'immagine finale una seconda volta in una texture che si può rileggere (`FrameResult::capture`, in `kCaptureFormat`, sRGB a 8 bit, grande come l'uscita), perché l'immagine della swapchain non si può. È così che la sandbox fa `--capture`.
- `addFrame` lavora alla risoluzione delle impostazioni (`RenderSettings::sceneExtent` dell'uscita), o a una più piccola con la [risoluzione dinamica](#la-risoluzione-dinamica) (`imageSize()` dà quella dell'ultimo frame), e aggiunge questi pass:
  1. "GBuffer" disegna nel G-buffer ciò che la camera vede della `RenderView` ([Cosa si disegna](#cosa-si-disegna), [Il G-buffer](#il-g-buffer)), sopra lo sfondo `RenderView::background`, con la luce emessa in `hdr`. Con la TAA, con `RenderSettings::jitter` o per la vista `Velocity` scrive anche la velocity ([Il jitter e la velocity](#il-jitter-e-la-velocity)). Spento dal pannello, pulisce soltanto.
  2. "Shadow", se una delle luci che "Lighting" usa è una spot con `castsShadow`, disegna in una shadow map la profondità della scena vista da quella luce, la prima se sono più d'una ([L'ombra della spot](#lombra-della-spot)), con `RenderSettings::shadow`. C'è solo se "Lighting" è acceso o la vista è `ShadowMap`. Spento dal pannello, non c'è, e la spot illumina senza ombra.
  3. "AmbientOcclusion" e "AmbientOcclusionFilter" calcolano quanta luce ambiente arriva a ogni pixel, con `RenderSettings::ambientOcclusion` ([L'occlusione ambientale](#locclusione-ambientale)). Hanno un solo interruttore, "AmbientOcclusion", che li spegne entrambi.
  4. "LightClusters", se ci sono luci e "Lighting" è acceso o la vista è `LightCount`, elenca le luci che arrivano in ogni blocco della vista, con `RenderSettings::lightClusters` ([Le luci per cluster](#le-luci-per-cluster)). Spento dal pannello, non c'è, e l'immagine è la stessa.
  5. "Lighting" somma a `hdr` la luce delle luci della `RenderView` e della luce ambiente, scurita dalle due occlusioni ([L'illuminazione](#lilluminazione)). La luce ambiente è quella della [lightmap](#le-lightmap), e `RenderSettings::ambientLuminance` dove non c'è. La luce della spot che fa ombra non arriva dove la shadow map dice che qualcosa la copre. Gira anche quando una vista del G-buffer è scelta, così il suo costo resta nel pannello. Spento dal pannello, non c'è.
  6. "Transparent" disegna sopra `hdr` le parti trasparenti che la camera vede ([I trasparenti](#i-trasparenti)). Senza "Lighting" mostrano solo la luce che emettono. Se non se ne vede nessuna, o con una vista del G-buffer, non c'è; spento dal pannello, i trasparenti non si disegnano.
  7. "TAA", con `AntiAliasing::Taa` e nessuna vista mostrata (con `Fsr3` e `Sgsr2` i pass "FSR" e "SGSR", [Gli upscaler](#gli-upscaler)), fonde `hdr` con la storia dei frame prima ([L'antialiasing temporale](#lantialiasing-temporale)). La sua immagine prende il posto di `hdr` per i pass che seguono. Senza, la storia riparte da zero quando la TAA torna.
  8. "Exposure", solo con `ExposureMode::Automatic`, misura l'immagine del frame, quella della TAA o `hdr`, e adatta l'esposizione ([L'esposizione e il tonemapping](#lesposizione-e-il-tonemapping)).
  9. "GBufferView", solo se `RenderSettings::gbufferView` sceglie una vista ([La vista del G-buffer](#la-vista-del-g-buffer)), o "LightmapView" se la vista è `LightmapUv` ([La vista delle lightmap](#la-vista-delle-lightmap)); allora "TAA" ed "Exposure" non ci sono. La vista `Lightmap` è una luce, non un dato: passa da "Exposure" e "Tonemap" come l'immagine finale.
  10. "DebugDraw", solo se il programma passa a `addFrame` un `DebugDraw` con delle linee ([Il disegno di debug](#il-disegno-di-debug)). Spento dal pannello, non c'è.
  11. "Tonemap" porta l'immagine del frame sull'uscita, con l'esposizione, la curva e il dithering delle impostazioni e, dopo la TAA, lo sharpening di `TaaSettings::sharpness`; oppure l'immagine della vista così com'è. Se l'immagine è più piccola la stira, con un filtro bilineare; se è più grande fa la media dei suoi pixel ([SSAA](#ssaa)). Sopra mette le linee di "DebugDraw", se ci sono.
  12. "FXAA", o "SmaaEdges", "SmaaWeights" e "SMAA", con `AntiAliasing::Fxaa` o `Smaa` e nessuna vista mostrata: "Tonemap" scrive allora un'immagine intermedia, e sono loro a scrivere l'uscita e a mettere le linee ([FXAA](#fxaa), [SMAA](#smaa)).
- `FrameResult` dice quale immagine "Tonemap" porta sull'uscita (`image`, una texture del grafo nel formato di `hdr`, con i colori lineari: luminanze in cd/m², o i valori della vista; con la TAA l'immagine della storia che il pass ha scritto), quanto è grande l'immagine 3D (`imageSize`) e quanto quella mostrata (`shownSize`, diversa quando la TAA la ingrandisce) e, se la si è chiesta, la cattura (`capture`). Dopo `execute`, `graph.texture(frame->capture)` la dà. `velocity` è il target della velocity, valido solo se il frame l'ha calcolata, e `jitter` di quanti pixel il jitter ha spostato la proiezione, 0 senza.
- `historyFrames()` dice quanti frame fonde l'immagine dell'ultimo frame: 0 senza un upscaler, 1 quando la storia è appena ripartita, poi uno in più a ogni frame.
- `exposure()` dà l'EV100 dell'ultimo frame, senza la compensazione. Con l'esposizione automatica lo decide la GPU, quindi è quello di `rhi::kFramesInFlight` frame prima, e nei primi frame è `nullopt`; lo è anche con una vista del G-buffer.
- `cullingClipFromWorld()` dà la vista e la proiezione della camera con il cui frustum l'ultimo frame ha confrontato le parti: quella della `RenderView`, o quella fermata da `freezeCulling`. Serve a disegnarlo con `DebugDraw::frustum`.
- `shadowClipFromWorld()` dà la vista e la proiezione della luce che ha fatto ombra nell'ultimo frame, `nullopt` se nessuna; anche questa serve a disegnarne il frustum. `shadowDrawCount()` dice quante parti di mesh ha disegnato il pass "Shadow".
- `pick()` e `takePick()` dicono che cosa si vede in un punto dell'immagine, se il `Renderer` è stato creato con `RendererDesc::picking` ([Scegliere con il puntatore](#scegliere-con-il-puntatore)).
- `drawCount()` dice quante parti di mesh ha disegnato il pass "GBuffer" nell'ultimo frame, una chiamata di disegno ciascuna, e `culledCount()` quante ne ha lasciate fuori perché la camera non le vede; `cullingMilliseconds()` è il tempo della CPU speso a sceglierle. `transparentDrawCount()` conta i disegni di "Transparent", due per ogni parte a doppia faccia, e `triangleCount()` i triangoli dei due pass. `skippedInstances()` conta le istanze la cui mesh non è in `GpuAssets`. `lightCount()` dice quante luci aveva la sua `RenderView` e `shadedLightCount()` quante ne ha usate "Lighting": al massimo 1024, nessuna se il pass è spento. `lightClusters()` dà i conteggi dei [cluster](#le-luci-per-cluster), `nullopt` nei primi frame e quando il pass non c'è. La sandbox le mostra nel pannello.
- `addFrame` scrive subito i dati del frame, cioè le costanti del frame, le istanze e le luci, in buffer che ruotano sui `rhi::kFramesInFlight` frame. Va quindi chiamato una volta per frame, tra `beginFrame` e l'esecuzione del grafo. La `RenderView` e le `GpuAssets` devono vivere finché il grafo non è eseguito.
- Se un buffer del frame non si crea, `addFrame` restituisce `nullopt` e il motivo è nel log: il grafo resta incompleto e non va eseguito.
- I pass che M5 e M6 aggiungono entrano nel `Renderer`: un programma che lo usa non deve aggiungerli da sé.

I pass restano pubblici. Un test, o un programma che vuole un frame diverso, li usa uno per uno come nelle sezioni che seguono, con un suo `FrameConstantsBuffer`.

## Le costanti del frame

```cpp
#include "kay/render/FrameConstantsBuffer.h"

// Alla partenza, dopo il device.
std::optional<kay::render::FrameConstantsBuffer> frameConstants =
    kay::render::FrameConstantsBuffer::create(*device);

// A ogni frame, una volta, prima dei pass che le leggono.
const kay::u64 constants = frameConstants->write(renderView.camera, gbuffer.size, frameNumber);
// Con il jitter della TAA: write(renderView.camera, gbuffer.size, frameNumber, kay::render::jitterOffset(frameNumber))
gbufferPass->addPass(graph, gbuffer, constants, geometry, gpuAssets, params);
```

Le costanti del frame sono ciò che ogni pass sa del frame: la camera e l'immagine. `write` le scrive in un buffer in memoria `Upload` e restituisce l'indirizzo del buffer, che i pass ricevono nelle push constant: è il parametro `frameConstants` del loro `addPass`. C'è un buffer per ogni frame in volo: `write` scrive quello letto dal frame di `rhi::kFramesInFlight` frame prima, che la GPU ha già finito, e per questo si chiama una volta per frame. Il `Renderer` ha il suo; un programma che costruisce il frame dai pass ne crea uno.

| Campo | Contenuto |
| --- | --- |
| `viewFromWorld`, `clipFromView`, `clipFromWorld` | La vista, la proiezione (Z invertita, piano lontano all'infinito) e il loro prodotto. Con il jitter la proiezione è spostata, e con lei `clipFromWorld` |
| `worldFromView`, `viewFromClip`, `worldFromClip` | Le tre inverse: servono, per esempio, a ricostruire la posizione di un pixel dalla sua profondità |
| `cameraPosition` | La posizione della camera nel mondo, in metri |
| `nearPlane` | Il piano vicino della proiezione, in metri: una profondità `d` è a `nearPlane / d` dalla camera |
| `sceneSize` | L'immagine 3D, in pixel |
| `textureSize` | Quanto sono grandi le texture che la contengono: di più, con la [risoluzione dinamica](#la-risoluzione-dinamica) |
| `mipBias` | Quanto si somma al livello di mipmap delle texture dei materiali: sotto 0 quando la TAA ingrandisce l'immagine |
| `frameNumber` | Il numero del frame: il `Renderer` lo conta da 0 |
| `unjitteredClipFromWorld` | `clipFromWorld` senza il jitter: dove un punto sta davvero sullo schermo. Lo usano la velocity e il disegno di debug |
| `previousClipFromWorld` | La vista e la proiezione del frame prima, senza jitter (`RenderCamera::previousClipFromWorld`); senza un frame prima, uguale a `unjitteredClipFromWorld` |
| `jitter` | Di quanti pixel il jitter sposta la proiezione, x a destra e y in basso; 0 senza |

Il nome di una matrice dice da quale spazio a quale porta un punto: `viewFromWorld` lo porta dal mondo allo spazio della camera. Negli shader si importa `common.frame`, si mette un campo `FrameConstants* frame` nelle push constant e si legge `pushConstants.frame->clipFromWorld` (scheda [shader](shader.md#costanti-del-frame)). La struttura ha il layout scalar e misura 560 byte; la sua copia in C++ è `FrameConstants` in `engine/render/src/GpuTypes.h`, con gli `static_assert` su dimensione e offset. L'esposizione non è qui, perché quella automatica la decide la GPU e resta in un suo buffer ([più sotto](#lesposizione-e-il-tonemapping)).

## Mesh e materiali sulla GPU

```cpp
#include "kay/render/GpuAssets.h"

kay::render::GpuAssets gpuAssets(*device); // dopo il device: va distrutto prima
const std::optional<kay::u32> firstMesh = gpuAssets.addAsset(*asset); // una SceneAsset di assets::loadGltf
if (!firstMesh)
{
    return false; // il motivo è già nel log
}
kay::scene::AssetPlacement placement;
placement.firstMesh = *firstMesh; // così le istanze della scena nominano le mesh caricate qui
scene.addAsset(*asset, placement);
```

`addAsset` porta sulla GPU tutto ciò che serve per disegnare una `SceneAsset`:

- `GpuAssets(device, desc)` prende anche un `GpuAssetsDesc`: con `rayGeometry` i vertici e gli indici servono pure alle [ray query](rhi.md#ray-query). È per gli strumenti, come il path tracer di [bake](bake.md#calcolare-la-luce); il gioco non lo chiede. `extraUsage` aggiunge un uso alle texture, per esempio `CopySource` per rileggerle in un test.
- **mesh:** per ognuna un buffer dei vertici (`assets::MeshVertex`, letti dagli shader tramite l'indirizzo) e uno degli indici a 32 bit, con le sue parti (`GpuMeshPart`: intervallo di indici, materiale e box). Le mesh si numerano da 0 nell'ordine in cui arrivano; `addAsset` restituisce il numero della prima, da dare alla scena come `firstMesh`. Una mesh senza triangoli non ha buffer. Quelle con il layout delle lightmap hanno un terzo buffer, con 4 byte per vertice (`GpuMesh::lightmapUvs`);
- **immagini:** texture campionate del set bindless, con tutte le mipmap, nel formato e nello spazio colore dell'immagine: BC7, BC5 e BC4 per quelle cotte, `Rgba8Srgb` o `Rgba8Unorm` per le altre;
- **materiali:** una tabella in un buffer della GPU (`Material` in `shaders/common/gbuffer.slang`), con i fattori e gli indici bindless delle texture. Il materiale 0 è quello di default del glTF, per le parti che non ne nominano uno. La tabella si riscrive intera a ogni `addAsset`, e la vecchia se ne va quando i frame in volo hanno finito di leggerla.

Le copie arrivano alla GPU al successivo `flushUploads`, `beginFrame` o `endFrame` del device. Se un buffer o una texture non si crea, `addAsset` scrive il motivo nel log, distrugge ciò che aveva creato per quell'asset e restituisce `nullopt`. Non si chiama dentro `Device::submitImmediate`. Il distruttore distrugge buffer e texture; il device li libera quando la GPU ha finito.

I materiali con `AlphaMode::Blend` li disegna il pass "Transparent" ([I trasparenti](#i-trasparenti)). Solo per la shadow map valgono come maschere: fanno ombra dove la loro alpha arriva a 0,5, così un vetro non oscura la stanza.

### Un pezzo alla volta

`addAsset` carica tutto insieme, e chi la chiama aspetta le copie: va bene per i test e per una scena piccola. Per una scena grande c'è un altro modo, che non ferma i frame:

```cpp
// `scena` ha i nodi, i materiali e i box delle mesh, non i vertici né i pixel (assets::openCookedScene).
const kay::render::LoadingAsset caricamento = gpuAssets.beginAsset(scena.asset);
placement.firstMesh = caricamento.firstMesh; // i numeri delle mesh ci sono da subito
scene.addAsset(scena.asset, placement);

// Quando una mesh o un'immagine è stata letta, in qualunque ordine:
gpuAssets.addMesh(caricamento.id, indice, mesh);         // std::shared_ptr; nullptr se non si legge
gpuAssets.addImage(caricamento.id, indice, immagine);

// A ogni frame, dopo beginFrame e prima di disegnare:
gpuAssets.update();
```

- **Una mesh compare quando è sulla GPU.** Fino ad allora non ha parti, quindi non si disegna.
- **Una texture che manca non ferma il suo materiale.** Il colore di base si scurisce a un quinto del suo fattore, l'emissivo si spegne, e per il resto valgono i fattori da soli. Quando la texture arriva, la tabella dei materiali la nomina, dal frame dopo.
- **`update`** dà al device ciò che si copia in un paio di frame e non di più, e crea buffer e texture per al massimo 1 ms a frame. Il resto aspetta in memoria. Quanto si copia a frame lo dice `r.uploadMiBPerFrame`, 8 MiB di default ([rhi](rhi.md#caricamenti-che-non-aspettano)).
- **`loadingProgress`** conta i pezzi: quanti in tutto, quanti in uso, quanti falliti, e quanti byte aspettano. Chi legge i file lo guarda per non leggerne troppi. `waitForUploads` aspetta tutto ciò che è stato dato.
- **Un'immagine si può dare un'altra volta**, anche quella di un asset di `addAsset`: la nuova prende il posto della vecchia, che si vede fino ad allora. È una texture nuova, con un altro indice bindless: la tabella dei materiali che la nomina arriva insieme a lei, e la vecchia se ne va quando nessun frame la legge più. La GPU non si ferma mai. Se arriva `nullptr`, resta la vecchia. Una mesh invece si dà una volta sola.
- **`streamImage(asset, indice, immagine)`** fa lo stesso per chi cambia di continuo i livelli di un'immagine: `loadingProgress` non la conta. Una alla volta per ogni immagine, e `isImageArriving` dice se è ancora in viaggio. `imageTexture` dà la texture in uso: se alla fine è quella di prima, la GPU non aveva posto.
- **`setMaterials(asset, materiali)`** cambia i valori dei materiali di un asset, che restano nello stesso ordine e nello stesso numero. `assetOf(mesh)` dice di quale asset è una mesh. Insieme servono a [ricaricare i contenuti](sandbox.md#la-ricarica-dei-contenuti) su cui qualcuno sta lavorando.
- La sandbox lo usa in `sandbox/src/SceneLoader.cpp`, che è anche l'esempio completo ([sandbox](sandbox.md#il-caricamento-della-scena)).

### I livelli che servono

Una texture di 2048 × 2048 pixel, su un oggetto che nell'immagine ne occupa 200, non si legge mai per intero: la GPU usa le mipmap più piccole. `TextureResidency` (`kay/render/TextureResidency.h`) decide quali livelli tenere. È logica pura: non conosce né la GPU né i file, e si prova senza di loro.

```cpp
#include "kay/render/TextureResidency.h"

kay::render::TextureResidency residenza;
const u32 legno = residenza.add({2048, 2048, 12, assets::PixelFormat::Bc7, 4}); // il livello 4 c'è sempre

// Più volte al secondo, per ogni oggetto che la usa: quanti pixel dell'immagine coprirebbe, intera.
residenza.want(legno, 310.0f, true); // true: l'oggetto è nell'inquadratura
kay::render::TextureLimits limiti;
limiti.budgetBytes = u64{256} * 1024 * 1024;
for (const kay::render::TextureChange& cambio : residenza.plan(limiti, secondi))
{
    // Leggere la texture `cambio.texture` dal livello `cambio.level` in poi, portarla sulla GPU, e:
    residenza.finished(cambio.texture, kay::render::TextureLoad::Done);
}
```

- **Il livello giusto** è il più piccolo che ha ancora un texel per ogni pixel dell'immagine.
- **I livelli fino a 128 × 128** ci sono sempre: un oggetto non resta mai senza le sue texture, e al massimo è sfocato per un attimo.
- **Chi non serve più resta**, finché c'è posto: voltarsi e tornare a guardare non rilegge niente. Quando il posto finisce, se ne va per primo ciò che non serve da più tempo.
- **Se il budget non basta** perdono un livello prima le texture degli oggetti fuori dall'inquadratura, poi quelle di tutti, nella stessa misura: l'immagine perde un po' di nitidezza ovunque, e non tutta in un punto.
- **Un livello di meno** si accetta solo dopo 2 secondi, così un oggetto sul confine tra due livelli non li fa cambiare di continuo.
- **Viaggiano insieme al massimo 32 MiB**, e prima ciò che libera posto, poi ciò che si vede, dal più sfocato. Se la GPU rifiuta una texture, nessun'altra cresce per 10 secondi.
- `stats` dice quante sono, quanto occupano, quanto servirebbe e quante sono sfocate. Le dimensioni sono quelle dei pixel: il driver ne aggiunge un po' di suo, circa un quinto nella stanza.

Le lightmap e le immagini delle sonde di riflessione restano intere.

## Cosa si disegna

Il [`Renderer`](#il-frame-standard) lo fa da solo: l'esempio serve a chi costruisce un frame suo, o scrive un pass che disegna mesh.

```cpp
#include "kay/render/FrameGeometry.h"

// Alla partenza, dopo il device: va distrutta prima.
kay::render::FrameGeometry geometry(*device);

// A ogni frame, una volta, dopo aver riempito la RenderView e prima dei pass che disegnano.
if (!geometry.update(renderView, gpuAssets))
{
    return false; // il buffer delle istanze non si è creato: il motivo è nel log
}

// In un pass: solo ciò che la sua camera può vedere.
const kay::math::Frustum frustum = kay::math::Frustum::fromViewProjection(
    renderView.camera.projection * renderView.camera.view);
const kay::render::DetailView detail = kay::render::DetailView::of(
    renderView.camera.position, renderView.camera.projection, altezzaImmagine, 1.0f); // errore massimo in pixel
kay::render::VisibleParts visible; // tenuto tra un frame e l'altro: conserva la memoria
geometry.partsInside(gpuAssets, frustum, detail, visible);
for (const kay::render::VisiblePart& drawn : visible.parts)
{
    const kay::render::FramePart& part = geometry.parts()[drawn.part];
    // part.variant dice la pipeline; part.mesh quali buffer; part.instance quale istanza;
    // drawn.firstIndex e drawn.indexCount quali indici, del livello di dettaglio scelto
}
```

`FrameGeometry` prepara una volta per frame ciò che serve a tutti i pass che disegnano la scena: "GBuffer", "Transparent" e "Shadow", che al posto del frustum della camera usa quello della luce.

- `update` scrive i dati delle istanze (matrice nel mondo e matrice delle normali) in un buffer del frame, di cui `instanceData()` dà l'indirizzo, ed elenca le loro parti (`FramePart`), ognuna con il suo box nel mondo. Si chiama una volta per frame: i buffer ruotano sui `rhi::kFramesInFlight` frame e crescono quando servono. Un'istanza la cui mesh non è in `GpuAssets` si salta, e `skippedInstances()` le conta.
- `parts()` mette vicine le parti che usano la stessa pipeline (`PartVariant`: quali facce scartare, e se c'è l'alpha mask), così un pass cambia pipeline al massimo sei volte; dentro ogni gruppo resta l'ordine della `RenderView`. Le parti trasparenti (`FramePart::transparent`) stanno in fondo, con la distanza dalla camera del centro della loro mesh.
- `partsInside(assets, frustum, detail, visible)` è il **frustum culling**: dà le parti il cui box sta, almeno in parte, dentro il [frustum](math.md#volumi-e-frustum). Si lavora per parte e non per mesh, perché una mesh può essere grande quanto la stanza. Una parte senza box (nessuno lo ha calcolato) c'è sempre. Senza frustum ci sono tutte. L'ultimo argomento dice quali parti si vogliono (`PartGroup`): `Opaque`, il default, `Transparent`, o `Shadow`, cioè tutte, comprese quelle delle istanze `shadowOnly` e senza quelle che non fanno ombra (`castsShadow`).
- L'immagine con il culling è identica a quella senza: il test può tenere una parte che non si vede, mai scartarne una che si vede. Non scarta ciò che è nascosto dietro un muro o un mobile: le stanze che non si vedono le toglie prima chi riempie la `RenderView`, con le [celle visibili](scene.md#cosa-si-vede-da-qui) di `scene`; per il resto servirà il culling sulla GPU (M24).
- **Guardarlo da fuori:** con `RenderSettings::freezeCulling` ("Freeze its view" nel pannello) l'inquadratura del culling resta dov'è mentre la camera si sposta, e si vede la scena ritagliata. Dopo aver riacceso il culling o tolto il fermo, l'inquadratura torna quella della camera.

### Livelli di dettaglio

Le mesh preparate da [kay-cook](cook.md) hanno per ogni parte fino a 4 versioni più semplici, ognuna con il suo errore in metri. A ogni frame `partsInside` sceglie, per ogni parte, la più semplice il cui errore, visto dalla distanza del punto più vicino del suo box, resta sotto `RenderSettings::maxDetailError` pixel dell'immagine 3D (1 di default). La shadow map fa lo stesso con i suoi texel, dalla posizione della luce.

- La distanza non dipende da dove guarda la camera: girandola nessun livello cambia.
- Un'istanza ingrandita ha un errore ingrandito altrettanto.
- `r.levelsOfDetail off` nella [console](#la-console), o la casella "Levels of detail" del pannello, li spegne: ogni parte torna intera. `r.maxDetailError 20` li rende evidenti, per controllarli.
- Una mesh letta dal sorgente non ha livelli, e si disegna sempre intera.

**I solidi chiusi.** Di una parte che il cooker ha riconosciuto come solido chiuso, con un materiale opaco, la GPU scarta le facce interne anche se il materiale è a doppia faccia: da fuori non si vedono mai. Con una maschera restano, perché dai buchi l'interno si vede. Se la camera entra in un solido del genere, non ne vede l'interno: per quei modelli si mette `"closedParts": false` nel [`.meta`](cook.md#il-file-meta).

**Quanto si guadagna.** Stanza di prova, Radeon integrata "Lucienne", `release`, 1280×720, TAA, 31 dicembre 2026; mediana di tre prove alternate di 150 frame, ognuna con la sua mediana. Le viste sono la spot (`--camera 1.5,1.6,2.0,41,-12`) e il centro (`--camera 0,1.6,0,0,-10`).

| | "GBuffer", spot | "Shadow", spot | Tutta la GPU, spot | "GBuffer", centro | "Shadow", centro | Tutta la GPU, centro |
| --- | --- | --- | --- | --- | --- | --- |
| Dal sorgente | 2,56 ms | 2,20 ms | 8,54 ms | 2,86 ms | 2,30 ms | 9,06 ms |
| Cotta, senza livelli né solidi chiusi | 2,51 ms | 2,26 ms | 8,64 ms | 2,70 ms | 2,09 ms | 8,75 ms |
| Con i solidi chiusi | 2,42 ms | 1,83 ms | 8,29 ms | 2,47 ms | 1,91 ms | 8,39 ms |
| Con i solidi chiusi e i livelli | 1,98 ms | 1,71 ms | 7,70 ms | 2,21 ms | 1,80 ms | 7,96 ms |

Dalla spot i triangoli del G-buffer passano da 640.000 a 144.000, e quelli della shadow map da 277.000 a 179.000. L'immagine cambia di più di 8 livelli su 255 in meno dello 0,07% dei pixel, quasi tutti sui bordi (senza antialiasing). Scegliere i livelli costa alla CPU 2–4 µs.

### Costo del culling

Misurato il 15 dicembre 2026 sulla RTX 4060, con la sandbox `release` e la stanza di prova (1,16 milioni di triangoli in 140 parti), senza vsync e senza pannello, mediana su 1200 frame. Le viste sono quelle di [ottimizzazioni](../ottimizzazioni.md#come-si-misura): "divano" è quella iniziale, dall'"angolo" si vede quasi tutta la stanza.

| Vista | Parti disegnate | "GBuffer" a 1280×720, senza e con il culling | a 2560×1440 |
| --- | --- | --- | --- |
| divano | 56 di 140 | 0,336 → 0,179 ms | 0,636 → 0,497 ms |
| parete | 22 di 140 | 0,322 → 0,117 ms | 0,582 → 0,426 ms |
| angolo | 115 di 140 | 0,403 → 0,387 ms | 0,870 → 0,853 ms |

- A 1280×720 la GPU passa, per l'intero frame, da 0,69 a 0,53 ms dal divano. A risoluzioni alte si risparmia la stessa geometria, ma i pixel pesano di più.
- La CPU elenca le parti e sceglie quelle visibili in 0,01 ms, di cui circa 0,003 per i test del frustum. Quasi li recupera da sola, perché registra meno disegni.
- In media, su 300 camere a caso nella stanza, restano 42 parti su 140 e il 29% dei triangoli (calcolato).
- Sulla Radeon 610M (16 dicembre 2026, 1280×720, tre prove alternate): 6,05–6,38 → 3,25–3,49 ms dal divano (−46%), 5,75–5,99 → 2,23–2,31 dalla parete (−61%), 8,01–8,05 → 7,59–7,66 dall'angolo (−5%). Il frame della GPU scende da 14,3–14,9 a 11,2–11,7 ms dal divano. Lì il culling costa 0,035–0,044 ms di CPU.

## Il G-buffer

Il [`Renderer`](#il-frame-standard) crea e usa questo pass da solo: l'esempio serve a chi costruisce un frame suo, come i test.

```cpp
#include "kay/render/GBufferPass.h"

// Alla partenza, dopo il device.
kay::render::GBufferPassDesc desc;
desc.shader = *gbufferSpirv;             // bin/shaders/gbuffer.spv
desc.shaderPath = shaderFolder / "gbuffer.spv"; // per F5
std::optional<kay::render::GBufferPass> gbufferPass = kay::render::GBufferPass::create(*device, desc);

// A ogni frame, dopo aver aggiornato la FrameGeometry.
const kay::render::GBufferTargets gbuffer = kay::render::createGBufferTargets(graph, sceneSize);
const kay::u64 constants = frameConstants->write(renderView.camera, gbuffer.size, frameNumber);
kay::render::GBufferPassParams params;
params.background = sfondo; // colore lineare di hdr dove non si disegna nulla, in cd/m²
params.emissiveScale = settings.emissiveScale;
params.drawInstances = settings.isPassEnabled(kay::render::GBufferPass::kName);
params.frustum = frustum; // solo ciò che la camera può vedere; senza, tutto
gbufferPass->addPass(graph, gbuffer, constants, geometry, gpuAssets, params);
// poi i pass che leggono il G-buffer, per esempio gbuffer.hdr
```

`createGBufferTargets` dichiara i cinque target come texture temporanee del grafo (ARCHITECTURE.md §5), più la velocity se il quarto argomento è `true`, e `indirect` se l'ultimo ne dà il formato; `GBufferTargets::size` ne ricorda la dimensione. Con il quinto argomento, i campioni, maggiore di 1 albedo, normale, materiale, velocity e `indirect` hanno più campioni, e due target in più, `multisampledHdr` e `multisampledDepth`, prendono il posto di `hdr` e `depth` nel pass, che li risolve ([L'antialiasing a campioni multipli](#lantialiasing-a-campioni-multipli)); `GBufferTargets::samples` li ricorda:

| Target | Formato | Contenuto |
| --- | --- | --- |
| `albedo` | `Rgba8Srgb` | Colore di base; occlusione della mappa del materiale (glTF `occlusionTexture`) nell'alpha |
| `normal` | `Rg16Snorm` | Normale nel mondo, in codifica ottaedrica (`octahedralEncode` in `shaders/common/gbuffer.slang`) |
| `material` | `Rgba8Unorm` | Rugosità, metallo, modello di shading (0: quello standard), libero |
| `hdr` | `Rgba16Float` | La luminanza, in cd/m²: quella che la superficie emette, a cui il pass "Lighting" somma quella che riflette ([L'illuminazione](#lilluminazione)) |
| `depth` | `D32Float` | Profondità, con la Z invertita |
| `indirect` | `Rg11b10Float` | Solo nei frame che mostrano le [lightmap](#le-lightmap): la luce della lightmap di ogni pixel, come luminanza in cd/m². 0 dove non c'è. `Rgba16Float` sulle GPU che non sanno disegnare nell'altro formato (`gbufferIndirectFormat`) |
| `velocity` | `Rg16Float` | Solo se chiesta: di quanto si è mosso il punto di superficie di ogni pixel dal frame prima, in unità di uv (x a destra, y in basso). 0 dove non si disegna nulla; con `velocityOfMovingPartsOnly`, `kVelocityFromDepth` (-4) dove non si disegna nulla e sulle parti ferme ([Il jitter e la velocity](#il-jitter-e-la-velocity)) |

`addPass` aggiunge il pass "GBuffer": pulisce i target (`hdr` al colore di sfondo, la profondità al piano lontano) e disegna le parti della [`FrameGeometry`](#cosa-si-disegna) che `params.frustum` può vedere, con una chiamata di disegno e il materiale di ciascuna, dalla camera delle [costanti del frame](#le-costanti-del-frame). La `FrameGeometry` e le `GpuAssets` devono restare com'erano finché il grafo non è eseguito.

- Le pipeline sono diciotto, e altre diciotto con il target `indirect`, che nascono al primo frame con le lightmap (`preparePipelines`): sei, una per ogni `PartVariant` di `shaders/gbuffer.slang`, le stesse sei che scrivono la velocity e le stesse sei con il target della velocity che lo lasciano com'è (`rhi::GraphicsPipelineDesc::keptColorTargets`). Le varianti: facce dietro scartate; facce davanti scartate, per le istanze la cui matrice specchia la mesh (determinante negativo), che rende orarie le facce visibili; nessuna faccia scartata, per i materiali a doppia faccia. Ognuna esiste opaca e con l'alpha mask, perché `discard` toglierebbe il test di profondità anticipato anche ai materiali opachi. Quando `GBufferTargets::velocity` è valido il pass usa quelle che la scrivono, e con `velocityOfMovingPartsOnly` solo per le parti che si muovono ([Il jitter e la velocity](#il-jitter-e-la-velocity)).
- **L'ordine dei disegni.** Le parti si disegnano nell'ordine di `FrameGeometry::parts`, raggruppate per pipeline; con `velocityOfMovingPartsOnly`, dentro ogni variante, quelle che si muovono dopo quelle ferme, così ogni pipeline si lega una volta sola. Ordinarle per distanza dalla camera è stato provato in M7.0 e scartato: sulla Radeon 610M la camera che gira costava 1,4–1,8 ms in più in "GBuffer" ([ottimizzazioni](../ottimizzazioni.md#ordine-dei-disegni)).
- Le normal map si usano solo se la mesh ha le tangenti (`tangent.w` diverso da 0). Della texture contano x e y: z è `sqrt(1 - x² - y²)`, e `normalScale` moltiplica x e y dopo, come chiede glTF. In un'istanza specchiata si inverte anche l'orientamento dello spazio tangente.
- `drawCount()` conta le chiamate di disegno dell'ultimo `addPass`, `culledCount()` le parti lasciate fuori.
- Fino a M5.1 il pass scriveva in `hdr` anche una luce ambiente costante (`GBufferPassParams::ambient` × albedo × occlusione). Da M5.2 la luce ambiente la aggiunge il pass "Lighting", con la BRDF, e il parametro non c'è più (ARCHITECTURE.md §8).
- Con `drawInstances` a `false` il pass pulisce soltanto: è l'interruttore del pannello di debug.
- Un pass non scrive in `hdr` più di 32752 (`kMaxHdr` in `shaders/common/gbuffer.slang`), metà del massimo di un float a 16 bit: così la luce emessa più quella riflessa resta un numero finito. Il riflesso di una lampada su un metallo lucido andrebbe oltre, e un pixel infinito sporcherebbe i vicini quando l'immagine si stira.
- Il costo del pass è in [Costo del culling](#costo-del-culling): la geometria pesa più dei pixel, e conta quanta ne resta nell'inquadratura. Con l'MSAA il costo cresce con i campioni: [Costo dell'MSAA](#costo-dellmsaa).

## Il jitter e la velocity

La TAA (M6.5) costruisce ogni pixel da più frame: per farlo le servono campioni in punti diversi del pixel e il punto in cui ogni superficie stava nel frame prima. Le due cose sono arrivate in M6.4; la [TAA](#lantialiasing-temporale) le accende da sé.

```cpp
#include "kay/render/FrameConstantsBuffer.h"

// Il Renderer lo fa da solo con la TAA o con RenderSettings::jitter; un frame costruito a mano così:
const kay::math::Vec2 jitter = kay::render::jitterOffset(frameNumber); // in pixel
const kay::u64 constants = frameConstants->write(renderView.camera, sceneSize, frameNumber, jitter);
const kay::render::GBufferTargets gbuffer =
    kay::render::createGBufferTargets(graph, sceneSize, kay::rhi::TextureUsage::None, true); // con la velocity

// Il programma ricorda la camera del frame prima, e la scena le trasformazioni delle istanze:
renderView.camera.previousClipFromWorld = previousClipFromWorld; // nullopt al primo frame o dopo un taglio
previousClipFromWorld = renderView.camera.projection * renderView.camera.view;
renderView.instances.push_back(kay::render::RenderInstance{mesh, world, previousWorld});
```

- **Il jitter.** `jitterOffset(frameNumber)` dà lo spostamento del frame: il punto `frameNumber % kJitterSampleCount + 1` delle sequenze di Halton in base 2 e 3 (`math::halton`), centrato sul pixel, in pixel, da -0,5 a 0,5. Gli 8 punti (`kJitterSampleCount`) coprono il pixel in modo uniforme e poi si ripetono; il primo è (0, -1/6). `jitterProjection(proiezione, spostamento, dimensione)` sposta la proiezione di tanto in un'immagine di quella dimensione: ogni punto, a qualunque profondità, cade quei pixel più a destra e più in basso. `FrameConstantsBuffer::write` usa la proiezione spostata per `clipFromView`, `clipFromWorld` e le loro inverse, e tiene quella vera in `unjitteredClipFromWorld`.
- **Quando c'è.** Il `Renderer` sposta la proiezione con la TAA o con `RenderSettings::jitter`, e solo se nessuna vista del G-buffer è mostrata: una vista deve restare ferma, per guardarla. `FrameResult::jitter` dice di quanto l'ha spostata.
- **La velocity.** Con la velocity il pass "GBuffer" calcola per ogni vertice due posizioni, entrambe senza jitter: quella di adesso (`unjitteredClipFromWorld` × `world`) e quella del frame prima (`previousClipFromWorld` × `previousWorld`). Nel pixel le due posizioni interpolate diventano uv, e la differenza, adesso meno prima, va nel target `velocity`: il punto che il pixel mostra stava, nel frame prima, a uv meno velocity. Così la velocity contiene sia il movimento della camera sia quello degli oggetti, e non il jitter.
- **Senza storia.** Un vertice che nel frame prima stava dietro la camera (w ≤ 0) non ha una posizione sullo schermo: la sua velocity vale 2 in x e y, fuori da ogni immagine, e la TAA scarta la storia di quel pixel.
- **Da dove viene il frame prima.** `RenderCamera::previousClipFromWorld` è la proiezione per la vista del frame prima, senza jitter: `nullopt` vuol dire come questo frame, cioè camera ferma. `RenderInstance::previousWorld` è la trasformazione dell'istanza nel frame prima, `nullopt` per un'istanza che allora non c'era. La sandbox li riempie da `scene::WorldTransform::previous` e dalla camera dell'ultimo frame ([sandbox](sandbox.md)).
- **Quando si calcola.** Con la TAA, con `RenderSettings::jitter` o per la vista `Velocity`; altrimenti il target non esiste e il pass usa le pipeline senza velocity: con `AntiAliasing::None` non si paga nulla.
- **Ciò che sta fermo** (M7.0). Con la TAA il pass scrive la velocity solo per le parti che si muovono (`FramePart::moving`: `previousWorld` diverso da `world`), con `GBufferPassParams::velocityOfMovingPartsOnly`. Le altre usano le pipeline che lasciano il target com'è, pulito a `kVelocityFromDepth`, e i loro vertici non calcolano la posizione del frame prima. Dove la trova, la TAA ricava la velocity dalla profondità: per un punto fermo basta la camera. Il `Renderer` dà al pass "TAA" una matrice, calcolata dalla CPU, che porta un punto dello spazio di clip di questo frame, con il jitter, a quello del frame prima (`TaaParams::previousClipFromClip`); con la camera ferma non la dà, e la velocity di ciò che sta fermo è 0, come la scriverebbe il G-buffer. Il risultato è lo stesso: un cubo fermo visto da una camera che si sposta a destra dà la stessa immagine di un cubo che si sposta a sinistra davanti a una camera ferma, che scrive la sua velocity (`tests/render/TaaTests.cpp`). La vista `Velocity` mostra sempre la velocity scritta da tutte le parti, e `FrameResult::velocity` la contiene così come il pass l'ha lasciata.
- **La prova:** `tests/render/VelocityTests.cpp`. Il jitter: gli 8 punti diversi, dentro il pixel, che si ripetono; la proiezione spostata muove i punti a ogni profondità del numero di pixel chiesto. Sulla GPU, con il `Renderer`: con la camera e la scena ferme e il jitter acceso la velocity è 0 in ogni pixel, frame dopo frame, mentre il jitter cambia; con la camera spostata di 0,1 m la velocity di oltre 1000 pixel del pavimento è quella calcolata sulla CPU per il centro del pixel, entro il 2%; un cubo spostato di 0,2 m ha la velocity del suo movimento e il pavimento 0; la vista `Velocity` mostra grigio medio, rosso dove il cubo si muove a destra, nero lo sfondo, senza jitter.

### Costo della velocity

Misurato sulla RTX 4060 (build release, la stanza dalla camera `1.5,1.6,2.0,41,-12`, 1200 frame, mediana di due prove): il pass "GBuffer" con la velocity (`--view velocity`) contro lo stesso pass senza (`--view depth`).

| Risoluzione | "GBuffer" senza | "GBuffer" con la velocity | In più | Memoria video in più |
| --- | --- | --- | --- | --- |
| 1280×720 | 0,228–0,230 ms | 0,268–0,269 ms | +0,04 ms (+17%) | 3,7 MiB |
| 2560×1440 | 0,515–0,517 ms | 0,620 ms | +0,10 ms (+20%) | 15 MiB |

- Il tempo della CPU del pass non cambia (0,025 ms).
- Il costo viene dal quinto target da scrivere, 4 byte per pixel, e dalle due moltiplicazioni per matrice in più per vertice, su 1,15 milioni di triangoli.
- Sulla Radeon 610M (16 dicembre 2026, 1280×720, tre prove alternate): "GBuffer" 3,69–3,80 ms senza velocity e 4,27–4,36 con, cioè +0,57 ms (+15%), con 3,8 MiB in più.
- Come ridurlo, se servirà, è in [ottimizzazioni](../ottimizzazioni.md#la-velocity-di-ciò-che-sta-fermo).

## L'antialiasing temporale

Un pixel mostra il colore di un solo punto, il suo centro: dove passa un bordo il pixel è tutto oggetto o tutto sfondo, e il bordo diventa una scala. La TAA (*temporal antialiasing*) guarda un punto diverso del pixel a ogni frame, con il [jitter](#il-jitter-e-la-velocity), e fonde i frame: il pixel mostra la media del suo quadrato, come se avesse molti campioni, al costo di un pass a schermo intero. È l'antialiasing di default; il [`Renderer`](#il-frame-standard) la usa da solo con `AntiAliasing::Taa`.

```cpp
#include "kay/render/TaaPass.h"

// Alla partenza, dopo il device.
kay::render::TaaPassDesc taaDesc;
taaDesc.shader = *taaSpirv;                    // bin/shaders/taa.spv
taaDesc.shaderPath = shaderFolder / "taa.spv"; // per F5
std::optional<kay::render::TaaPass> taaPass = kay::render::TaaPass::create(*device, taaDesc);

// A ogni frame, dopo "Lighting", con il frame disegnato con il jitter e la velocity.
kay::render::TaaParams params;
params.current = gbuffer.hdr;
params.velocity = gbuffer.velocity;
params.depth = gbuffer.depth;
params.size = gbuffer.size;
params.frameConstants = constants;  // FrameConstantsBuffer::write di questo frame
params.exposure = esposizione;      // quella con cui "Tonemap" ha portato a schermo il frame prima
params.resetHistory = camera.cut;   // la camera è saltata altrove
const kay::render::GraphTexture image = taaPass->addPass(graph, params); // al posto di hdr
```

- **Il pass "TAA"** (`shaders/taa.slang`) è un compute shader, a gruppi di 8×8 pixel (`kGroupSize`). Ogni gruppo legge una volta sola, nella memoria condivisa, i colori di `hdr` e la profondità del suo riquadro, con un pixel di bordo. Per ogni pixel guarda i 3×3 pixel attorno e ne ricava la media e la deviazione dei colori; prende la velocity del pixel più vicino alla camera tra i nove, così il bordo di un oggetto davanti si muove con l'oggetto; legge la storia nel punto in cui la superficie stava nel frame prima, con un filtro Catmull-Rom a 5 letture, che non la sfoca, o con una lettura sola dove la velocity è 0, dove il filtro darebbe lo stesso texel; la riporta dentro il box media ± 1,5 deviazioni, verso il centro del box; infine la fonde con il frame nuovo, ricostruito al centro del pixel dai nove vicini.
- **Il frame nuovo al centro del pixel.** Il jitter sposta l'immagine: il campione di ogni pixel cade in un punto diverso a ogni frame. I nove vicini pesano exp(−8 d²), con d la distanza in pixel tra dove il vicino è stato disegnato e il centro del pixel (`taaFilterWeights`, calcolati una volta per frame dalla CPU, `kFilterSharpness`). Con il solo campione del pixel l'immagine di una scena ferma tremava al ritmo degli 8 punti del jitter; un filtro più largo trema meno ma sfoca.
- **I pesi.** Il frame nuovo conta `kCurrentWeight` (0,05): l'immagine è fatta più o meno degli ultimi venti frame. Con 0,1 la media degli 8 punti del jitter lasciava un'increspatura che faceva tremare i bordi. Dopo una ripartenza i primi frame si mediano alla pari (1/1, 1/2, 1/3...), così l'immagine si pulisce in pochi frame. Media, deviazione e fusione si fanno in YCoCg, dove il box segue meglio i colori, su colori compressi con 1/(1 + luminanza × esposizione): un pixel molto più luminoso degli altri, per esempio il riflesso di una lampada, non pesa più del suo posto. Per questo il pass chiede l'esposizione: il `Renderer` gli passa quella del frame prima, o quella della camera al primo frame.
- **Le scie.** Dove un oggetto se ne va, la storia ha ancora il suo colore, ma i 3×3 pixel attorno mostrano solo lo sfondo: il box si stringe sullo sfondo e la storia vi viene riportata. Dove la storia cade fuori dall'immagine, o la velocity dice che il punto non era sullo schermo, il pixel mostra il frame nuovo così com'è.
- **I dettagli più sottili di un pixel.** Il jitter vede un filo, una gamba di una sedia lontana o il bordo di una cornice solo in alcuni degli 8 punti. Negli altri frame nessuno dei nove vicini lo ha, il box non lo comprende e la storia lo perdeva, per ritrovarlo qualche frame dopo: tremava. Un pixel fermo (velocity 0) in cui il frame nuovo ha un dettaglio sottile, più chiaro o più scuro di entrambi i vicini in una delle quattro direzioni, blocca la sua storia: nei frame in cui il dettaglio manca la storia resta com'è, in quelli in cui c'è viene riportata nel box come sempre, così un cambio della luce la raggiunge. Il blocco dura 15 frame dall'ultima volta che il dettaglio si è visto, sparisce dove qualcosa si muove e sta nell'alfa della storia, che nessun altro legge. Porta con sé la luminosità del dettaglio, e vale solo se la storia è a metà strada tra il dettaglio e ciò che il pixel mostra ora: anche il bordo di un'ombra che scorre su un pavimento fermo sembra per un frame un dettaglio sottile, e fino a M16.3 lasciava dietro di sé dei puntini per 16 frame. L'idea viene dai *lock* di AMD FidelityFX Super Resolution 2.
- **Da un'immagine più piccola.** Con `TaaParams::outputSize` più grande di `size` il pass usa un altro entry point, `csUpscale`, e scrive un'immagine grande come lo schermo ([La risoluzione dinamica](#la-risoluzione-dinamica)).
- **La storia** sono due immagini `Rgba16Float` grandi come lo schermo, create al primo frame e tenute tra un frame e l'altro: una si legge e l'altra si scrive, e si scambiano a ogni frame. Quella scritta è l'immagine che il frame mostra (`FrameResult::image`), e il pass la scrive come storage texture. Nel grafo entrano con `importTexture`, in `ShaderRead`. L'alfa porta il blocco dei dettagli sottili.
- **I trasparenti** non hanno velocity: dove `TaaParams::reactive` dice che coprono il pixel, il frame nuovo pesa di più e la storia non si blocca ([I trasparenti](#i-trasparenti)).
- **Quando riparte.** Con una dimensione nuova dello schermo (o dell'immagine 3D, sopra il 100%), con `resetHistory`, dopo `reset()` e dopo i frame senza il pass: senza TAA, con una vista del G-buffer. Il `Renderer` passa come `resetHistory` il campo `RenderView::cameraCut`, che il programma accende quando la camera salta altrove o cambia scena; quel frame deve lasciare vuoto `previousClipFromWorld`.
- **Lo sharpening.** La storia, ricampionata a ogni frame, ammorbidisce un po' le texture fini. Il pass "Tonemap" le rende nitide con `TaaSettings::sharpness` ([Lo sharpening](#lo-sharpening)), solo nei frame in cui la TAA ha girato.
- **Si spegne** con `AntiAliasing::None`, dal pannello ("Antialiasing") o con `--aa none` nella sandbox: il frame torna identico, byte per byte, a quello senza TAA, senza jitter e senza velocity. Non ha una casella nella tabella dei pass, perché il selettore fa lo stesso.
- **Limiti.** Le texture molto fini restano un po' più morbide che senza TAA anche con lo sharpening; un oggetto più sottile di un pixel, come i fili del lampadario, diventa continuo ma più chiaro; ciò che non scrive la velocity giusta (oggi tutto la scrive: mesh ferme, mosse e camera) lascerebbe scie. Pochi pixel di bordi molto luminosi e sottili, come l'orlo illuminato del paralume, cambiano ancora un po' tra un frame e l'altro; un dettaglio sottile che si muove trema come prima, perché il blocco vale solo dove tutto è fermo; dove un dettaglio sottile sparisce del tutto, per esempio una luce spenta che lo rende uguale allo sfondo, la storia lo tiene ancora per 16 frame. Le tecniche per ridurre il costo sono in [ottimizzazioni](../ottimizzazioni.md#taa).
- **La prova:** `tests/render/TaaTests.cpp`, con un cubo bianco su sfondo nero o grigio. Dopo 32 frame con la camera ferma l'immagine della TAA differisce dalla media degli 8 frame con il jitter per meno del 30% di quanto ne differisce l'immagine senza antialiasing (sulla RTX 4060 e su llvmpipe l'8%), e il centro del cubo e lo sfondo non cambiano. Un cubo che si muove di 1,5 pixel a frame non lascia scie: i pixel che ha lasciato, oltre 3 pixel dietro il suo bordo, differiscono dallo sfondo per meno del 5% del contrasto (misurato: 0,03%). Una barra spessa 8 mm a 3 m dalla camera, cioè un terzo di pixel, ferma: dopo 64 frame, negli 8 successivi nessun pixel cambia più del 15% del più chiaro della barra (misurato il 10%; prima il 100%, perché la barra spariva e ricompariva). I pesi del filtro sommano a 1 e favoriscono il vicino disegnato più vicino al centro. Spenta, il frame è identico a quello di prima di accenderla. `historyFrames()` conta 1, 2, 3 e torna a 1 dopo una dimensione nuova, un taglio della camera, una vista del G-buffer (0 mentre è mostrata) e la TAA spenta e riaccesa.

### Costo della TAA

Misurato sulla RTX 4060 (build release, la stanza dalla camera `1.5,1.6,2.0,41,-12` con `--exposure 4.3`, 1200 frame, mediana di due prove concordi): `--aa taa` contro `--aa none`.

| Risoluzione | "TAA" | "Tonemap", in più per lo sharpening | "GBuffer", in più per la velocity | Frame della GPU, senza e con | Memoria video in più |
| --- | --- | --- | --- | --- | --- |
| 1280×720 | 0,067 ms | +0,013 ms | +0,05 ms | 0,556 → 0,688 ms (+0,13) | 18,8 MiB |
| 2560×1440 | 0,308 ms | +0,042 ms | +0,13 ms | 2,05 → 2,55 ms (+0,50) | 75 MiB |

- La CPU registra il pass in 0,003–0,004 ms.
- La memoria sono le due immagini della storia, 8 byte per pixel ciascuna, e la velocity, 4.
- Il pass legge per ogni pixel 9 colori, 9 profondità, una velocity e 5 volte la storia: a 1440p, con 4 volte i pixel, costa 4,6 volte quanto a 720p.
- Sulla Radeon 610M (16 dicembre 2026, 1280×720, tre prove alternate): "TAA" 3,27–3,42 ms, "Tonemap" +0,27 ms per lo sharpening, "GBuffer" +0,8 ms per la velocity e il jitter; il frame della GPU passa da 11,5–11,9 a 16,2–16,3 ms (+4,5), con 18,8 MiB in più. Il pass costava lì 50 volte quanto sulla RTX 4060, mentre gli altri pass da 15 a 23 volte tanto. Lo stesso giorno è diventato un compute shader, con la correzione del tremolio: 2,26–2,28 ms a camera ferma e 2,59–2,60 con la camera che gira, contro 3,30–3,38 e 3,44–3,48 di prima (senza display, 600 frame); dettagli in [ottimizzazioni](../ottimizzazioni.md#il-pass-della-taa). Sulla RTX 4060 il pass nuovo è da misurare.
- Come ridurlo è in [ottimizzazioni](../ottimizzazioni.md#taa).

## La risoluzione dinamica

Una scena pesante può chiedere alla GPU più di 16,7 ms, e il gioco scende sotto i 60 fps. La risoluzione dinamica disegna allora meno pixel: il movimento resta fluido, e l'immagine perde un po' di dettaglio. Il [`Renderer`](#il-frame-standard) fa tutto da solo.

```cpp
settings.dynamicResolution.enabled = true;         // il default
settings.dynamicResolution.minScale = 0.5f;        // fin dove scende, in frazione di ogni lato
settings.dynamicResolution.targetFrameRate = 60.0f; // da 20 a 360
```

- **Come decide** (`DynamicResolution`). Guarda la mediana dei tempi della GPU di 8 frame, così un frame lento da solo non conta.
  - Sopra l'obiettivo scende subito, di quanto basta se il tempo segue il numero dei pixel, a passi del 5%.
  - Sotto l'obiettivo risale di un passo per volta, e solo dopo tre finestre di fila in cui il frame più grande starebbe nel 90% dell'obiettivo. Per questo non oscilla.
- **Nessuna immagine nuova.** Le texture del frame sono grandi quanto il massimo, e il frame ne usa l'angolo in alto a sinistra: cambiare scala non crea niente e non fa scatti. La memoria quindi non scende.
- **Chi ingrandisce.** Con la TAA l'immagine torna grande come lo schermo dentro il pass "TAA": ogni frame vede punti diversi, e in qualche frame ogni pixel dello schermo ha avuto il suo campione. Le texture si leggono a un livello di mipmap più fine, per lo stesso motivo. Con gli altri antialiasing la stira "Tonemap", con un filtro bilineare.
- **In movimento** il frame nuovo pesa 8 volte di più che da fermo: la storia si rifiltra a ogni frame, e con il peso di un pixel fermo si sfocava prima che i campioni nuovi la sostituissero.
- **Quando non c'è.** Sopra il 100% ([SSAA](#ssaa)) e mentre una vista del G-buffer è mostrata. La spengono l'[editor](editor.md), dove si guardano i dettagli, le sonde di riflessione di `kay-bake`, e la sandbox con `--frames` o `--resolution`.
- **`forcedScale`** mostra una scala fissa, per guardarla e per i test.
- **La prova.** `tests/render/DynamicResolutionTests.cpp` simula GPU diverse e controlla che la scala si fermi senza oscillare; `RendererTests.cpp` che cambiare scala non crei texture; `TaaTests.cpp` che dal 50%, dal 67% e dal 90% l'immagine si avvicini a quella piena, e che la luce in movimento non lasci puntini.

Quanto si allontana l'immagine dal riferimento, l'[SSAA](#ssaa) al 200%: la stanza a 1280×720, radice dell'errore quadratico medio su 255 gradini.

| | 50% | 67% | 75% | TAA al 100% |
| --- | --- | --- | --- | --- |
| Camera ferma, stirata | 5,7 | 4,4 | 4,2 | |
| Camera ferma, con la TAA | 2,5 | 1,9 | 1,9 | 1,6 |
| Camera in movimento, stirata | 5,6 | 4,4 | 4,1 | |
| Camera in movimento, con la TAA | 3,8 | 3,2 | 3,0 | 3,6 |

### Costo della risoluzione dinamica

Misurato sulla Radeon di workstation1 il 2 gennaio 2027, come [quello di FXAA](#costo-di-fxaa). Scale fisse, in ms:

| | 100% | 75% | 67% | 50% |
| --- | --- | --- | --- | --- |
| Frame della GPU a 1280×720 | 8,5 | 7,2 | 6,5 | 5,5 |
| Frame della GPU a 1920×1080 | 15,8 | 13,1 | 11,9 | 9,4 |
| "TAA" a 1920×1080 | 2,9 | 2,8 | 2,8 | 2,8 |

"TAA" e "Tonemap" lavorano sui pixel dello schermo, e non scendono. Scelta automatica, con N luci in più attorno alla camera:

| | Spenta | Accesa | Immagine 3D |
| --- | --- | --- | --- |
| 1280×720, 64 luci | 20,8 | 15,0 | 1024×576 |
| 1920×1080, senza luci in più | 16,0 | 15,7 | 1920×1080 |
| 1920×1080, 32 luci | 28,2 | 14,2 | 1152×648 |
| 1920×1080, 64 luci | 45,1 | 15,8 | 960×540 |

- Accesa e al 100% non costa niente di misurabile, né alla GPU né alla CPU.
- Una GPU che riposa abbassa la sua frequenza e sembra più lenta: con lo schermo spento, a 20 fps, la stanza a 1920×1080 scende all'80% anche se ce la farebbe.

## Gli upscaler

Un upscaler disegna l'immagine 3D con meno pixel e la riporta alla misura dello schermo usando anche i frame di prima: una GPU lenta risparmia su tutti i pass che lavorano a pixel. L'engine ne ha tre, dietro una sola interfaccia, `render::Upscaler`:

| | `AntiAliasing` | A cosa serve |
| --- | --- | --- |
| [TAA](#lantialiasing-temporale) | `Taa`, il default | A piena risoluzione, e per la [risoluzione dinamica](#la-risoluzione-dinamica) |
| FSR 3.1 | `Fsr3` | Per le GPU dedicate: il migliore con ciò che si muove, e il più caro |
| SGSR 2 | `Sgsr2` | Fatto per le GPU dei telefoni: due pass, costa poco più della TAA |

```cpp
settings.antiAliasing = kay::render::AntiAliasing::Fsr3;
settings.resolutionScale = 0.67f; // Qualità 0,67, Bilanciato 0,59, Prestazioni 0,50
```

- **Chi decide la misura.** `resolutionScale` è quella massima; con la [risoluzione dinamica](#la-risoluzione-dinamica) accesa scende ancora da lì.
- **Cosa riceve un upscaler** (`UpscalerParams`): il colore, la profondità e la velocity del frame, quanto lo coprono i trasparenti, il jitter, la matrice che riporta un punto al frame di prima, l'esposizione e se la storia va buttata.
- **Cosa dà:** l'immagine lineare, grande come lo schermo, che poi "Exposure" e "Tonemap" leggono.
- **Uno alla volta.** Il `Renderer` li crea tutti all'avvio, ma le loro immagini nascono al primo uso. Cambiando upscaler la storia riparte.

### FSR 3.1

*FidelityFX Super Resolution* di AMD. Girano gli shader di AMD senza modifiche (`shaders/thirdparty/fsr3/`, licenza MIT), compilati con Slang come pass del nostro grafo. La libreria di AMD per la CPU non c'è: chiamerebbe Vulkan fuori da `rhi`.

- **I pass** (`Fsr3Upscaler`): "FSR clear", "FSR inputs", "FSR luminance", "FSR light pyramid", "FSR light change", "FSR reactivity", "FSR instability" e "FSR accumulate". Ognuno ha il suo tempo nel pannello.
- **Le differenze** dagli shader di AMD stanno in un file solo, `shaders/fsr3/callbacks.slang`, che dice dove leggere e scrivere. La velocity di ciò che sta fermo si calcola dalla profondità, come fa la TAA, e lo sharpening è quello di "Tonemap".
- **I trasparenti** non hanno velocity: dove coprono il pixel la storia conta meno (`kReactiveness`).
- **Quando sceglierlo.** Su una GPU dedicata. Su una integrata costa quanto i pass che fa risparmiare, e la TAA dà un'immagine altrettanto vicina al riferimento.
- **Limiti.** Gira con numeri a 32 bit, anche dove la GPU ne avrebbe di più piccoli e più veloci ([ottimizzazioni](../ottimizzazioni.md#fsr-31-con-numeri-a-16-bit)).
- **Le prove**, comuni a FSR e SGSR: `tests/render/UpscalerTests.cpp`. Una scena ferma converge alla media dei frame, un cubo fermo visto da una camera che si muove resta al suo posto, un oggetto che si muove non lascia scie, e cambiare scala non fa ripartire la storia.

### SGSR 2

*Snapdragon Game Super Resolution 2* di Qualcomm, nella variante a due pass (licenza BSD-3). Lo abbiamo riscritto in Slang dal GLSL originale: un file solo, `shaders/sgsr2.slang`, lanciato da `Sgsr2Upscaler`.

- **Cosa fa.** "SGSR convert" prepara ogni pixel dell'immagine 3D: il colore dopo una curva, di quanto si è spostata la sua superficie e quanto risalta da ciò che ha dietro. "SGSR upscale" filtra i vicini di ogni pixel dello schermo, riporta la storia dentro i loro colori e fonde i due.
- **Le differenze dall'originale** sono elencate in cima allo shader. Le due che contano:
  - i colori stanno in 64 bit e non in 32: in una stanza buia i 32 si vedono, e qui i 64 sono anche più veloci;
  - la storia tiene i colori della scena, così resta giusta quando cambia l'esposizione, e per questo la curva si toglie con l'inversa esatta. Il margine dell'originale scurirebbe la storia a ogni frame.

### Qualità e costo degli upscaler

Errore rispetto all'[SSAA](#ssaa) al 200%, come nella [risoluzione dinamica](#la-risoluzione-dinamica), su 255 gradini, a 1280×720:

| | 50% | 59% | 67% | 100% |
| --- | --- | --- | --- | --- |
| Camera ferma, TAA | 2,5 | 2,2 | 1,9 | 1,6 |
| Camera ferma, FSR 3.1 | 2,8 | 2,4 | 2,2 | 1,9 |
| Camera ferma, SGSR 2 | 2,7 | 2,3 | 2,3 | 1,9 |
| Camera in movimento, TAA | 3,8 | 3,3 | 3,2 | 3,6 |
| Camera in movimento, FSR 3.1 | 4,0 | 3,5 | 3,2 | 2,8 |
| Camera in movimento, SGSR 2 | 4,5 | 3,8 | 3,5 | 2,8 |
| Casse che cadono, TAA | 2,5 | | 2,0 | 1,8 |
| Casse che cadono, FSR 3.1 | 1,8 | | 1,5 | 1,1 |
| Casse che cadono, SGSR 2 | 2,5 | | 2,0 | 1,0 |

Costo sulla Radeon di workstation1 il 2 gennaio 2027, nella stanza, `release`, mediana di tre prove di 300 frame, in ms:

| | 50% | 59% | 67% | 100% |
| --- | --- | --- | --- | --- |
| TAA a 1280×720 | 1,3 | 1,4 | 1,4 | 1,3 |
| FSR 3.1 a 1280×720 | 4,3 | 5,0 | 5,4 | 8,4 |
| SGSR 2 a 1280×720 | 1,4 | 1,8 | 2,0 | 2,6 |
| TAA a 1920×1080 | 3,0 | 3,0 | 3,2 | 2,7 |
| FSR 3.1 a 1920×1080 | 10,0 | 11,0 | 12,6 | 19,1 |
| SGSR 2 a 1920×1080 | 3,4 | 3,8 | 4,2 | 6,0 |
| Frame della GPU a 1920×1080, TAA | 8,8 | 9,8 | 11,0 | 15,6 |
| Frame della GPU a 1920×1080, FSR 3.1 | 15,9 | 17,8 | 20,4 | 31,9 |
| Frame della GPU a 1920×1080, SGSR 2 | 9,3 | 10,7 | 12,1 | 18,9 |

- **Su una GPU integrata la scelta è la TAA:** costa meno degli altri due, e con la camera che si muove è la più vicina al riferimento sotto il 100%.
- Con FSR dal 50% il frame costa quanto a piena risoluzione con la TAA: su questa GPU non conviene.
- La memoria video in più, rispetto alla TAA alla stessa scala, va per FSR da 12 MiB (1280×720, 50%) a 97 MiB (1920×1080, 100%), per SGSR da 4 a 32.
- L'avvio non cambia: 1 s la prima volta e 0,3 s dopo, con o senza gli shader di FSR.
- Sulla RTX 4060 è da misurare.

## L'antialiasing a campioni multipli

L'MSAA lo accende il selettore dell'antialiasing; il [`Renderer`](#il-frame-standard) fa il resto da solo.

```cpp
settings.antiAliasing = kay::render::AntiAliasing::Msaa;
settings.msaa.samples = 4;         // 2, 4 (il default) o 8
settings.msaa.everySample = false; // true: ogni campione di ogni pixel, per i test e le misure
// dopo il frame: renderer->msaaSamples() è il conteggio usato
```

- **I campioni** sono quelli chiesti se la GPU li supporta per tutti i target del G-buffer (`msaaSampleCounts(device)`, una maschera con un bit per conteggio; Vulkan garantisce 1 e 4). Altrimenti il `Renderer` usa il conteggio supportato più vicino (`nearestSampleCount`, a pari distanza il minore) e lo scrive nel log, una volta per ogni richiesta nuova. `gbufferBytes(dimensione, velocity, campioni)` dice quanta memoria occupa il G-buffer.
- **TAA e MSAA si escludono:** con l'MSAA non ci sono né il jitter né il pass "TAA", e la velocity c'è solo per la vista "Velocity".
- **"GBuffer"** disegna in albedo, normale, materiale (e velocity) a più campioni, e in due target in più: `multisampledHdr`, con la luce emessa e lo sfondo, e `multisampledDepth`. A fine pass risolve `multisampledDepth` in `depth`, a un campione, con il campione 0. `multisampledHdr` lo risolve in `hdr`, con la media, solo quando "Lighting" è spento (`GBufferPassParams::resolveHdr`). Le pipeline di un conteggio nascono la prima volta che serve (`GBufferPass::preparePipelines`).
- **Alpha mask:** con più campioni i materiali con l'alpha mask scrivono da sé quali campioni coprono (*alpha to coverage*, con l'uscita `SV_Coverage`): l'alpha, resa netta sulla larghezza di un pixel come propone Golus, dice quanti campioni coprire, e i bordi ritagliati di foglie e griglie hanno le sfumature dell'MSAA. Lo fa lo shader e non lo stato della pipeline perché l'alpha di albedo porta l'occlusione della mappa.
- **Quali pixel sono bordi.** Un frammento scrive gli stessi valori in tutti i campioni che copre; se ne lascia qualcuno ad altri frammenti, "GBuffer" lo segna nell'alpha di `material`. Un pixel segnato sta sul bordo di un triangolo, che non è sempre il bordo di una superficie: dentro una mesh due triangoli si dividono il pixel e vedono la stessa superficie. Così un pixel segnato è un bordo solo se i suoi campioni differiscono nell'albedo, nella rugosità o nel metallo (oltre 0,02), nella normale (oltre 0,01 in codifica ottaedrica, circa un grado) o nella distanza (oltre il 2%). Dove due mesh si incrociano i frammenti coprono tutto il pixel, nessun campione è segnato e conta la differenza delle normali o dei materiali. È `isEdgePixel` in `shaders/common/msaa.slang`; nella stanza, dalla camera della spot, il 5% dei pixel.
- **"Lighting"** diventa due pass. Il primo, "Lighting", scrive tutto `hdr`: per ogni pixel la luce emessa e quella riflessa del campione 0, e in una maschera a un campione ("MSAA edges", `D32`) 1 sui bordi e 0 altrove. Il secondo, "LightingEdges", disegna un triangolo a schermo intero alla profondità 0,5 con il test `Less`, così lo shader gira solo sui bordi, e scrive la media di tutti i campioni. Ogni campione si calcola nel suo punto (le posizioni standard di Vulkan) e pesa 1/(1 + luminanza × esposizione del frame prima), come nella TAA, perché un campione molto luminoso non prevalga e i bordi delle lampade restino morbidi dopo la curva. Con `everySample` ogni pixel è un bordo: l'immagine è la stessa, il costo quello del caso peggiore. In un pass solo, una wave con un pixel sul bordo aspetterebbe i suoi campioni, e le wave toccate dai bordi sono molte più dei pixel: costava 9,3 ms invece di 6,9 sulla Radeon 610M.
- **"AmbientOcclusion"** legge la profondità risolta e il campione 0 della normale; le viste del G-buffer il campione 0 di ogni target.
- **La vista "MSAA edges"** (`GBufferView::MsaaEdges`, `--view msaa-edges`) mostra in rosso i pixel che "LightingEdges" calcola, sopra l'albedo scurita.
- **I test** sono in `tests/render/MsaaTests.cpp`: con 4 campioni l'errore rispetto alla media degli 8 frame del jitter è meno della metà di quello senza antialiasing, mentre il centro del cubo e lo sfondo non cambiano; `everySample` dà la stessa immagine; la vista segna il bordo di una faccia e non la diagonale tra i suoi due triangoli. Quelli di `rhi` sono in `tests/rhi/DrawTests.cpp`.

### Costo dell'MSAA

Misurato sulla Radeon 610M il 16 dicembre 2026: build release, 1280×720, la stanza dalla camera `1.5,1.6,2.0,41,-12` con `--exposure 4.3`, senza display, mediana di due prove di 600 frame. In ms:

| | Senza | TAA | MSAA 2× | MSAA 4× | MSAA 8× |
| --- | --- | --- | --- | --- | --- |
| "GBuffer" | 4,15 | 4,6 | 7,25 | 10,5 | 16,3 |
| "AmbientOcclusion" | 3,5 | 3,5 | 3,95 | 4,1 | 4,6 |
| "Lighting" | 3,08 | 3,1 | 3,96 | 4,95 | 7,29 |
| "LightingEdges" | — | — | 0,82 | 1,96 | 5,10 |
| "TAA" | — | 2,25 | — | — | — |
| Frame della GPU | 12,1 | 15,2 | 17,5 | 23,0 | 34,9 |
| Memoria video | 210,6 MiB | 229,3 MiB | 252,1 MiB | 295,8 MiB | 395,8 MiB |

- Il G-buffer occupa, a 1280×720, 21,1 MiB con un campione, 52,7 con due, 94,9 con quattro e 179,3 con otto; a 2560×1440, 84,4, 210,9, 379,7 e 717,2 MiB. Il pannello lo mostra. Sulla 610M, con 1,7 GiB di budget, anche 8 campioni a 1280×720 ci stanno.
- Il costo di "GBuffer" viene dalle scritture dei campioni: 4 volte i byte per pixel di ogni target.
- Su RADV, nella prima versione, spegnere la compressione DCC (`RADV_DEBUG=nodcc`) rendeva "GBuffer" 2,5 ms più veloce e "Lighting" un po' più lento: è il driver, non c'è nulla da fare nell'engine.
- Sulla RTX 4060 è da misurare.
- Cosa si è provato e come ridurlo è in [ottimizzazioni](../ottimizzazioni.md#msaa).

## FXAA

*Fast Approximate Anti-Aliasing* (Timothy Lottes, NVIDIA, 2011) lavora sull'immagine finita, dopo il tonemapping. Lo accende il selettore dell'antialiasing; il [`Renderer`](#il-frame-standard) fa il resto da solo.

```cpp
settings.antiAliasing = kay::render::AntiAliasing::Fxaa;
settings.fxaa.quality = kay::render::FxaaQuality::High; // Low, Medium o High (il default)
```

- **Dove sta nel frame.** Con FXAA "Tonemap" non scrive la swapchain ma un'immagine intermedia `Rgba8Srgb`, grande come lo schermo, con la luminanza percepita di ogni colore nell'alpha (`TonemapParams::storeLuma`): la radice della luminanza lineare, che costa poco e assomiglia a come l'occhio distingue i grigi. "FXAA" la legge e scrive la swapchain. Gli altri antialiasing non pagano niente: "Tonemap" scrive la swapchain, come prima.
- **Cosa fa** (`shaders/fxaa.slang`, scritto da noi seguendo l'algoritmo pubblicato di FXAA 3.11). Un pixel con attorno la sua stessa luminanza resta com'è: è il caso di quasi tutti. Negli altri capisce se il bordo è orizzontale o verticale e lo segue nei due versi finché la luminanza cambia: sono le estremità di uno scalino. Più un'estremità è vicina, più il pixel prende colore dall'altra parte del bordo, e lo scalino diventa una rampa. Un pixel diverso da tutti i vicini, come un filo sottile, si avvicina un po' alla loro media.
- **La qualità** cambia tre cose: quanto deve essere forte un bordo per contare (il 25%, il 16,6% o il 12,5% della luminanza più alta attorno, e mai meno di 0,083, 0,0625 o 0,031), quanti passi si fanno lungo il bordo (5, 8 o 12) e quanto si ammorbidisce un pixel isolato (0,5 o 0,75).
- **Cosa resta nitido.** Le linee del disegno di debug: con FXAA le sovrappone "FXAA", dopo il filtro, e non "Tonemap". E l'interfaccia, che è l'ultimo pass.
- **FXAA e gli altri si escludono:** niente jitter, niente velocity, un campione per pixel, niente sharpening.
- **Limiti.** Guarda un frame solo: un filo più sottile di un pixel resta spezzato, e i bordi che si muovono tremano un po', dove la TAA li tiene fermi. Sulle diagonali a 45° gli scalini sono lunghi un pixel e non c'è un bordo da seguire: toglie solo il 25–35% dell'errore. Una texture con contrasti netti, come un testo o un quadro, si ammorbidisce un po': nei quadri della stanza cambia 1 pixel su 5, con [SMAA](#smaa) 1 su 100.
- **La prova:** `tests/render/FxaaTests.cpp`, con un semipiano chiaro su uno scuro a sette angoli. L'errore quadratico rispetto all'immagine ideale scende a meno di un decimo a 6° e di tre decimi a 20°; i pixel lontani dal bordo, una sfumatura lenta e il rumore del dithering escono identici, byte per byte.

### Costo di FXAA

Misurato sulla Radeon di workstation1 il 2 gennaio 2027: build release, il livello `room` dalla camera `1.5,1.6,2.0,41,-12` con `--exposure 4.3`, senza display, mediana di tre prove di 200 frame. In ms:

| | Senza | Bassa | Media | Alta |
| --- | --- | --- | --- | --- |
| "FXAA" a 1280×720 | — | 0,32 | 0,35 | 0,46 |
| Frame della GPU a 1280×720 | 7,07 | 7,41 | 7,45 | 7,53 |
| "FXAA" a 1920×1080 | — | 0,65 | 0,74 | 0,93 |
| Frame della GPU a 1920×1080 | 12,5 | 13,2 | 13,2 | 13,4 |

- La memoria in più è l'immagine intermedia, 4 byte per pixel dello schermo: 3,5 MiB a 1280×720, 7,9 a 1920×1080.
- La CPU registra il pass in 0,01 ms.
- Sulla RTX 4060 è da misurare.

## SMAA

*Enhanced Subpixel Morphological Antialiasing* (Jorge Jimenez e altri, 2012) lavora come FXAA sull'immagine finita, ma prima di ammorbidire un bordo ne riconosce la forma. Si sceglie allo stesso modo:

```cpp
settings.antiAliasing = kay::render::AntiAliasing::Smaa;
settings.smaa.quality = kay::render::SmaaQuality::High; // Low, Medium, High (il default) o Ultra
```

- **Dove sta nel frame.** Dove sta [FXAA](#fxaa): "Tonemap" scrive la stessa immagine intermedia, con la luminanza nell'alpha, e l'ultimo dei tre pass scrive la swapchain e sovrappone il disegno di debug.
- **Cosa fa**, in tre pass (`shaders/smaa.slang`, `SmaaPass`):
  1. "SmaaEdges" segna, in un target `Rg8Unorm`, i lati sinistro e superiore dove un pixel è diverso dal vicino;
  2. "SmaaWeights" segue ogni bordo fino alle sue estremità, guarda come finisce (uno scalino, un angolo, niente) e legge da una tabella quanta parte del pixel sta dall'altra parte; il risultato va in un target `Rgba8Unorm`;
  3. "SMAA" mescola ogni pixel con i vicini secondo quei pesi.
- **Di chi è il codice.** Gli autori pubblicano un'implementazione di riferimento (licenza MIT): la scarica CMake (`cmake/KayDependencies.cmake`) e `smaa.slang` la include così com'è. Le sue due tabelle già calcolate, 180 KB, si caricano sulla GPU con il `Renderer`. Dopo le tappe la sostituisce una versione nostra.
- **La qualità** è uno dei quattro livelli del riferimento:

| | Bassa | Media | Alta | Ultra |
| --- | --- | --- | --- | --- |
| Differenza di luminanza che fa un bordo | 0,15 | 0,1 | 0,1 | 0,05 |
| Pixel cercati lungo un bordo, in ogni verso | 8 | 16 | 32 | 64 |
| Passi cercati lungo una diagonale | nessuno | nessuno | 8 | 16 |
| Angoli lasciati a spigolo | no | no | in parte | in parte |

- **Quando sceglierlo.** Al posto di FXAA, se la GPU ha mezzo millisecondo in più: le diagonali a 45° diventano lisce e le texture restano come sono. Con la TAA disponibile, la TAA resta migliore sui bordi in movimento.
- **Cosa resta nitido, e con chi si esclude:** come [FXAA](#fxaa).
- **Limiti.** Riconosce i bordi dalla luminanza: due colori diversi ma ugualmente chiari, o due grigi vicini in una stanza buia, per lui non hanno un bordo in mezzo. "Ultra" ne vede di più. Come FXAA guarda un frame solo: un filo più sottile di un pixel resta spezzato.
- **La prova:** `tests/render/SmaaTests.cpp`. Il target dei bordi è quello atteso, pixel per pixel, attorno a un rettangolo; l'errore quadratico di un semipiano inclinato scende a meno di un decimo a 6° e di tre decimi a 20°, e con "High" e "Ultra" la scaletta a 45° prende i due grigi del riferimento, un quarto e tre quarti; una sfumatura lenta esce identica.

### Costo di SMAA

Misurato come [quello di FXAA](#costo-di-fxaa), lo stesso giorno. In ms:

| | Senza | Bassa | Media | Alta | Ultra |
| --- | --- | --- | --- | --- | --- |
| "SmaaEdges" a 1280×720 | — | 0,13 | 0,13 | 0,13 | 0,14 |
| "SmaaWeights" a 1280×720 | — | 0,25 | 0,31 | 0,35 | 0,41 |
| "SMAA" a 1280×720 | — | 0,31 | 0,32 | 0,32 | 0,32 |
| Frame della GPU a 1280×720 | 7,07 | 7,81 | 7,79 | 7,80 | 7,99 |
| I tre pass a 1920×1080 | — | 1,37 | 1,50 | 1,50 | 1,65 |
| Frame della GPU a 1920×1080 | 12,5 | 13,9 | 14,0 | 14,1 | 14,4 |

- Le qualità si distinguono poco: il costo è quasi tutto nel guardare ogni pixel dello schermo. Per questo il default è "High".
- La memoria in più sono l'immagine intermedia, i bordi e i pesi, 10 byte per pixel dello schermo: 21,6 MiB a 1920×1080, con gli allineamenti.
- Sulla RTX 4060 è da misurare.

## SSAA

*Supersampling*: l'immagine 3D si disegna più grande dello schermo, e ogni pixel dello schermo è la media di quelli che ha sotto. Non è un valore del selettore ma la scala della risoluzione sopra il 100%, quindi si combina con tutti gli antialiasing.

```cpp
settings.resolutionScale = 1.41f; // "SSAA 2x": 2 pixel dell'immagine 3D per ognuno dello schermo
settings.resolutionScale = 2.0f;  // "SSAA 4x": il massimo, 4 pixel
```

- **Chi fa la media.** Il pass "Tonemap", con una seconda pipeline (`psReduce`) usata solo quando l'immagine 3D è più grande dell'uscita. Al 200% esatto somma i 2 × 2 pixel sotto ognuno. Alle altre scale usa il filtro di Mitchell-Netravali, largo quattro pixel dello schermo, che tiene nitidi i bordi.
- **Le lampade.** Un pixel conta meno quanto più è luminoso dopo l'esposizione, come nella TAA e nell'MSAA: altrimenti un solo pixel di lampada vincerebbe sugli altri tre e il suo bordo resterebbe a scalini.
- **Quando serve.** È il riferimento per giudicare gli altri antialiasing, e l'opzione di chi ha GPU d'avanzo. Un'immagine con la TAA al 200% è la più vicina al vero che l'engine sappia fare.
- **La prova:** `tests/render/TonemapTests.cpp` confronta ogni pixel con un riferimento in C++, al 141%, al 194% e al 200%, su colori a caso con dentro delle lampade. `tests/render/RendererTests.cpp` controlla che tornando al 100% la memoria video torni quella di prima.

Quanto si allontana ogni tecnica dall'immagine con la TAA al 200%: la stanza a camera ferma, a 1280×720, radice dell'errore quadratico medio su 255 gradini.

| Nessuno | FXAA | SMAA | MSAA 4x | SSAA 2x | TAA | SSAA 4x |
| --- | --- | --- | --- | --- | --- | --- |
| 3,4 | 2,7 | 2,8 | 2,3 | 2,3 | 1,6 | 1,5 |

Con la camera ferma la TAA vale quanto l'SSAA 4x, e costa circa un ottavo: 1,5 ms contro 12,5.

### Costo di SSAA

Misurato come [quello di FXAA](#costo-di-fxaa), lo stesso giorno, con 120 frame. In ms:

| | 100% | 141% | 200% |
| --- | --- | --- | --- |
| "Tonemap" a 1280×720 | 0,34 | 3,5 | 0,92 |
| Frame della GPU a 1280×720 | 7,0 | 14,4 | 19,5 |
| Frame della GPU a 1280×720, con la TAA | 8,5 | 17,0 | 24,6 |
| "Tonemap" a 1920×1080 | 0,70 | 7,9 | 2,1 |
| Frame della GPU a 1920×1080 | 12,5 | 28,5 | 39,1 |
| Frame della GPU a 1920×1080, con la TAA | 15,5 | 34,5 | 51,4 |
| Memoria dei target a 1920×1080, MiB | 87 | 152 | 280 |
| Memoria dei target a 1920×1080, con la TAA, MiB | 127 | 235 | 439 |

- Al 141% "Tonemap" costa quasi quattro volte che al 200%: il filtro largo legge circa 32 pixel per ognuno dello schermo, quello a scatola 4.
- Sulla RTX 4060 è da misurare.

## L'ombra della spot

Anche questo pass lo usa il [`Renderer`](#il-frame-standard) da solo, dopo "GBuffer", quando una spot della `RenderView` fa ombra.

```cpp
#include "kay/render/ShadowPass.h"

// Alla partenza, dopo il device.
kay::render::ShadowPassDesc desc;
desc.shader = *shadowSpirv;                    // bin/shaders/shadow.spv
desc.shaderPath = shaderFolder / "shadow.spv"; // per F5
std::optional<kay::render::ShadowPass> shadowPass = kay::render::ShadowPass::create(*device, desc);

// A ogni frame, dopo FrameGeometry::update: `light` è la spot con castsShadow, la `index`-esima della RenderView.
const kay::render::ShadowCamera camera = kay::render::shadowCamera(light);
kay::render::ShadowMap shadow;
shadow.texture = shadowPass->addPass(graph, geometry, gpuAssets, camera, settings.shadow);
shadow.light = index;
shadow.clipFromWorld = camera.clipFromWorld;
shadow.halfAngle = camera.halfAngle;
shadow.side = settings.shadow.side();
shadow.filter = settings.shadow.filter;
shadow.normalOffset = settings.shadow.normalOffset;
lightingParams.shadow = shadow; // il pass "Lighting" la confronta con i punti dell'immagine
```

`addPass` aggiunge il pass "Shadow", che disegna in una shadow map nuova del grafo (`kShadowMapFormat`, `D32` con la Z invertita, `settings.side()` texel per lato) la profondità delle parti che la luce vede, e la restituisce. Lo shader è `shaders/shadow.slang` ([shader](shader.md#ombra)).

- **Una sola luce:** la prima spot con `RenderLight::castsShadow` tra quelle che "Lighting" usa. Nessuna luce la ha di default: la sceglie il programma, e nella sandbox la si sceglie a mano (ARCHITECTURE.md §8, 15 dicembre 2026). Le altre luci, e le puntiformi e le direzionali, non fanno ombra.
- **La camera della luce** (`shadowCamera`): una prospettiva dalla luce lungo il suo asse, larga quanto il cono esterno più 0,02 radianti (circa 1°), con la Z invertita e il piano lontano all'infinito come la camera, e il piano vicino a `kShadowNearPlane` (5 cm). Il mezzo angolo si ferma a `kMaxShadowHalfAngle` (80°): una spot più larga fa ombra solo dentro gli 80°.
- **Cosa si disegna:** le parti di `FrameGeometry` che stanno nel frustum della luce (`partsInside`), con le sei varianti delle pipeline del pass "GBuffer": culling delle facce dietro, delle facce davanti per le istanze specchiate, nessun culling per i materiali a doppia faccia. Le pipeline dei materiali opachi non hanno fragment shader, scrivono solo la profondità; quelle con l'alpha mask scartano i pixel sotto `alphaCutoff`, come nel G-buffer. `drawCount()` e `culledCount()` dicono quante parti ha disegnato e quante ha lasciato fuori.
- **Contro l'acne**, tre correzioni, regolabili nel pannello:
  - il bias di profondità costante (`depthBias`) e quello proporzionale alla pendenza (`slopeBias`), nella pipeline ([rhi](rhi.md#bias-di-profondità)), con il segno meno per la Z invertita: allontanano dalla luce la profondità scritta;
  - l'offset lungo la normale (`normalOffset`), nel pass "Lighting": il punto da confrontare si sposta lungo la normale di quel numero di texel della shadow map, misurati alla sua distanza dalla luce. Toglie l'acne sulle superfici quasi parallele alla luce, dove il bias dovrebbe essere grande e staccherebbe le ombre dagli oggetti (peter panning).
- **Il confronto:** il pass "Lighting" porta il punto nello spazio della shadow map e confronta la sua profondità con quella memorizzata, con il sampler di confronto del set bindless ([rhi](rhi.md#sampler-di-confronto)): la GPU confronta i 4 texel attorno al punto e ne interpola il risultato. Con `ShadowFilter::Pcf3x3` (default) fa 9 confronti un texel l'uno dall'altro e ne fa la media, e il bordo dell'ombra sfuma su circa 3 texel; con `ShadowFilter::Single` ne fa uno, più economico, con i bordi a scalini. Fuori dalla shadow map il punto è illuminato.
- **Quando c'è:** solo se "Lighting" è acceso o la vista è `ShadowMap`. Spento dal pannello, non c'è, e la spot illumina senza ombra.
- **La prova:** `tests/render/ShadowTests.cpp` disegna con il `Renderer` un pavimento, un cubo sospeso e una spot dall'alto. Il pavimento sotto il cubo è in ombra e il bordo dell'ombra cade dove lo dice la geometria, entro 2 pixel, con i due filtri; con la luce a 60° dalla normale i pixel illuminati valgono quanto con l'ombra spenta, entro l'1% (senza bias e offset il test fallisce); con il pass spento, senza luce scelta o con una puntiforme nessun pixel è in ombra; la vista `ShadowMap` mostra la distanza giusta.

### Costo dell'ombra

Misurato il 16 dicembre 2026 sulla RTX 4060, nella stanza di prova con `--shadow "Ceiling spot"`, `release`, senza vsync e senza pannello, 1200 frame, mediana di due prove, con la camera rivolta alla zona che la spot illumina (`--camera 1.5,1.6,2.0,41,-12`):

| Lato della shadow map | 512 | 1024 | 2048 |
| --- | --- | --- | --- |
| "Shadow", GPU | 0,108 ms | 0,118–0,119 ms | 0,186 ms (0,198–0,199 a 2560×1440) |
| Memoria video | 1 MiB | 4 MiB | 16 MiB |

| "Lighting", GPU | 1280×720 | 2560×1440 |
| --- | --- | --- |
| Senza ombra | 0,130–0,131 ms | 0,525–0,526 ms |
| Con l'ombra, PCF 3 × 3 | 0,133 ms | 0,532–0,538 ms |
| Con l'ombra, un confronto | 0,132 ms | 0,528–0,530 ms |

- In tutto, con la shadow map a 2048, il frame della GPU passa da 0,55 a 0,74 ms a 1280×720 e da 2,03 a 2,24 ms a 2560×1440.
- Il costo di "Shadow" è quasi tutto di geometria: da 2048 a 512 texel per lato scende solo da 0,186 a 0,108 ms. Disegna 36 parti delle 140 della stanza, sempre le stesse, perché il frustum della luce non segue la camera.
- Il filtro si paga solo nei pixel che la spot illumina: sulla RTX 4060 è quasi gratis.
- La CPU del pass "Shadow" vale 0,009–0,010 ms; quella del frame sale di circa 0,013 ms.
- Sulla Radeon 610M (16 dicembre 2026, 1280×720, tre prove alternate, `--aa none`): "Shadow" 2,64–2,79 ms a 2048, 1,38–1,45 a 1024 e 1,02–1,05 a 512; "Lighting" 3,00–3,05 ms senza ombra, 3,33–3,39 con il PCF 3 × 3 a 2048, 3,03–3,15 con un confronto a 2048, 3,02–3,13 con il PCF a 1024 o a 512. Il frame della GPU passa da 11,7–12,0 a 15,1–15,5 ms con la mappa a 2048 e a 13,5–13,6 con quella a 1024. Lì pesa la risoluzione: a 1024 "Shadow" costa la metà e il filtro quasi niente.
- Le ottimizzazioni possibili sono in [Docs/ottimizzazioni.md](../ottimizzazioni.md#ombra).

## Le lightmap

Le calcola [`kay-bake`](bake.md), ferme, prima del gioco: dicono quanta luce arriva a ogni punto degli oggetti che non si muovono. `render` le legge soltanto.

```cpp
#include "kay/render/GpuLightmaps.h"

// Alla partenza, dopo il device.
kay::render::GpuLightmaps gpuLightmaps(*device);
const kay::u32 caricamento = gpuLightmaps.begin(lightmaps); // assets::Lightmaps: le pagine e i posti

// Quando un'immagine è stata letta, in qualunque ordine:
gpuLightmaps.setImage(caricamento, pagina, kay::render::LightmapImage::Light, immagine);

// A ogni frame, dopo beginFrame:
gpuLightmaps.update();
renderer->addFrame(graph, uscita, renderView, gpuAssets, settings, &debugDraw, &gpuLightmaps);
```

Chi legge i file cotti di un livello non scrive questo codice: c'è [`game::LevelLight`](game.md#la-luce-di-un-livello).

- **Si accendono tutte insieme**, quando anche l'ultima pagina è sulla GPU. Intanto il livello si vede con la luce uniforme.
- **Si possono cambiare mentre si guarda:** un altro `begin` prepara le nuove, e quelle in uso restano finché le altre non sono complete. Se un'immagine non si legge, un errore lo dice e non cambia niente.
- **Chi ha quale:** `RenderInstance::lightmap` è il numero del nodo nel livello, 0 per chi non ne ha.

**Dove passa la luce.** Il pass "GBuffer" legge la lightmap e scrive la luce nel target `indirect`. "Lighting" la prende al posto di quella uniforme, la scurisce con le due occlusioni e la somma a `hdr`. In un passo solo non si può: l'occlusione si calcola dopo "GBuffer".

**Le normal map** restano visibili anche nell'ombra: la seconda immagine di ogni pagina dice da dove viene la luce, e una superficie inclinata da quella parte ne prende di più. Il conto è esatto per una lampada sola e per una luce uguale da metà dello spazio. La seconda immagine si legge solo per i materiali con una normal map.

**Le lampade** seguono il loro [modo](scene.md#le-lightmap-di-un-livello) (`RenderLight::bakeMode`). Quelle `Baked` escono dal frame, perché la loro luce è già tutta nelle lightmap. A ciò che si muove la portano le [sonde](#la-luce-di-chi-non-ha-una-lightmap). Con le lightmap spente, o non ancora calcolate, illuminano come le altre.

**Quanto costano**, nella stanza a 1280×720, sulla Radeon del Ryzen 3 5300U, `release`, 1º gennaio 2027:

| | Senza | Con | |
| --- | --- | --- | --- |
| "GBuffer" | 2,03 ms | 2,49 ms | +0,46 |
| "Lighting" | 1,02 ms | 1,06 ms | +0,04 |

- Nel livello di prova, 841 oggetti in tre pagine, il costo è simile: 0,57 ms in più in "GBuffer" (da 1,80 a 2,37) e 0,03 in "Lighting" (da 0,79 a 0,82).
- Una pagina da 2048 occupa 8 MiB di memoria video, e il target `indirect` 3,5 MiB a 1280×720.
- **Un frame senza lightmap non paga niente:** usa altre pipeline, e il target non c'è.
- **Quattro byte per pixel bastano:** con `Rgba16Float` il costo sarebbe 0,88 ms invece di 0,50. La differenza nell'immagine arriva a 3 livelli su 255, e senza esasperare il contrasto non si vede.
- **Le altre diciotto pipeline** nascono nel primo frame che mostra le lightmap: 2 ms, oppure 85 la prima volta in assoluto, quando il driver non ha ancora niente nella sua cache.

`tests/render/LightmapTests.cpp` controlla tutto questo su un quadrato bianco che riempie l'immagine, dove un pixel vale la luce del suo texel divisa per π.

### La luce di chi non ha una lightmap

Nei frame che mostrano le lightmap, un oggetto che non ne ha può avere una luce tutta sua, diversa per ogni lato:

```cpp
// Nella RenderView: l'illuminamento, in lux, di un lato rivolto in ogni direzione (math::SphericalHarmonics).
view.ambientLights.push_back(luce);
istanza.ambientLight = static_cast<kay::u32>(view.ambientLights.size()); // il suo numero più 1; 0: nessuna
```

La riempie [`game::LevelLight`](game.md#la-luce-di-un-livello) dalle sonde del livello. `FrameGeometry` mette le luci in fondo al buffer delle istanze; "GBuffer" le scrive nel target `indirect`, come quelle delle lightmap, e "Transparent" le usa al posto della luce uniforme, perché i trasparenti non leggono le lightmap. La stessa funzione (`shaders/common/probes.slang`) serve a tutti e due.

- **Solo insieme alle lightmap.** Queste luci contengono anche le lampade `Baked`, che solo allora escono dal frame. Negli altri frame non contano, e non costano niente.
- **La lightmap viene prima:** chi ha tutte e due usa la lightmap, tranne per le sue parti trasparenti.
- `lightProbes` le spegne: per confrontare, o per misurare.
- **Il costo** nella stanza non si distingue dal rumore: 2,48 ms "GBuffer" con e senza, 0,24 "Transparent" (Radeon del Ryzen 3 5300U, 1280×720, `release`). Sulla CPU è di un microsecondo per ogni oggetto senza lightmap.

### I riflessi della stanza

Nei frame che mostrano le lightmap, vetri, metalli e pavimenti lucidi riflettono la stanza: la *sonda di riflessione* in cui si trovano, un'immagine di ciò che c'è attorno a un punto, che [`kay-bake`](bake.md#le-sonde-di-riflessione) ha fatto prima. `render::GpuReflections` le tiene sulla GPU, una cubemap per sonda, e si usa come `GpuLightmaps`:

```cpp
#include "kay/render/GpuReflections.h"

kay::render::GpuReflections riflessi(*device);
const kay::u32 carico = riflessi.begin(sonde); // assets::ReflectionProbes
riflessi.setImage(carico, 0, immagine);        // per ognuna, quando arriva
riflessi.update();                             // a ogni frame
renderer->addFrame(graph, uscita, view, gpuAssets, settings, &debugDraw, {&lightmap, &riflessi});
```

Di solito non si fa a mano: c'è [`game::LevelLight`](game.md#la-luce-di-un-livello).

Per ogni pixel, `shaders/common/reflections.slang`:

- **Sceglie la sonda** dalla sua scatola. Se sono due vale la più piccola, e vicino al bordo le due si mescolano. Su un muro tra due stanze conta il lato da cui lo si guarda.
- **Corregge la parallasse.** L'immagine è fatta da un punto solo: il raggio riflesso si segue fino al lato della scatola, e si guarda quel punto. Il riflesso di un muro sta al suo posto; quello di un mobile in mezzo alla stanza è spostato.
- **Legge la versione giusta per la rugosità:** nitida per uno specchio, sfocata per un metallo satinato.
- **Lascia il posto alla luce locale** quando la superficie è ruvida. Una sonda è chiara come il punto in cui è stata fatta, non come l'angolo in cui sta la superficie: più questa è ruvida, più la luminosità viene dalla sua lightmap; oltre 0,5 anche il colore, e a 1 tutto.

Poi:

- **Un frame ne usa al massimo 16**, le più vicine tra quelle che la camera vede. `Renderer::reflectionCount()` dice quante.
- **Senza lightmap non ci sono**, perché nelle immagini c'è la luce delle lampade `Baked`.
- **Ciò che si muove non si vede nei riflessi.** Per quello servono i riflessi dello schermo, proposti per M32.
- **Il costo**, nella stanza con tre sonde, a 1280×720 sulla Radeon del Ryzen 3 5300U, `release`, 2 gennaio 2027: +0,24 ms in "Lighting" (da 1,14 a 1,37) e da 0,06 a 0,12 in "Transparent". Nel livello di prova, dove quasi tutto riflette, +0,33 in "Lighting" (da 0,89 a 1,22). Un pixel che cade in una scatola sola legge una cubemap sola.

`tests/render/ReflectionsTests.cpp` controlla la parallasse, la scelta della sonda e la rugosità su stanze in cui ogni punto ha il colore della sua posizione.

## L'occlusione ambientale

Anche questi pass li usa il [`Renderer`](#il-frame-standard) da solo, tra "GBuffer" e "Lighting".

La luce ambiente arriva da ogni direzione, ma in un angolo, sotto un tavolo o dietro un quadro una parte è coperta dalle superfici vicine. L'occlusione ambientale dice, per ogni pixel, quanta ne arriva: 1 se niente la copre, 0 se tutto è coperto. `AmbientOcclusionPass` la calcola a ogni frame da ciò che il G-buffer ha già, la profondità e le normali, con il GTAO (*Ground Truth Ambient Occlusion*, Jimenez e altri, 2016).

Le occlusioni sono due, e non vanno confuse:

| | Occlusione della mappa | Occlusione ambientale |
| --- | --- | --- |
| Da dove viene | Dal materiale glTF (`occlusionTexture`), cotta da chi ha fatto il modello | Calcolata a ogni frame |
| Cosa vede | I dettagli dell'oggetto stesso, anche quelli più piccoli di un pixel | Anche gli oggetti vicini, che la mappa non conosce |
| Dove sta | Nell'alpha di `albedo` | In una texture sua, `R8Unorm` |
| Vista | `MapOcclusion` | `AmbientOcclusion` |

Il pass "Lighting" usa la più scura delle due, e solo per la luce ambiente: le luci avranno le loro ombre (M6.3).

```cpp
#include "kay/render/AmbientOcclusionPass.h"

// Alla partenza, dopo il device.
kay::render::AmbientOcclusionPassDesc desc;
desc.shader = *ambientOcclusionSpirv;                     // bin/shaders/ambient_occlusion.spv
desc.shaderPath = shaderFolder / "ambient_occlusion.spv"; // per F5
std::optional<kay::render::AmbientOcclusionPass> occlusionPass =
    kay::render::AmbientOcclusionPass::create(*device, desc);

// A ogni frame, dopo il pass "GBuffer", con le stesse costanti del frame.
kay::render::GraphTexture ambientOcclusion; // non valida: nessuna occlusione calcolata
if (settings.isPassEnabled(kay::render::AmbientOcclusionPass::kName))
{
    ambientOcclusion = occlusionPass->addPasses(graph, gbuffer, constants, settings.ambientOcclusion);
}
// Poi, nei parametri di "Lighting" e della vista del G-buffer:
params.ambientOcclusion = ambientOcclusion;
```

`addPasses` aggiunge due pass, a mezza risoluzione quattro, tutti un triangolo a schermo intero (`shaders/ambient_occlusion.slang`, [shader](shader.md)), e restituisce l'immagine filtrata, grande come il G-buffer:

- **"AmbientOcclusion"** (`kName`) guarda attorno a ogni pixel lungo alcune fette dello schermo, da una parte e dall'altra. In ogni fetta trova i due orizzonti, cioè quanto in alto arrivano le superfici entro il raggio, e integra in forma chiusa la luce che passa tra loro, pesata con il coseno. Su una superficie libera il risultato è esattamente 1, qualunque sia la sua inclinazione.
- **"AmbientOcclusionFilter"** (`kFilterName`) toglie il rumore delle poche fette con una media di 3 × 3 pixel che lascia fuori le superfici a un'altra profondità e applica l'intensità; a mezza risoluzione lavora sull'immagine piccola e l'intensità viene dopo.

A mezza risoluzione (`halfResolution`, il default da M7.0) i pass sono quattro:

- **"AmbientOcclusionDepth"** (`kDepthName`), prima degli altri, sceglie per ogni blocco di 2 × 2 pixel del G-buffer la superficie che lo rappresenta e ne copia profondità e normale in due immagini piccole (`kHalfDepthFormat`, `R32Float`, e `Rg16Snorm`). Due pixel sono sulla stessa superficie se le profondità distano meno del 2% e le normali meno di circa 35°; vince quella che copre più pixel del blocco, e a pari pixel quella più rivolta alla camera. Una fessura o il fianco di un gradino largo un pixel, come lo spazio tra due ante, copre al massimo due pixel del blocco accanto alla superficie in cui è scavato, che copre gli altri due e guarda la camera: non vince mai, ovunque cada. Prima, con il solo pixel in alto a sinistra, vinceva dove lo attraversava e altrove no, e la sua occlusione disegnava una fila di puntini scuri. Se il pixel in alto a sinistra non è sulla superficie scelta, la profondità è quella del piano degli altri tre in quel punto, o di un pixel vicino della superficie. I punti che "AmbientOcclusion" guarda sono così vicini in memoria come a piena risoluzione: leggendo la profondità del G-buffer costava il doppio.
- **"AmbientOcclusion"** e **"AmbientOcclusionFilter"** lavorano sulle immagini piccole; il filtro scrive in `kHalfFilteredFormat` (`R16Float`), senza l'intensità.
- **"AmbientOcclusionUpsample"** (`kUpsampleName`) porta l'immagine a piena risoluzione in `kAmbientOcclusionFormat`: ogni pixel prende i 2 × 2 pixel piccoli attorno, pesati come in un filtro bilineare e per quanto la loro profondità è vicina al piano della sua superficie, e applica l'intensità. Fare lo stesso calcolo dentro "Lighting", senza il pass e la sua immagine, è stato provato in M7.0 e scartato: sulla 610M "Lighting" cresceva quanto il pass costava ([ottimizzazioni](../ottimizzazioni.md#provate-e-scartate)).

| Qualità | Fette × passi per lato | Punti per pixel |
| --- | --- | --- |
| `Low` | 1 × 2 | 4 |
| `Medium` | 2 × 2 | 8 |
| `High` | 3 × 3 | 18 |
| `Ultra` | 9 × 3 | 54, per confrontare le altre |

- La direzione delle fette cambia da un pixel all'altro con uno schema di 3 × 3 pixel, lo stesso in ogni frame: il filtro lo cancella, e un'immagine ferma resta ferma. Uno schema che cambia a ogni frame, lasciato da mediare alla TAA, è stato provato in M7.0 e scartato: non toglieva i puntini lungo le fessure e faceva cambiare l'immagine da un frame all'altro il 12% in più.
- Una superficie copre del tutto fino al 40% del raggio; da lì il suo effetto cala, e al raggio è zero. Un oggetto che si avvicina non fa quindi scattare l'immagine.
- Dove non c'è nulla (profondità 0) vale 1. Lo stesso dove il raggio, visto da lontano, è più piccolo di un pixel.
- I valori delle impostazioni fuori dai loro intervalli vengono riportati dentro. `extraUsage` aggiunge usi all'immagine, per esempio `CopySource` per rileggerla.

**Cosa non vede.** Il GTAO conosce solo ciò che è sullo schermo:

- un oggetto fuori dall'immagine, o nascosto dietro un altro, non copre nulla. Lungo i bordi dell'immagine l'occlusione è quindi più chiara del giusto, e cambia quando la camera gira;
- di un oggetto vede solo la faccia davanti, e lo tratta come se fosse spesso: un oggetto sottile, come la gamba di una sedia, scurisce un po' più del dovuto ciò che gli sta dietro, entro il raggio;
- a mezza risoluzione un oggetto largo meno di due pixel, come la fessura tra due ante, prende l'occlusione della superficie attorno; lungo le fessure orizzontali larghe circa due pixel resta una tratteggiatura leggera, che si vede anche a piena risoluzione.

### Costo dell'occlusione ambientale

Misurato il 15 dicembre 2026 sulla Radeon 610M, con la sandbox `release` e la stanza di prova, a 1280×720 senza vsync e senza pannello, mediana su 1200 frame (`--ambient-occlusion`):

| Qualità | "AmbientOcclusion" | "AmbientOcclusionFilter" | fps | Scarto da `Ultra` |
| --- | --- | --- | --- | --- |
| spenta | – | – | 141–145 | |
| `Low` | 2,37 ms | 1,02 ms | 93 | 0,043 |
| `Medium` (default) | 3,30 ms | 1,07 ms | 82 | 0,035 |
| `High` | 5,49 ms | 1,08 ms | 71 | 0,009 |
| `Ultra` | 13,64 ms | 1,03 ms | 45 | – |
| `Low`, mezza risoluzione | 1,07 ms | 1,02 ms | 106 | 0,049 |
| `Medium`, mezza risoluzione | 1,80 ms | 1,06 ms | 97 | 0,043 |
| `High`, mezza risoluzione | 1,97 ms | 0,94 ms | 98 | 0,026 |
| `Ultra`, mezza risoluzione | 3,88 ms | 0,97 ms | 80 | 0,024 |

Lo scarto è quello quadratico medio tra le immagini della vista "Ambient occlusion", da 0 a 1, dal punto di partenza della stanza.

- Con l'occlusione accesa "Lighting" costa circa 0,2 ms in più (1,2 invece di 1,0), per la texture in più, i rimbalzi multipli e l'occlusione speculare.
- Sulle GPU deboli conviene `High` a mezza risoluzione: qui costa meno di `Low` a piena risoluzione e si avvicina a `Ultra` più di `Medium`. In cambio i bordi degli oggetti sottili sono meno precisi.
- Le due immagini aggiungono 4,8 MiB di memoria video a 1280×720, 1,9 a mezza risoluzione. La CPU registra i due pass in 0,02 ms.

Sulla RTX 4060, lo stesso giorno e nello stesso modo, con M6.1; i due pass insieme:

| Qualità | 1280×720 | 2560×1440 |
| --- | --- | --- |
| `Low` | 0,14 ms | 0,62 ms |
| `Medium` (default) | 0,19 ms | 0,92 ms |
| `High` | 0,30 ms | 1,70 ms |
| `Ultra` | 0,64 ms | 3,85 ms |
| `Low`, mezza risoluzione | 0,08 ms | 0,34 ms |
| `Medium`, mezza risoluzione | 0,10 ms | 0,46 ms |
| `High`, mezza risoluzione | 0,15 ms | 0,75 ms |
| `Ultra`, mezza risoluzione | 0,29 ms | 1,64 ms |

A 2560×1440 il filtro vale 0,18 ms a ogni qualità: in alcune prove il lavoro di altri programmi lo faceva sembrare più lungo, e qui si usa il valore delle prove pulite. Come ridurre questi costi è in [ottimizzazioni](../ottimizzazioni.md#occlusione-ambientale).

**A 1920×1080 sulla Radeon 610M, con il default di M7.0.** Misurato il 17 dicembre 2026 con l'alimentatore, build `release`, finestra `offscreen`, dalla camera `1.5,1.6,2.0,41,-12` con l'esposizione a 4,3 EV e la TAA, mediana di 600 frame in tre prove alternate:

| Pass | `Medium` a piena risoluzione (fino a M7.0) | `High` a mezza risoluzione (default) |
| --- | --- | --- |
| "AmbientOcclusionDepth" | — | 0,56–0,57 ms |
| "AmbientOcclusion" | 8,41–9,22 ms | 2,81–2,98 ms |
| "AmbientOcclusionFilter" | 2,22–2,37 ms | 0,60–0,62 ms |
| "AmbientOcclusionUpsample" | — | 1,19–1,32 ms |
| **In tutto** | **10,6–11,6 ms** | **5,2–5,5 ms** |

Lo scarto da `Ultra` della vista, dalla spot, dal divano e dall'angolo: 0,029, 0,029 e 0,027 per `High` a mezza risoluzione, 0,027, 0,037 e 0,038 per `Medium` a piena. Sulla RTX 4060 la catena nuova, con la copia della profondità, va ancora misurata.

## Le luci per cluster

Anche questo pass lo usa il [`Renderer`](#il-frame-standard) da solo, prima di "Lighting".

Con molte luci quasi tutte non arrivano a un dato pixel. Il pass "LightClusters" divide ciò che la camera vede in blocchi, i cluster, e scrive per ognuno l'elenco delle luci che lo toccano: "Lighting" calcola in ogni pixel solo quelle del suo blocco. L'immagine è la stessa, il costo no.

```cpp
#include "kay/render/LightClustersPass.h"

// Alla partenza, dopo il device.
kay::render::LightClustersPassDesc desc;
desc.shader = *clustersSpirv;                          // bin/shaders/light_clusters.spv
desc.shaderPath = shaderFolder / "light_clusters.spv"; // per F5
std::optional<kay::render::LightClustersPass> clustersPass =
    kay::render::LightClustersPass::create(*device, desc);

// A ogni frame, prima di "Lighting", con le matrici date alle costanti del frame (jitter compreso).
lightingParams.clusters = clustersPass->addPass(graph, constants, view, projection, renderView.lights,
                                                settings.lightClusters.maxLights);
```

- **La griglia:** 16 × 9 riquadri dell'immagine per 24 fette di profondità, 3456 cluster. La prima fetta va dalla camera a 0,5 m, le altre si allungano sempre dello stesso fattore fino a 100 m, l'ultima non ha fine. Si ricostruisce tutta a ogni frame, in un compute shader (`shaders/light_clusters.slang`, [shader](shader.md#le-luci-per-cluster)).
- **Quali luci:** puntiformi e spot. La CPU scarta prima quelle fuori dall'inquadratura (`lightCount()` dice quante ne restano). Le direzionali arrivano ovunque: non stanno in nessun elenco, e ogni pixel le calcola.
- **Fin dove arriva una luce:** al suo `range`. Senza, fin dove il suo illuminamento scende a `kMinClusterIlluminance` (0,01 lux): `lightReach(luce)` lo dice in metri. Una lampada da 64 candele senza `range` arriva a 80 m, cioè ovunque in una casa, e i cluster non possono scartarla. **In un livello con molte luci vanno quindi dati i `range`.**
- **Quante per cluster:** `RenderSettings::lightClusters.maxLights`, 64 di default, da 4 a 256 (`r.clusterMaxLights`). Dove se ne sovrappongono di più, quelle oltre non illuminano, e il log lo dice una volta per ogni valore dell'impostazione. Ogni luce in più costa 14 KiB di memoria video: con 64 l'elenco pesa 0,87 MiB.
- **Cosa è successo:** `statistics()`, e `Renderer::lightClusters()`, dicono quante luci ha il cluster più pieno, quanti cluster ne hanno troppe e quante ne ha uno in media. Le conta la GPU, quindi sono di qualche frame prima.
- **Vederli:** la vista `LightCount` ([La vista del G-buffer](#la-vista-del-g-buffer)) colora ogni pixel per il numero di luci che calcola.
- **Spento dal pannello,** ogni pixel torna a calcolare tutte le luci: la stessa immagine, più lenta. Serve a confrontare e a misurare.

### Costo dei cluster

Misurato il 31 dicembre 2026 sulla Radeon "Lucienne", in `release` a 1280×720 con la TAA, dalla prima stanza di un livello generato (`make_test_level.py`) e senza portali, così le luci arrivano tutte al renderer. Mediana di 300 frame, la migliore di due prove alternate:

| Luci | Senza cluster: "Lighting" | Con i cluster: "LightClusters" + "Lighting" | In un cluster, in media e al massimo |
| --- | --- | --- | --- |
| 8, in 8 stanze | 1,00 ms | 0,02 + 0,58 ms | 0,7 e 4 |
| 64, in 8 stanze | 5,15 ms | 0,03 + 0,89 ms | 2,8 e 12 |
| 256, in 8 stanze | 19,4 ms | 0,07 + 1,59 ms | 7,3 e 49 |
| 1024, in 8 stanze | 80,5 ms | 0,24 + 5,00 ms | 29 e 170: 447 cluster pieni |
| 1024, in 40 stanze | 78,9 ms | 0,27 + 1,48 ms | 6,5 e 291: 8 cluster pieni |

- Con i portali accesi, come sempre in un livello, le 1024 luci delle 40 stanze diventano 76: 0,04 + 1,47 ms, contro 6,31 senza cluster.
- **Il caso peggiore** è quando tutte le luci arrivano ovunque (`--lights N`, nella stanza di prova): l'elenco non toglie nulla. Con 32 luci "Lighting" passa da 6,9 a 7,2 ms, con 64 da 13,3 a 14,1.
- **I pixel si calcolano a gruppi** (64 su AMD, i subgroup), e quasi sempre un gruppo sta tutto in un cluster: allora "Lighting" legge ogni luce una volta per tutti. Vale dal 15 al 35% del pass; senza, le 32 luci del caso peggiore costavano 9,9 ms.
- Una griglia di 32 × 18 riquadri toglie a "Lighting" dall'1 al 3%, meno di quanto costa in più riempirla (0,19 ms invece di 0,08 con 256 luci).
- Sulla CPU il pass costa 0,003 ms.

## L'illuminazione

Anche questo pass lo usa il [`Renderer`](#il-frame-standard) da solo, dopo "GBuffer", l'occlusione ambientale e "LightClusters".

```cpp
#include "kay/render/LightingPass.h"

// Alla partenza, dopo il device.
kay::render::LightingPassDesc desc;
desc.shader = *lightingSpirv;                    // bin/shaders/lighting.spv
desc.shaderPath = shaderFolder / "lighting.spv"; // per F5
std::optional<kay::render::LightingPass> lightingPass = kay::render::LightingPass::create(*device, desc);

// A ogni frame, dopo il pass "GBuffer", con le stesse costanti del frame.
kay::render::LightingParams params;
params.ambientLuminance = settings.ambientLuminance; // cd/m²
params.ambientOcclusion = ambientOcclusion; // da AmbientOcclusionPass; non valida: solo quella della mappa
params.multipleBounces = settings.ambientOcclusion.multipleBounces;
params.shadow = shadow; // da ShadowPass, come in L'ombra della spot; nullopt: nessuna luce fa ombra
params.clusters = clusters; // da LightClustersPass; nullopt: ogni pixel calcola tutte le luci
if (settings.isPassEnabled(kay::render::LightingPass::kName))
{
    lightingPass->addPass(graph, gbuffer, constants, renderView.lights, params);
}
```

`addPass` aggiunge il pass "Lighting", che legge albedo, normale, materiale e profondità del G-buffer e somma a `hdr` la luce che ogni superficie riflette verso la camera. È un triangolo a schermo intero con la fusione additiva (`rhi::BlendMode::Additive`, [rhi](rhi.md#pipeline)) sopra la luce emessa che "GBuffer" ha lasciato in `hdr`. Dove non c'è nulla (profondità 0) scarta il pixel, e resta lo sfondo. Lo shader è `shaders/lighting.slang`, la BRDF sta in `shaders/common/brdf.slang` ([shader](shader.md#illuminazione)).

- **Le luci** sono quelle della `RenderView`, nel suo ordine: puntiformi e spot in candele, direzionali in lux, con il colore lineare (`KHR_lights_punctual`, ARCHITECTURE.md §4). Il pass ne usa al massimo `LightingPass::kMaxLights` (1024, 32 fino a M9.2), le prime: oltre, lo scrive nel log, di nuovo ogni volta che il numero delle luci cambia. `lightCount()` dice quante ne ha usate l'ultimo `addPass`. Con `LightingParams::clusters` un pixel calcola solo le direzionali e quelle del suo [cluster](#le-luci-per-cluster).
- **Attenuazione con la distanza:** l'inverso del quadrato, con la finestra sul `range` raccomandata dall'estensione, `saturate(1 − (d / range)⁴) / d²`: la luce si spegne del tutto a `range` metri, e con `range` 0 non ha limite. La distanza minima è 1 cm, perché il valore resti finito.
- **Attenuazione degli spot:** quella dell'estensione, 1 dentro il cono interno, 0 fuori da quello esterno e in mezzo una rampa sul coseno dell'angolo, al quadrato. I due fattori della rampa (`spotScale` e `spotOffset`) li calcola la CPU, una volta per luce.
- **Ombra:** con `LightingParams::shadow` la luce `ShadowMap::light` arriva solo dove la shadow map dice che nulla la copre ([L'ombra della spot](#lombra-della-spot)). Il fattore dell'ombra moltiplica la sua attenuazione e si calcola solo dove la luce arriva, dentro il cono e il `range`.
- **BRDF:** quella dell'appendice B della specifica glTF 2.0: la diffusione di Lambert, pesata per la luce che il riflesso non prende, più il riflesso GGX, con la visibilità di Smith ad altezze correlate e il Fresnel di Schlick. α = rugosità², con la rugosità percettiva non sotto 0,045, perché con una luce puntiforme una superficie liscia del tutto darebbe un riflesso infinito. GGX conta un rimbalzo solo tra le microfaccette, e un metallo del tutto ruvido perderebbe più di metà della luce: da M15.2 `multipleBounceScale` la restituisce, con una tabella (`render::DfgTable`, 32 × 32, da `make_dfg_table.py`).
- **Luce ambiente:** uniforme, con la luminanza `ambientLuminance` in cd/m², uguale da ogni direzione. La parte che va al riflesso viene dalla tabella DFG (lo *split sum* di Karis); la diffusione prende la luce che il riflesso non prende. Un materiale bianco non metallico rimanda così esattamente la luminanza dell'ambiente (il test del forno bianco). Dove c'è una [lightmap](#le-lightmap) la luminanza è la sua, a colori, anche per il riflesso: una superficie lucida in un angolo buio riflette un ambiente buio. Con le sonde di riflessione il riflesso è quello [della stanza](#i-riflessi-della-stanza).
- **La prova:** `tests/render/SphereGridTests.cpp` disegna con il `Renderer` la griglia di sfere di [assets](assets.md#la-griglia-di-sfere), illuminata da una luce direzionale dalla camera, e confronta dieci pixel per sfera con la BRDF calcolata sulla CPU a partire dalla sola scena: la differenza massima è lo 0,3% sulla Radeon 610M e l'1,1% su llvmpipe, con una tolleranza del 2%. Per guardarla: `kay-sandbox --scene spheres` ([cosa guardare](sandbox.md#la-griglia-di-sfere)).
- **Occlusione:** la più scura tra quella della mappa del materiale e quella [ambientale](#locclusione-ambientale), come in Filament, perché il prodotto scurirebbe due volte gli angoli che vedono entrambe. Vale solo per la luce ambiente, non per le luci:
  - la diffusione si moltiplica per l'occlusione. Con `multipleBounces` si usa invece la cubica di Jimenez e altri (2016), che restituisce la luce rimbalzata tra le superfici attorno: un angolo bianco resta più chiaro di uno scuro, e su un materiale nero non cambia quasi nulla;
  - il riflesso usa l'occlusione speculare di Lagarde e de Rousiers (2014), ricavata dall'occlusione, da N·V e dalla rugosità: una superficie liscia vista di fronte perde meno riflesso di una ruvida. Fino a M5.2 l'occlusione della mappa moltiplicava anche il riflesso.
- **Posizione dei pixel:** ricostruita dalla profondità con `worldFromClip` delle [costanti del frame](#le-costanti-del-frame).
- **Con l'MSAA** il pass diventa due, "Lighting" e "LightingEdges": il primo calcola il campione 0 di ogni pixel, il secondo tutti i campioni dei soli pixel sui bordi ([L'antialiasing a campioni multipli](#lantialiasing-a-campioni-multipli)). La luce di un punto la calcola `reflectedRadiance` di `common/lights.slang`, la stessa per i [trasparenti](#i-trasparenti). `LightingParams::exposure` (l'esposizione del frame prima, per i pesi dei campioni) e `everySample` servono solo lì.
- Le luci vanno subito in un buffer `Upload` del frame (1024 × 52 byte, più gli 80 dell'ombra e 4 per ogni direzionale), uno per ogni frame in volo, come le istanze del pass "GBuffer": `addPass` si chiama una volta per frame.
- `addPass` restituisce le luci del frame come le ha messe sulla GPU (`FrameLights`): servono al pass dei trasparenti.
- Spento dal pannello, il pass non si aggiunge al grafo e in `hdr` resta solo la luce emessa.

### Costo dell'illuminazione

Misurato il 15 dicembre 2026 sulla RTX 4060, con la sandbox `release` e la stanza di prova, senza vsync e senza pannello, mediana su 1200 frame. Con `--lights N` le luci puntiformi stanno vicino alla camera e illuminano tutto ciò che vede, quindi ogni pixel le calcola tutte:

| Luci | 2560×1366 | 1280×720 |
| --- | --- | --- |
| 1 direzionale (la luce di riserva della sandbox) | 0,155 ms | 0,040 ms |
| 1 puntiforme | 0,170 ms | 0,045 ms |
| 8 puntiformi | 0,608 ms | 0,164 ms |
| 32 puntiformi | 2,205 ms | 0,574 ms |

- 2560×1366 è la finestra più grande che KWin concede su un monitor 2560×1440, per il pannello di Plasma: il 95% dei pixel di 1440p. Riportato a 2560×1440, il costo è circa 0,16, 0,18, 0,64 e 2,32 ms.
- Il costo cresce con i pixel per le luci: queste misure sono di prima dei [cluster](#le-luci-per-cluster), e danno il costo di una luce che arriva davvero al pixel.
- Calcolare una volta per pixel ciò che della BRDF non dipende dalla luce (`BrdfView` in `common/brdf.slang`) ha tolto circa il 4% con 32 luci.
- Sulla Radeon 610M, a 1280×720 e con la build di M5.2, il pass costa 0,92 ms con la luce di riserva, 1,05 con una luce puntiforme, 3,97 con 8 e 14,19 con 32: con 32 luci la stanza scende a 48 fps. Con l'occlusione ambientale accesa vanno aggiunti circa 0,2 ms.
- Con le sei luci della stanza di prova (cinque puntiformi e una spot, M5.5) e l'occlusione accesa, sulla Radeon 610M il pass costa 3,0–3,1 ms a 1280×720: ogni luce puntiforme in più circa 0,4. Sulla RTX 4060, con la build di M5.5, 0,126 ms a 1280×720 e 0,50 a 2560×1366.

## I trasparenti

Il G-buffer tiene una superficie sola per pixel, quindi non può contenere un vetro e ciò che gli sta dietro. I materiali `BLEND` di glTF si disegnano perciò dopo "Lighting", uno sopra l'altro, e ogni frammento calcola da sé la propria luce (*forward rendering*). Il [`Renderer`](#il-frame-standard) lo fa da solo.

```cpp
#include "kay/render/TransparentPass.h"

// Alla partenza, dopo il device.
kay::render::TransparentPassDesc desc;
desc.shader = *forwardSpirv;       // bin/shaders/forward.spv
desc.vertexShader = *gbufferSpirv; // bin/shaders/gbuffer.spv, di cui usa il vertex shader
std::optional<kay::render::TransparentPass> transparentPass =
    kay::render::TransparentPass::create(*device, desc);

// A ogni frame, dopo "Lighting" e prima della TAA.
kay::render::TransparentPassParams params;
params.lights = lightingPass->addPass(graph, gbuffer, constants, renderView.lights, lightingParams);
params.emissiveScale = settings.emissiveScale;
params.frustum = frustum;
params.detail = detail;
params.taa = true;               // chiede la maschera per la TAA
params.cameraMoved = cameraMossa;
taaParams.reactive = transparentPass->addPass(graph, gbuffer, constants, geometry, gpuAssets, params);
```

- **La formula.** Il pixel diventa `alpha × luce della superficie + (1 − alpha) × ciò che c'è dietro`, con la fusione `Premultiplied` di [rhi](rhi.md#pipeline). Come chiede glTF, l'alpha dice quanta superficie c'è, e vale quindi anche per i riflessi: un vetro con alpha 0,02 quasi non riflette.
- **La luce** è quella delle superfici opache, dallo stesso codice (`common/surface.slang` per il materiale, `common/lights.slang` per le luci): cluster, ombra della spot, luce ambiente. L'occlusione ambientale del frame non c'è, perché è quella della superficie dietro; quella della mappa del materiale sì.
- **L'ordine** va dal più lontano al più vicino, dal centro del box di ogni mesh; le parti di una mesh restano nell'ordine del file. Se due superfici si attraversano, o una grande ne circonda una piccola, l'ordine può venire sbagliato: si divide la mesh.
- **Le doppie facce** si disegnano due volte, prima quelle dietro e poi quelle davanti.
- **La profondità** si confronta e non si scrive: un trasparente dietro un opaco non si vede, e non ne nasconde un altro.
- **Con la TAA** un trasparente non ha una velocity: la storia del pixel è quella della superficie dietro. Se la camera o un trasparente si è mosso, il pass scrive in una maschera quanto ogni pixel è coperto (`R8Unorm`, "Reactive mask"), e lì il frame nuovo pesa fino a 0,5 (`kReactiveWeight` in `taa.slang`). Sotto un vetro che si muove l'errore medio passa da 0,022 a 0,005, su un bianco che vale 1. A scena ferma la maschera non c'è, e la TAA lavora come sempre.
- **Con l'MSAA** il pass disegna a un campione per pixel, sull'immagine già risolta: i bordi dei trasparenti restano seghettati.
- **Le ombre.** La shadow map tratta i trasparenti come maschere, con soglia 0,5.
- **Non c'è:** la rifrazione e `KHR_materials_transmission`. Le viste del G-buffer non mostrano i trasparenti.
- **La prova:** `tests/render/TransparentTests.cpp` confronta i pixel con la formula e con la BRDF calcolata sulla CPU, con e senza cluster, e controlla l'ordine, le doppie facce, l'ombra, l'MSAA e la maschera della TAA.

### Costo dei trasparenti

Radeon "Lucienne", `release`, 1280×720, 31 dicembre 2026: migliore di tre prove alternate da 300 frame, camera ferma.

| Vista | Disegni | "Transparent" | Frame della GPU, senza e con |
| --- | --- | --- | --- |
| Stanza di prova, tavolo di vetro e bicchieri | 4 | 0,14 ms | 7,88 → 7,93 ms |
| Stanza di prova, tutta | 8 | 0,12 ms | 7,37 → 7,42 ms |
| Livello, davanti a una parete di vetro | 10 | 0,21 ms | 4,74 → 4,94 ms |
| Livello da 40 stanze e 1024 luci | 3 | 0,10 ms | 5,80 → 5,91 ms |
| Livello da 8 stanze e 1024 luci | 1 | 1,17 ms | 9,07 → 10,24 ms |

- Il costo segue i pixel coperti e le luci che arrivano a ognuno, come in "Lighting". L'ultima riga è il caso peggiore provato: un vetro che copre molti pixel in stanze piene di luci.
- Con la camera in movimento la maschera costa in più 0,04–0,06 ms in "TAA" e 0,01–0,03 in "Transparent" (misurato sui livelli).
- La CPU registra il pass in 0,005–0,016 ms.
- "GBuffer" e "Lighting" costano come prima.
- Sulla RTX 4060 è da misurare.

## L'esposizione e il tonemapping

Anche questi pass li usa il [`Renderer`](#il-frame-standard) da solo, alla fine del frame.

In `hdr` ci sono luminanze vere, in cd/m²: una parete la sera ne ha da qualche unità a qualche decina, il globo di una lampada centinaia o migliaia. Lo schermo mostra solo valori da 0 a 1. L'esposizione dice quale luminanza diventa bianca, la curva di tonemapping cosa succede a ciò che sta sopra.

```cpp
#include "kay/render/ExposurePass.h"
#include "kay/render/TonemapPass.h"

// Alla partenza, dopo il device.
kay::render::ExposurePassDesc exposureDesc;
exposureDesc.shader = *exposureSpirv;                    // bin/shaders/exposure.spv
exposureDesc.shaderPath = shaderFolder / "exposure.spv"; // per F5
std::optional<kay::render::ExposurePass> exposurePass =
    kay::render::ExposurePass::create(*device, exposureDesc);
kay::render::TonemapPassDesc tonemapDesc;
tonemapDesc.shader = *tonemapSpirv;                    // bin/shaders/tonemap.spv
tonemapDesc.shaderPath = shaderFolder / "tonemap.spv"; // per F5
tonemapDesc.outputFormat = device->backbufferFormat();
std::optional<kay::render::TonemapPass> tonemapPass =
    kay::render::TonemapPass::create(*device, tonemapDesc);

// A ogni frame, dopo i pass che scrivono in hdr.
kay::render::TonemapParams params;
params.tonemapper = settings.tonemapper;
params.dithering = settings.dithering;
params.sharpness = 0.0f; // dopo la TAA: settings.taa.sharpness
params.exposure = std::exp2(settings.exposure.compensation);
// L'esposizione automatica. Per una fissa: params.exposure *= kay::render::exposureFromEv100(ev100);
params.automaticExposure =
    exposurePass->addPass(graph, gbuffer.hdr, gbuffer.size, settings.exposure, renderView.deltaSeconds);
tonemapPass->addPass(graph, gbuffer.hdr, gbuffer.size, backbuffer, device->backbufferSize(), params);
```

### L'esposizione

Si misura in **EV100**, l'unità dei fotografi riferita a ISO 100: un EV in più vale per una scena due volte più luminosa, e dimezza l'immagine. La convenzione è quella di Lagarde e de Rousiers (*Moving Frostbite to PBR*, 2014): diventa bianca una luminanza di 1,2 × 2^EV100 cd/m², quindi `exposureFromEv100(ev100)`, il numero che moltiplica `hdr`, è 1 / (1,2 × 2^EV100).

Per orientarsi: un esterno in pieno sole sta attorno a 15, un ufficio a 7 o 8, una casa di sera tra 5 e 7, un paesaggio sotto la luna piena a −2.

| Modo | Da dove viene l'EV100 |
| --- | --- |
| `Automatic` (default) | Dal pass "Exposure", che misura l'immagine |
| `Camera` | Da apertura, tempo e ISO della camera ([scene](scene.md#lesposizione-della-camera)), con `RenderView::camera.ev100` |
| `Manual` | Da `ExposureSettings::ev100`: l'immagine non cambia mai da sola, come serve ai confronti |

La compensazione si somma in tutti e tre i modi, ed è una sola, nelle impostazioni.

### L'esposizione automatica

`ExposurePass` aggiunge il pass "Exposure", due compute shader in `shaders/exposure.slang`:

- il primo conta la luminanza di un pixel ogni quattro in un istogramma di 256 classi, larghe 0,1 EV;
- il secondo fa la media, senza i pixel più scuri e più chiari (`lowPercentile`, `highPercentile`), e cerca l'EV100 che la porta al **grigio medio**, il 18% del bianco (`kMiddleGray`). L'esposimetro di una macchina fotografica mira al 10% e lascia scura una stanza dalle pareti chiare. L'esposizione in uso si avvicina a quella chiesta alle velocità delle impostazioni, e resta sempre tra `minEv100` e `maxEv100`.

Cose da sapere:

- Il risultato resta in un buffer della GPU, da un frame all'altro, e "Tonemap" lo legge nello stesso frame: nessuna attesa della CPU e nessun frame di ritardo. La CPU ne riceve una copia `rhi::kFramesInFlight` frame dopo (`reading()`), per il pannello.
- Il primo frame non si adatta: parte subito dal valore che l'immagine chiede. Lo stesso dopo `reset()`, da chiamare quando la camera salta altrove o cambia scena. Il `Renderer` lo chiama da solo dopo i frame senza il pass.
- L'adattamento non dipende dagli fps: dieci passi da un centesimo di secondo portano dove porta uno da un decimo.
- Un'immagine tutta nera chiede l'esposizione più lunga permessa, `minEv100`. I pixel che non sono numeri contano come neri.
- La misura guarda l'immagine e non la scena: davanti a una parete bianca l'immagine si scurisce, davanti a una nera si schiarisce, come con una macchina fotografica in automatico.
- `addPass` si chiama una volta per frame, e solo per un grafo che poi si esegue. Il grafo conosce solo le texture: le barriere dei due buffer le registra il pass, con [`CommandList::bufferBarriers`](rhi.md#stati-delle-texture-e-barriere).

### Le curve

| `Tonemapper` | Che cosa fa |
| --- | --- |
| `PbrNeutral` (default) | Khronos PBR Neutral (2024). I colori dei materiali restano fedeli: fino a 0,8 toglie soltanto la luce che un dielettrico riflette di fronte, al massimo 0,04, uguale per i tre canali. Oltre, comprime le luci e le porta verso il bianco |
| `Aces` | ACES, nell'approssimazione di Stephen Hill: l'aspetto della pellicola, con più contrasto e colori meno saturi. A parità di esposizione è più scuro |
| `None` | Nessuna curva: ciò che supera 1 si taglia. Serve ai test e ai confronti |

Aggiungerne una vuol dire scrivere una funzione in `shaders/common/tonemap.slang`, il suo valore in `Tonemapper` e il riferimento in C++ in `tests/render/TonemapReference.h`.

### Il dithering

L'uscita ha 8 bit per canale: in una sfumatura scura i passi si vedono come bande. Con `dithering` il pass aggiunge a ogni pixel un rumore di mezzo passo al massimo, in più o in meno, prima della scrittura: le bande diventano una grana che l'occhio non vede. Il rumore (*interleaved gradient noise*, Jimenez 2014) è sempre lo stesso, quindi un'immagine ferma resta ferma. Un colore che cade esattamente su un passo non cambia.

### Lo sharpening

Dopo la [TAA](#lantialiasing-temporale) le texture fini sono un po' più morbide. Con `TonemapParams::sharpness` maggiore di 0 il pass "Tonemap" legge anche i 4 pixel vicini, sopra, sotto, a destra e a sinistra, e allontana il colore del pixel dalla loro media di `sharpness` volte la differenza; il risultato resta tra il più scuro e il più chiaro dei cinque, così attorno ai bordi non nascono aloni. Il valore viene riportato tra 0 e `TaaSettings::kMaxSharpness` (1). Il `Renderer` lo usa solo nei frame in cui la TAA ha girato, con `TaaSettings::sharpness` (0,25); a 0 il pass legge un solo pixel, come prima.

### L'unità dell'emissivo

glTF la fissa: un colore emissivo di 1 è una luminanza di 1 cd/m², e `KHR_materials_emissive_strength` la moltiplica. Molti file però sono fatti per programmi senza esposizione, dove 1 è il bianco dello schermo: accanto a luci in candele le loro lampade sembrano spente. `RenderSettings::emissiveScale` moltiplica tutto l'emissivo della scena. La sandbox usa 100 con `--scene`, tranne per i file con un materiale che usa quell'estensione, che le unità giuste le ha già; il globo opaco di una lampadina da 800 lumen ha davvero tra 800 e 2000 cd/m².

### Costo dell'esposizione e del tonemapping

Misurato il 15 dicembre 2026 sulla Radeon 610M, con la sandbox `release` e la stanza di prova, a 1280×720 senza vsync e senza pannello, mediana su 1200 frame:

| Pass | Costo |
| --- | --- |
| "Exposure" | 0,19 ms |
| "Exposure", immagine 3D al 50% | 0,10 ms |
| "Tonemap", PBR Neutral | 0,25 ms |
| "Tonemap", ACES | 0,35 ms |
| "Tonemap", nessuna curva | 0,22 ms |

- "Tonemap" scrive tutti i pixel dell'uscita, quindi non scende con la risoluzione dell'immagine 3D. Il pass "Output" che c'era prima, una copia e basta, costava 0,18 ms.
- "Exposure" conta un pixel ogni quattro: contarli tutti costava 0,54 ms e dava lo stesso EV100; farlo con le atomiche dirette sul buffer, senza la memoria del gruppo, 1,8.
- La CPU registra i due pass in 0,01 ms. I buffer sono pochi kilobyte.
- Sulla RTX 4060, con la stanza illuminata dalle sue lampade (build di M5.5): "Exposure" 0,016 ms a 1280×720 e 0,048 a 2560×1366; "Tonemap" 0,015 e 0,048 con PBR Neutral, 0,018 e 0,059 con ACES.
- Lo sharpening dopo la TAA (M6.5), sulla RTX 4060: "Tonemap" passa da 0,015 a 0,028 ms a 1280×720 e da 0,070 a 0,112 a 2560×1440. Sulla Radeon 610M da 0,26–0,28 a 0,53–0,55 ms a 1280×720.

## La vista del G-buffer

Anche questo pass lo usa il [`Renderer`](#il-frame-standard), quando `RenderSettings::gbufferView` sceglie una vista.

```cpp
#include "kay/render/GBufferViewPass.h"

// Alla partenza, dopo il device.
kay::render::GBufferViewPassDesc desc;
desc.shader = *viewSpirv;                             // bin/shaders/gbuffer_view.spv
desc.shaderPath = shaderFolder / "gbuffer_view.spv"; // per F5
std::optional<kay::render::GBufferViewPass> viewPass = kay::render::GBufferViewPass::create(*device, desc);

// A ogni frame, dopo il pass "GBuffer", con le stesse costanti del frame.
kay::render::GraphTexture shown = gbuffer.hdr;
if (settings.gbufferView != kay::render::GBufferView::Final)
{
    kay::render::GBufferViewParams params;
    params.view = settings.gbufferView;
    params.depthRange = settings.depthViewRange;
    params.ambientOcclusion = ambientOcclusion; // da AmbientOcclusionPass; non valida: la sua vista è bianca
    params.shadowMap = shadow.texture;          // da ShadowPass; non valida: la sua vista è bianca
    shown = viewPass->addPass(graph, gbuffer, constants, params);
}
// "Tonemap" mostra `shown` sull'uscita: con le impostazioni di default di TonemapParams, cioè così com'è
```

`addPass` aggiunge il pass "GBufferView", che legge i quattro target, l'occlusione ambientale, la shadow map e la velocity, se c'è, e disegna ciò che la vista chiede in un'immagine nuova del grafo, grande come il G-buffer e nel formato di `hdr`, e la restituisce: il programma la mostra al posto di `hdr`. Così la risoluzione ridotta, che stira l'immagine sull'uscita, e la cattura della sandbox funzionano come con l'immagine finale.

| Vista | Cosa si vede |
| --- | --- |
| `Albedo` | Il colore di base memorizzato |
| `MapOcclusion` | L'occlusione della mappa del materiale, in grigio: bianco dove non c'è. La stanza di prova non ha mappe di occlusione, quindi lì è tutta bianca |
| `AmbientOcclusion` | L'[occlusione ambientale](#locclusione-ambientale) calcolata e filtrata, in grigio: bianco dove niente copre la luce, e su ogni superficie se il pass è spento |
| `Normal` | La normale nel mondo: x, y e z da -1 a 1 come rosso, verde e blu da 0 a 1. Il pavimento (+Y) è verde, il soffitto viola |
| `Roughness` | La rugosità, in grigio |
| `Metallic` | Il metallo, in grigio |
| `Depth` | La distanza lungo l'asse della camera, in grigio: nero alla camera, bianco da `depthRange` metri in poi |
| `ShadowMap` | La [shadow map](#lombra-della-spot) stirata su tutta l'immagine: la distanza dalla luce lungo il suo asse, in grigio come `Depth`. Bianca dove la luce non vede nulla, e tutta bianca se nessuna luce fa ombra |
| `Velocity` | La [velocity](#il-jitter-e-la-velocity) in pixel per frame: x come rosso e y come verde attorno al grigio medio, pieni a `kVelocityViewPixels` (8) pixel. Ciò che sta fermo è grigio; a destra è più rosso, in basso più verde. Il `Renderer` la calcola apposta per questa vista |
| `MsaaEdges` | Con l'MSAA, in rosso i pixel sui bordi, di cui il pass "LightingEdges" calcola ogni campione ([L'antialiasing a campioni multipli](#lantialiasing-a-campioni-multipli)); altrove l'albedo a un decimo, nero dove non si è disegnato nulla. Senza MSAA non c'è rosso |
| `LightCount` | Quante luci calcola ogni pixel, con le direzionali: nero nessuna, blu 1, verde 4, giallo 16, rosso 64 o più. Si vedono i riquadri e le fette dei [cluster](#le-luci-per-cluster); senza di loro è un colore solo |
| `Lightmap` | La luce delle [lightmap](#le-lightmap) da sola, come se tutto fosse bianco, con l'esposizione e la curva dell'immagine finale. Nero dove non ci sono |

- I valori escono come lo schermo deve mostrarli: decodificati da sRGB, perché l'uscita sRGB li codifica, così una rugosità di 0,5 è grigio medio (128). L'albedo esce lineare, e lo schermo mostra il colore memorizzato. Per questo il `Renderer` mostra le viste senza esposizione, curva e dithering.
- Un texel per pixel, senza filtri: la normale ottaedrica non si può interpolare dove l'ottaedro si piega. Con l'MSAA ogni vista mostra il campione 0, che è anche quello della profondità risolta.
- La profondità torna distanza con il piano vicino della camera, preso dalle costanti del frame: con la Z invertita e il piano lontano all'infinito vale `nearPlane / depth`.
- Dove il pass "GBuffer" non ha disegnato nulla (profondità 0) ogni vista è nera, tranne la profondità, bianca.
- `extraUsage` aggiunge usi all'immagine, per esempio `CopySource` per rileggerla.

#### La vista delle lightmap

`LightmapUv` (`--view lightmap-uv`) la disegna un pass suo, "LightmapView" (`LightmapViewPass`), perché nel G-buffer le UV delle [lightmap](bake.md) non ci sono. Ridisegna le superfici opache con una scacchiera: un quadrato per texel, una tinta per oggetto (da `RenderInstance::id`), rosso scuro per le mesh senza layout. Dove i texel sono più piccoli dei pixel i quadrati sfumano nella loro media. Il pass sta nel grafo solo quando la vista è scelta: 0,97 ms nella stanza a 1280×720, sulla Radeon del Ryzen 3 5300U.
- Il pass esiste solo mentre una vista è scelta, quindi non ha un interruttore: sulla Radeon 610M costa 0,25–0,56 ms a 1280×720.

## Il disegno di debug

```cpp
#include "kay/render/DebugDraw.h"

kay::render::DebugDraw debugDraw; // del programma, accanto al Renderer

// Da qualunque punto del programma, anche da un altro thread, prima di addFrame.
debugDraw.box(instanceWorld, mesh.bounds, kay::render::kDebugGreen);           // per questo frame
debugDraw.arrow(point, point + normal * 0.3f, kay::render::kDebugRed, 2.0f);   // per due secondi
debugDraw.label(light.position, "Lamp_01", kay::render::kDebugYellow);

// A ogni frame: il Renderer prende le forme, disegna le linee e scarta quelle scadute.
renderer->addFrame(graph, output, renderView, gpuAssets, settings, &debugDraw);
kay::render::drawDebugLabels(debugDraw.labels(), renderView.camera); // dentro il frame di ImGui
imgui->addPass(graph, backbuffer);
```

- **Le forme** sono fatte di linee di un pixel, perché Vulkan non garantisce linee più larghe: `line`, `box` (anche portato da una matrice, come il box di una mesh dove l'istanza la mette), `sphere` (tre cerchi), `cone` (il cono di una spot), `arrow`, `frustum` (ciò che vede una camera, fino a una distanza, perché il piano lontano è all'infinito) e `label`, un testo accanto a un punto.
- **La durata:** con `seconds` a 0, il default, una forma c'è nel frame successivo e basta; per tenerla a schermo la si aggiunge a ogni frame. Con un valore più grande resta quei secondi, contati dal primo frame che la disegna con `RenderView::deltaSeconds`: serve per ciò che succede in un istante, come una collisione.
- **I colori** (`DebugColor`) sono quelli dello schermo, sRGB: né l'esposizione né la curva li cambiano. Ce ne sono sei già pronti (`kDebugWhite`, `kDebugRed`, `kDebugGreen`, `kDebugBlue`, `kDebugYellow`, `kDebugCyan`).
- **Thread:** un mutex protegge le forme aggiunte, e le linee di una forma restano insieme. Il `Renderer` le legge da un solo thread.
- **Limiti:** al massimo 262.144 linee (`kMaxLines`) e 4096 etichette (`kMaxLabels`). Oltre, quelle nuove si perdono, con un avviso nel log ogni volta che il limite si raggiunge.
- `clear()` toglie tutto, anche ciò che deve ancora durare.

### Il pass "DebugDraw"

`DebugDrawPass` copia le linee del frame in un buffer e le disegna in un'immagine sua, `Rgba8Srgb` grande come l'immagine 3D, pulita a nero trasparente. Usa la profondità del G-buffer senza scriverla: ciò che sta dietro una superficie non si vede. Le linee sono avvicinate alla camera dello 0,2% della loro distanza, 2 cm a 10 m, così gli spigoli di un box appoggiato a un muro non spariscono a metà. "Tonemap" poi sovrappone l'immagine a quella finale, dopo la curva e il dithering (`TonemapParams::overlay`): i colori restano quelli chiesti, anche sopra una vista del G-buffer e nella cattura.

- Il pass e la sua immagine esistono solo nei frame con delle linee: senza, il frame è identico byte per byte.
- L'interruttore "DebugDraw" del pannello lo spegne; le forme continuano ad arrivare e a scadere.
- Con la risoluzione ridotta le linee si stirano con l'immagine, e si allargano.

### Le etichette

`drawDebugLabels(labels, camera)` disegna i testi con ImGui, sei pixel a destra del loro punto, nella lista di disegno dello sfondo: le finestre di ImGui li coprono, le linee della scena no. Un punto dietro la camera, più vicino del suo piano vicino o molto fuori dall'immagine non ha etichetta. Va chiamata nel frame di ImGui, dopo `addFrame`, che porta le etichette al frame, e prima di `ImGuiRenderer::addPass`; senza l'interfaccia non si vedono. La sandbox la chiama solo mentre il pass "DebugDraw" è acceso, così l'interruttore del pannello spegne anche le etichette.

### Costo del disegno di debug

Misurato il 15 dicembre 2026 sulla RTX 4060, con la sandbox `release` e la stanza di prova, senza vsync e senza pannello, mediana su 1200 frame, con `--debug-draw boxes,lights`: i box delle 140 parti e le sei luci, circa 2300 linee.

| | 1280×720 | 2560×1440 |
| --- | --- | --- |
| "DebugDraw", GPU | 0,006–0,007 ms | 0,009–0,011 ms |
| "Tonemap", in più per l'immagine sovrapposta | 0,002 ms | 0,011–0,014 ms |
| CPU del frame, in più | 0,08–0,10 ms | 0,08–0,11 ms |

- Quasi tutto il tempo della CPU va nella sandbox, che a ogni frame calcola le forme: i cerchi delle sfere con seni e coseni, e i box. Il pass registra i suoi comandi in 0,006 ms.
- L'immagine del pass aggiunge 3,9 MiB di memoria video a 1280×720, solo nei frame con delle linee.
- Senza linee non c'è nulla da pagare: né il pass, né l'immagine, né la lettura in "Tonemap".
- Sulla Radeon 610M (16 dicembre 2026, 1280×720, dal divano): "DebugDraw" 0,058–0,068 ms, ma "Tonemap" 0,16–0,22 ms in più per l'immagine sovrapposta, e la CPU del frame 0,13–0,16 ms in più. Come ridurre la sovrapposizione è in [ottimizzazioni](../ottimizzazioni.md#la-sovrapposizione-del-disegno-di-debug).

## Scegliere con il puntatore

Serve a un programma in cui si clicca sugli oggetti, come l'[editor](editor.md).

```cpp
rendererDesc.picking = true; // alla creazione del Renderer

// Nel frame del clic, prima di addFrame: in pixel dell'immagine d'uscita, dall'angolo in alto a sinistra.
renderer->pick(position);
// In ogni frame: la risposta arriva una volta sola, rhi::kFramesInFlight frame dopo.
if (const std::optional<kay::render::PickResult> found = renderer->takePick())
{
    // found->id è il RenderInstance::id di ciò che si vede lì, o nullopt se non c'è niente;
    // found->position è il punto della sua superficie, nel mondo.
}
```

- I pass "Picking" e "PickingRead" stanno nel grafo solo nel frame del clic. Il primo disegna la scena in un'immagine di un pixel, con una proiezione stretta attorno a quel pixel, e al posto del colore scrive il numero dell'istanza; il secondo copia numero e profondità dove la CPU li legge.
- Il pass "GBuffer" non cambia: niente target in più, e con l'MSAA funziona allo stesso modo.
- Si scelgono anche i trasparenti, come un vetro. Non si sceglie ciò che la maschera alfa taglia via, né un trasparente del tutto invisibile.
- `RenderInstance::id` lo decide il programma, fino a `PickingPass::kMaxId` (circa 16 milioni). `game::fillRenderView` ci mette l'indice dell'entità.
- Due clic nello stesso frame: vale l'ultimo.
- **Costo**, sulla Radeon del Ryzen 3 5300U, con la vista 3D dell'editor a 955×635, due prove da 300 clic: "Picking" 0,005–0,013 ms nella stanza e meno di 0,001 nel livello di prova, "PickingRead" 0,004 e 0,007–0,013. Il frame del clic, tutto compreso, nella stanza dura come gli altri; nel livello di prova 0,7 ms in più sulla GPU (7,6–7,7 contro 6,9–7,0), e i due pass da soli non lo spiegano. Gli altri frame costano come prima. Da misurare sulla RTX 4060.

## RenderView

```cpp
#include "kay/render/RenderView.h"

kay::render::RenderView view; // tenuta tra un frame e l'altro: le liste conservano la memoria
// A ogni frame la riempie game::fillRenderView dalla scena; a mano si fa così:
view.clear();
view.camera.view = camera.viewMatrix();
view.camera.projection = camera.projectionMatrix(aspect);
view.camera.position = camera.position;
view.camera.nearPlane = camera.nearPlane;
view.camera.ev100 = camera.ev100();
view.instances.push_back(kay::render::RenderInstance{numeroDellaMesh, trasformazioneNelMondo});
view.background = sfondo; // dove non si disegna nulla: colore lineare, in cd/m²
view.deltaSeconds = secondi; // dal frame precedente: l'esposizione automatica si adatta con questo tempo
view.cameraCut = salto; // la camera è saltata altrove: la TAA riparte da zero
```

`render` non conosce [scene](scene.md): a ogni frame [game](game.md#la-copia-per-render) copia ciò che serve in una `RenderView`, fatta solo di dati semplici. Così il renderer si prova da solo, con viste costruite a mano, e in futuro potrà girare su un altro thread, su una copia della vista.

| Campo | Contenuto |
| --- | --- |
| `camera.view` | Dal mondo allo spazio della camera, che guarda lungo -Z |
| `camera.projection` | Dallo spazio della camera a quello di clip: Z invertita, piano lontano all'infinito |
| `camera.position` | Posizione della camera nel mondo, in metri |
| `camera.nearPlane` | Il piano vicino della proiezione, in metri (0,1 se non lo si dà): con lui la profondità torna distanza |
| `camera.ev100` | L'esposizione della camera, in EV100 (6 se non la si dà), per `ExposureMode::Camera` |
| `camera.previousClipFromWorld` | `projection * view` del frame prima, per la [velocity](#il-jitter-e-la-velocity); `nullopt`, il default, vuol dire come questo frame |
| `instances` | Le mesh da disegnare: per ciascuna `mesh`, il numero che il programma le ha dato (lo stesso dato alla scena), e `world`, la trasformazione dallo spazio della mesh al mondo. Un determinante negativo specchia la mesh e rende orarie le facce davanti. `previousWorld` è la trasformazione del frame prima, per la velocity: `nullopt`, il default, vuol dire come `world`. `id` è il numero che [`takePick`](#scegliere-con-il-puntatore) restituisce. `shadowOnly` segna un'istanza che la camera non può vedere ma la luce con l'ombra sì: finisce solo nella shadow map; `castsShadow` spento, al contrario, la toglie da lì. Il costruttore `RenderInstance{mesh, world}` o `{mesh, world, previousWorld}` li riempie |
| `lights` | Le luci nel mondo: `type` (`assets::LightType`), `position`, `direction` (lunga 1, verso cui la luce illumina), `color` (RGB lineare), `intensity` (candele, o lux per le direzionali), `range` (0: nessun limite), `innerConeAngle` e `outerConeAngle` per gli spot |
| `ambientLights` | Le luci che arrivano da tutte le parti a qualche istanza: `RenderInstance::ambientLight` ne dice il numero più 1, 0 per nessuna. Contano solo [con le lightmap](#la-luce-di-chi-non-ha-una-lightmap) |
| `background` | Il colore lineare dell'immagine dove non si disegna nulla, in cd/m²: il pass "GBuffer" ci pulisce `hdr`. `clear()` lo riporta a nero |
| `deltaSeconds` | I secondi passati dal frame precedente, per l'adattamento dell'esposizione automatica. 0, il valore dopo `clear()`, la tiene ferma |
| `cameraCut` | Vero nel frame in cui la camera salta altrove o la scena cambia: la [TAA](#lantialiasing-temporale) dimentica la storia, che mostra un'altra inquadratura. Quel frame lascia vuoto `camera.previousClipFromWorld`. `clear()` lo riporta a falso |

`clear()` svuota le liste senza liberarne la memoria. Il pass "GBuffer" disegna le istanze della `RenderView`, con le mesh e i materiali di `GpuAssets`; il pass "Lighting" usa le prime 1024 luci.

## Regole

- Il grafo si riempie e si esegue dal thread principale, come `rhi`.
- Gli errori di chi dichiara sono assert:
  - leggere una temporanea, o caricarla con `Load`, prima che un pass l'abbia scritta;
  - la stessa texture due volte nello stesso pass;
  - più di 8 attachment di colore (`rhi::kMaxColorTargets`), o un secondo attachment di profondità;
  - una temporanea di profondità come attachment di colore, o il contrario;
  - una `GraphTexture` di prima di `clear()`;
  - la stessa texture importata due volte nello stesso grafo, o in uno stato diverso da quello dichiarato.
- Dentro la funzione di un pass con attachment non si aprono altri rendering e non si registrano barriere (`rhi` lo vieta dentro un rendering): i lavori di tipo diverso vanno in pass diversi.
- Al massimo 64 timer per frame (`rhi::kMaxGpuTimers`), contando quelli dei pass, e 64 marcatori (`rhi::kMaxGpuMarkers`): quindi al massimo 64 pass.

## Pass della v0.1

| # | Pass | Scrive |
| --- | --- | --- |
| 1 | Ombra di una luce spot | profondità `D32`, 2048×2048 |
| 2 | G-buffer, con 2, 4 o 8 campioni per pixel quando l'MSAA è acceso | albedo, normale, materiale, profondità; `velocity` con la TAA |
| 3 | Occlusione ambientale (GTAO) e il suo filtro | `ambientOcclusion` |
| 4 | Illuminazione deferred, fino a 1024 luci; prima, il pass che elenca quelle di ogni blocco della vista | si somma a `hdr` |
| 4b | Trasparenti, dal più lontano al più vicino (M9.4) | si fondono con `hdr` |
| 5 | TAA, l'antialiasing di default | un'immagine della storia, che prende il posto di `hdr` |
| 6 | Esposizione e tonemapping | swapchain |
| 6b | FXAA o SMAA, quando uno dei due è scelto: il pass 6 scrive allora un'immagine intermedia | swapchain |
| 7 | Interfaccia di debug (ImGui) | swapchain |

Oggi esistono il pass 1, "Shadow" (M6.3, nel grafo subito dopo il pass 2), il pass 2, "GBuffer" (M4.3, con il frustum culling da M6.1 e la velocity da M6.4), il pass 3, "AmbientOcclusion" e "AmbientOcclusionFilter" (M5.3), il pass 4, "Lighting" (M5.2, con "LightingEdges" per l'MSAA da M6.6 e "LightClusters" prima di lui da M9.3), il 4b, "Transparent" (M9.4), il pass 5, "TAA" (M6.5), il pass 6, "Exposure" e "Tonemap" (M5.4, con lo sharpening dopo la TAA da M6.5), e il pass 7, "ImGui" (M3.3). Con l'MSAA (M6.6) il pass 2 disegna con 2, 4 o 8 campioni e il 5 non c'è. Il pass di debug "GBufferView" (M4.4), quando una vista è scelta, prende il posto del 5 e dà a "Tonemap" la sua immagine al posto di `hdr`; "DebugDraw" (M6.2), solo per lo sviluppo, sta subito prima di "Tonemap". Da M5.1 i pass dall'1 al 6 li aggiunge il [`Renderer`](#il-frame-standard), man mano che arrivano; il 7 lo aggiunge il programma. Il renderer è deferred fin da subito, anche se per poche luci basterebbe un forward: passarci dopo vorrebbe dire riscrivere materiali e luci. Ogni pass ha un costo in millisecondi visibile a schermo, nel pannello di debug, e si può spegnere: il `Renderer` lo dichiara in `RenderSettings` (`declarePasses`) e chiede `isPassEnabled` prima di aggiungerlo.

## Le immagini di riferimento

Venti immagini salvate in `tests/render/references/` dicono che aspetto deve avere ciò che l'engine disegna. Tre casi di test (`tests/render/ReferenceImageTests.cpp`) le ridisegnano e le confrontano: chi cambia uno shader e sposta l'immagine se ne accorge anche se nessun altro test lo guarda.

- **Che cosa c'è:** la griglia di sfere con i suoi materiali (colore, normali, rugosità, metallo); una stanza del livello di prova con ogni antialiasing e ogni upscaler; la stessa stanza nelle altre viste del G-buffer (occlusione, profondità, shadow map, velocity, bordi dell'MSAA, numero di luci). Le lightmap le guardano altri test, con la [scena di Cornell](bake.md).
- **Come si confrontano:** con NVIDIA FLIP, che dà a ogni pixel un errore da 0 a 1 secondo quanto l'occhio vede la differenza passando da un'immagine all'altra.
- **Su quale GPU:** le immagini salvate vengono da llvmpipe, che le ripete uguali al bit, e lì la soglia è strettissima: se ne accorge anche con la nitidezza aumentata del 30%, che a occhio quasi non si nota. Su una GPU vera gli arrotondamenti cambiano, e la soglia è larga: lì il test vede solo ciò che cambia davvero l'aspetto.

**Quando un test fallisce,** il log dice in quale cartella guardare (`build/<preset>/test-images/`): c'è l'immagine nuova e la mappa delle differenze, nera dove non ce ne sono e gialla dove sono più grandi. Se il cambiamento è voluto, si rifanno le immagini e si guarda con git che cosa è cambiato prima del commit:

```sh
KAY_UPDATE_REFERENCES=1 KAY_GPU=llvmpipe ./build/release/bin/kay-tests --test-case="render: the saved*"
```

Per aggiungere un'immagine basta una chiamata a `checkImage` o a `checkView` con un nome nuovo, poi lo stesso comando.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Preset di qualità | M17.3 (v0.4) | Oggi ogni impostazione si sceglie da sola |
| Streaming delle lightmap e dei riflessi | Se un livello grande lo chiede | Oggi restano sulla GPU per intero: 27 MiB nella stanza |
| Aliasing della memoria delle temporanee | Quando la memoria lo chiede | Due temporanee che non servono mai insieme potrebbero condividere la memoria; conta sulla Radeon 610M |
| Riordino dei pass, async compute | Dopo la v0.1 | Oggi i pass girano nell'ordine di dichiarazione, su una sola coda |
| Texture temporanee con mipmap, buffer temporanei | Quando un pass li chiede | Oggi le temporanee sono texture 2D con un livello; i buffer si creano fuori dal grafo |
| Profondità in sola lettura, letture solo nel fragment shader | Quando un pass li chiede | Servono stati più fini in `rhi` |
| ImGui: appunti del sistema | Quando servono | Oggi si copia e incolla solo dentro ImGui; vanno collegati a quelli di SDL in [platform](platform.md) |
| ImGui: aggiornamenti parziali delle texture | Se le misure lo chiedono | Oggi si ricarica tutto l'atlante e la CPU aspetta la GPU; basterebbe copiare il rettangolo cambiato, con un buffer per frame |
| ImGui: temporanee del grafo in `ImGui::Image` | Quando servirà vedere un target accanto all'immagine, per esempio nell'editor | Serve un modo per dire al grafo che il pass "ImGui" legge quella texture. In M4.4 la vista del G-buffer ha preso un'altra strada: un'immagine a schermo intero al posto di quella finale |
| Aloni delle luci (bloom), correzione del colore con una LUT, vignettatura | M33 (v0.8, proposta) | Oggi una lampada forte è bianca e basta, senza alone |
| Uscita HDR | Quando serve | Oggi l'uscita è sRGB a 8 bit; su uno schermo HDR la curva dovrebbe arrivare oltre il bianco |
| Scartare ciò che è nascosto dietro altro | Culling sulla GPU in M24 (v0.5, proposta) | Oggi si scarta ciò che è fuori dall'inquadratura e, in un livello con le celle, ciò che sta nelle stanze che non si vedono (M9.2) |
| Mesh con meno triangoli da lontano (livelli di dettaglio) | Da decidere con M8.2 | Dalla vista iniziale della stanza l'82% dei triangoli inquadrati è più piccolo di un pixel a 1280×720: è l'[ottimizzazione](../ottimizzazioni.md#livelli-di-dettaglio-delle-mesh) che rende di più |
| Ciò che si muove nei riflessi | Riflessi dello schermo, M32 (proposta) | Le [sonde](#i-riflessi-della-stanza) mostrano la stanza vuota, e una sola parallasse per scatola |
| Occlusione ambientale più pulita e più economica | Accumulo nel tempo con la TAA (M32.1) | Oggi lo schema delle fette è fermo e ogni frame parte da zero: con la TAA gli stessi punti, spalmati su più frame, danno meno rumore. Non c'è una piramide della profondità, che chiede temporanee con mipmap, né una correzione per gli oggetti sottili |
| Antialiasing | Uno SMAA nostro, dopo le tappe | Oggi ci sono la TAA (M6.5), il default, l'MSAA (M6.6), FXAA (M16.1), SMAA (M16.2) e l'SSAA (M16.3), che si combina con gli altri; con `AntiAliasing::None` i bordi sono seghettati. Ogni tecnica entra nel selettore `RenderSettings::antiAliasing` quando arriva. Con l'MSAA i bordi dei trasparenti restano seghettati: un target a più campioni solo se le immagini lo chiedono |
| TAA più nitida e più stabile | Se gli occhi o le misure lo chiedono; l'upscaling temporale in M17 | Oggi la storia si riporta entro media ± deviazione dei 3×3 pixel attorno: le texture fini restano un po' morbide e un oggetto più sottile di un pixel può sfarfallare. I trasparenti, che non hanno velocity, passano da una maschera (M9.4); le particelle useranno la stessa |
| Rifrazione (`KHR_materials_transmission`) e trasparenza indipendente dall'ordine | Se il gioco le chiede | Oggi un vetro lascia vedere dritto ciò che c'è dietro, e l'ordine è per mesh |
| ImGui: forme del cursore, gamepad, composizione del testo (IME) | Quando servono | ImGui le supporta, il renderer non ancora |
| Pool più furbo | Se le misure lo chiedono | Un grafo eseguito di rado (per esempio una sonda ogni 10 frame) perde le sue texture dopo 3 esecuzioni di altri grafi, e le ricrea |

Cosa si potrebbe rendere più veloce, con le misure e le soluzioni possibili, è in [ottimizzazioni](../ottimizzazioni.md).

## Quando arriva

| Tappa | Contenuto | Fatto quando |
| --- | --- | --- |
| M2 | Ancora niente: il cubo con texture si disegna direttamente con `rhi` | fatto |
| M3 | Render graph (M3.2), tempi GPU (M3.1, in `rhi`), ImGui (M3.3), pannello di debug e impostazioni (M3.4), limite agli fps (M3.5), ricompilazione degli shader con F5 (M3.6, in `rhi` e nella sandbox) | fatto |
| M4 | `RenderView` (M4.2), mesh e materiali sulla GPU e G-buffer (M4.3), ispezione dei target (M4.4) | fatto |
| M5 | `Renderer` e costanti del frame (M5.1), illuminazione con la BRDF di glTF (M5.2), occlusione ambientale (GTAO, M5.3), esposizione e tonemapping (M5.4), griglia di sfere e luci della stanza (M5.5) | fatto |
| M6 | Frustum culling (M6.1, fatto), disegno di debug (M6.2, fatto), ombra spot (M6.3, fatta), jitter e velocity (M6.4, fatti), antialiasing (TAA in M6.5 e MSAA in M6.6, fatti) | Da un clone pulito si compila e si esplora la stanza: v0.1 |
| M9 | Celle e portali (M9.1 e M9.2, in [scene](scene.md)), luci per cluster (M9.3) e pass dei trasparenti (M9.4) | fatto |
| v0.3 | Livelli (M12), lightmap (M14) e sonde (M15), calcolate da [bake](bake.md); streaming delle texture (M15.3) | fatto |
| v0.4 | FXAA, SMAA, SSAA e risoluzione dinamica (M16), upscaler e preset (M17), test di prestazioni e a immagini (M19) | La stanza gira a 60 fps a 1440p su una RTX 4060 |
| v0.5–v1.0 *(proposta)* | Fase 2: culling sulla GPU (M24), ombre in cache e di contatto, subsurface scattering (M28), GTAO completo, SSR e luci ad area (M32), nebbia volumetrica e post-processing (M33). Fase 3: particelle GPU (M36) | Un livello intero a 1440p nativi sta nel budget |
