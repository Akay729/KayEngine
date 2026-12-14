# KayEngine

KayEngine è un engine grafico open source, con licenza MIT, per giochi ambientati quasi interamente al chiuso. L'obiettivo è una resa al livello di Frostbite in *Star Wars Battlefront II* (2017) e di Fox Engine in *MGS V: The Phantom Pain* (2015), a 60 fps stabili, con illuminazione precalcolata e senza ray tracing a runtime.

> **Stato: tappe M1, M2, M3 e M4 completate** (aggiornato al 14 dicembre 2026). Oltre alle basi (build, log, finestra, input, compilazione degli shader, test), l'engine crea il device Vulkan con la validation, la swapchain e due frame in volo; gestisce la memoria della GPU, i buffer e le texture bindless; crea pipeline, con una cache su disco, e disegna attraverso un render graph che misura i millisecondi di ogni pass sulla CPU e sulla GPU. Carica scene glTF (`assets::loadGltf`), ne fa una `scene::Scene` e a ogni frame una `render::RenderView`, che il pass "GBuffer" disegna con i materiali PBR nel G-buffer; ogni target del G-buffer si può guardare a schermo. La sandbox esplora con mouse e tastiera una stanza di prova scaricabile (un soggiorno CC0 da 1,15 milioni di triangoli) o un cubo con texture, con un pannello di debug fatto con Dear ImGui: tempi di ogni pass, vsync, limite agli fps, anisotropia, risoluzione e target da mostrare cambiano mentre gira; F5 ricompila gli shader senza riavviarla. M1, M2 e M3 fino al limite agli fps sono provate su RTX 4060 (NVIDIA), Radeon 610M (RADV) e llvmpipe; F5 e M4 per ora sulla Radeon 610M e su llvmpipe. M4 sta sul branch `m4`, non ancora unito a `main`. La prossima tappa è M5: luci, PBR, esposizione e tonemapping. Lo stato dettagliato, con ciò che resta da verificare, è in [ARCHITECTURE.md §9](ARCHITECTURE.md#9-stato).

## Obiettivi tecnici

Le scelte operative, con versioni e motivi, sono in [ARCHITECTURE.md](ARCHITECTURE.md).

