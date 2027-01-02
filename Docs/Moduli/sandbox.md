# sandbox

> **Stato: funzionante.** È il programma di esempio dell'engine: apre una finestra e disegna una scena glTF, per esempio la [stanza di prova](#la-stanza-di-prova) con le sue lampade, la [griglia di sfere](#la-griglia-di-sfere) con cui si controllano i materiali, la [scena della fisica](#la-scena-della-fisica), oppure un cubo con texture. Il frame è quello standard di [render](render.md#il-frame-standard), attraverso il render graph: G-buffer, ombra della spot, occlusione ambientale, illuminazione, antialiasing temporale (TAA), esposizione e tonemapping. La scena si esplora con una camera libera, con mouse e tastiera o con un gamepad, e ogni target del G-buffer si può guardare a schermo. Il [disegno di debug](#il-disegno-di-debug) mostra i box delle parti delle mesh, il frustum del culling e le luci. Le luci si cambiano dalla [finestra "Scene"](#la-finestra-scene), che sceglie anche la spot che fa ombra, e si salvano in un file accanto alla scena. Nel titolo mostra gli fps, quelli che la macchina potrebbe raggiungere e i tempi della CPU e della GPU; il pannello di debug, fatto con Dear ImGui, mostra anche i tempi di ogni pass e cambia vsync, limite agli fps, anisotropia, risoluzione dell'immagine 3D, vista del G-buffer, antialiasing, frustum culling, luce ambiente, occlusione ambientale, ombra, esposizione, tonemapping e i pass "GBuffer", "Shadow", "AmbientOcclusion" e "Lighting" mentre la sandbox gira. La [console](#la-console) (F2) mostra il log e cambia le stesse impostazioni per nome, come `--set` all'avvio. F5 ricompila gli shader e la sandbox li usa subito, senza riavviarla. A ogni tappa mostra ciò che l'engine sa fare.

| | |
| --- | --- |
| Eseguibile | `build/<preset>/bin/kay-sandbox` |
| Sorgente | In `sandbox/src/`: `main.cpp`; `SceneSetup.cpp` prepara ciò che `--scene` o `--level` chiedono, con le sue luci e la vista iniziale; `SceneLoader.cpp` la carica mentre i frame vanno avanti; `ContentReloader.cpp` ricarica ciò che si salva in `content/`; `GameAudio.cpp` è il [suono](audio.md): il mixer, il dispositivo, i volumi e gli eventi, ed è la sezione "Audio"; `SceneSounds.cpp` dà un suono al portatile della stanza e alle macchine del livello; `GameEvents.cpp` raccoglie i passi e gli urti, ed è la sezione "Events"; `GameLoop.cpp` fa avanzare il gioco, cioè gli oggetti di `--spin` e la fisica, ed è la sezione "Game" del pannello; `PhysicsScene.cpp` è la scena della fisica; `ScenePhysics.cpp` prepara le forme della [fisica](fisica.md), ed è la sezione "Physics"; `PlayerInput.cpp` traduce tasti, mouse e gamepad nelle azioni della camera e della scena della fisica, ed è la sezione "Input"; `Multiplayer.cpp` ospita una [partita](net.md) o ci entra, ed è la sezione "Network"; `SceneLights.cpp` aggiunge le luci, le sposta e le salva; `SceneWindow.cpp` è la finestra "Scene" |
| Usa | `core`, `math`, `platform`, `io`, `rhi`, `assets`, `scene`, `render`, `physics`, `audio`, `game`, `import`, gli shader compilati e i file di `content/` |

## Cosa fa

1. Apre il [log su file](#file-che-scrive) e scrive versione e commit della build. Prepara le impostazioni, prima i default dell'engine e della scena, poi il [preset di qualità](render.md#i-preset-di-qualità), poi quelle [ricordate](#le-impostazioni-ricordate), poi le opzioni, poi `--set`: un errore in `--set` ferma tutto qui. Poi legge `shaders/imgui.spv` e prepara la scena (`sandbox::setUpScene`): il file glTF di `--scene`, con il suo [file delle luci](#il-file-delle-luci) se c'è, la griglia di sfere con `--scene spheres` o, senza `--scene`, il cubo, con `content/textures/checker.png`. Scena e scacchiera si leggono come le ha preparate [kay-cook](cook.md): in `release` dal pacchetto `bin/content.kpak`, negli altri preset da `bin/content/.cooked`, due collegamenti a `content/.cooked/`; con `--content source`, o se non sono state cotte, dai sorgenti, che la build copia accanto all'eseguibile. Una build incompleta o una scena che non si legge si fermano qui, prima di aprire la finestra. Gli shader del frame li legge il `Renderer` dalla stessa cartella, dopo. Le pipeline ricordano il file del loro shader, per F5.
2. Apre una finestra 1280×720, o grande come dice `--window`, e crea il device Vulkan, con la validation nel preset `debug`, la [cache delle pipeline](#file-che-scrive), il vsync e l'anisotropia delle impostazioni (`render::RenderSettings`).
3. Carica la scena sulla GPU con `render::GpuAssets` e la aggiunge alla `scene::Scene`, che tiene anche la camera, con il numero di mesh che `GpuAssets` le ha dato. Una scena cotta si carica [mentre i frame vanno avanti](#il-caricamento-della-scena), se non c'è `--frames`. Anche il cubo e le sfere sono `assets::SceneAsset`, come se venissero da un file glTF: il cubo è la mesh di `assets::makeCube`, con la scacchiera come colore di base e un nodo nell'origine. Poi mette le [luci](#le-luci), ognuna su un nodo suo, e libera la copia della scena nella memoria della CPU. Crea il `render::Renderer` ([render](render.md#il-frame-standard)), che legge da `shaders/` gli shader dei suoi pass (`gbuffer.spv`, `shadow.spv`, `ambient_occlusion.spv`, `lighting.spv`, `taa.spv`, `exposure.spv`, `gbuffer_view.spv`, `tonemap.spv`, `debug_draw.spv`) e dichiara nelle impostazioni gli interruttori dei pass "GBuffer", "Shadow", "AmbientOcclusion", "Lighting" e "DebugDraw"; poi il renderer di ImGui ([render](render.md#imgui)) e il [pannello di debug](#il-pannello-di-debug).
4. A ogni frame aspetta la GPU, lo schermo e il limite agli fps, se c'è ([`waitForNextFrame`](rhi.md#latenza), prima di leggere l'input), legge gli eventi, esegue i [passi fissi](game.md#il-ciclo-di-un-frame) del gioco e mette ciò che si muove tra gli ultimi due (`GameLoop::update`), muove la [camera libera](game.md#la-camera-libera), passa al device le impostazioni cambiate dal pannello (`applyDeviceSettings`, con la frequenza del monitor), aggiorna le trasformazioni della scena e la copia nella `RenderView` ([`game::fillRenderView`](game.md#la-copia-per-render): camera, istanze e luci nel mondo, ogni istanza con la trasformazione del frame prima), le aggiunge la vista e la proiezione della camera del frame prima (`RenderCamera::previousClipFromWorld`, per la [velocity](render.md#il-jitter-e-la-velocity)), poi disegna la scena sopra uno sfondo che cambia lentamente colore (fermo con `--capture`, così due catture si confrontano): lo mette nella `RenderView` (`background`), insieme al tempo passato dal frame precedente (`deltaSeconds`), che serve all'esposizione automatica. Per il cubo la camera parte da un punto da cui si vedono tre facce; per le sfere, di fronte; in una scena caricata, dalla [vista iniziale](#la-vista-iniziale) calcolata sul box della scena; con `--camera`, da dove dice l'opzione. Il [titolo della finestra](#il-titolo-della-finestra) e il pannello mostrano fps e tempi.
5. Il frame passa dal [render graph](render.md#render-graph), ricostruito a ogni frame: il `Renderer` vi aggiunge il frame standard, che finisce sull'immagine della swapchain, e la sandbox il pass di ImGui:
   - "GBuffer" disegna nel G-buffer ([render](render.md#il-g-buffer)) ciò che la camera può vedere della `RenderView`, scelto dal frustum culling ([render](render.md#cosa-si-disegna)): cinque texture temporanee alla risoluzione delle impostazioni. Nel target `hdr` scrive la luce emessa dalle superfici. Spento dal pannello, pulisce soltanto.
   - "AmbientOcclusion" e "AmbientOcclusionFilter" calcolano quanta luce ambiente arriva a ogni pixel, date le superfici vicine ([render](render.md#locclusione-ambientale)). Spenti dal pannello, con la sola casella "AmbientOcclusion", la luce ambiente arriva intera anche negli angoli.
   - "LightClusters" elenca le luci che arrivano in ogni blocco della vista, così un pixel calcola solo le sue ([render](render.md#le-luci-per-cluster)). Spento dal pannello, l'immagine è la stessa e "Lighting" costa di più.
   - "Lighting" somma a `hdr` la luce che le superfici riflettono, dalle luci della scena e dalla luce ambiente del pannello ([render](render.md#lilluminazione)). Spento dal pannello, resta solo la luce emessa: si vedono lo sfondo e le superfici emissive, il resto è nero. Con l'MSAA (`--aa msaa`) "Lighting" calcola il campione 0 di ogni pixel e "LightingEdges" tutti i campioni dei pixel sui bordi ([render](render.md#lantialiasing-a-campioni-multipli)); "GBuffer" disegna con 2, 4 o 8 campioni.
   - "TAA", con l'antialiasing di default, fonde ogni frame, disegnato con il jitter, con quelli prima ([render](render.md#lantialiasing-temporale)): la sua immagine prende il posto di `hdr`. Con `--aa none` o con l'MSAA, o "None" e "MSAA" nel pannello, non c'è.
   - Gli otto pass "FSR", con `--aa fsr3`, o i due "SGSR", con `--aa sgsr2`, prendono il posto di "TAA" ([render](render.md#gli-upscaler)).
   - "Exposure", solo con l'esposizione automatica, misura l'immagine del frame e decide quanta luce far passare, adattandosi nel tempo ([render](render.md#lesposizione-automatica)).
   - "GBufferView", solo quando nel pannello ("View") o con `--view` è scelto un target del G-buffer o l'occlusione ambientale: lo disegna in un'immagine che prende il posto di `hdr` ([render](render.md#la-vista-del-g-buffer)).
   - "Tonemap" porta l'immagine del frame sull'immagine della swapchain con l'esposizione, la curva di tonemapping, il dithering e, dopo la TAA, lo sharpening, oppure l'immagine della vista così com'è, stirandola con un filtro bilineare se è più piccola e facendone la media se è più grande ([render](render.md#lesposizione-e-il-tonemapping)).
   - "FXAA", solo con `--aa fxaa` o "FXAA" nel pannello, ammorbidisce i bordi dell'immagine che "Tonemap" ha appena fatto ([render](render.md#fxaa)).
   - "SmaaEdges", "SmaaWeights" e "SMAA", solo con `--aa smaa` o "SMAA" nel pannello, fanno lo stesso lavoro di "FXAA" riconoscendo la forma dei bordi ([render](render.md#smaa)).
   - "Capture", solo con `--capture`, disegna la stessa immagine una seconda volta in una texture che si può rileggere.
   - "ImGui", aggiunto dalla sandbox, disegna sopra il pannello, la finestra "Scene" e la console.

   Il grafo registra barriere e rendering, mette ogni pass in un timer della GPU e in un'etichetta di debug, visibile in RenderDoc, e misura il tempo della CPU di ogni pass. Le temporanee vengono dal pool di texture del grafo, che le tiene tra un frame e l'altro e le sostituisce quando cambiano la dimensione della finestra o la risoluzione.
6. All'uscita scrive, con `--capture`, l'immagine dell'ultimo frame, poi nel log quanti frame ha eseguito e quanti ne ha disegnati, le [statistiche dei frame](#statistiche-dei-frame) se è partita con `--frames`, quanta memoria di sistema usava il processo e quanta memoria video l'engine rispetto al budget, con il numero di buffer e texture ancora vivi. Dell'ultimo frame scrive anche l'esposizione, quante parti delle mesh ha disegnato e quante ne ha scartate, e la camera nella forma che prende `--camera`: così una vista trovata esplorando si ripete. Per il cubo: 15 buffer (vertici e indici del cubo, la tabella dei materiali, l'esposizione automatica e quella fissa di "Tonemap", e due per ciascuno di questi, uno per frame in volo: le istanze del G-buffer, le costanti del frame, le luci, la copia dell'esposizione per la CPU, ImGui) e 12 texture (la scacchiera, i sei target del G-buffer, con la velocity che serve alla TAA, le due immagini dell'occlusione ambientale, le due della storia della TAA e l'atlante dei font di ImGui). Con `--aa none` la velocity e la storia non ci sono: 9 texture. Con il pannello nascosto dall'avvio (`--no-interface`) restano 13 buffer e 11 texture; una vista del G-buffer aggiunge la sua immagine, `--capture` un buffer e la sua, `--debug-draw` i due buffer delle linee, uno per frame in volo, e l'immagine in cui si disegnano.

La texture è una scacchiera 256×256 con un riquadro rosso nell'angolo in alto a sinistra e uno verde in quello in alto a destra: su ogni faccia del cubo si vede subito se le coordinate uv sono dritte. La crea lo script `content/textures/make_textures.py`, che usa solo la libreria standard di Python (`python3 -I content/textures/make_textures.py`).

## Comandi

La camera segue [azioni](game.md#le-azioni), nel contesto `camera`, che la console può collegare ad altri tasti (`input.bind`):

| Azione | Tastiera e mouse | Gamepad | Effetto |
| --- | --- | --- | --- |
| `Look` | Il mouse, con il tasto destro tenuto premuto | Stick destro | Gira la camera: a destra e a sinistra, in alto e in basso. Il cursore sparisce finché il tasto resta premuto |
| `Move` | W, A, S, D | Stick sinistro | Avanti, a sinistra, indietro, a destra. Avanti segue lo sguardo, anche verso l'alto o il basso. Con lo stick la velocità segue la corsa |
| `Ascend` | E, Q | Grilletto destro, sinistro | Sale e scende, in verticale |
| `Fast` | Shift, tenuto premuto | Stick sinistro premuto | Velocità di 12 m/s invece di 3 |

P, o Back sul gamepad (`sandbox.Walk`), fa entrare nella scena un [personaggio](game.md#il-personaggio), nel punto del pavimento sotto la camera, e lo fa uscire. Mentre si cammina valgono le azioni del contesto `player`, al posto di quelle della camera:

| Azione | Tastiera e mouse | Gamepad | Effetto |
| --- | --- | --- | --- |
| `Look` | Il mouse, senza tenere premuto nulla | Stick destro | Gira la vista |
| `Move` | W, A, S, D | Stick sinistro | Cammina, a 3 m/s |
| `Run` | Shift, tenuto premuto | Stick sinistro premuto | Corre, a 5,5 m/s |
| `Jump` | Spazio | Pulsante in basso (`South`) | Salta un metro |
| `Crouch` | C o Ctrl, tenuto premuto | Pulsante a destra (`East`) | Si accovaccia, e va a 1,5 m/s |
| `Interact` | E | Pulsante a sinistra (`West`) | Dice che cosa c'è al centro dell'immagine, fino a 2 m dagli occhi: il suo box si disegna in bianco per un secondo e mezzo, e il pannello ne scrive il nome |
| `SwitchView` | V | Stick destro premuto | Passa dalla prima alla terza persona, e torna |
| `sandbox.FreeMouse` | Tab | | Libera il mouse per il pannello, e lo riprende |

Nella [scena della fisica](#la-scena-della-fisica) ci sono anche quelle del contesto `playground`:

| Azione | Tastiera e mouse | Gamepad | Effetto |
| --- | --- | --- | --- |
| `Throw` | Tasto sinistro del mouse, F | Dorsale destro (`RightShoulder`) | Lancia una palla dove guarda la camera, dalla camera o dalla mano di chi cammina |
| `Reset` | R | Pulsante in alto (`North`) | Rimette tutto a posto, e toglie le palle |

Gli altri tasti sono della sandbox, e non si cambiano:

| Comando | Effetto |
| --- | --- |
| Spazio, tenuto premuto | Schiarisce lo sfondo: mostra che la tastiera arriva al ciclo. Non mentre si cammina, quando è il salto |
| F1 | Nasconde e mostra l'interfaccia di ImGui: il pannello di debug, la finestra "Scene" e la console. Nascosta, il pass "ImGui" non c'è e il suo costo sparisce. Funziona anche mentre ImGui ha la tastiera |
| F2 | Apre e chiude la [console](#la-console); se l'interfaccia è nascosta la fa tornare. Funziona anche mentre ImGui ha la tastiera |
| F5 | Ricompila gli shader e ricarica le pipeline il cui SPIR-V è cambiato, mentre la sandbox continua a disegnare (vedi [Ricompilare gli shader](#ricompilare-gli-shader-f5)). Funziona anche mentre ImGui ha la tastiera |
| Esc | Chiude la sandbox. Nella console svuota la riga, poi chiude la console |

Mouse e tastiera vanno a ImGui quando li vuole: il mouse mentre il cursore è sopra una sua finestra, la tastiera mentre un suo campo di testo è attivo. In quei momenti la camera li ignora, ed Esc e Spazio non agiscono; il gamepad è sempre della camera. Il tasto destro fa guardare intorno solo se premuto fuori dalle finestre di ImGui, e mentre si guarda ImGui non vede il mouse.

I tasti sono posizioni fisiche: su una tastiera francese i tasti di W, A e Q sono Z, Q e A. Lo sguardo non supera ±89° in alto e in basso. Se la sandbox si blocca per un attimo (per esempio trascinando la finestra), al frame dopo la camera si sposta al massimo di 0,1 secondi di movimento, senza saltare via. Le regole del movimento sono in [game](game.md#la-camera-libera).

Ridimensionamento e riduzione a icona sono gestiti. Quando non c'è niente da disegnare la sandbox salta il frame e aspetta 16 ms, per non consumare CPU. Senza vsync e senza limite agli fps disegna invece più frame che può, apposta: serve a misurare.

## Opzioni

| Opzione | Effetto |
| --- | --- |
| `--frames N` | Esce da sola dopo N frame e scrive nel log le statistiche dei tempi dei frame, della CPU, della GPU e di ogni pass, sulla GPU e sulla CPU: utile per una prova automatica e per misurare |
| `--preset NAME` | Il [preset di qualità](render.md#i-preset-di-qualità) per questa volta: `low`, `medium`, `high` o `ultra`; con `auto`, il default senza `--frames`, quello per la GPU. Con `--frames`, senza questa opzione, valgono i default dell'engine, così ogni macchina disegna la stessa immagine |
| `--measure-gpu` | Prova tutti i preset, [mette la GPU nell'elenco](#provare-i-preset-sulla-tua-gpu) ed esce |
| `--no-vsync` | Parte con il vsync spento: presenta il più in fretta possibile invece di seguire il refresh dello schermo. Il pannello lo riaccende |
| `--fps-limit N` o `--fps-limit display` | Parte con un limite agli fps: N da 10 a 1000, oppure la frequenza del monitor su cui sta la finestra, che segue la finestra quando cambia monitor. Con `--no-vsync --fps-limit display` i frame seguono il monitor anche mentre lo schermo è condiviso (vedi [Vsync e cattura dello schermo](#vsync-e-cattura-dello-schermo)). Il pannello lo cambia |
| `--no-interface` | Parte con il pannello nascosto, come dopo F1: confrontando due prove si misura quanto costa |
| `--dynamic-resolution on\|off` | La [risoluzione dinamica](render.md#la-risoluzione-dinamica): l'immagine 3D diventa più piccola quando la GPU non tiene i 60 fps. Accesa di default, spenta con `--frames` e con `--resolution`, che altrimenti è la misura massima. All'uscita il log dice quanto era grande l'ultima immagine |
| `--resolution PERCENT` | Disegna l'immagine 3D a PERCENT di ogni lato della finestra, da 25 a 200 (di default 100): per misurare quanto costa la risoluzione. Sopra 100 è [SSAA](render.md#ssaa): 141 disegna 2 pixel per ognuno dello schermo, 200 ne disegna 4. Il pannello la cambia |
| `--scene FILE` | Disegna una scena glTF (`.gltf` o `.glb`) invece del cubo. FILE è un percorso, oppure il nome di un file in `bin/content/scenes/`, dove la build copia le scene di `content/scenes/`: `--scene shapespark-example-room.glb` (vedi [La stanza di prova](#la-stanza-di-prova)). Se accanto c'è il suo [file delle luci](#il-file-delle-luci), usa quelle |
| `--level NAME` | Apre un [livello](scene.md#il-livello): il nome di un file di `content/levels/`, come `--level room` o `--level test`, oppure un percorso ([I livelli](#i-livelli)). Non va insieme a `--scene` e `--copies` |
| `--content package`, `cooked` o `source` | Da dove legge le scene e le immagini di `content/`: come le ha preparate [kay-cook](cook.md), dal [pacchetto](cook.md#il-pacchetto) `bin/content.kpak` (`package`, il default in `release`) o dalla loro cartella (`cooked`, il default negli altri preset), oppure dai sorgenti, per confrontarle. Se il pacchetto non c'è, la sandbox avvisa e usa la cartella. Una scena data per percorso si legge sempre dal sorgente. Se una scena non è stata cotta la sandbox lo dice nel log e legge il sorgente. `--set r.textureMaxSize=1024` lascia su disco i livelli più grandi delle texture |
| `--watch on` o `off` | Se osservare `content/` e [ricaricare ciò che cambia](#la-ricarica-dei-contenuti): di default sì, tranne con `--frames`. Vale solo con `--content cooked`, e solo dove la sandbox è stata compilata |
| `--loading stream` o `wait` | Una scena cotta si carica mentre i frame vanno avanti (`stream`, il default) o tutta prima del primo frame (`wait`, il default con `--frames`, così misure e catture partono sempre dalla scena intera). Vedi [Il caricamento della scena](#il-caricamento-della-scena) |
| `--scene spheres` | Disegna la [griglia di sfere](#la-griglia-di-sfere): da sinistra a destra cresce la rugosità, dal basso in alto il metallo |
| `--scene physics` | Disegna la [scena della fisica](#la-scena-della-fisica): casse che crollano, solidi che rotolano, una piattaforma, e palle da lanciare |
| `--view NAME` | Parte mostrando un target del G-buffer invece dell'immagine finale: `final` (il default), `albedo`, `map-occlusion` (l'occlusione delle mappe dei materiali), `ambient-occlusion` (quella calcolata a ogni frame), `normal`, `roughness`, `metallic`, `depth`, `shadow-map` (la [shadow map](render.md#lombra-della-spot) della spot che fa ombra) `velocity` (quanto si è mosso ogni pixel dal frame prima: con la camera ferma tutto grigio medio), `msaa-edges` (con `--aa msaa`, in rosso i pixel di cui "LightingEdges" calcola ogni campione) `light-count` (quante [luci](render.md#le-luci-per-cluster) calcola ogni pixel: blu 1, verde 4, giallo 16, rosso 64 o più) `lightmap-uv` (i texel delle [lightmap](bake.md#vedere-i-texel), un quadrato per texel) o `lightmap` (la [luce delle lightmap](render.md#le-lightmap) da sola), senza distinzione tra maiuscole e minuscole. Il pannello la cambia |
| `--ambient-occlusion LEVEL` | Parte con questa qualità dell'[occlusione ambientale](render.md#locclusione-ambientale): `off`, `low`, `medium`, `high` o `ultra`. Con `-half` in fondo la calcola a mezza risoluzione, senza a piena: il default, da M7.0, è `high-half`. Serve a misurarne il costo a ogni livello. Il pannello la cambia |
| `--lights N` | Mette N luci puntiformi bianche, da 1 a 64, al posto di quelle della scena, su un cerchio orizzontale di 0,5 m attorno al punto da cui parte la camera: illuminano tutto ciò che la camera vede da lì, quindi ogni pixel le calcola tutte, anche con i [cluster](render.md#le-luci-per-cluster). Serve a misurare il pass "Lighting" con quel numero di luci. Vedi [Le luci](#le-luci) |
| `--exposure auto`, `--exposure camera` o `--exposure EV` | Da dove viene l'[esposizione](render.md#lesposizione): `auto` la misura sull'immagine e la adatta nel tempo (il default per un file di `--scene`); `camera` la prende da apertura, tempo e ISO della camera, f/2,8, 1/60 s e ISO 800 (il default per il cubo e per le sfere, dove lo sfondo scuro ingannerebbe la misura); un numero da −8 a 17,5 la fissa in EV100: 6 una stanza di sera, 15 una giornata di sole. Con un valore fisso due catture si confrontano. Il pannello la cambia |
| `--tonemapper NAME` | La [curva](render.md#le-curve) che porta le luci forti dentro lo schermo: `pbr-neutral` (il default), `aces` o `none`. Il pannello la cambia |
| `--aa NAME` | L'antialiasing: `taa` (il default), l'[antialiasing temporale](render.md#lantialiasing-temporale); `msaa`, quello a [campioni multipli](render.md#lantialiasing-a-campioni-multipli) con 4 campioni, o `msaa2`, `msaa4`, `msaa8`, con 2, 4 o 8 (se la GPU non li supporta, il conteggio supportato più vicino, con un avviso nel log); `fxaa`, [FXAA](render.md#fxaa), che ammorbidisce i bordi dell'immagine finita (la qualità è `--set r.fxaa.quality=low`, `medium` o `high`); `smaa`, [SMAA](render.md#smaa), che ne riconosce la forma ed è più nitido (`--set r.smaa.quality=low`, `medium`, `high` o `ultra`); `fsr3` e `sgsr2`, gli upscaler [FSR 3.1](render.md#fsr-31) e [SGSR 2](render.md#sgsr-2), da usare con `--resolution 67`, `59` o `50`; `none`, l'immagine grezza, con i bordi a scalini. Con `none` il frame è identico a quello di M6.4, quindi serve a confrontare le catture e a misurare gli antialiasing. All'uscita, con l'MSAA, il log dice i campioni usati. Il pannello lo cambia, e con l'MSAA mostra i campioni e la memoria del G-buffer |
| `--no-culling` | Disegna anche ciò che la camera non può vedere, per misurare quanto fanno risparmiare il [frustum culling](render.md#cosa-si-disegna) e quello [attraverso i portali](scene.md#cosa-si-vede-da-qui): l'immagine è la stessa. `--no-culling --set scene.portalCulling=on` spegne solo il primo, `--set scene.portalCulling=off` solo il secondo. Il pannello lo cambia |
| `--debug-draw LISTA` | Le forme del [disegno di debug](#il-disegno-di-debug), nomi separati da virgole: `boxes`, `culling`, `lights`, `cells`, `collision`, `probes`, `reflections`, oppure `all`. Serve a misurare il pass "DebugDraw" e a catturarlo; il pannello le cambia |
| `--shadow NOME` | La spot che si chiama NOME fa ombra, al posto di quella che sceglie il [file delle luci](#il-file-delle-luci) (vedi [L'ombra della spot](render.md#lombra-della-spot)). Esce con codice 1 se la scena non ha una spot con quel nome. Serve alle misure e alle catture, dove nessuno può scegliere la luce nella [finestra "Scene"](#la-finestra-scene): per la stanza di prova `--shadow "Ceiling spot"` |
| `--shadow-map LATO` | Il lato della shadow map: `512`, `1024` o `2048` (il default). Con `-single` in fondo la filtra con un confronto solo invece che con 3 × 3: `1024-single`. Serve a misurarne il costo; il pannello li cambia |
| `--camera X,Y,Z` o `--camera X,Y,Z,YAW,PITCH` | Da dove parte la camera, in metri, e dove guarda, in gradi: `0,0`, il default, è verso -Z; uno yaw positivo gira a sinistra, un pitch positivo guarda in alto (da −89 a 89). Il pannello e il log mostrano la camera in questa forma, da copiare. Serve a misurare e a catturare sempre la stessa vista |
| `--camera-move X,Y,Z` o `--camera-move X,Y,Z,YAW` | Sposta la camera di tanto a ogni frame, disegnato o no, in metri lungo gli assi della scena, e la gira di YAW gradi a sinistra. Con `--frames` ogni prova finisce nello stesso punto: serve a catture e misure con la camera in movimento, come la vista `velocity` (con `0,0,0,0.2` il centro dell'immagine si sposta di 2,2 pixel per frame) e la TAA. Con `--player` è chi cammina ad andare da quella parte, alla sua velocità e finché i muri lo lasciano |
| `--camera-path FILE` | Muove la camera lungo un [percorso](#un-percorso-della-camera) registrato ed esce alla fine. Ogni frame vale un sessantesimo di secondo, per la camera e per il gioco. Ogni volta disegna le stesse immagini. Esce con codice 1 se il file manca o non è un percorso. Non va con `--camera-move`, `--player` e `--record-path` |
| `--record-path FILE` | All'uscita scrive in FILE la strada che ha fatto la camera |
| `--csv FILE` | Con `--frames` o `--camera-path`: all'uscita scrive in FILE i [numeri della prova](#un-percorso-della-camera), tempi, memoria e GPU |
| `--player first` o `--player third` | Parte camminando, in prima o in terza persona, come con P. Esce con codice 1 se sotto la camera nessuno può stare in piedi |
| `--host [PORTA]` | Apre la partita agli altri, sulla porta 27182 UDP o su quella data (0: una libera). Entra chi mostra la stessa scena con la stessa versione della sandbox, fino a 4 giocatori. Un glTF di `--scene` letto dal sorgente e quello cotto sono due scene diverse, perché gli oggetti che si muovono li aggiunge la cottura. Vedi [la sezione "Network"](#la-sezione-network) |
| `--join INDIRIZZO` | Entra nella partita di un'altra sandbox: `--join 192.168.1.7`, `--join 192.168.1.7:5000`, o `--join lan` per la prima che si trova in rete locale |
| `--spin GRADI` | Fa girare ogni oggetto della scena su sé stesso, di quei gradi al secondo (da −3600 a 3600; positivi a sinistra, visti dall'alto), attorno alla verticale che passa per il centro del suo box. Gira a [passo fisso](game.md), quindi la sezione ["Game"](#la-sezione-game) lo ferma e lo rallenta. Con `--copies 20000` misura quanto costano gli oggetti in movimento. Con `--capture` o `--camera-path` ogni frame vale un passo, qualunque sia la sua durata, così due catture si confrontano |
| `--window LARGHEZZAxALTEZZA` | Apre la finestra di quella dimensione, in coordinate della finestra, ogni lato da 320 a 7680 (di default `1280x720`): per esempio `--window 2560x1440` per le misure sulla RTX 4060. Il sistema delle finestre può darne una più piccola: KWin, sul monitor 2560×1440 con il pannello di Plasma, la ferma a 2560×1366. In una [sessione virtuale](#misurare-senza-disturbare-il-desktop) più grande la dà intera |
| `--threads N` | I thread del job system, compreso il principale, da 1 a 256; di default uno per thread hardware. Decodificano le immagini di una scena (M7.2) e registrano i [pass con molti disegni](render.md#disegni-su-più-thread) (M7.7): con 1 fa tutto il thread principale, per confrontare i tempi. Il log dice quanti sono |
| `--copies N` | Disegna N volte il cubo (da 1 a 20000) o la griglia di sfere (da 1 a 408, cioè fino a 19992 sfere), affiancati: la scena con migliaia di disegni che serve a misurare la CPU, per esempio con `--threads 1` e poi senza, o con `--set r.recording.parallel=off`. Non vale per un file di `--scene`. All'uscita, le statistiche dicono in quante parti è stato registrato ogni pass |
| `--set NOME=VALORE` | Cambia una [variabile dell'engine](render.md#le-variabili) prima dell'avvio, per esempio `--set r.vsync=off` o `--set r.exposure.mode=camera`. Si può ripetere, e vale dopo le altre opzioni. Un valore fuori dall'intervallo diventa l'estremo più vicino, e il log lo dice. Esce con codice 1 se la variabile non esiste o non accetta il valore. L'elenco lo dà il comando `list` della [console](#la-console) |
| `--audio on\|off` | Se suonare sul dispositivo del sistema: di default sì, tranne con `--frames`. Con `off` i suoni vanno nel vuoto, alla stessa velocità |
| `--sound EVENT` | Suona un [evento](audio.md#il-file-degli-eventi) all'avvio, con il nome che ha in `content/sounds/sandbox.sounds.json`: per esempio `--sound Test.Bell`. Esce con codice 1 se non c'è |
| `--settings on\|off` | Se leggere e ricordare le [impostazioni dell'utente](#le-impostazioni-ricordate): di default sì, tranne con `--frames` |
| `--capture FILE` | All'uscita scrive in FILE l'ultimo frame come lo mostra la finestra, grande come lei, senza l'interfaccia, in un PPM binario: con l'esposizione e il tonemapping, oppure la vista del G-buffer. Con questa opzione lo sfondo tiene un solo colore, quindi due catture della stessa vista con un'esposizione fissa sono uguali byte per byte. Aggiunge al frame il pass "Capture". Per confrontare macchine e versioni e guardare un cambiamento anche senza display; `magick FILE immagine.png` la converte |
| `--wait-for-profiler` | Prima di aprire la finestra e di caricare la scena aspetta che un profiler Tracy si colleghi, così la cattura comprende anche l'avvio; Ctrl+C rinuncia. Vale solo nelle build con Tracy, cioè nel preset `profile`: nelle altre la sandbox lo dice ed esce con codice 2 (vedi [Profiling](core.md#profiling)) |
| `--version` | Scrive versione e commit della build, come `kay-sandbox 0.1.2 (35f2b06)`, ed esce |
| `--help` | Elenca le opzioni |

| Variabile d'ambiente | Effetto |
| --- | --- |
| `SDL_VIDEO_DRIVER=offscreen` | Gira senza display, per esempio in uno script o via SSH |
| `SDL_VIDEO_DRIVER=x11` | Usa X11, per esempio se RenderDoc non riesce a catturare su Wayland |
| `KAY_GPU=<testo>` | Usa la GPU il cui nome contiene il testo, per esempio `KAY_GPU=llvmpipe` |
| `KAY_VRAM_BUDGET_MB=<n>` | Simula una GPU con n MiB di memoria video, per esempio `1740` per la classe della Radeon 610M |

Con `SDL_VIDEO_DRIVER=offscreen` la GPU NVIDIA non può presentare: il suo driver non supporta le superfici senza display (`VK_EXT_headless_surface`), quindi la sandbox gira su llvmpipe. Le variabili di `rhi` sono spiegate nella sua [scheda](rhi.md#variabili-dambiente).

Codici di uscita: `0` se tutto è andato bene; `1` per un errore (finestra o device non creati, shader, texture o scena mancanti o illeggibili, [file delle luci](#il-file-delle-luci) illeggibile, nessuna spot con il nome di `--shadow`, `--set` con una variabile sconosciuta o un valore che non accetta, messaggi della validation o del loader Vulkan, memoria video oltre il budget simulato, cattura non scritta); `2` per un'opzione sbagliata.

## Il titolo della finestra

```text
KayEngine Sandbox | 144 fps (2380 possible) | CPU 0.42 ms | GPU 0.01 ms | camera 1.6 1.3 2.4
```

Si aggiorna una volta al secondo, con le medie dell'ultimo secondo:

- **fps:** i frame disegnati davvero. Con il vsync seguono il monitor (75 o 144 sulle due schermate della macchina di sviluppo).
- **possible:** gli fps che la macchina saprebbe preparare senza il vsync, `1000 / max(ms CPU, ms GPU)`. È una stima un po' ottimista: i dettagli sono in [rhi](rhi.md#tempi-della-cpu-e-della-gpu).
- **CPU:** il lavoro della CPU per un frame, compreso quello tra un frame e l'altro, senza le attese del vsync.
- **GPU:** il lavoro della GPU per un frame, dal primo all'ultimo comando. `n/a` se la GPU non scrive timestamp.
- **camera:** la posizione della camera, in metri.

Le medie del titolo le calcola il pannello di debug (`DebugPanel::figures`), anche mentre è nascosto.

## Il pannello di debug

La finestra "KayEngine", in alto a sinistra, è il pannello di debug dell'engine ([render](render.md#il-pannello)), con in fondo le righe della sandbox: la scena (il nome del file, "cube" o "spheres"); la camera, posizione, yaw e pitch nella forma di `--camera`; le parti delle mesh disegnate e quelle scartate dal frustum culling, con il tempo della CPU speso a sceglierle ("Parts 56, culled 84 in 0.010 ms"); i disegni dei trasparenti ("Transparent draws 8", due per ogni parte a doppia faccia); le luci ("Lights 33, shaded 33": quante ne ha la scena e quante ne ha usate il pass "Lighting", al massimo 1024 e nessuna se il pass è spento), e quante ne ha un cluster in media e al massimo. Le ultime sono di qualche frame prima. Mostra, con le medie dell'ultimo secondo:

- gli fps a schermo e quelli possibili, i tempi della CPU e della GPU del frame, e quanto passa dall'input allo schermo ("33.3 ms from the input to the screen"), dove il driver lo dice;
- gli ultimi 600 frame ("Last frames"), in tre grafici: intervallo tra i frame, CPU e GPU, con le linee di 60 e 30 fps, la mediana, il 99° percentile e il massimo, e il numero dei frame in ritardo ([render](render.md#gli-ultimi-frame));
- la tabella dei pass "GBuffer", "AmbientOcclusion", "AmbientOcclusionFilter", "LightClusters", "Lighting", "Exposure" (con l'esposizione automatica), "GBufferView" (quando c'è), "Tonemap" e "ImGui", con i millisecondi della GPU e della CPU di ciascuno; la casella della colonna "On" spegne "GBuffer", che allora pulisce soltanto il G-buffer, "AmbientOcclusion", con il suo filtro, "LightClusters" e "Lighting";
- le impostazioni: il vsync, con il modo di presentazione in uso ("fifo" con il vsync, di solito "mailbox" senza); la [latenza bassa](rhi.md#latenza) ("Low latency"); il limite agli fps ("Frame limit": Off, Display, cioè la frequenza del monitor, oppure 30, 60, 120 o 240), con accanto il limite in uso; l'anisotropia, da "Off" a "16x", che si vede guardando una faccia del cubo di taglio; la risoluzione dell'immagine 3D, dal 25% al 200%, che sotto il 100% fa vedere i pixel ingranditi e sopra è [SSAA](render.md#ssaa), con i pulsanti "SSAA 2x" e "SSAA 4x"; la casella della [risoluzione dinamica](render.md#la-risoluzione-dinamica) ("Dynamic resolution"), con l'obiettivo, il minimo e il grafico della scala; la vista ("View"): l'immagine finale, un target del G-buffer o l'occlusione ambientale, con l'intervallo della profondità ("Depth range") quando si guarda la profondità; il frustum culling, e la casella che ne ferma l'inquadratura ("Freeze its view"): si ferma, ci si sposta con la camera e si vede da fuori che cosa resta della scena; la luce ambiente ("Ambient", da 0 a 10000 cd/m²) e il fattore della luce emessa dai materiali ("Emissive");
- l'occlusione ambientale ("Ambient occlusion"): qualità, raggio, intensità, mezza risoluzione e rimbalzi multipli;
- l'esposizione ("Exposure"): il modo, l'EV100 in uso e quello che l'immagine chiede, la compensazione, i limiti e le velocità di quella automatica, la curva di tonemapping e il dithering;
- la memoria di sistema, con quella della scena e di `render`, e la memoria video; la GPU e il driver, e la casella "ImGui demo", che apre la finestra dimostrativa di ImGui con tutti i suoi elementi;
- durante il [caricamento della scena](#il-caricamento-della-scena), una barra con i pezzi arrivati ("Loading: 40 of 95"), che poi sparisce;
- in fondo, dopo le righe della sandbox, la sezione "Shaders" della sandbox: il pulsante "Rebuild (F5)", che fa ciò che fa F5, l'esito dell'ultima ricompilazione e, se è fallita, l'output del compilatore in un riquadro che scorre;
- la sezione "Content", con le ultime sei [ricariche dei contenuti](#la-ricarica-dei-contenuti) e, se `kay-cook` è fallito, ciò che ha scritto;
- la sezione ["Game"](#la-sezione-game), chiusa all'avvio, che ferma e rallenta il tempo;
- la sezione ["Physics"](#la-sezione-physics), chiusa all'avvio, con i corpi e quanto costano;
- la sezione ["Player"](#la-sezione-player), chiusa all'avvio, con il personaggio e le sue camere;
- la sezione ["Events"](#la-sezione-events), chiusa all'avvio, con i passi e gli urti;
- la sezione ["Audio"](#la-sezione-audio), chiusa all'avvio, con il dispositivo, i volumi, gli eventi da suonare e quelli che suonano;
- la sezione ["Input"](#la-sezione-input), chiusa all'avvio, con il gamepad, la sensibilità e le azioni;
- la sezione "Debug" della sandbox, chiusa all'avvio, con le caselle del [disegno di debug](#il-disegno-di-debug).

Le impostazioni valgono dal frame successivo. Quelle della qualità, dell'esposizione, del vsync e degli fps si ricordano da un avvio all'altro ([sotto](#le-impostazioni-ricordate)); le altre tornano ai valori di default. La finestra si sposta trascinandola; posizione e dimensione delle finestre restano da un avvio all'altro (vedi [File che scrive](#file-che-scrive)).

### La sezione "Quality"

Il preset in uso, e se l'ha scelto il programma ("automatic") o se ne hai cambiato qualcosa ("changed"). Sceglierne un altro mette tutti i suoi valori; "The one for this GPU" torna alla scelta del programma. Al primo avvio su una GPU che non è nell'elenco una finestrella dice che la sandbox sta cercando quello giusto: due o tre secondi.

### La sezione "Game"

Ferma e rallenta ciò che si muove, per guardarlo. Si muovono gli oggetti di `--spin` e quelli della [scena della fisica](#la-scena-della-fisica).

- **"Pause"** ferma il tempo del gioco. La camera libera continua a volare.
- **"One step"**, con il gioco in pausa, lo fa avanzare di un passo, cioè 1/60 di secondo.
- **"Speed"**, da 0,05 a 2, è la velocità del tempo.
- Sotto: i passi fatti e il tempo del gioco, i passi al secondo e i millisecondi della CPU per frame, in media sull'ultimo secondo, e il tempo perso nei frame troppo lunghi (sotto i 15 fps il gioco rallenta).

Dalla console e con `--set` sono `game.paused`, `game.speed` e il comando `game.step`. Non si ricordano da un avvio all'altro.

### La sezione "Physics"

Ogni mesh che la sandbox mostra è solida: ferma, con la sua superficie semplificata, o mossa dal gioco, con il suo solido, quando gira con `--spin`.

- **"Throw a ball" e "Put everything back"**, solo nella [scena della fisica](#la-scena-della-fisica): come i loro tasti.
- **"Bodies" e "moving":** i corpi, e quanti la fisica sta muovendo.
- **"Step":** i millisecondi della CPU di un passo, in media sull'ultimo secondo, con la copia dei corpi nella scena.
- **"Memory":** la memoria della fisica, che è anche tra quelle del pannello e del log all'uscita.
- **"Ahead":** che cosa c'è al centro dell'immagine e a quanti metri, con un raggio dalla camera.

Le forme si vedono con ["Collision shapes"](#il-disegno-di-debug). Una scena cotta le ha già pronte; per una letta dal sorgente, il cubo e le sfere la sandbox le calcola all'avvio. Sono tutte lì prima del primo frame: quelle della stanza si leggono in 2–3 ms.

### La sezione "Player"

- **"Walk from here"** fa entrare il personaggio, come P, e poi diventa "Back to the free camera".
- **"First person" e "Third person"** scelgono la vista, anche prima di entrare.
- **"Field of view", "Camera distance" e "Camera height"** sono il campo visivo verticale di chi cammina e la posizione della camera in terza persona. Si ricordano.
- **"Walking speed", "Running speed" e "Jump"** servono a trovare i valori giusti, e non si ricordano.
- Mentre si cammina dice se è a terra o in aria, se è accovacciato, a che velocità va e che cosa ha trovato `Interact`.

Con il mouse preso dalla vista il pannello non si può toccare: Tab lo libera. Dalla console e con `--set` sono le variabili `player.*`. Chi cade fuori dalla scena torna dove era entrato.

### La sezione "Events"

Gli ultimi otto eventi che [si sentono](game.md#i-suoni-del-gioco), il più recente in alto:

- **i passi e gli atterraggi** di chi cammina, con la superficie e la velocità: "Footstep on wood, 3.0 m/s";
- **gli urti** tra gli oggetti, con i loro nomi, di che cosa sono fatti e l'impulso: "__chair01__02 (fabric) on Table (wood), 21.2 N s".

Le superfici vengono dal `.meta` della scena ([cook](cook.md#il-file-meta)): dove nessuno le ha dette c'è un punto interrogativo.

### La sezione "Audio"

- **L'uscita:** il dispositivo su cui si sente, attraverso che cosa e con quanto ritardo; oppure "No output", quando non ce n'è uno o con `--audio off`.
- **Il costo** di mescolare nell'ultimo secondo, in media e nel caso peggiore, in percentuale di un core. Oltre il 100% si sentirebbero degli scrocchi.
- **Le voci** che si mescolano e quelle [virtuali](audio.md#le-voci-virtuali), che non si possono sentire. Se la [musica](audio.md#la-musica) è rimasta senza un pezzo, qui sotto c'è per quanto tempo ha taciuto.
- **I volumi,** uno per [bus](audio.md#i-bus), ognuno sotto una barra che mostra quanto forte è adesso, da −60 a 0 dB. Con "Silent in the background" la sandbox tace quando passi a un'altra finestra. Si ricordano.
- **Gli eventi** di `content/sounds/sandbox.sounds.json`, ognuno con "Play". Chi ha una distanza resta dov'è la camera in quel momento: allontanati per sentirlo calare.
- **Ciò che suona:** l'evento, quale dei suoi suoni, quanto forte arriva all'orecchio e "Stop". Le istanze virtuali sono in grigio.

Ciò che suona da solo nelle scene:

| Dove | Cosa si sente |
| --- | --- |
| Ovunque si cammini (tasto P, o `--player`) | I passi, su legno, pietra, tappeto o metallo, e gli atterraggi |
| Ovunque si spostino oggetti | Gli urti di legno, metallo, pietra, ceramica, vetro, tessuto e plastica |
| La stanza (`shapespark-example-room.glb`) | La ventola del portatile, sulla scrivania: si sente da vicino |
| Il livello (`test-level.glb`) | Le bocchette dell'aria nei muri e i serbatoi, che ronzano |

La musica non parte da sola: `--sound Test.Music`, o "Play" qui sopra.

| Evento di prova | Cos'è | Cosa fa provare |
| --- | --- | --- |
| `Test.Bell` | Una campanella | Il bus dell'interfaccia: si sente uguale dappertutto |
| `Test.Knock` | Un colpo su una porta, in tre versioni | Le varianti, il volume e l'altezza a caso; si sente fino a 15 m |
| `Test.Hum` | Il ronzio di una macchina, che continua | Le voci virtuali: oltre gli 8 m diventa virtuale, e tornando riprende |
| `Test.Music` | Quattro accordi lenti con qualche nota, 32 secondi che si ripetono | La [musica](audio.md#la-musica) decodificata mentre suona, sul suo bus |

I suoni li genera `python3 content/sounds/make_sounds.py`; con `--vorbis` rifà anche la musica e la ventola, e allora serve `oggenc` (su Fedora `sudo dnf install vorbis-tools`).

### La sezione "Network"

Qui si gioca insieme, con il modulo [net](net.md). Si condividono i giocatori, con i loro personaggi, e ciò che si muove: gli oggetti con una massa del livello, e tutto quello di `--scene physics`. Chi è ospite può lanciare una palla (F) e rimettere tutto a posto (R): lo chiede a chi ospita, che lo fa per tutti.

**Gli altri vedono solo chi cammina.** La camera libera non ha un corpo: P, o `--player first`, fa comparire una capsula con una visiera, di un colore diverso per ogni giocatore, girata dove guarda chi la muove in prima persona. Dei loro passi e degli urti si sente il suono.

- **Da soli**: il proprio nome, il pulsante "Host a session", un indirizzo in cui entrare, e l'elenco delle partite trovate in rete locale. Quelle con un'altra scena o un'altra versione si vedono ma non si possono scegliere: passandoci sopra si legge il perché.
- **In una partita**: la porta aperta, per chi ospita; i giocatori con ritardo, pacchetti persi e KiB al secondo; "Put out" per allontanare qualcuno; "Close the session" o "Leave" per tornare da soli.
- **Chi è ospite** legge anche di quanto vede gli altri in ritardo ("Shown") e quante volte chi ospita ha corretto il suo personaggio ("Put right"), di quanto e a che costo. Camminando in un posto in cui niente si muove il numero resta fermo.
- **"Simulate a bad network"**: ritardo, variazione del ritardo, pacchetti persi e fuori ordine, per vedere il gioco come lo vede chi ha una rete peggiore. Sono anche le variabili `net.simulated.delay`, `net.simulated.jitter`, `net.simulated.loss` e `net.simulated.reordered`.

Il nome è la variabile `net.playerName`, e si ricorda tra una volta e l'altra.

Per provare con due sandbox sullo stesso computer, in due terminali:

```sh
./build/release/bin/kay-sandbox --level room --player third --host --set net.playerName=Anna
./build/release/bin/kay-sandbox --level room --player third --join lan --set net.playerName=Bruno
```

Chi cammina quando la partita comincia, o finisce, continua a camminare da dov'era.

### La sezione "Input"

- **Il gamepad:** il nome di quello usato per ultimo, e "Rumble", che lo fa vibrare. Si collega e si scollega mentre la sandbox gira.
- **La sensibilità:** del mouse e dello stick, l'inversione di ciascuno, la zona morta e la curva degli stick ([cosa vogliono dire](game.md#sensibilità-e-stick)). Se la camera si muove da sola con lo stick fermo, alza "Stick dead zone".
- **Le azioni:** cosa muove ciascuna, e il suo valore in questo momento. È il posto in cui guardare se un tasto o un gamepad non risponde.
- **"Default bindings"** toglie i collegamenti cambiati con `input.bind`.

### Le impostazioni ricordate

Ciò che cambi dal pannello o dalla console, se la variabile ha il flag [`Saved`](render.md#le-variabili), si ritrova all'avvio dopo: sta in `settings.json`, nella [cartella dei dati utente](#file-che-scrive), scritto un secondo dopo l'ultimo cambiamento e all'uscita ([io](io.md#le-impostazioni-salvate)).

- **Le opzioni** (`--no-vsync`, `--aa`, `--set` e le altre) vincono sul file, ma valgono solo per quella volta: non finiscono nel file, e la scelta di prima resta.
- **Con `--frames`** il file non si legge e non si scrive, perché una misura o una cattura deve partire sempre dagli stessi valori. `--settings on` e `--settings off` decidono diversamente.
- **L'esposizione** ha un default diverso per scena: automatica per un file, quella della camera per il cubo e le sfere. Una volta scelta vale per tutte; `reset r.exposure.mode` nella console la rimette al default.
- **I tasti cambiati** con `input.bind` stanno in un file loro, `input.json`, con le stesse regole: con `--frames` valgono quelli del gioco.
- **Il preset di qualità** sta in un file suo, `quality.json`. `settings.json` tiene solo ciò che hai cambiato rispetto al preset.
- Per ripartire da zero si cancellano `settings.json`, `quality.json` e `input.json`.

### La console

F2 apre la [console dell'engine](render.md#la-console), in basso a destra la prima volta: le ultime 1000 righe del log e una riga in cui scrivere.

```text
list shadow              le variabili con "shadow" nel nome, con i valori
help r.shadow.filter     cosa fa, cosa accetta, il default
r.shadow.filter single   la cambia; anche r.shadow.filter = single
r.vsync                  la mostra
reset r.shadow.filter    il default
clear                    svuota la console
input.list               le azioni e i tasti che le muovono
input.bind camera.Fast Space   cambia i tasti di un'azione
input.reset              rimette quelli del gioco
```

- Tab completa nomi e valori, su e giù richiamano le righe scritte prima, Esc svuota la riga e poi chiude la console.
- Le variabili sono le impostazioni del pannello: chi cambia una cosa da una parte la trova cambiata dall'altra.
- Il default è quello dell'engine o della scena, non quello delle opzioni: con `--no-vsync`, `reset r.vsync` riaccende il vsync.
- Due variabili si leggono solo all'avvio, quindi si danno con `--set`: `jobs.maxThreads`, il massimo dei thread del job system quando `--threads` non c'è, e `rhi.gpuMarkers`, che con `off` spegne i [marcatori della GPU](rhi.md#marcatori-della-gpu).
- Ciò che si scrive va anche nel log su file, con la risposta.

### Il disegno di debug

La sezione "Debug" del pannello, o `--debug-draw`, sceglie cosa disegnare sopra l'immagine con il [disegno di debug](render.md#il-disegno-di-debug) di `render` (`sandbox/src/DebugShapes.h`). Le linee sono nascoste da ciò che sta davanti, e restano nella cattura.

- **"Boxes of the parts"** (`boxes`): il box nel mondo di ogni parte delle mesh, quello che il frustum culling confronta con l'inquadratura. Verde se il pass "GBuffer" disegna la parte, rosso se il culling la lascia fuori. Con il culling attivo e libero i rossi sono fuori dall'immagine: si vedono fermando l'inquadratura ("Freeze its view") e spostandosi.
- **"Frustum of the culling"** (`culling`): ciò che vede la camera fermata da "Freeze its view", fino a 15 m, in azzurro. Senza quella casella non si disegna: il frustum della camera libera è il bordo dell'immagine.
- **"Lights"** (`lights`): ogni luce del colore della sua luce, portato al più chiaro. Una piccola sfera dove sta una luce puntiforme o spot; la sfera della portata, se la luce ne ha una; il cono esterno di una spot, lungo quanto la portata o 1,5 m; una freccia di 1,5 m lungo una luce direzionale. Con l'interfaccia visibile, accanto a ogni luce c'è il suo nome; l'interruttore "DebugDraw" del pannello spegne anche i nomi, insieme alle linee. Se una spot fa ombra, anche il frustum della sua shadow map, in giallo, lungo 3 m.
- **"Cells and portals"** (`cells`): le [celle](scene.md#celle-e-portali) di un livello, con i loro nomi: gli spigoli in blu, in bianco quelli della cella in cui sta la camera, in rosso quelli delle celle che non si vedono, 35 cm dentro il volume, perché sul confine li coprirebbero i pannelli delle pareti. I portali in giallo, con le diagonali; in ciano, appena davanti alla camera, il rettangolo dell'immagine che mostra ogni portale attraversato. "Freeze its view" tiene ferme anche le celle visibili mentre la camera si sposta. In una scena senza celle non disegna nulla.
- **"Collision shapes"** (`collision`): i triangoli delle [forme della fisica](fisica.md#le-forme) entro 20 m dalla camera, al più 60.000. In blu ciò che non si muove mai, in giallo ciò che muove il gioco, in verde ciò che muove la fisica, in ciano ciò che dorme finché qualcosa non lo tocca. Sono disegnate un poco più vicine alla camera, così coprono la superficie su cui stanno. Ogni triangolo sono tre linee: nella stanza costano 8,4 ms di CPU per frame, nella scena della fisica 0,6.
- **"Light probes"** (`probes`): le [sonde di luce](game.md#la-luce-di-un-livello) di un livello passato da `kay-bake`, entro sei metri dalla camera: una sfera bianca con la luce di ogni sonda, una croce rossa per quelle dentro un solido. Le sfere sono oggetti dell'immagine, non linee; con `--view lightmap` mostrano la sola luce delle sonde.
- **"Reflection probes"** (`reflections`): le [sonde di riflessione](scene.md#i-riflessi) dello stesso livello: una sfera a specchio dove ognuna è stata fatta, che mostra la sua immagine, e in azzurro la scatola di ciò che la riflette.

### La finestra "Scene"

In alto a destra; al primo avvio è ridotta alla barra del titolo, e si apre con la freccia. Elenca le luci della scena, le cambia mentre la sandbox gira e le salva. Sta nella sandbox (`sandbox/src/SceneWindow.cpp`) e non nel pannello di `render`, che la scena non la conosce.

- **L'elenco** dice nome, tipo e intensità di ogni luce. Un clic ne sceglie una, e sotto compaiono i suoi comandi.
- **"Add light"** aggiunge una lampadina da 800 lumen, cioè una puntiforme da 64 candele, dove sta la camera, e la sceglie. **"Delete"** toglie la luce scelta; l'oggetto che la porta, come una lampada di un livello, resta.
- **I comandi della luce:** il tipo; il colore; l'intensità, in candele, o in lux per le direzionali (sotto quella di una puntiforme c'è scritto quanti lumen sono); la portata ("Range", 0 per nessun limite); i due coni degli spot; la posizione; la direzione, con yaw e pitch come quelli della camera. Un valore si cambia trascinandolo, o scrivendolo dopo un Ctrl+clic.
- **"Casts the shadow"**, solo per le spot: la luce scelta fa [ombra](render.md#lombra-della-spot). Una sola luce alla volta, quindi accenderla su una spot la spegne sulle altre; spenta, nessuna luce fa ombra. All'avvio nessuna luce fa ombra, a meno che il file delle luci o `--shadow` ne scelgano una.
- **"Move to the camera"** porta la luce dove sta la camera e la gira verso ciò che la camera guarda: è il modo più rapido di mettere una spot.
- **"Save lights"** scrive tutte le luci nel [file delle luci](#il-file-delle-luci) della scena, o nel livello aperto con `--level`; accanto al pulsante si legge se ci sono modifiche non salvate, o se il salvataggio è fallito. È spento per il cubo, per le sfere e con `--lights`, che non hanno un file delle luci.
- **"Entities and components"**, chiusa all'avvio, dice quante entità ha la scena e quante hanno ogni [componente](scene.md#entità-componenti-e-query).

Una modifica vale già nel frame che si sta disegnando. Chi chiude senza salvare la perde.

### Vsync e cattura dello schermo

Con il vsync, su Wayland il ritmo dei frame lo decide il compositor. Su KWin (Plasma 6.8.4, driver NVIDIA 620.85) questo abbassa gli fps in due casi, misurati il 14 dicembre 2026:

| Situazione | fps con il vsync |
| --- | --- |
| Finestra visibile | quelli del monitor (75 o 144) |
| Finestra coperta del tutto da altre finestre | quelli del monitor: coprirla non rallenta |
| Finestra ridotta a icona | circa 30 |
| Condivisione dello schermo attiva (Discord), finestra sul monitor condiviso | 20–30 |
| Condivisione dello schermo attiva, finestra sull'altro monitor | quelli del monitor |

Durante la condivisione KWin rallenta la presentazione con il vsync solo sul monitor catturato. La sandbox passa quasi tutto il frame dentro `vkAcquireNextImageKHR`, ad aspettare il suo turno, mentre la CPU e la GPU lavorano meno di 1 ms per frame. Più immagini nella swapchain non cambiano nulla. Non è un errore dell'engine, ma il gioco ne risente.

**Mentre condividi lo schermo:** spegni il vsync e metti il limite su "Display" dal pannello, oppure parti con `--no-vsync --fps-limit display`. Il monitor catturato continua ad aggiornarsi al suo ritmo, e con il limite la sandbox gli dà un frame per ogni refresh, senza disegnarne migliaia inutili. Misure sul monitor a 143,86 Hz, durante la condivisione:

| Impostazioni | fps della sandbox | Frame mostrati da KWin |
| --- | --- | --- |
| Vsync | 20 | 20 al secondo |
| Vsync e limite "Display" | 20: il limite non aiuta | 20 al secondo |
| Senza vsync, limite "Display" | 144 (frame da 6,95 ms) | 140 al secondo |
| Senza vsync, limite 72 | 72 | 71 al secondo, tutti regolari |

I frame mostrati vengono dai frame callback di Wayland che la sandbox riceve, letti con `WAYLAND_DEBUG=client`. Senza vsync i frame non sono agganciati al refresh: qualche frame resta sullo schermo per due refresh. Un divisore della frequenza, come 72 su 144, è il più regolare. I dettagli sono in [ARCHITECTURE.md §9](../../ARCHITECTURE.md#9-stato).

## Ricompilare gli shader (F5)

Si modifica uno shader in `shaders/`, si preme F5 nella sandbox, e il frame dopo la fine della ricompilazione disegna con lo shader nuovo:

1. F5 lancia `cmake --build <cartella di build> --target kay-shaders` con il CMake e la cartella che hanno compilato la sandbox: la build li scrive nel programma (le definizioni `KAY_CMAKE_COMMAND` e `KAY_BUILD_DIR` in `sandbox/CMakeLists.txt`). Il comando gira in un processo a parte ([platform](platform.md#lanciare-un-programma)) e la sandbox continua a disegnare; mentre gira, il pannello dice da quanti secondi. Un secondo F5 durante la ricompilazione non fa nulla.
2. Se la ricompilazione riesce, la sandbox chiama `Device::reloadShaders` ([rhi](rhi.md#ricaricare-gli-shader)): le pipeline dei pass ("GBuffer", che ne ha sei, "AmbientOcclusion" e "Exposure", con due ciascuno, "Lighting", "GBufferView", "Tonemap" e "ImGui") il cui SPIR-V è cambiato si ricostruiscono, e il frame successivo le usa. Il log e il pannello dicono quante sono, per esempio "Built in 0.5 s: 1 of 14 pipelines reloaded" dopo una modifica a `tonemap.slang`.
3. Se la ricompilazione fallisce, per esempio per un errore di sintassi, le pipeline restano quelle di prima. L'output del compilatore va nel log, come errore, e nel pannello. Se uno shader compila ma non va bene per la sua pipeline, per esempio perché manca un entry point, quella pipeline tiene lo shader vecchio e il log dice perché.

Gli shader si ricompilano con le stesse regole della build: validazione con `spirv-val` e avvisi trattati come errori. Sulla Radeon 610M, in `debug`, ricompilare `mesh.slang` richiede circa mezzo secondo, e ricostruire la pipeline 9 ms, durante i quali il frame si ferma.

F5 serve solo durante lo sviluppo: una sandbox copiata altrove, senza la sua cartella di build, lo dice nel pannello e non fa altro. Le modifiche a un modulo di `shaders/common/` ricompilano tutti gli shader che lo importano.

## Statistiche dei frame

Con `--frames N`, all'uscita il log riporta le serie di millisecondi del frame, della CPU, della GPU e di ogni pass, poi gli fps. Una prova in `debug`, con il vsync, sul monitor a 75 Hz, del 14 dicembre 2026 (M3.4), quando il cubo si disegnava nel pass "Cube", che da M4.3 ha lasciato il posto a "GBuffer", e "Tonemap" si chiamava "Output":

```text
[info ] Frame time over 599 frames: mean 13.291 ms, median 13.362, p95 13.892, p99 15.749, max 18.392 ms (vsync on)
[info ] CPU time over 597 frames: mean 0.769 ms, median 0.742, p95 1.010, p99 1.397, max 2.686 ms
[info ] GPU time over 597 frames: mean 0.115 ms, median 0.095, p95 0.261, p99 0.299, max 0.406 ms
[info ] GPU time of pass "Cube" over 597 frames: mean 0.042 ms, median 0.028, p95 0.094, p99 0.130, max 0.236 ms
[info ] CPU time of pass "Cube" over 599 frames: mean 0.147 ms, median 0.139, p95 0.203, p99 0.280, max 0.943 ms
[info ] GPU time of pass "Output" over 597 frames: mean 0.049 ms, median 0.041, p95 0.112, p99 0.117, max 0.144 ms
[info ] CPU time of pass "Output" over 599 frames: mean 0.070 ms, median 0.065, p95 0.089, p99 0.117, max 0.851 ms
[info ] GPU time of pass "ImGui" over 597 frames: mean 0.025 ms, median 0.022, p95 0.057, p99 0.058, max 0.061 ms
[info ] CPU time of pass "ImGui" over 599 frames: mean 0.059 ms, median 0.056, p95 0.078, p99 0.097, max 0.186 ms
[info ] Frame rate: 75 fps on screen, 1300 possible (limited by the CPU)
```

- **Frame time:** i millisecondi tra un frame disegnato e il successivo, quindi il ritmo reale, vsync e limite agli fps compresi. Tra parentesi lo stato del vsync e, se c'è, il limite: per esempio "(vsync off, limit 144 fps)". Gli intervalli che comprendono frame saltati, per esempio con la finestra ridotta a icona, non contano: sono pause, non frame. **CPU time** e **GPU time:** i tempi di [rhi](rhi.md#tempi-della-cpu-e-della-gpu). Il primo frame non conta, perché crea anche la swapchain, e gli ultimi due non hanno ancora i tempi quando la sandbox esce.
- **Time from the input to the screen** (da M17.4): quanto passa da quando la sandbox può leggere l'input a quando il frame è sullo schermo ([rhi](rhi.md#latenza)). Manca dove il driver non lo dice. Con `SDL_VIDEO_DRIVER=offscreen` lo schermo non c'è, e il numero non vuol dire niente.
- **CPU time of the game** (da M10.2): il tempo della CPU speso nei [passi fissi](game.md) e nell'interpolazione. È compreso in quello della CPU.
- **CPU time of the physics** (da M10.4): la parte dei passi fissi che va alla [fisica](fisica.md), con la copia dei corpi nella scena. È compreso in quello del gioco.
- **CPU time of the culling** (da M6.1): il tempo della CPU speso, a ogni frame, a elencare le parti delle mesh e a scegliere quelle che la camera può vedere. È compreso in quello della CPU.
- **GPU time of pass** e **CPU time of pass:** il tempo della GPU di ogni pass del grafo, dal suo timer, e quello che la CPU ha speso a registrarlo, nell'ordine in cui i pass compaiono. Un pass che manca in alcuni frame, come "ImGui" quando il pannello è nascosto, ha meno frame degli altri.
- Per ogni serie: media, mediana, 95° e 99° percentile, massimo. I percentili dicono quanto sono regolari i frame: un p99 molto più alto della mediana vuol dire scatti.
- **Frame rate:** gli fps a schermo, dalla media dei frame time, e quelli possibili, dalle medie di CPU e GPU, con quale delle due limita.
- Con il vsync acceso il frame time segue lo schermo: a 75 Hz la media è circa 13,3 ms, a 144 Hz circa 6,9 ms, qualunque sia il lavoro. I tempi della CPU e della GPU invece restano quelli del lavoro, quindi gli fps possibili si leggono anche con il vsync. Con il vsync la GPU lavora a frequenze basse e i suoi tempi crescono: nella prova sopra 0,115 ms per frame, contro 0,025 senza vsync.
- I numeri dipendono dal preset: in `debug` la validation rallenta molto la CPU. Per misurare si usa `profile` o `release`.
- Sulla RTX 4060, finestra 1280×720, senza vsync, il 14 dicembre 2026 (M3.4): in `release` 0,11 ms di CPU e 0,025 di GPU per frame, circa 4000 fps a schermo; in `debug` 0,59 ms di CPU, circa 1300 fps. Senza pannello (`--no-interface`) la CPU scende a 0,07 ms in `release` e a 0,37 in `debug`: il pannello costa circa 0,045 ms di CPU per frame in `release` (i dettagli in [render](render.md#costo-del-pannello)). Rispetto a M3.3 (0,07 ms di CPU, 6800–6900 fps) ci sono in più il pannello, il pass "Output" e l'immagine 3D separata; gli fps a schermo calano più della CPU e della GPU perché, a questi ritmi, contano anche le attese di `beginFrame` e la presentazione, che i tempi della CPU non comprendono.
- Le misure qui sotto sono di M3.4–M3.6, con il pass "Cube", che disegnava il cubo senza G-buffer. Quelle del pass "GBuffer" sono nelle note di lavoro di M4.3 in [TODO.md](../../TODO.md).
- I pass, sulla RTX 4060 in `release`: "Cube" 0,010 ms di GPU e 0,020 di CPU, "Output" 0,010 e 0,004, "ImGui" 0,005 e 0,004. Con la risoluzione al 50% "Cube" scende a 0,006 ms e al 25% a 0,005; "Output" resta a 0,010, perché scrive comunque tutti i pixel della finestra.
- Su llvmpipe, che fa il lavoro della GPU sul processore e dà un'idea di una GPU debole, in `release`: "Cube" 1,9 ms al 100%, 1,06 al 50%, 0,78 al 25%; "Output" circa 2,1 ms a ogni risoluzione; "ImGui" 1,3 ms.
- Sulla Radeon 610M, in `release`, il 14 dicembre 2026: 0,13 ms di CPU e 0,32 di GPU per frame, circa 2500 fps a schermo, e qui il limite è la GPU. "Cube" costa 0,13 ms al 100%, 0,07 al 50% e 0,02 al 25%; "Output" 0,15 ms al 100%, 0,13 al 50% e 0,11 al 25%; "ImGui" 0,03. "Output" era il costo minimo di ogni pass a schermo intero: a 1280×720 vale 0,15 ms, a 2560×1440 si può stimare quattro volte tanto, circa 0,6 ms. Le misure complete sono nelle note di lavoro di M3.6 in [TODO.md](../../TODO.md).

### Un percorso della camera

Due misure si confrontano solo se hanno disegnato le stesse immagini. Un percorso è la strada della camera in un file JSON, che la sandbox ripete sempre uguale:

```sh
./build/release/bin/kay-sandbox --level room --record-path giro.json            # vola nella stanza, poi chiudi
./build/release/bin/kay-sandbox --level room --camera-path giro.json --no-vsync --no-interface --csv giro.csv
```

- **Registrare:** il percorso comincia quando la camera si muove e finisce quando si ferma per l'ultima volta. C'è un punto ogni quarto di secondo. Vale qualunque cosa muova la camera, anche chi cammina con `--player`.
- **Ripetere:** ogni frame fa avanzare la camera e il gioco di un sessantesimo di secondo, per quanto tempo ci metta davvero, e tra un punto e l'altro la camera segue una curva morbida. Il frame 300 mostra sempre la stessa scena, anche con oggetti che girano: sulla stessa GPU l'immagine è identica a 20 e a 100 fps. Alla fine del percorso la sandbox esce, o prima con `--frames N`, per esempio per guardare con `--capture` che cosa si vede a metà.
- **Scriverlo a mano:** bastano pochi punti, come in `tests/perf/paths/room.json`. Ogni punto ha i secondi dall'inizio, la posizione in metri e gli angoli in gradi, come li scrive il pannello per `--camera`. Il primo sta a zero secondi.

`--csv FILE` scrive i numeri della prova, con `--frames` o `--camera-path`. Ha tre colonne: che cosa (`measure`), l'unità e il valore.

- **La prova:** versione, commit, GPU, driver, dimensione dell'immagine, numero di frame.
- **Memoria e avvio:** la memoria di sistema e quella video alla fine, e i secondi dall'avvio alla fine del primo frame (`start`).
- **I tempi:** per il frame, la CPU, la GPU, ogni pass e le altre serie del log: media, mediana, 95° e 99° percentile, massimo, e la media dell'1% e dello 0,1% dei frame peggiori. Queste due sono gli scatti, che la media di tutti nasconde.

### Il test di prestazioni

Ripete cinque casi e confronta i tempi con quelli salvati per la stessa GPU: dice se una modifica ha rallentato l'engine. Dura circa due minuti e si lancia a computer fermo, sulla build `release`:

```sh
ctest --test-dir build/release -C perf -R kay-perf --output-on-failure
```

Il `ctest` normale non lo esegue: con altri programmi che lavorano i numeri non dicono niente.

- **I casi** sono in `tests/perf/cases.json`, e i loro percorsi in `tests/perf/paths/`:
  - per la GPU, la stanza a 1280×720 e a 1920×1080, e il livello di prova a 1920×1080;
  - per la CPU, 20.000 cubi in un'immagine piccolissima, fermi (`draws-cpu`) e che girano (`moving-cpu`).
- **Un caso confronta solo chi è al limite**, la GPU o la CPU. L'altra a ogni frame aspetta, e il sistema la addormenta o la rallenta come vuole: nella stanza la stessa CPU mette 0,38, 0,63 o 0,87 ms per lo stesso lavoro, secondo il minuto. Per questo i tempi della CPU nel CSV di un caso della GPU non si confrontano.
- **Ogni caso gira tre volte** e di ogni numero conta il migliore, perché ciò che fa il resto del computer può solo rallentare. I casi oltre un limite si ripetono alla fine, dopo tutti gli altri: un disturbo passa, un peggioramento vero resta. Se gli altri programmi stanno usando la CPU, lo dice.
- **I numeri di riferimento** stanno in `tests/perf/machines/`, un file per GPU. Su una GPU nuova il test non confronta niente e lo dice: il file si crea con il comando qui sotto e va nel repository.
- **I limiti** (`LIMITS` in `tests/perf/run.py`) dicono di quanto si può peggiorare: 5% sulla mediana della GPU, 10% su quella della CPU, 15% e 35% sui frame peggiori, 2% sulla memoria video, 25% su quella di sistema, che cambia da sola da un giro all'altro. A ogni limite si aggiunge un piccolo margine fisso.
- I CSV di ogni giro restano in `build/release/perf/`.

```sh
python3 -I tests/perf/run.py build/release/bin/kay-sandbox --update        # una macchina nuova, o un costo in più voluto
python3 -I tests/perf/run.py build/release/bin/kay-sandbox --case room-720p  # un caso solo
```

### Provare i preset sulla tua GPU

```sh
SDL_VIDEO_DRIVER=offscreen ./build/release/bin/kay-sandbox --level room --window 1920x1080 --measure-gpu
```

In cinque secondi prova i quattro preset e scrive in `content/settings/gpus.json`, tra i sorgenti, i millisecondi di ognuno, la GPU, il driver e il preset giusto. Una GPU che c'è già prende la misura nuova. Poi il file va nel repository con un commit: da lì in avanti chi ha quella GPU parte subito con il suo preset. Niente viene mandato via internet.

- Scena e dimensione della finestra sono sempre quelle del comando, altrimenti i numeri non si confrontano.
- Con i programmi aperti che usano la GPU la misura viene più lenta: meglio chiuderli.

### Misurare la latenza

La latenza dipende dallo schermo: serve una finestra vera, e con lo schermo spento KWin la aggiorna 20 volte al secondo. Un KWin virtuale, con il suo schermo a 60 Hz e separato dalla sessione, dà numeri che si ripetono a qualunque ora:

```sh
cat > /tmp/misura.sh <<'FINE'
#!/bin/bash
for latenza in on off on off; do
    SDL_VIDEO_DRIVER=wayland ./build/release/bin/kay-sandbox --level room --preset high \
        --frames 900 --no-interface --set r.lowLatency=$latenza 2>&1 | grep -E "Frame time|input to the screen"
done
FINE
chmod +x /tmp/misura.sh
env -u WAYLAND_DISPLAY -u DISPLAY dbus-run-session -- kwin_wayland --virtual --width 1920 --height 1080 \
    --socket kay-virtual --no-lockscreen --exit-with-session /tmp/misura.sh
```

Gli fps devono restare gli stessi con e senza: una latenza bassa che perde frame non è un guadagno.

### Misurare senza disturbare il desktop

Una finestra che si apre durante una misura prende il fuoco a chi sta lavorando. Su Wayland con KWin la sandbox può girare in una sessione virtuale, che usa la stessa GPU e non mostra nulla. Serve un piccolo script, per esempio `misura.sh`:

```sh
#!/bin/sh
unset DISPLAY
export SDL_VIDEO_DRIVER=wayland
./build/release/bin/kay-sandbox --scene shapespark-example-room.glb --no-vsync --no-interface \
    --frames 1200 --window 2560x1440 > misura.log 2>&1
```

```sh
XDG_DATA_HOME=$(mktemp -d) dbus-run-session -- kwin_wayland --virtual --width 2800 --height 1700 \
    --no-lockscreen --no-global-shortcuts --exit-with-session ./misura.sh
```

- **Lo schermo virtuale deve essere più grande della finestra:** se è uguale, KWin toglie 28 righe per la barra del titolo, e le misure sarebbero a 2560×1412.
- `XDG_DATA_HOME` tiene separata la cache delle pipeline: senza `DISPLAY` il driver NVIDIA si presenta con un altro identificativo e la cache del desktop verrebbe riscritta.

## La griglia di sfere

```sh
./build/release/bin/kay-sandbox --scene spheres
```

49 sfere dello stesso arancio ([assets](assets.md#la-griglia-di-sfere)), in 7 righe e 7 colonne: da sinistra a destra cresce la rugosità, dal basso in alto il metallo. Le illuminano una luce direzionale, da dietro la camera, e una puntiforme da destra. Serve a controllare i materiali a colpo d'occhio, per esempio mentre si cambia uno shader e si preme F5. Cosa guardare:

- **Da sinistra a destra** i riflessi si allargano e si spengono, senza salti da una sfera all'altra. Nelle prime colonne sono due: quello della luce direzionale al centro e quello della puntiforme a destra.
- **In basso**, i materiali che non sono metalli: il colore arancio è luce diffusa, e i riflessi sono bianchi.
- **In alto**, i metalli: nessuna luce diffusa, e i riflessi prendono il colore del materiale. Attorno ai riflessi i metalli lisci sono scuri, perché da riflettere hanno solo le due luci e la luce ambiente uniforme; una stanza da specchiare arriverà con le sonde (M15).

La camera sta di fronte, a circa 5 m, con un campo visivo di 20°: con quello solito di 60°, da vicino, le sfere negli angoli sembrerebbero ovali. L'esposizione è quella della camera, perché lo sfondo scuro ingannerebbe la misura. La finestra "Scene" cambia anche le luci delle sfere, ma non le salva.

Il controllo esatto lo fa un test, che confronta i pixel con la BRDF calcolata sulla CPU ([render](render.md#lilluminazione)).

## La scena della fisica

```sh
./build/release/bin/kay-sandbox --scene physics
```

Un recinto di 16 × 14 m e, davanti, un percorso di 16 × 14 per chi cammina: li fa il programma, per vedere che cosa sa fare la [fisica](fisica.md) e metterci le mani:

- **Una torre di nove casse** che pende troppo: crolla da sola appena la scena parte.
- **Una piramide di 28 casse** che sta in piedi, finché una palla non la colpisce.
- **Una rampa** da cui scendono sfere, capsule e due solidi convessi, uno a venti facce e un prisma a dieci lati. Le strisce fanno vedere come girano.
- **Una piattaforma** che va avanti e indietro in otto secondi, salendo e scendendo, e porta tre casse. La muove il gioco, non la fisica.
- **Le palle:** il tasto sinistro del mouse o F ne lancia una da 10 kg, a 18 m/s, dalla camera. Ce ne stanno 64: una in più prende il posto della prima.
- **Il percorso**, che si prova con `--player first` o con P. In verde ciò che si sale, in rosso ciò che non si sale:
  - cinque gradini, da 10 a 50 cm: si salgono fino a 30;
  - una scala di otto gradini, fino a un bordo a 1,6 m da cui saltare giù;
  - cinque pendenze, di 15°, 30°, 40°, 50° e 60°: si sale fino a 45°, e dalle altre si scivola;
  - un passaggio alto 1,3 m, dove si passa solo accovacciati;
  - quattro casse da 5, 25, 80 e 200 kg: si spingono le prime due.
- **R** rimette tutto a posto. Ripartono anche la torre e la rampa, e a parità di passi finiscono nello stesso punto.

Da provare insieme:

- `--debug-draw collision`, o "Collision shapes" nel pannello: in verde ciò che si muove, in ciano ciò che si è addormentato. Colpire la piramide la sveglia.
- La sezione "Game": "Pause", "One step" e "Speed" fermano e rallentano il crollo.
- `--spin 45`: girano il pavimento, le pareti e la rampa, e trascinano ciò che toccano.

Attorno alle ombre in movimento si vedono dei puntini scuri: è un difetto noto dell'antialiasing temporale ([ARCHITECTURE.md §9](../../ARCHITECTURE.md#9-stato)), che con `--aa none` non c'è.

## La stanza di prova

La stanza di prova è la "Shapespark example room": un soggiorno con balcone di circa 8 × 14 m, CC0 1.0, con 1,15 milioni di triangoli, 74 materiali e 31 immagini in un `.glb` da 63 MB. Non sta nel repository: si scarica una volta dalla fonte, con lo SHA256 controllato (fonte, licenza e contenuto in `content/scenes/README.md`).

```sh
cmake -P content/scenes/download.cmake       # in content/scenes/; se la connessione cade, riprende da dove era
cmake --build --preset release               # la copia in build/release/bin/content/scenes/
./build/release/bin/kay-sandbox --scene shapespark-example-room.glb
```

- La build la [cuoce](cook.md), e la sandbox legge i file cotti in circa 60 ms. Dal sorgente (`--content source`) ne servono circa 600 in `release` con 8 thread, quasi tutti per decodificare le immagini e generare le mipmap. Il log lo riporta, con il numero di nodi, mesh, triangoli, materiali e immagini.
- I vetri di finestre, tavolo, stufa, lampada e bicchieri sono trasparenti. Il file li dichiara opachi, e li corregge il `.meta` della scena ([cook](cook.md#il-file-meta)): dal sorgente restano opachi.
- **Alcuni oggetti si muovono**, quando chi cammina li spinge o qualcosa li colpisce: le sette sedie, il vaso con la pianta, l'altro vaso, la candela, i libri sul tavolo e due lampade. Stanno nel `.meta` con il loro peso. La luce di una lampada spostata resta dov'era, perché il file delle luci non sa a chi appartiene. Dal sorgente non si muove niente.
- Dal sorgente il log elenca i 9 materiali `BLEND` che diventano opachi ([import](import.md)) e avvisa per ognuna delle 17 immagini più grandi di 1024 pixel, che si riducono: quelle cotte arrivano a 2048.
- Il file non ha luci: le sue lampade sono accese da un [file delle luci](#il-file-delle-luci) che sta nel repository. In ognuna delle cinque lampade c'è una luce dal colore caldo: tre puntiformi da 64 candele, cioè lampadine da circa 800 lumen, e due spot rivolte verso il basso. Una spot dal soffitto, "Ceiling spot", illumina il divano e il tappeto, ed è quella che fa ombra: per darla a un'altra spot servono `--shadow Lamp_04`, per esempio, o la casella "Casts the shadow" nella finestra "Scene". L'elenco completo è nel [README delle scene](../../content/scenes/README.md#le-luci-della-stanza).
- Nessuna luce fa ancora ombra: la luce attraversa i paralumi, i mobili e i muri. Il paralume di una lampada accesa non si illumina da dentro, perché il suo materiale non lascia passare la luce.
- L'unico materiale emissivo è quello dei globi della lampada da tavolo. Vale 1, che in glTF è 1 cd/m², molto meno di un globo acceso: con `--scene` la sandbox moltiplica l'emissivo per 100 (`kSceneEmissiveScale`, "Emissive" nel pannello), e i globi escono bianchi ([render](render.md#lunità-dellemissivo)). Non lo fa con i file che dichiarano quanto brillano i loro materiali, come il livello di prova (`sandbox::givesLuminances`).
- Sulla Radeon 610M, a 1280×720 in `release`, senza vsync e con il portatile a batteria, la stanza gira a circa 60 fps, 88 con l'occlusione ambientale spenta: il pass "GBuffer" costa circa 6 ms, l'occlusione 4,7, "Lighting" 3 con le sei luci. Usa 211 MiB di memoria video (15 dicembre 2026, note di M5.5 in [TODO.md](../../TODO.md)).
- Sulla RTX 4060, in `release` e con il frustum culling (M6.1), la stanza gira a circa 1130 fps a 1280×720 e a 320 a 2560×1440. Usa 206 e 288 MiB di memoria video (15 dicembre 2026).
- Il file non ha mappe di occlusione: la vista "Map occlusion" è tutta bianca. In "Ambient occlusion" si vedono gli angoli, i libri, il divano, i quadri sul muro e le gambe delle sedie; nell'immagine finale l'effetto è leggero vicino alle lampade, la cui luce l'occlusione non tocca, e si vede meglio dove arriva quasi solo la luce ambiente.

### Il livello di prova

Un livello di fantascienza di più stanze, unite da corridoi, con celle e portali. È nostro (MIT) e lo genera uno script, con la sola libreria standard di Python:

```sh
python3 -I content/scenes/make_test_level.py                      # 12 stanze, 48 luci
cmake --build --preset release                                     # lo cuoce
./build/release/bin/kay-sandbox --scene test-level.glb --debug-draw cells
```

- `--rooms N` e `--lights N` arrivano alle centinaia, per le prove di carico: con `--rooms 400 --lights 2000` sono 938 celle e 30.000 oggetti. `--seed N` dà un altro livello, e le stesse opzioni danno sempre lo stesso file.
- **Le casse si spingono**, camminando: sono 50, da 40 kg. Un livello generato prima del 31 dicembre 2026 va rigenerato, perché alcune nascevano dentro le pareti.
- La camera parte al centro della prima stanza, a 1,7 m da terra (`kEyeHeight`), rivolta verso la sua prima porta (`sandbox::levelView`). Il pannello dice in quale cella sta.
- Le stanze sono fatte di pezzi che si ripetono: 19 mesh per 891 oggetti. Come se ne aggiunge uno è scritto in testa allo script e nel [README delle scene](../../content/scenes/README.md#livello-di-prova).
- I vetri sono materiali `BLEND`, con alpha 0,18: li disegna il pass ["Transparent"](render.md#i-trasparenti), dopo la luce. La sua casella nella tabella dei pass li toglie.
- Al pass "Lighting" arrivano solo le luci che raggiungono le celle visibili, qui 7 su 48 dalla prima stanza, e ogni pixel calcola quelle del suo [cluster](render.md#le-luci-per-cluster), poco più di una in media. `--view light-count` lo mostra.

### I livelli

`--level room` e `--level test` aprono la stanza e il livello di prova come [livelli](scene.md#il-livello), dai file di [`content/levels/`](../../content/levels/README.md):

```sh
./build/release/bin/kay-sandbox --level room
./build/release/bin/kay-sandbox --level test --player first
```

- **L'immagine è quella di `--scene`.** Su 9 coppie di catture, da tre viste e dalle tre forme dei contenuti, 5 sono identiche e nelle altre cambiano al massimo 23 pixel su 921.600, di 3 livelli su 255. La differenza nasce in `--scene`, che trasforma la direzione delle luci in due angoli e ritorno; il livello la usa com'è.
- **Le luci stanno sui nodi.** "Save lights" scrive nel livello le luci cambiate, spostate, aggiunte e tolte, e nient'altro: ciò che la fisica ha spostato torna al suo posto al prossimo avvio. Il file si scrive prima in `content/levels/` e poi nella copia di `bin/`.
- **La camera** parte dal nodo con `"start": true`, se il livello ne ha uno, all'altezza degli occhi; altrimenti come con `--scene`.
- **Le variabili del livello** (`settings`) si applicano per ultime, e solo a quelle che la riga di comando non ha cambiato.
- **Con `--content source`** il livello e i suoi glTF si leggono dai sorgenti, senza le correzioni dei `.meta` ai materiali.

### Il caricamento della scena

Una scena cotta si carica mentre i frame vanno avanti: la sandbox legge solo il file della scena, mette nodi, luci e camera al loro posto e disegna subito. Le mesh compaiono man mano che arrivano sulla GPU. Delle texture arrivano prima i livelli piccoli, poi solo [quelli che l'immagine usa](game.md#le-texture-che-servono), che cambiano mentre ci si muove; un materiale a cui manca una texture resta più scuro finché non c'è. I file li legge `io::AsyncReader`, li decodifica il job system e li porta sulla GPU `render::GpuAssets` ([un pezzo alla volta](render.md#un-pezzo-alla-volta)).

- **Quanto dura:** la stanza, 95 file, ci mette circa 100 ms, e le texture sono al livello giusto dopo 300 (Ryzen 3 5300U con la Radeon "Lucienne", `release`, 1280×720, senza vsync, 2 gennaio 2027). Negli 11 frame che disegna intanto, il più lungo dura 9–11 ms contro una mediana di 7,5. Il log lo scrive a ogni caricamento: "Scene loaded in N ms, ... longest X ms".
- **Se un pezzo non si legge** il resto si carica comunque, il log dice quale, e all'uscita il codice è 1.
- **Con `--frames`** la scena si carica tutta prima del primo frame, così misure e catture partono sempre uguali. `--loading stream` e `--loading wait` scelgono a mano. Con `wait` le texture sono intere, e lo streaming non c'è.
- **Le scene lette dal sorgente**, il cubo e le sfere si caricano sempre tutte insieme, prima del primo frame.

### La sezione "Textures"

Nel pannello, per una scena che si è caricata con `--loading stream`:

- la casella "Stream the textures" (`r.textureStreaming`): spenta, ogni texture si legge intera;
- il budget in MiB (`r.textureBudgetMiB`), dove 0 è automatico;
- quanto occupano le texture, quanto ne chiede l'immagine, quante si stanno caricando e quante sono sfocate. Se il budget non basta, di quanti livelli si è sceso.

All'uscita il log scrive gli stessi numeri, nella riga "Textures:". Per vedere cosa succede con poca memoria: `--level room --set r.textureBudgetMiB=1`.

### La ricarica dei contenuti

È per i contenuti ciò che F5 è per gli shader, ma senza premere nulla: si salva una texture o una scena in `content/`, e la sandbox la mostra.

1. `platform::FileWatcher` osserva `content/` e le sue sottocartelle, e aspetta che il salvataggio sia finito ([platform](platform.md#sapere-quando-un-file-cambia)).
2. La sandbox lancia [`kay-cook`](cook.md#mentre-la-sandbox-gira), che rifà solo ciò che è cambiato, mentre i frame continuano.
3. Le immagini e i materiali cambiati prendono il posto dei vecchi sulla GPU, mentre i frame continuano ([render](render.md#un-pezzo-alla-volta)). Il log e la sezione "Content" del pannello dicono cosa si è ricaricato, e in quanto.

- **Quanto dura:** da quando si salva una texture 2048×2048 della stanza a quando si vede, 1,6–1,8 s in `release` e 2,2 in `debug` (Ryzen 3 5300U con la Radeon "Lucienne", 31 dicembre 2026). Quasi tutto è `kay-cook`, che comprime. Il frame più lungo, intanto, dura 22,5 ms contro i 17,3 di una prova senza ricariche, con il limite a 60 fps.
- **Cosa si ricarica:** il contenuto delle immagini, i valori dei materiali e le [lightmap](render.md#le-lightmap) del livello: quando `kay-bake` finisce, si vedono. Se cambiano le mesh, i nodi o le luci del file, oppure se si aggiungono o si tolgono materiali e immagini, il log e il pannello dicono di riavviare la sandbox.
- **Se `kay-cook` fallisce**, per esempio per un'immagine rovinata, resta tutto com'era e il pannello mostra il suo errore. Corretto il file, la ricarica riparte da sola.
- **`r.textureMaxSize`**, cambiata dalla console, vale subito, anche con il pacchetto: con lo streaming si rileggono le texture che cambiano livello, senza si rileggono tutte.
- **Quando è attiva:** con `--content cooked`, il default in `debug` e `profile`, se la sandbox trova i sorgenti e `kay-cook` dove è stata compilata, e senza `--frames`. In `release` si aggiunge `--content cooked`. `--watch on` e `--watch off` scelgono a mano. Il cubo ricarica la sua scacchiera. Le sfere non hanno file, e una scena data per percorso viene dal sorgente: lì non c'è nulla da ricaricare.

### La vista iniziale

La camera parte dalla vista di `sandbox::startingView`, calcolata sul box della scena (`sandbox::sceneBounds`: i box delle mesh portati dalle trasformazioni dei nodi), che il log riporta:

- in una scena alta, larga e profonda almeno 2 m (`kMinWalkableSize`), cioè una stanza, la camera sta al centro del box, che in una stanza è circa all'altezza degli occhi, e guarda lungo il lato orizzontale più lungo, verso -Z o -X. Nella stanza di prova parte da (-0,2; 1,5; 0,4) e guarda il divano, la libreria e la stufa;
- davanti a un oggetto più piccolo sta fuori, davanti, a destra e in alto, alla distanza a cui la sfera attorno al box riempie il campo verticale, e guarda il centro;
- una scena senza mesh lascia la camera nell'origine, verso -Z.

Un livello con le celle comincia invece nella prima (`sandbox::levelView`, [qui sopra](#il-livello-di-prova)). Le camere dei file glTF non si leggono ancora.

## Le luci

Le luci della scena vengono da uno solo di questi posti, il primo che c'è:

1. l'opzione `--lights N`;
2. il file delle luci accanto alla scena;
3. il file glTF della scena, la griglia di sfere o la scena della fisica;
4. la luce di riserva, se la scena resta senza luci.

La luce ambiente non viene dalla scena: è `RenderSettings::ambientLuminance`, 5 cd/m² di default, e il pannello la cambia ("Ambient").

### Il file delle luci

`<nome>.lights.gltf`, accanto a `<nome>.glb` o `<nome>.gltf`: un glTF che contiene solo luci ([import](import.md#salvare-le-luci)). Se c'è, le sue luci prendono il posto di quelle della scena. Così una scena scaricata, o esportata da qualcun altro, riceve le luci senza essere toccata, e le luci stanno nel repository anche quando la scena è troppo grande per starci: è il caso di `content/scenes/shapespark-example-room.lights.gltf`.

- **Per farne uno:** si apre la scena con `--scene`, si aggiungono le luci dalla [finestra "Scene"](#la-finestra-scene) e si preme "Save lights". È anche un file di testo con una riga per luce, che si può correggere a mano.
- **Dove si salva:** accanto alla scena. Le scene di `bin/content/scenes/` però sono copie che la build fa di quelle di `content/scenes/`: per queste il file si scrive prima nel repository, poi accanto alla copia, altrimenti la build successiva riporterebbe le luci di prima. `git diff` mostra cosa è cambiato.
- **L'ombra:** la luce che fa ombra porta `"extras": {"castsShadow": true}`, il posto che glTF lascia ai programmi, così la scelta fatta nella finestra "Scene" vale anche al prossimo avvio. `--shadow` la cambia per una prova, senza toccare il file.
- **Se è rovinato** la sandbox lo scrive nel log ed esce con codice 1: partire con altre luci porterebbe a salvarle sopra quelle da recuperare.

### Le luci che aggiunge la sandbox

Le crea `sandbox/src/SceneLights.cpp`, prima del primo frame:

- **La luce di riserva** (`addFallbackLight`): se la scena non ha luci, un'entità "Fallback light" con una luce direzionale bianca di 200 lux (`kFallbackLightIlluminance`), quelli di una stanza con le lampade accese, che scende inclinata verso -X e -Z (`fallbackLightDirection`), così le tre facce del cubo che la camera vede all'inizio hanno luminosità diverse. Il log lo dice. Serve al cubo e alle scene che non hanno luci, né nel loro file né in uno accanto. Nella finestra "Scene" è una luce come le altre: chi ne aggiunge di proprie la toglie con "Delete", altrimenti si salva con loro.
- **Le luci di `--lights N`** (`addLightCircle`): N luci puntiformi bianche, senza `range`, su un cerchio orizzontale di 0,5 m (`kLightCircleRadius`) attorno al punto da cui parte la camera, con 1500 candele in tutto (`kLightCircleIntensity`), circa 24 lampadine da 800 lumen, divise in parti uguali: l'immagine ha circa la stessa luminosità con qualunque N, e solo il costo cambia. Prendono il posto delle luci della scena, così una misura con N luci ne ha proprio N. Fino a M5.4 si aggiungevano a quelle.

## File che scrive

La sandbox salva i suoi file nella cartella dei dati utente (`Platform::userDataPath`), su Linux `~/.local/share/KayEngine/KayEngine Sandbox/`:

- `kay-sandbox.log`, che in caso di [crash](core.md#stack-e-crash) finisce con lo stack del thread: una copia del log ([`kay::LogFile`](core.md#log-su-file)), aperta prima di tutto il resto, così ha anche la versione, il commit e le righe di SDL. Il file della volta prima diventa `kay-sandbox.log.old`. Chi prova la sandbox su un'altra macchina può mandare i due file: dicono GPU, driver, versione, errori e, con `--frames`, i tempi.
- `pipeline-cache.bin`, la cache delle pipeline. Al secondo avvio la pipeline del cubo si crea in 0,3 ms invece di 30: il log, a livello debug, riporta entrambe le cose.
- `input.json`, i [collegamenti cambiati](game.md#il-file-dei-collegamenti), e `input.json.bad`, una copia del file se era rovinato;
- `settings.json`, le [impostazioni ricordate](#le-impostazioni-ricordate), e `settings.json.bad`, una copia del file se era rovinato.
- `quality.json`, il [preset di qualità](render.md#i-preset-di-qualità) scelto, e per quale GPU e driver.
- `imgui.ini`, posizione e dimensione delle finestre di ImGui, scritto da ImGui stessa.

Solo quando lo si chiede scrive anche altrove: "Save lights" il [file delle luci](#il-file-delle-luci), `--capture` l'immagine, `--measure-gpu` l'elenco delle GPU, `--record-path` il [percorso della camera](#un-percorso-della-camera), `--csv` i numeri della prova.

I file della cartella si possono cancellare in ogni momento; se la cartella non si può creare, la sandbox gira senza log su file e senza cache, e le finestre di ImGui ripartono ogni volta dalla loro posizione iniziale.

## Un programma minimo

Lo scheletro della sandbox, ridotto all'essenziale: apre una finestra e la colora. È il punto di partenza per un programma tuo; compila con le regole dell'engine e gira senza messaggi di validation. Per disegnare una scena basta aggiungere il `Renderer` ([Disegnare una scena](#disegnare-una-scena), qui sotto); per disegnare a mano, il passo successivo è il [render graph](render.md#render-graph), con i comandi di [rhi](rhi.md#disegnare). Un esempio completo è il sorgente della sandbox.

```cpp
// SPDX-License-Identifier: MIT
#include <chrono>
#include <optional>
#include <thread>

#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"
#include "kay/rhi/Device.h"

using namespace kay::platform;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;

int main()
{
    // Gli oggetti si distruggono in ordine inverso: prima il device, poi la finestra, infine la piattaforma.
    PlatformDesc platformDesc;
    platformDesc.appName = "Demo";
    std::optional<Platform> platform = Platform::create(platformDesc);
    if (!platform)
    {
        return 1; // il motivo è già nel log
    }
    WindowDesc windowDesc;
    windowDesc.title = "Demo";
    std::optional<Window> window = Window::create(*platform, windowDesc);
    if (!window)
    {
        return 1;
    }
    DeviceDesc deviceDesc;
    deviceDesc.window = &*window;
    std::optional<Device> device = Device::create(deviceDesc);
    if (!device)
    {
        return 1;
    }

    Input input;
    while (!window->shouldClose())
    {
        platform->pumpEvents(*window, input);
        if (input.wasKeyPressed(Key::Escape))
        {
            window->requestClose();
        }

        if (device->beginFrame(window->pixelSize())) // false se la finestra è ridotta a icona
        {
            device->clearBackbuffer(0.1f, 0.2f, 0.4f); // colore lineare
            device->endFrame();
        }
        else
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(16)); // niente da disegnare
        }
    }
    device->waitIdle();
    return device->validationMessageCount() == 0 && device->loaderMessageCount() == 0 ? 0 : 1;
}
```

L'ordine delle dichiarazioni conta: le regole sono in [platform](platform.md) e [rhi](rhi.md).

### Disegnare una scena

Per disegnare una scena glTF con il frame standard bastano poche righe in più, attorno a quelle dello scheletro. Il `Renderer` di [render](render.md#il-frame-standard) costruisce il frame; il programma carica la scena, la copia a ogni frame nella `RenderView` ed esegue il grafo. Gli shader devono essere in `bin/shaders/`, accanto all'eseguibile, dove li mette la build (`add_dependencies(demo kay-shaders)`, sotto).

```cpp
// Dopo il device. Gli oggetti si distruggono in ordine inverso, tutti prima del device.
std::optional<kay::assets::SceneAsset> asset = kay::assets::loadGltf("stanza.glb");
kay::render::GpuAssets gpuAssets(*device);
const std::optional<kay::u32> firstMesh = asset ? gpuAssets.addAsset(*asset) : std::nullopt;
kay::render::RendererDesc rendererDesc;
rendererDesc.shaderFolder = platform->basePath() / "shaders";
rendererDesc.outputFormat = device->backbufferFormat();
std::optional<kay::render::Renderer> renderer = kay::render::Renderer::create(*device, rendererDesc);
if (!firstMesh || !renderer)
{
    return 1; // il motivo è già nel log
}
kay::scene::Scene scene;
kay::scene::AssetPlacement placement;
placement.firstMesh = *firstMesh;
static_cast<void>(scene.addAsset(*asset, placement));
kay::render::RenderSettings settings;
kay::render::RenderView view;
kay::render::RenderGraph graph;
kay::render::TexturePool pool(*device);

// Nel ciclo, al posto di clearBackbuffer.
if (device->beginFrame(window->pixelSize()))
{
    const Extent2D size = device->backbufferSize();
    scene.updateTransforms();
    const kay::f32 aspect = static_cast<kay::f32>(size.width) / static_cast<kay::f32>(size.height);
    kay::game::fillRenderView(scene, aspect, view);
    graph.clear();
    const kay::render::GraphTexture backbuffer =
        graph.importTexture(device->backbuffer(), kay::rhi::TextureState::ColorAttachment, "Backbuffer");
    if (!renderer->addFrame(graph, {backbuffer, size}, view, gpuAssets, settings))
    {
        return 1;
    }
    kay::rhi::CommandList commands = device->commandList();
    if (!graph.execute(pool, commands))
    {
        return 1;
    }
    device->endFrame();
}
```

`fillRenderView` viene da [game](game.md#la-copia-per-render), che ha anche il ciclo per ciò che si muove; la camera della scena va messa dove guarda la stanza, per esempio con `sandbox::startingView`. Gli include sono quelli dei moduli nominati: `kay/assets/SceneAsset.h`, `kay/game/SceneView.h`, `kay/render/GpuAssets.h`, `kay/render/Renderer.h`, `kay/render/RenderGraph.h`, `kay/render/TexturePool.h`, `kay/scene/Scene.h`. Il resto della sandbox, cioè pannello, comandi della camera, F5 e cattura, si aggiunge sopra questo.

## Aggiungere un programma tuo

Per ora un programma nuovo vive nel repository, accanto alla sandbox:

1. Crea una cartella, per esempio `demo/`, con il sorgente in `demo/src/main.cpp`.
2. Aggiungi `demo/CMakeLists.txt`:

   ```cmake
   add_executable(demo src/main.cpp)
   target_link_libraries(demo PRIVATE kay::render kay::assets) # kay::render porta con sé rhi, platform, core e ImGui
   add_dependencies(demo kay-shaders kay-content)            # se il programma carica shader e file di content/
   ```

   `kay::render` serve per il `Renderer` e il render graph; chi disegna solo con `rhi` collega `kay::rhi`. Per una scena si collega `kay::game`, che porta con sé `kay::scene` e `kay::render`. `kay::assets` serve solo per caricare immagini e mesh. `kay-content` copia i file di `content/` in `bin/content/`, e c'è quando si compila anche la sandbox (`KAY_BUILD_SANDBOX`, acceso di default).

3. Aggiungi `add_subdirectory(demo)` al `CMakeLists.txt` principale, dopo `add_subdirectory(shaders)`.
4. Compila con `cmake --build --preset debug`. L'eseguibile finisce in `build/debug/bin/`, accanto agli shader.

Per avere le stesse regole dell'engine (avvisi trattati come errori nei preset, niente eccezioni né RTTI) collega anche `kay-engine-options`, come fa la sandbox.

Usare KayEngine come dipendenza di un altro progetto CMake, con `add_subdirectory` o `FetchContent`, non è ancora provato.

Un programma che disegna una scena copia [scene](scene.md) in [render](render.md#renderview), che non si conoscono, con `fillRenderView` di [game](game.md#la-copia-per-render). Dalla sandbox si possono copiare altri pezzi: `sandbox/src/SceneSetup.h` e `SceneSetup.cpp` danno il box di una `assets::SceneAsset` e una vista iniziale da cui guardarla; `SceneLights.h` e `SceneLights.cpp` aggiungono le luci lette da un file e le salvano.

## Cosa manca

| Funzione | Quando |
| --- | --- |
| Camera letta dal file glTF | Quando una scena di prova ne avrà una: oggi la vista iniziale si calcola dal box della scena |
