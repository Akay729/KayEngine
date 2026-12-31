# Moduli di KayEngine

Una scheda per ogni modulo dell'engine: cosa fa oggi, come si usa e cosa manca. Le schede sono scritte per chi usa KayEngine per costruire un gioco o una demo; le scelte interne e i loro motivi sono in [ARCHITECTURE.md](../../ARCHITECTURE.md).

Aggiornate al 31 dicembre 2026: tappe da M1 a M8 chiuse, cioè la v0.1.2 (versione 0.1.2). M3 ha portato i tempi della CPU e della GPU (M3.1), il render graph (M3.2), ImGui (M3.3), il pannello di debug con le impostazioni (M3.4), il limite agli fps (M3.5) e la ricompilazione degli shader con F5 (M3.6). M4 ha portato il caricamento glTF (M4.1), il modulo `scene` con la `RenderView` (M4.2), mesh e materiali sulla GPU con il G-buffer (M4.3) e l'ispezione dei target con la stanza di prova (M4.4). M5 ha portato il `Renderer`, che in `render` costruisce il frame standard, e le costanti del frame (M5.1), il pass di illuminazione con la BRDF di glTF e la fusione additiva (M5.2), l'occlusione ambientale calcolata a ogni frame con il GTAO (M5.3), l'esposizione, automatica o della camera, e il tonemapping (M5.4), poi la griglia di sfere che controlla i materiali e le luci della stanza di prova, che si cambiano e si salvano dalla sandbox (M5.5). M6 ha portato i volumi (box, sfere, frustum) e il frustum culling (M6.1), poi il disegno di debug, con linee, forme ed etichette sopra l'immagine 3D (M6.2), l'ombra della luce spot scelta a mano (M6.3), il jitter della proiezione con il velocity buffer (M6.4), la TAA, l'antialiasing di default, con il selettore dell'antialiasing (M6.5), l'MSAA, con 2, 4 o 8 campioni per pixel (M6.6), e infine la versione dell'engine con il commit della build, il log su file e le licenze delle dipendenze accanto ai programmi (M6.7). M7 ha portato l'occlusione ambientale a mezza risoluzione, per i 1080p sulle GPU deboli (M7.0), il job system (M7.1), il caricamento delle scene su più thread (M7.2), Tracy e lo storico dei frame (M7.3), la memoria per categorie e un frame che non alloca (M7.4), le variabili dell'engine con la console (M7.5), lo stack nel log e i marcatori della GPU (M7.6), e i disegni registrati su più thread (M7.7). M8 ha portato il modulo `io` (M8.1), il cooker con il modulo `import` (M8.2), le texture compresse (M8.3), i pacchetti (M8.4), il caricamento che non ferma i frame (M8.5) e la ricarica dei contenuti che si salvano (M8.6). M9, in corso, ha portato il livello di prova di più stanze, con celle e portali (M9.1). Fino alla v1.0 le API possono cambiare a ogni tappa.

## Stato

