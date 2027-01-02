# KayEngine

KayEngine è un engine grafico open source, con licenza MIT, per giochi ambientati quasi interamente al chiuso. L'obiettivo è una resa al livello di Frostbite in *Star Wars Battlefront II* (2017) e di Fox Engine in *MGS V: The Phantom Pain* (2015), a 60 fps stabili, con illuminazione precalcolata e senza ray tracing a runtime.

> **Stato: v0.2.0, tappe da M1 a M11 completate** (aggiornato al 1º gennaio 2027). Oltre alle basi (build, log, finestra, input, compilazione degli shader, test), l'engine crea il device Vulkan con la validation, la swapchain e due frame in volo; gestisce la memoria della GPU, i buffer e le texture bindless; crea pipeline, con una cache su disco, e disegna attraverso un render graph che misura i millisecondi di ogni pass sulla CPU e sulla GPU. Carica scene glTF, preparate prima da un cooker (`kay-cook`) o lette direttamente, ne fa una `scene::Scene` e a ogni frame una `render::RenderView`, da cui il `render::Renderer` costruisce il frame: il frustum culling lascia fuori ciò che la camera non può vedere, il pass "GBuffer" disegna il resto con i materiali PBR nel G-buffer, due pass calcolano l'occlusione ambientale (GTAO), il pass "Lighting" la illumina con le sue luci (fino a 1024: ogni pixel calcola solo quelle che gli arrivano) e una luce ambiente uniforme, con la BRDF della specifica glTF e l'ombra di una spot, il pass "Transparent" disegna sopra i vetri, la TAA fonde ogni frame con quelli prima e toglie i bordi a scalini, o in alternativa l'MSAA li toglie con 2, 4 o 8 campioni per pixel, un'esposizione automatica si adatta alla scena e il tonemapping la porta sullo schermo, e ogni target del G-buffer si può guardare a schermo. La sandbox esplora con mouse e tastiera, o con un gamepad, una stanza di prova scaricabile (un soggiorno CC0 da 1,15 milioni di triangoli), illuminata dalle sue lampade, una griglia di sfere per controllare i materiali o un cubo con texture. Le luci si cambiano da una finestra e si salvano in un file accanto alla scena. C'è un pannello di debug fatto con Dear ImGui: tempi di ogni pass, parti delle mesh disegnate e scartate, numero delle luci; vsync, limite agli fps, anisotropia, risoluzione, target da mostrare, antialiasing, frustum culling, luce ambiente, occlusione ambientale, esposizione e tonemapping cambiano mentre gira; F5 ricompila gli shader senza riavviarla. M1–M5 sono provate su RTX 4060 (NVIDIA), Radeon 610M (RADV) e llvmpipe; F5, sulla RTX 4060, solo dai test. M6, che chiude la v0.1, ha portato il frustum culling (M6.1), il disegno di debug (M6.2), l'ombra della spot (M6.3), il jitter con la velocity (M6.4) e la TAA (M6.5), provati su RTX 4060, Radeon 610M e llvmpipe, l'MSAA (M6.6), provato sulla Radeon 610M e su llvmpipe, e le istruzioni di build qui sotto, eseguite alla lettera in un container Fedora 44 vuoto, con la versione (`--version`), il log su file e le licenze delle dipendenze accanto ai programmi (M6.7). Sulla Radeon 610M la stanza gira a 1280×720 a 66 fps con la TAA e a 44 con l'MSAA a 4 campioni; a 1920×1080 ne faceva circa 29, e con M7.0 circa 40. M7, che chiude la v0.1.1, ha portato il job system, il caricamento delle immagini su più thread, il profiler Tracy, la memoria divisa per categorie e un frame che non alloca, le variabili dell'engine con una console (F2), lo stack nel log dopo un assert o un crash, i marcatori che dicono dove si è fermata la GPU, e la registrazione dei disegni su più thread. M8, che chiude la v0.1.2, ha portato i contenuti preparati da `kay-cook` (texture compresse, mesh ottimizzate con livelli di dettaglio), i pacchetti, il caricamento mentre i frame vanno avanti e la ricarica a caldo: una texture salvata si vede nella sandbox dopo un paio di secondi. Sulla macchina di prova la stanza è pronta in 0,16 s dall'avvio invece di 0,67, con il 19% di memoria video in meno. M9, che chiude la v0.1.3, ha portato un livello di fantascienza generato da uno script, il culling attraverso le porte, fino a 1024 luci e i materiali trasparenti. M10, la prima metà della v0.2, ha portato un ECS, il gioco a passo fisso, le azioni da tastiera, mouse e gamepad, la fisica con Jolt e un personaggio in prima e in terza persona: nella stanza e nel livello si cammina, e si spingono sedie e casse. M11, che chiude la v0.2, ha portato il suono, sopra miniaudio: eventi descritti in un file, sei bus, voci virtuali, la direzione da cui arriva un suono, la musica decodificata mentre suona, e i suoni di passi, urti e macchine. Da M7.3 in poi è provata su una Radeon integrata "Lucienne" e su llvmpipe, non ancora sulla RTX 4060. Restano la prova a mano di una persona e le misure sulla RTX 4060. Il piano delle tappe è in [TODO.md](TODO.md): in sotto-tappe fino a M19, che chiude la fase 1 con la v0.4, e come proposta fino alla v1.0 (M39). Lo stato dettagliato, con ciò che resta da verificare, è in [ARCHITECTURE.md §9](ARCHITECTURE.md#9-stato).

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

