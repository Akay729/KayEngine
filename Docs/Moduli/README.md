# Moduli di KayEngine

Una scheda per ogni modulo dell'engine: cosa fa oggi, come si usa e cosa manca. Le schede sono scritte per chi usa KayEngine per costruire un gioco o una demo; le scelte interne e i loro motivi sono in [ARCHITECTURE.md](../../ARCHITECTURE.md).

Aggiornate al 14 dicembre 2026: tappe M1 (versione 0.0.1), M2 e M3 chiuse. M3 ha portato i tempi della CPU e della GPU (M3.1), il render graph (M3.2), ImGui (M3.3), il pannello di debug con le impostazioni (M3.4), il limite agli fps (M3.5) e la ricompilazione degli shader con F5 (M3.6). È in corso M4, che porta il caricamento glTF (M4.1, fatto), il modulo `scene` con la `RenderView` (M4.2, fatto), mesh e materiali sulla GPU con il G-buffer (M4.3, fatto) e l'ispezione dei target con la stanza di prova (M4.4). Fino alla v1.0 le API possono cambiare a ogni tappa.

## Stato

| Modulo | Stato | Cosa offre oggi | Prossimo passo |
| --- | --- | --- | --- |
| [core](core.md) | Pronto | Tipi, log, assert, handle, file, tempo, variabili d'ambiente | Job system (v0.2) |
| [math](math.md) | Pronto | Vettori, matrici e quaternioni di GLM; proiezione con la Z invertita, matrice di vista, matrice delle normali | Volumi per il frustum culling (M6) |
| [platform](platform.md) | Pronto | Finestra, tastiera e mouse, input di testo, frequenza del monitor, cartella dei dati utente, processi lanciati senza fermare i frame | Appunti del sistema (quando servono) |
| [rhi](rhi.md) | Parziale | Device Vulkan con validation, swapchain, frame in volo, memoria GPU, buffer con indirizzo, texture con descriptor set bindless, budget della memoria video, pipeline grafiche e compute con cache su disco, comandi di disegno con barriere precise ed etichette di debug, tempi della CPU e della GPU con timer per parti del frame, fusione con l'alpha e scissor, vsync, anisotropia e limite agli fps che cambiano mentre gira, pipeline ricostruite quando il loro SPIR-V cambia | Caricamento di mesh e materiali sulla GPU (M4) |
| [shader](shader.md) | Pronto | Compilazione Slang → SPIR-V durante la build, con validazione; modulo `bindless` per leggere le texture; `gbuffer.slang` per il G-buffer, con il modulo `common/gbuffer`, `fullscreen.slang` per copiare un'immagine sullo schermo, `imgui.slang` per ImGui; ricompilazione con F5 a sandbox aperta | Pass del G-buffer (M4) |
| [assets](assets.md) | Parziale | Scene glTF 2.0 (mesh con tangenti, materiali PBR, immagini, nodi, luci), immagini PNG e JPEG con mipmap, formato dei vertici, cubo di prova | Cooker (v0.2) |
| [scene](scene.md) | Parziale | Nodi con le trasformazioni in gerarchia, istanze di mesh, luci, camera con movimento libero; costruzione da una scena glTF | Esposizione della camera (M5), portali e celle (v0.2) |
| [render](render.md) | Parziale | Render graph: barriere calcolate dagli usi dichiarati, texture temporanee riusate tra i frame, un timer della GPU, il tempo della CPU e un'etichetta di debug per pass; Dear ImGui disegnata in un pass, con l'input di `platform`; impostazioni (`RenderSettings`, con il limite agli fps) e pannello di debug con i tempi di ogni pass; la `RenderView` (camera, istanze e luci di un frame), che il programma riempie dalla sua scena; `GpuAssets` (mesh, materiali e immagini delle scene sulla GPU) e il pass "GBuffer" con i materiali PBR | Luci, esposizione e tonemapping (M5) |
| [sandbox](sandbox.md) | Funzionante | Programma di esempio: un cubo con texture, disegnato attraverso il render graph in un'immagine 3D a risoluzione regolabile, da esplorare con mouse e tastiera; fps a schermo e possibili e tempi nel titolo, nel pannello di debug e nelle statistiche, anche per pass; vsync, limite agli fps, anisotropia e risoluzione cambiano dal pannello; F5 ricompila gli shader | Stanza caricata da glTF (M4) |
| [bake](bake.md) | Assente | — | Lightmap e sonde (v0.3) |
| [editor](editor.md) | Assente | — | Dopo la v0.1, senza data |
| [fisica](fisica.md) | Assente | — | Jolt (v0.2) |
| [audio](audio.md) | Assente | — | miniaudio (v0.2) |
| [animazioni](animazioni.md) | Assente | — | Non pianificato |
| [prototipazione](prototipazione.md) | Assente | — | Non pianificato |

- **Pronto:** fa ciò che promette ed è coperto da test.
- **Parziale:** funziona, ma copre solo una parte del suo compito.
- **Funzionante:** vale per la sandbox, che è un programma di esempio e non una libreria.
- **Assente:** non c'è codice; la scheda dice cosa dovrà fare e cosa esiste già che lo aiuta.

Non hanno una scheda perché nessuna tappa li prevede: rete, intelligenza artificiale e navigazione, interfaccia di gioco, salvataggi, localizzazione.

In M2 sono nati in anticipo `assets` (allora solo immagini e il cubo di prova: il glTF è arrivato in M4.1) e `scene` (per ora solo la camera), più un modulo nuovo, `math`, con vettori e matrici. Il piano dettagliato della tappa in corso, M4, è in [TODO.md](../../TODO.md), insieme alle note di lavoro di M2 e M3.

## Come si collegano

Ogni modulo usa solo quelli che lo precedono:

- `core` non dipende da nessuno;
- `platform` usa `core` ed è l'unico modulo che usa SDL;
- `rhi` usa `core` e `platform` ed è l'unico che usa Vulkan;
- `math` usa solo `core`;
- `assets` usa solo `core` e non conosce la GPU; `scene` usa `core`, `math` e `assets` (si costruisce da una scena glTF) e non conosce né l'input né la GPU;
- `render` usa `core`, `math`, `platform` (l'input per ImGui), `rhi` e `assets`, ma non `scene`: a ogni frame il programma gli passa una descrizione semplice di ciò che deve disegnare, la `RenderView`;
- il tuo programma, come la sandbox, li usa tutti.

## Per iniziare

1. Compila e lancia i test con `cmake --workflow --preset debug`. I requisiti sono nel [README](../../README.md#compilare).
2. Avvia la sandbox: `./build/debug/bin/kay-sandbox`.
3. Leggi la scheda [sandbox](sandbox.md): contiene il programma minimo e spiega come aggiungerne uno tuo.

## Schema delle schede

Ogni scheda ha la stessa struttura: stato, a cosa serve, cosa fa già, come si usa con esempi, regole, cosa manca. Le schede dei moduli assenti dicono cosa dovranno fare, quando arrivano e cosa resta da decidere.

A ogni tappa chiusa si aggiornano le schede dei moduli toccati e la tabella qui sopra.