| Modulo | Stato | Cosa offre oggi | Prossimo passo |
| --- | --- | --- | --- |
| [core](core.md) | Pronto | Tipi, log, anche su file, assert, handle, file (anche sostituiti in un colpo solo), tempo, variabili d'ambiente, versione dell'engine e commit della build; job system, arena lineare, zone per Tracy; variabili e comandi con un nome, ultime righe del log; lo stack di assert, `panic` e crash | Stack e crash anche su Windows, con il port |
| [math](math.md) | Pronto | Vettori, matrici e quaternioni di GLM; proiezione con la Z invertita, matrice di vista, matrice delle normali; box, sfere e il frustum della camera, con i test per il culling; sequenze di Halton | Tipi per le trasformazioni (posizione, rotazione, scala), con l'editor (M13) |
| [platform](platform.md) | Pronto | Finestra, tastiera e mouse, input di testo, frequenza del monitor, cartella dei dati utente, anche prima di avviare SDL, processi lanciati senza fermare i frame; l'avviso quando un file cambia, su Linux | Gamepad (M10) |
| [io](io.md) | Parziale | File con percorsi logici (`content:/`, `user:/`), scritti tutti in una volta; JSON, letto e scritto; le impostazioni dell'utente ricordate da un avvio all'altro; pacchetti di file compressi, e letture che non fanno aspettare | Struct C++ lette e scritte da sole (M12.2) |
| [rhi](rhi.md) | Parziale | Device Vulkan con validation, swapchain, frame in volo, memoria GPU, buffer con indirizzo, texture con descriptor set bindless, budget della memoria video, pipeline grafiche e compute con cache su disco, comandi di disegno con barriere precise ed etichette di debug, barriere per i buffer che gli shader scrivono, tempi della CPU e della GPU con timer per parti del frame, marcatori che dicono dov'era la GPU quando il device va perso, fusione con l'alpha e additiva, scissor, vsync, anisotropia e limite agli fps che cambiano mentre gira, pipeline ricostruite quando il loro SPIR-V cambia, texture sostituite sotto lo stesso handle, sampler di confronto per le shadow map e bias di profondità dinamico, texture e pipeline a più campioni con il resolve (MSAA), caricamenti che non aspettano, su una coda a parte dove c'è | Alpha premoltiplicata (M9.4) |
| [shader](shader.md) | Pronto | Compilazione Slang → SPIR-V durante la build, con validazione; modulo `bindless` per leggere le texture; `gbuffer.slang` per il G-buffer, con il modulo `common/gbuffer`, il modulo `common/frame` con le costanti del frame, `lighting.slang` per l'illuminazione, con la BRDF di glTF nel modulo `common/brdf`, `ambient_occlusion.slang` per l'occlusione ambientale, `exposure.slang` per l'esposizione automatica, `tonemap.slang` per portare l'immagine sullo schermo, con le curve nel modulo `common/tonemap`, `imgui.slang` per ImGui, `debug_draw.slang` per le linee del disegno di debug, `shadow.slang` per la shadow map della spot, con il modulo `common/mesh` condiviso con il G-buffer, `taa.slang` per la TAA, il modulo `common/msaa` per i bordi dell'MSAA; ricompilazione con F5 a sandbox aperta | — |
| [assets](assets.md) | Parziale | Scene, mesh, materiali e immagini in memoria; lettura dei file cotti, con ogni controllo, tutti insieme o uno alla volta mentre il programma va avanti; mipmap; il box di ogni mesh e di ogni sua parte; cubo, sfera e griglia di sfere di prova | — |
| [scene](scene.md) | Parziale | Nodi con le trasformazioni in gerarchia, istanze di mesh, luci, camera con movimento libero e con l'esposizione di una macchina fotografica (apertura, tempo, ISO); costruzione da una scena glTF; la trasformazione del frame prima, per la velocity; le celle e i portali di un livello, le celle di ogni oggetto e di ogni luce, e quelle che si vedono da un punto attraverso i portali | |
| [render](render.md) | Parziale | Render graph: barriere calcolate dagli usi dichiarati, texture temporanee riusate tra i frame, un timer della GPU, il tempo della CPU e un'etichetta di debug per pass; Dear ImGui disegnata in un pass, con l'input di `platform`; impostazioni (`RenderSettings`, con il limite agli fps) e pannello di debug con i tempi di ogni pass; le impostazioni come variabili con un nome e la console che le cambia; la `RenderView` (camera, istanze e luci di un frame), che il programma riempie dalla sua scena; `GpuAssets` (mesh, materiali e immagini delle scene sulla GPU, caricate insieme o un pezzo alla volta); il frustum culling, che lascia fuori ciò che la camera non può vedere; il pass "GBuffer" con i materiali PBR; il `Renderer`, che costruisce il frame standard da una `RenderView`, e le costanti del frame; il pass "Lighting", con fino a 1024 luci, ogni pixel solo con quelle che gli arrivano (i cluster), e una luce ambiente uniforme; l'occlusione ambientale (GTAO), con quattro qualità e la mezza risoluzione; l'esposizione automatica e il tonemapping, con Khronos PBR Neutral o ACES; il disegno di debug (`DebugDraw`), con linee, forme ed etichette sopra l'immagine 3D; l'ombra della spot scelta (`ShadowPass`), con il filtro PCF; jitter della proiezione e velocity di ogni pixel; la TAA (`TaaPass`), l'antialiasing di default, con lo sharpening in "Tonemap"; l'MSAA, con la luce per campione sui soli bordi | Pass dei trasparenti (M9.4) |
| [import](import.md) | Pronto | Scene glTF 2.0, con le celle e i portali di un livello, immagini PNG e JPEG; le luci di una scena salvate in un glTF a parte; mesh ottimizzate, con livelli di dettaglio e solidi chiusi; scrittura dei file cotti. Fuori dall'engine: lo usano gli strumenti e i programmi che lo vogliono | — |
| [cook](cook.md) | Pronto | `kay-cook`, il programma che trasforma i contenuti nei file che l'engine legge, e rifà solo ciò che è cambiato; ne fa anche un pacchetto | — |
| [sandbox](sandbox.md) | Funzionante | Programma di esempio: una scena glTF, come la stanza di prova con le sue lampade, la griglia di sfere dei materiali o un cubo con texture, disegnati dal `Renderer` di `render` in un'immagine 3D a risoluzione regolabile, da esplorare con mouse e tastiera; fps a schermo e possibili e tempi nel titolo, nel pannello di debug e nelle statistiche, anche per pass; vsync, limite agli fps, anisotropia, risoluzione, antialiasing, frustum culling, luce ambiente, occlusione ambientale, esposizione e tonemapping cambiano dal pannello; le luci dalla finestra "Scene", che le salva accanto alla scena; i box delle parti, il frustum del culling e le forme delle luci, disegnati sopra l'immagine dal pannello o con `--debug-draw`; la console, con F2, e `--set` per cambiare le variabili dell'engine; la spot che fa ombra, scelta nella finestra "Scene" o con `--shadow`; `--camera`, `--camera-move`, `--no-culling`, `--lights`, `--ambient-occlusion`, `--shadow-map`, `--exposure`, `--aa` e `--window` per le misure; F5 ricompila gli shader; il log anche in un file, che tiene quello della volta prima, e `--version`; le scene cotte si caricano mentre i frame vanno avanti, e una texture o un materiale salvati in `content/` si vedono dopo un paio di secondi | — |
| [bake](bake.md) | Assente | — | Lightmap (M14) e sonde (M15), nella v0.3 |
| [editor](editor.md) | Assente | — | Reflection e formato dei livelli (M12), editor minimo (M13), nella v0.3 |
| [fisica](fisica.md) | Assente | — | Jolt, modulo `physics` (M10) |
| [audio](audio.md) | Assente | — | miniaudio, modulo `audio` (M11) |
| [animazioni](animazioni.md) | Assente | — | Modulo `anim` nella v0.6 (proposta: M26 e M27) |
| [prototipazione](prototipazione.md) | Assente | — | Non pianificato; il disegno di debug (M6.2, fatto) e il modulo `game` (M10) ne coprono una parte |