L'antialiasing di default è la TAA del passo 8; MSAA, FXAA, SMAA e SSAA sono alternative a scelta.

## Moduli previsti

| Modulo | Responsabilità | Dipende da |
| --- | --- | --- |
| `core` | log, assert, stack e crash, handle, file, tempo, job system, variabili e comandi | nessuno |
| `math` | vettori, matrici, quaternioni, pose; volumi per il culling | `core` |
| `platform` | finestra, input da tastiera, mouse e gamepad, processi | `core` |
| `io` | file system virtuale, pacchetti, lettura asincrona, JSON, impostazioni salvate | `core` |
| `rhi` | astrazione Vulkan, bindless | `core`, `platform` |
| `assets` | modelli, materiali e immagini in memoria; lettura dei formati cotti | `core`, `math`, `io` |
| `scene` | trasformazioni, istanze, luci, camera, celle e portali | `core`, `math`, `assets` |
| `render` | render graph, pass, materiali, interfaccia ImGui, impostazioni, pannello di debug e console | `core`, `math`, `platform`, `rhi`, `assets` |
| `physics` | corpi, passo, query e personaggio, con Jolt | `core`, `math` |
| `audio` | eventi sonori, mixer a bus e uscita sul dispositivo del sistema, con miniaudio; suoni con una direzione, musica in streaming | `core`, `math`, `io` |
| `import` | lettura di glTF, PNG e JPEG e scrittura dei formati cotti; per gli strumenti, fuori dal gioco | `core`, `math`, `io`, `assets` |
| `anim` (M26) | scheletri, clip, fusione e IK, con ozz-animation | `core`, `math`, `assets` |
| `nav` (M30) | navmesh e percorsi, con Recast e Detour | `core`, `math`, `assets` |
| `ui` (M22) | interfaccia di gioco e testo, disegnati da un pass di `render` | `core`, `math`, `platform`, `assets`, `render` |
| `game` | passo fisso e movimento interpolato, azioni del giocatore, personaggio e camere; collega scena, fisica, render e audio | tutti i precedenti |
| `bake` | `kay-bake`, che calcola le lightmap, e da M15 le sonde; strumento, fuori dal gioco | `core`, `math`, `assets`, `import`, `rhi`, `render`, `scene`, `game` |
| `editor` | `kay-editor`, l'editor dei livelli; strumento, fuori dal gioco | tutti |