| Aspetto | Scelta |
| --- | --- |
| Linguaggio | C++20 |
| API grafica | Vulkan 1.3 o superiore, shader in Slang; Direct3D 12 solo se servirà per una piattaforma specifica |
| Piattaforme | PC e console della generazione attuale |
| Prestazioni | 60 fps (16,6 ms per frame) a 1440p nativi, senza upscaler, su una RTX 4060 |
| Hardware minimo | Deve girare anche su macchine vecchie o deboli: GPU dedicate da NVIDIA GTX 10 in su, GPU integrate come la Radeon 610M, CPU della classe Ryzen 7 2700 o Ryzen 5 7520U ([dettagli](ARCHITECTURE.md#requisiti-minimi)) |
| Renderer | Deferred con luci clustered; forward per i trasparenti |
| Illuminazione | Lightmap e sonde, calcolate nell'editor da un path tracer su GPU |

KayEngine vuole essere molto più leggero degli engine generalisti: niente costi senza un motivo misurabile. Una tecnica entra nell'engine solo se:

1. ha un costo misurabile in millisecondi sulla GPU di riferimento;
2. ha una versione di qualità più bassa per l'hardware debole;
3. si può spegnere senza rompere il resto del frame.

## Pipeline di rendering

Questa è la pipeline finale; la prima release ne usa una [versione ridotta](ARCHITECTURE.md#5-rendering-della-v01). I passi di un frame, in ordine:

1. Culling per stanze sulla CPU (portali e celle)
2. Culling GPU sui meshlet (frustum e Hi-Z)
3. Depth pre-pass e velocity
4. Shadow map in cache
5. G-buffer
6. **Illuminazione deferred**: lightmap, sonde, luci dinamiche e riflessi
7. Trasparenti e particelle (forward)
8. TAA
9. Post-processing in HDR
10. Tonemapping e LUT
11. UI e presentazione

Clustering delle luci, GTAO con ombre di contatto, nebbia volumetrica e SSR stocastico girano in async compute: partono dopo il depth pre-pass e confluiscono nel passo 6.

## Moduli previsti

| Modulo | Responsabilità | Dipende da |
| --- | --- | --- |
| `core` | log, assert, handle, file, tempo | nessuno |
| `platform` | finestra, input | `core` |
| `rhi` | astrazione Vulkan, bindless | `core`, `platform` |
| `assets` | importazione di modelli e immagini | `core` |
| `scene` | trasformazioni, istanze, luci, camera | `core` |
| `render` | render graph, pass, materiali, interfaccia ImGui, impostazioni e pannello di debug | `core`, `platform`, `rhi`, `assets` |
| `bake` | lightmap, sonde, riflessi (dopo la v0.1) | `render`, `scene` |
| `editor` | strumenti (dopo la v0.1) | tutti |

Un modulo può dipendere solo da quelli che lo precedono nella tabella.

## Roadmap

Le fasi non hanno date: ognuna si chiude quando raggiunge il suo criterio di uscita, e solo allora inizia la successiva.

| Fase | Contenuto | Criterio di uscita |
| --- | --- | --- |
| 1 · Base | RHI Vulkan bindless, render graph, PBR e camera fisica, portali e celle, baker delle lightmap, sonde di irradianza e riflessi, luci clustered, TAA e risoluzione dinamica | Una stanza di prova con luce precalcolata gira a 60 fps a 1440p nativi su GPU media |
| 2 · Qualità | Culling GPU sui meshlet, ombre in cache e di contatto, SSR stocastico, GTAO, luci ad area, nebbia volumetrica, post-processing e DOF, subsurface scattering | Un livello intero a 1440p nativi sta nel budget, con ogni pass misurato |
| 3 · Rifinitura | Particelle GPU, lens flare, preset per GPU deboli, upscaler; virtual texturing e ray tracing su PC sono opzionali | Prestazioni verificate su tutte le piattaforme |

### Prima release (v0.1)

Una stanza caricata da glTF, esplorabile con una camera libera, con materiali PBR, luci dinamiche e un'ombra. È il primo passo della fase 1, diviso in [sette tappe](ARCHITECTURE.md#6-tappe-della-v01).

- [x] Scegliere lo stack e scrivere `ARCHITECTURE.md`
- [x] Scegliere la GPU di riferimento (RTX 4060)
- [x] M0: progetto CMake, finestra, compilazione degli shader
- [x] M1: device Vulkan, swapchain, frame in volo
- [x] M2: buffer, texture, bindless, pipeline, camera
- [x] M3: render graph, tempi della GPU, ImGui, pannello di debug, limite agli fps, F5
- [x] M4: caricamento glTF, `scene`, G-buffer, ispezione dei target, stanza di prova
- [ ] M5: PBR, luci, esposizione, tonemapping
- [ ] M6: ombra spot, frustum culling, istruzioni di build: **v0.1**

## Compilare

Servono Linux (provato su Fedora 44, con GPU NVIDIA, AMD e llvmpipe) o Windows (non ancora provato), un compilatore C++20, CMake 3.28 o superiore, Ninja, SDL3, Slang 2026.24 e un driver Vulkan 1.3. Su Fedora:

```sh
sudo dnf install gcc-c++ cmake ninja-build SDL3-devel spirv-tools vulkan-loader vulkan-validation-layers
```

Per lavorare sul progetto (formattazione, RenderDoc, sanitizer) servono altri pacchetti: il comando completo è in [ARCHITECTURE.md](ARCHITECTURE.md#preparare-la-macchina-fedora).

`slangc` si scarica dalle [release di Slang](https://github.com/shader-slang/slang/releases): le istruzioni sono in [ARCHITECTURE.md](ARCHITECTURE.md#preparare-la-macchina-fedora). CMake lo cerca nel `PATH`, in `$SLANG_ROOT/bin`, `$VULKAN_SDK/bin` e `~/.local/opt/slang/bin`. Se SDL3 non è installato, CMake lo scarica e lo compila da solo. Gli header Vulkan, volk, vk-bootstrap, Vulkan Memory Allocator, stb_image, cgltf, GLM e Dear ImGui vengono sempre scaricati alla versione fissata: il Vulkan SDK non serve.

I test creano un device Vulkan e aprono le finestre con il driver `offscreen` di SDL, quindi non serve un display: basta anche un driver software come llvmpipe di Mesa. Nelle build Debug la validation è attiva, e ogni suo messaggio fa fallire test e sandbox.

```sh
cmake --workflow --preset debug              # configura, compila e lancia i test
./build/debug/bin/kay-sandbox                # apre la sandbox: tasto destro e W A S D per muoversi, F1 per il pannello, F5 per ricompilare gli shader, Esc per uscire
```

La sandbox accetta `--frames N`, per uscire da sola dopo N frame e scrivere nel log le statistiche dei tempi per frame, della CPU, della GPU e di ogni pass, `--no-vsync`, `--fps-limit N|display`, che limita gli fps a N o alla frequenza del monitor, `--no-interface`, che parte con il pannello di debug nascosto, e `--resolution PERCENT`, che disegna l'immagine 3D a una frazione della finestra; `--help` elenca le opzioni. Il titolo della finestra mostra gli fps, quelli possibili senza il vsync e i millisecondi di CPU e GPU; il pannello di debug, in alto a sinistra, anche i tempi di ogni pass, e cambia vsync, limite agli fps, anisotropia e risoluzione mentre la sandbox gira. Dopo aver modificato uno shader in `shaders/`, F5 lo ricompila con CMake e la sandbox lo usa dal frame successivo; se il compilatore trova errori, li mostra nel pannello e le pipeline restano quelle di prima. Su KDE Plasma, mentre Discord o un altro programma condivide lo schermo, con il vsync la sandbox può scendere a 20–30 fps: in quel caso si spegne il vsync e si mette il limite agli fps su "Display" dal pannello, oppure si parte con `--no-vsync --fps-limit display` ([dettagli](Docs/Moduli/sandbox.md#vsync-e-cattura-dello-schermo)).

### La stanza di prova

La stanza di prova, la "Shapespark example room" (CC0 1.0, 63 MB), non sta nel repository: si scarica una volta, dalla fonte, con lo SHA256 controllato, poi la build la copia accanto alla sandbox. Fonte, licenza e contenuto sono in [content/scenes/README.md](content/scenes/README.md).

```sh
cmake -P content/scenes/download.cmake       # scarica la stanza in content/scenes/; se la connessione cade, riprende da dove era
cmake --build --preset release               # la copia in build/release/bin/content/scenes/
./build/release/bin/kay-sandbox --scene shapespark-example-room.glb
```

`--scene` accetta anche il percorso di un altro file `.gltf` o `.glb`. Il pannello di debug ("View") o `--view NAME` mostrano al posto dell'immagine un target del G-buffer: `albedo`, `occlusion`, `normal`, `roughness`, `metallic` o `depth`. `--capture FILE` scrive l'immagine 3D dell'ultimo frame in un file PPM, per confrontare macchine e versioni anche senza display.

Sono disponibili i preset `debug`, `profile` (ottimizzato, con simboli di debug) e `release`. Le build finiscono in `build/<preset>/`.

## Licenza

Il codice è distribuito con licenza [MIT](LICENSE).

## Documentazione

- [ARCHITECTURE.md](ARCHITECTURE.md): stack, moduli, fondamenta Vulkan, tappe e decisioni prese
- [TODO.md](TODO.md): piano dettagliato delle tappe M2, M3 e M4, una sotto-tappa per sessione
- [content/scenes/README.md](content/scenes/README.md): le scene di prova, con fonte e licenza
- [CLAUDE.md](CLAUDE.md): comandi e convenzioni del codice, per chi lavora sul progetto con Claude Code

Il documento di ricerca *Engine grafico: tecnologie Frostbite e Fox Engine* contiene l'analisi dei due engine, le tecniche scelte e scartate con i motivi e le fonti. Non fa parte del repository.