- **Pronto:** fa ciò che promette ed è coperto da test.
- **Parziale:** funziona, ma copre solo una parte del suo compito.
- **Funzionante:** vale per la sandbox, che è un programma di esempio e non una libreria.
- **Assente:** non c'è codice; la scheda dice cosa dovrà fare e cosa esiste già che lo aiuta.

Non hanno ancora una scheda perché sono lontani: interfaccia di gioco e localizzazione (proposta: M22), salvataggi (M21), navigazione e intelligenza artificiale (M30 e M31), rete (solo se la decisione D3 la chiede). I moduli nuovi (`game` in M10, poi `ui` e `nav`) avranno una scheda quando nascono; `physics`, `audio`, `anim`, `bake` ed `editor` partiranno dalle schede che esistono già.

Ciò che si potrebbe rendere più veloce o più piccolo, con le misure e le soluzioni possibili, è in [ottimizzazioni](../ottimizzazioni.md): chi vede un'ottimizzazione la scrive lì.

In M2 sono nati in anticipo `assets` (allora solo immagini e il cubo di prova: il glTF è arrivato in M4.1) e `scene` (per ora solo la camera), più un modulo nuovo, `math`, con vettori e matrici. Il piano delle prossime tappe è in [TODO.md](../../TODO.md), insieme alle note di lavoro di M2, M3 e M4: in sotto-tappe da M5 a M19 (fino alla v0.4), come proposta da M20 a M39 (fino alla v1.0).

## Come si collegano

Ogni modulo usa solo quelli che lo precedono:

- `core` non dipende da nessuno;
- `platform` usa `core` ed è l'unico modulo che usa SDL;
- `io` usa solo `core`, ed è l'unico che usa yyjson;
- `rhi` usa `core` e `platform` ed è l'unico che usa Vulkan;
- `math` usa solo `core`;
- `assets` usa `core`, `math` e `io` e non conosce la GPU; `scene` usa `core`, `math` e `assets` (si costruisce da una scena glTF) e non conosce né l'input né la GPU;
- `render` usa `core`, `math`, `platform` (l'input per ImGui), `rhi` e `assets`, ma non `scene`: a ogni frame il programma gli passa una descrizione semplice di ciò che deve disegnare, la `RenderView`;
- `import` usa `core`, `math`, `io` e `assets`, e nessun modulo dell'engine lo usa: legge i formati sorgente per `kay-cook` e per i programmi che vogliono aprirli;
- il tuo programma, come la sandbox, li usa tutti.

## Per iniziare

1. Compila e lancia i test con `cmake --workflow --preset debug`. I requisiti sono nel [README](../../README.md#compilare).
2. Avvia la sandbox: `./build/debug/bin/kay-sandbox`.
3. Leggi la scheda [sandbox](sandbox.md): contiene il programma minimo e spiega come aggiungerne uno tuo.

## Schema delle schede

Ogni scheda ha la stessa struttura: stato, a cosa serve, cosa fa già, come si usa con esempi, regole, cosa manca. Le schede dei moduli assenti dicono cosa dovranno fare, quando arrivano e cosa resta da decidere.

A ogni tappa chiusa si aggiornano le schede dei moduli toccati e la tabella qui sopra.