Un modulo può dipendere solo da quelli che lo precedono nella tabella. Tra parentesi, la tappa in cui nasce un modulo che ancora non c'è.

## Roadmap

Le fasi non hanno date: ognuna si chiude quando raggiunge il suo criterio di uscita, e solo allora inizia la successiva.

| Fase | Contenuto | Criterio di uscita |
| --- | --- | --- |
| 1 · Base | RHI Vulkan bindless, render graph, PBR e camera fisica, portali e celle, baker delle lightmap, sonde di irradianza e riflessi, luci clustered, antialiasing (TAA, MSAA, FXAA, SMAA, SSAA) e risoluzione dinamica | Una stanza di prova con luce precalcolata gira a 60 fps a 1440p nativi su GPU media |
| 2 · Qualità | Culling GPU sui meshlet, ombre in cache e di contatto, SSR stocastico, GTAO completo, luci ad area, nebbia volumetrica, post-processing e DOF, subsurface scattering | Un livello intero a 1440p nativi sta nel budget, con ogni pass misurato |
| 3 · Rifinitura | Particelle GPU, lens flare, preset per GPU deboli, upscaler; virtual texturing e ray tracing su PC sono opzionali | Prestazioni verificate su tutte le piattaforme |

Il piano in [TODO.md](TODO.md) porta upscaler e preset di qualità già nella v0.4, perché la macchina minima ne ha bisogno, anticipa alla v0.1 una prima versione del GTAO, e distribuisce la fase 2 nelle release dalla v0.5 alla v0.8, una tappa per release.

### Prima release (v0.1)

Una stanza caricata da glTF, esplorabile con una camera libera, con materiali PBR, luci dinamiche, un'ombra, l'occlusione ambientale e l'antialiasing (TAA o MSAA). È il primo passo della fase 1, diviso in [sette tappe](ARCHITECTURE.md#6-tappe-della-v01).

- [x] Scegliere lo stack e scrivere `ARCHITECTURE.md`
- [x] Scegliere la GPU di riferimento (RTX 4060)
- [x] M0: progetto CMake, finestra, compilazione degli shader
- [x] M1: device Vulkan, swapchain, frame in volo
- [x] M2: buffer, texture, bindless, pipeline, camera
- [x] M3: render graph, tempi della GPU, ImGui, pannello di debug, limite agli fps, F5
- [x] M4: caricamento glTF, `scene`, G-buffer, ispezione dei target, stanza di prova
- [x] M5: PBR, luci, occlusione ambientale (GTAO), esposizione, tonemapping, griglia di sfere, luci della stanza di prova
- [x] M6: frustum culling, disegno di debug, ombra spot, antialiasing (TAA e MSAA), istruzioni di build: **v0.1**

### Seconda release (v0.2)

