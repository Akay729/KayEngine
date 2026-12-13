# render

> **Stato: assente.** Non c'è ancora codice: oggi la sandbox disegna il cubo direttamente con la `CommandList` di [rhi](rhi.md). Il modulo nasce in M3.2 con il render graph.

| | |
| --- | --- |
| Target CMake | `kay::render` (previsto) |
| Dipende da | `core`, `rhi`, `assets` |

## Cosa dovrà fare

Trasformare ciò che il programma vuole vedere in un'immagine. A ogni frame riceve una `RenderView` (camera, istanze, luci) e non conosce [scene](scene.md).

### Render graph

Ogni pass dichiara cosa legge e cosa scrive. Il grafo calcola le barriere, gestisce le risorse temporanee e misura il tempo GPU di ogni pass. Un'idea dell'interfaccia, ancora da definire:

```cpp
graph.addPass("Lighting")
    .read(gbufferAlbedo).read(gbufferNormal).read(gbufferMaterial)
    .read(depth).read(shadowMap)
    .colorAttachment(hdr, LoadOp::Load)
    .execute([&](CommandList& cmd) { /* ... */ });
```

Nella prima versione i pass girano nell'ordine in cui sono dichiarati. Aliasing della memoria, riordino e async compute si aggiungeranno dopo, dietro la stessa interfaccia.

### Pass della v0.1

| # | Pass | Scrive |
| --- | --- | --- |
| 1 | Ombra di una luce spot | profondità `D32`, 2048×2048 |
| 2 | G-buffer | albedo, normale, materiale, profondità |
| 3 | Illuminazione deferred, fino a 32 luci | `hdr` |
| 4 | Esposizione e tonemapping | swapchain |
| 5 | Interfaccia di debug (ImGui) | swapchain |

Il renderer è deferred fin da subito, anche se per poche luci basterebbe un forward: passarci dopo vorrebbe dire riscrivere materiali e luci. Ogni pass ha un costo in millisecondi visibile a schermo, e si può spegnere.

## Cosa c'è già

- In [rhi](rhi.md): la `CommandList` con transizioni, rendering, pipeline grafiche e compute, e i timer della GPU (`beginTimer`, `endTimer`) che il grafo metterà intorno a ogni pass. I tempi arrivano con `Device::frameTimings`.
- `shaders/fullscreen.slang`, il triangolo a schermo intero che diventerà il pass di tonemapping (vedi [shader](shader.md)).

## Quando arriva

| Tappa | Contenuto | Fatto quando |
| --- | --- | --- |
| M2 | Ancora niente: il cubo con texture si disegna direttamente con `rhi` | |
| M3 | Render graph, tempi GPU, ImGui | Il cubo passa dal grafo e i ms di ogni pass sono a schermo |
| M4 | G-buffer | La stanza è visibile e ogni target si può ispezionare a schermo |
| M5 | PBR, luci, esposizione, tonemapping | Una griglia di sfere con rugosità e metallo variabili è corretta |
| M6 | Ombra spot, frustum culling | Da un clone pulito si compila e si esplora la stanza: v0.1 |
| v0.2 | Luci clustered, portali e celle | |
| v0.3 | Lightmap e sonde, calcolate da [bake](bake.md) | |
| v0.4 | TAA, velocity buffer, risoluzione dinamica | La stanza gira a 60 fps a 1440p su una RTX 4060 |