Le fondamenta per un gioco: lavoro distribuito su tutti i core, contenuti cotti e caricati senza fermare i frame, livelli di più stanze, un ECS, fisica e audio. Ogni tappa è anche una release intermedia, dalla v0.1.1 alla v0.1.3. Il piano in sotto-tappe è in [TODO.md](TODO.md). Le release successive sono qui sotto e in [ARCHITECTURE.md §7](ARCHITECTURE.md#7-dopo-la-v01).

- [x] M7: 1080p nativi a 40–45 fps sulla Radeon 610M, job system, Tracy, memoria per categorie, CVar e console, diagnosi dei crash, comandi su più thread: **v0.1.1**
- [x] M8: cooker (texture BC, mesh ottimizzate), pacchetti, caricamento asincrono, ricarica a caldo: **v0.1.2**
- [x] M9: livello sci-fi generato, celle e portali, luci clustered, trasparenti: **v0.1.3**
- [x] M10: ECS, passo fisso, input ad azioni e gamepad, fisica con Jolt, personaggio in prima e in terza persona
- [x] M11: audio: eventi, bus, voci virtuali, suono 3D, musica in streaming, i suoni del gioco: **v0.2**

### Terza release (v0.3)

L'editor e la luce precalcolata: livelli salvati in un formato nostro, un editor per modificarli, lightmap e sonde calcolate sulla GPU, texture caricate per livello di mipmap.

- [x] M12: reflection, serializzazione, formato dei livelli
- [x] M13: editor minimo, con gizmo, annulla e ripeti, ispettore, gioca nell'editor
- [x] M14: baker delle lightmap
- [x] M15: sonde di irradianza e di riflessione, streaming delle texture: **v0.3**

### Quarta release (v0.4)

Chiude la fase 1: tutti gli antialiasing, risoluzione che si adatta, un preset per ogni GPU, Windows, e i test che misurano il criterio della fase.

- [x] M16: FXAA, SMAA, SSAA, risoluzione dinamica
- [x] M17: upscaler (FSR 3.1, SGSR 2), preset di qualità, latenza
- [ ] M18: port Windows
- [ ] M19: test di prestazioni e a immagini di riferimento: **v0.4**, fine della fase 1

### Dalla v0.5 alla v1.0 (proposta)

Le tappe da M20 a M39 sono una proposta, da dettagliare dopo le decisioni sul tipo di gioco ([TODO.md](TODO.md#oltre-la-fase-1-dalla-v05-alla-v10-proposta)).

| Release | Tappe | Contenuto |
| --- | --- | --- |
| v0.5 · fondamenta del gioco | M20–M25 | Entità ed eventi, gameplay ricaricabile, salvataggi, streaming per celle, interfaccia e localizzazione, audio delle stanze, culling sulla GPU |
| v0.6 · personaggi | M26–M29 | Animazione, IK, ragdoll, ombre in cache, subsurface scattering, editor completo |
| v0.7 · intelligenza artificiale | M30–M32 | Navigazione, percezione e comportamenti, GTAO completo, SSR, luci ad area |
| v0.8 · narrazione | M33–M35 | Nebbia volumetrica e post-processing (fine della fase 2), cinematiche, dialoghi, musica adattiva |
| v1.0 · pubblicazione | M36–M39 | Particelle GPU, distribuzione, localizzazione e accessibilità complete, verifica su tutte le piattaforme (fine della fase 3) |

## Compilare

Servono Linux (provato su Fedora 44, con GPU NVIDIA, AMD e llvmpipe) o Windows (non ancora provato), un compilatore C++20, CMake 3.28 o superiore, Ninja, git, SDL3, OpenSSL, Slang 2026.24 e un driver Vulkan 1.3. Su Fedora:

```sh
sudo dnf install gcc-c++ cmake ninja-build git SDL3-devel openssl-devel spirv-tools vulkan-loader vulkan-validation-layers
```

Il driver Vulkan è quello della scheda video: `mesa-vulkan-drivers` per AMD e Intel, già installato con Fedora, il driver NVIDIA per le GeForce. Su una macchina senza GPU, o in un container, `sudo dnf install mesa-vulkan-drivers` installa llvmpipe, un driver software che basta per i test. Lì però i driver delle schede vere, che arrivano con lo stesso pacchetto, non trovano il loro dispositivo e scrivono errori che fanno fallire test e sandbox: prima di compilare si carica solo llvmpipe, con `export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json`. Per lavorare sul progetto (formattazione, RenderDoc, sanitizer) servono altri pacchetti: il comando completo è in [ARCHITECTURE.md](ARCHITECTURE.md#preparare-la-macchina-fedora).

`slangc` si prende dalle [release di Slang](https://github.com/shader-slang/slang/releases): il pacchetto Fedora `slang` è un altro progetto (S-Lang). Questi comandi lo scaricano, ne controllano lo SHA256 e lo mettono in `~/.local/opt/slang`, dove CMake lo cerca, oltre che nel `PATH`, in `$SLANG_ROOT/bin` e in `$VULKAN_SDK/bin`:

```sh
curl -LO https://github.com/shader-slang/slang/releases/download/v2026.24/slang-2026.24-linux-x86_64.tar.gz
echo "3fca796a0b71bee278f1cde48fd8fb4e3d18033dd62cd3e556a2661377dc5b47  slang-2026.24-linux-x86_64.tar.gz" | sha256sum -c
mkdir -p ~/.local/opt/slang-2026.24
tar xzf slang-2026.24-linux-x86_64.tar.gz -C ~/.local/opt/slang-2026.24
ln -sfn ~/.local/opt/slang-2026.24 ~/.local/opt/slang
```

Se SDL3 non è installato, CMake lo scarica e lo compila da solo. Gli header Vulkan, volk, vk-bootstrap, Vulkan Memory Allocator, stb_image, cgltf, GLM, Dear ImGui e le altre librerie elencate in [ARCHITECTURE.md §2](ARCHITECTURE.md) vengono sempre scaricati alla versione fissata: il Vulkan SDK non serve. Ogni build copia i testi delle loro licenze in `build/<preset>/bin/licenses/`, con un indice in `README.txt`.

I test creano un device Vulkan e aprono le finestre con il driver `offscreen` di SDL, quindi non serve un display: basta anche llvmpipe. Nelle build Debug la validation è attiva, e ogni suo messaggio fa fallire test e sandbox.

```sh
git clone https://github.com/Akay729/KayEngine.git
cd KayEngine
cmake --workflow --preset debug              # configura, compila e lancia i test
./build/debug/bin/kay-sandbox                # apre la sandbox: tasto destro e W A S D, o un gamepad, per muoversi, P per camminare, F1 per il pannello, F2 per la console, F5 per ricompilare gli shader, Esc per uscire
```

Con 8 GB di RAM o meno il compilatore può esaurirla: in quel caso si limitano i processi in parallelo, con `CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --workflow --preset debug`.

La sandbox accetta `--frames N`, per uscire da sola dopo N frame e scrivere nel log le statistiche dei tempi per frame, della CPU, della GPU e di ogni pass, `--preset low|medium|high|ultra|auto`, che sceglie la qualità dell'immagine, `--measure-gpu`, che la prova sulla tua GPU e la aggiunge all'elenco del progetto, `--no-vsync`, `--fps-limit N|display`, che limita gli fps a N o alla frequenza del monitor, `--no-interface`, che parte con il pannello di debug nascosto, `--resolution PERCENT`, che disegna l'immagine 3D a una frazione della finestra, o più grande, fino a 200, per l'SSAA, `--dynamic-resolution on|off`, che la fa scendere da sola quando la GPU non tiene i 60 fps, `--window LARGHEZZAxALTEZZA`, che sceglie la dimensione della finestra, `--set NOME=VALORE`, che cambia una variabile dell'engine, per esempio `--set r.vsync=off` (il comando `list` della console, che si apre con F2, le elenca), `--lights N`, che mette N luci puntiformi attorno alla camera, al posto di quelle della scena, per misurare il pass di illuminazione, `--ambient-occlusion LEVEL`, che sceglie la qualità dell'occlusione ambientale (`off`, `low`, `medium`, `high`, `ultra`, con `-half` in fondo per la mezza risoluzione), `--exposure auto|camera|EV`, che sceglie tra l'esposizione automatica, quella della camera e un valore fisso in EV100, `--tonemapper NAME`, che sceglie la curva (`pbr-neutral`, `aces` o `none`), `--aa NAME`, che sceglie l'antialiasing (`taa`, il default, `msaa`, con 4 campioni per pixel, `msaa2`, `msaa4`, `msaa8`, `fxaa`, `smaa`, `fsr3` e `sgsr2`, che sono anche upscaler, o `none`), `--camera X,Y,Z[,YAW,PITCH]`, che sceglie da dove parte la camera, `--record-path FILE` e `--camera-path FILE`, che registrano la strada della camera e la ripetono uguale, `--csv FILE`, che scrive in un file i tempi e la memoria della prova, `--player first|third`, che parte camminando, in prima o in terza persona, e `--no-culling`, che disegna anche ciò che la camera non può vedere; `--version` scrive versione e commit della build, `--help` elenca le opzioni. Il log va anche in un file, `~/.local/share/KayEngine/KayEngine Sandbox/kay-sandbox.log`, e quello della volta prima resta accanto come `kay-sandbox.log.old`: se la sandbox non funziona su una macchina, sono i file da mandare. Il titolo della finestra mostra gli fps, quelli possibili senza il vsync e i millisecondi di CPU e GPU; il pannello di debug, in alto a sinistra, anche i tempi di ogni pass, e cambia vsync, limite agli fps, anisotropia, risoluzione, antialiasing, frustum culling, luce ambiente, occlusione ambientale, esposizione e tonemapping mentre la sandbox gira. In alto a destra la finestra "Scene" elenca le luci della scena, le cambia e le salva. Una scena senza luci riceve una luce direzionale dall'alto. Dopo aver modificato uno shader in `shaders/`, F5 lo ricompila con CMake e la sandbox lo usa dal frame successivo; se il compilatore trova errori, li mostra nel pannello e le pipeline restano quelle di prima. Su KDE Plasma, mentre Discord o un altro programma condivide lo schermo, con il vsync la sandbox può scendere a 20–30 fps: in quel caso si spegne il vsync e si mette il limite agli fps su "Display" dal pannello, oppure si parte con `--no-vsync --fps-limit display` ([dettagli](Docs/Moduli/sandbox.md#vsync-e-cattura-dello-schermo)).

### La stanza di prova

La stanza di prova, la "Shapespark example room" (CC0 1.0, 63 MB), non sta nel repository: si scarica una volta, dalla fonte, con lo SHA256 controllato, poi la build la cuoce, cioè la trasforma nei file che l'engine legge in un attimo. Fonte, licenza e contenuto sono in [content/scenes/README.md](content/scenes/README.md).

```sh
cmake -P content/scenes/download.cmake       # scarica la stanza in content/scenes/; se la connessione cade, riprende da dove era
cmake --preset release                       # configura la build ottimizzata, la prima volta
cmake --build --preset release               # la compila, e cuoce la stanza in content/.cooked/
./build/release/bin/kay-sandbox --scene shapespark-example-room.glb
```

A cuocere è [`kay-cook`](Docs/Moduli/cook.md), che rifà solo ciò che è cambiato; a mano si lancia con `./build/release/bin/kay-cook content`. La build mette i file cotti anche in un pacchetto solo, `bin/content.kpak`: la sandbox in `release` legge da lì. Una scena nuova si mette in `content/scenes/` e si ricompila.

Le lampade della stanza sono accese da [un file di sole luci](Docs/Moduli/sandbox.md#il-file-delle-luci), che sta nel repository. `--scene` accetta anche il percorso di un altro file `.gltf` o `.glb`, e `--scene spheres` mostra la [griglia di sfere](Docs/Moduli/sandbox.md#la-griglia-di-sfere): rugosità crescente da sinistra a destra, metallo dal basso in alto. `--level room` e `--level test` aprono la stanza e il [livello di prova](Docs/Moduli/sandbox.md#il-livello-di-prova) come [livelli](Docs/Moduli/sandbox.md#i-livelli), nel formato dell'engine. `--scene physics` è la [scena della fisica](Docs/Moduli/sandbox.md#la-scena-della-fisica): il tasto sinistro del mouse lancia una palla contro le casse, R rimette tutto a posto. Il pannello di debug ("View") o `--view NAME` mostrano al posto dell'immagine un target del G-buffer o l'occlusione ambientale: `albedo`, `map-occlusion` (l'occlusione delle mappe dei materiali), `ambient-occlusion` (quella calcolata a ogni frame), `normal`, `roughness`, `metallic`, `depth`, `shadow-map`, `velocity`, `light-count` (quante luci calcola ogni pixel) o, con l'MSAA, `msaa-edges` (i pixel sui bordi, che l'MSAA calcola campione per campione). `--capture FILE` scrive l'ultimo frame in un file PPM, come lo mostra la finestra ma senza l'interfaccia, per confrontare macchine e versioni anche senza display; con `--exposure EV` l'esposizione è la stessa in ogni cattura.

Sono disponibili i preset `debug`, `profile` (ottimizzato, con simboli di debug e il profiler [Tracy](tools/tracy/README.md)) e `release`. Le build finiscono in `build/<preset>/`.

### L'editor

```sh
./build/release/bin/kay-editor --level room
```

[`kay-editor`](Docs/Moduli/editor.md) apre un livello di `content/levels/`, lo mostra come lo disegna il gioco e lo salva. Ci si muove nel livello con il tasto destro del mouse e W A S D, si sceglie un oggetto o una luce con un clic e lo si sposta, ruota o scala con i gizmo (W, E, R). L'ispettore ne mostra e ne cambia i campi, il menu Add aggiunge luci e mesh, Ctrl+Z annulla. Play (Ctrl+P) fa camminare nel livello senza uscire dall'editor, Esc libera il mouse e Stop torna a modificarlo. La finestra "Lightmaps" calcola la luce che rimbalza nel livello mentre si continua a lavorare.

### La luce calcolata prima

```sh
./build/release/bin/kay-bake content levels/room.level.json
```

[`kay-bake`](Docs/Moduli/bake.md) calcola la luce che rimbalza tra gli oggetti fermi di un livello e la scrive accanto a lui. Serve una GPU con le ray query; su quelle AMD che non ne hanno l'hardware si prova con `RADV_EXPERIMENTAL=emulate_rt` davanti al comando. Dopo un altro giro di `kay-cook`, o della build, la sandbox le mostra.

### Camminare

P fa entrare nella scena un personaggio, sul pavimento sotto la camera, e lo fa uscire; `--player first` e `--player third` partono già camminando:

```sh
./build/release/bin/kay-sandbox --scene shapespark-example-room.glb --player first
```

W A S D per camminare, il mouse per guardare, Shift per correre, Spazio per saltare, C per accovacciarsi, V per passare dalla prima alla terza persona, Tab per liberare il mouse; con un gamepad gli stick, `South` per saltare e `East` per accovacciarsi ([tutti i comandi](Docs/Moduli/sandbox.md#comandi)). Nella stanza si spingono le sedie, i vasi e le lampade da tavolo, nel [livello](Docs/Moduli/sandbox.md#il-livello-di-prova) le casse. `--scene physics` ha un percorso di gradini, pendenze e casse da spingere.

## Licenza

Il codice è distribuito con licenza [MIT](LICENSE).

## Documentazione

- [ARCHITECTURE.md](ARCHITECTURE.md): stack, moduli, fondamenta Vulkan, tappe e decisioni prese
- [TODO.md](TODO.md): piano delle tappe, in sotto-tappe da M2 a M19 e come proposta da M20 a M39 (v1.0), una sotto-tappa per sessione, con le decisioni da prendere e le dipendenze da approvare
- [Docs/Moduli/](Docs/Moduli/README.md): una scheda per modulo, con ciò che offre oggi, gli esempi e ciò che manca
- [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md): ciò che si potrebbe rendere più veloce o più piccolo, con le misure e le soluzioni possibili
- [content/scenes/README.md](content/scenes/README.md): le scene di prova, con fonte e licenza
- [CLAUDE.md](CLAUDE.md): comandi e convenzioni del codice, per chi lavora sul progetto con Claude Code

Il documento di ricerca *Engine grafico: tecnologie Frostbite e Fox Engine* contiene l'analisi dei due engine, le tecniche scelte e scartate con i motivi e le fonti. Non fa parte del repository.
