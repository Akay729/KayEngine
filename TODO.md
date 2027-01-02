# KayEngine — piano delle tappe, da M2 a M39

Piano di lavoro dettagliato. [ARCHITECTURE.md](ARCHITECTURE.md) dice *cosa* si costruisce e *perché*; qui c'è *come*, una sotto-tappa alla volta, con abbastanza contesto per riprendere anche dopo un'interruzione.

- Le tappe da M2 a M6, che chiude la v0.1, sono chiuse: le loro sezioni conservano piano e note di lavoro.
- Le tappe da M7 a M11 portano alla v0.2, una release per tappa: M7 è la v0.1.1, M8 la v0.1.2, M9 la v0.1.3, M10 e M11 insieme la v0.2.0. Le decisioni, prese il 16 dicembre 2026, sono nella tabella [Decisioni da prendere](#decisioni-da-prendere).
- Le tappe da M7 a M19, fino alla v0.4 che chiude la fase 1 della roadmap, sono pianificate in sotto-tappe. La panoramica, le decisioni da prendere e le dipendenze da approvare sono in [Piano da M5 a M39](#piano-da-m5-a-m39).
- Le tappe da M20 a M39, dalla v0.5 alla v1.0, sono una proposta con obiettivi e criteri. Si dettagliano prima della v0.5, dopo le decisioni sul tipo di gioco: [Oltre la fase 1](#oltre-la-fase-1-dalla-v05-alla-v10-proposta).

Ultimo aggiornamento: 2 gennaio 2027 (la v0.2 è chiusa: M7, M8, M9, M10 e M11 sono unite a `main`, con i tag `v0.1.1`, `v0.1.2`, `v0.1.3` e `v0.2.0`. Con M11 il gioco si sente: eventi sonori descritti in un file, suoni con una direzione, musica in streaming, passi, urti e macchine. M12 è chiusa: i livelli sono file nostri, in JSON e cotti, letti e scritti dalla reflection. M13 è chiusa: in `kay-editor` si apre un livello, si modifica, si annulla, si salva e si gioca. Restano fuori i materiali, che chiedono una scelta sul formato. M14 è chiusa, e unita a `main`: `kay-bake` calcola le lightmap di un livello, da riga di comando o dall'editor, e il gioco le mostra. Restano le prove sulla RTX 4060, non prima del 6 gennaio 2027. Anche M15 è chiusa: con M15.1 ciò che si muove prende la luce dalle sonde che `kay-bake` calcola, con M15.2 ciò che è lucido riflette la sua stanza, e con M15.3 sulla GPU stanno solo i livelli delle texture che servono: chiusa il 2 gennaio, è unita a `main` senza tag, e `v0.3.0` aspetta il progetto. M16 è chiusa il 2 gennaio, unita a `main` senza tag: ci sono FXAA, SMAA e SSAA, e la risoluzione scende da sola quando la GPU non tiene i 60 fps. M17 è chiusa lo stesso giorno, anche lei senza tag: FSR 3.1 e SGSR 2, un preset per ogni GPU, e a 60 fps 33 ms dall'input allo schermo invece di 83. Di M19 sono fatti il test di prestazioni e quello a immagini; resta la chiusura della fase 1, che chiede la RTX 4060. La sera del 1º gennaio 2027 il progetto ha deciso le scelte di M15–M17 e M19–M21: l'engine si pensa per il multiplayer, M18 è sospesa. Il 2 gennaio ha deciso quelle della rete: la tappa MR viene prima di M20, con MR.1 due programmi si collegano e si mandano messaggi, con MR.2 due sandbox si trovano in rete locale e hanno gli stessi giocatori, con MR.3 gli oggetti si muovono per tutti, e con MR.4 ognuno vede camminare gli altri, mentre il proprio personaggio risponde subito. Le decisioni di M12 e M13 e le dipendenze dell'editor sono approvate dal 1º gennaio 2027).

## Come si usa

- Ogni sotto-tappa (M2.1, M2.2, ...) è una sessione di lavoro e si chiude con **un commit** che ha il suo nome, per esempio `M2.1: memoria GPU, buffer e caricamento con staging`. Così `git log --oneline` mostra a che punto si è.
- Quando inizi una sotto-tappa, cambia il suo **Stato** in "in corso" (senza commit) e aggiorna il Quadro qui sotto.
- Durante il lavoro scrivi nelle **Note di lavoro** della sotto-tappa ciò che non è ovvio: scelte prese, problemi trovati, cosa resta. Se la sessione si interrompe, chi riprende parte da lì.
- Prima del commit:
  1. `cmake --workflow --preset debug` senza warning e con i test verdi; la sandbox gira senza messaggi.
  2. Aggiorna questo file (Stato "fatto" e Quadro), [ARCHITECTURE.md](ARCHITECTURE.md) §9, le schede in [Docs/Moduli/](Docs/Moduli/) dei moduli toccati e, se un modulo nasce, la tabella dei moduli in ARCHITECTURE.md §3.
  3. Controlla `git status` e i file in stage.
- Se una decisione di questo file si rivela sbagliata, cambiala qui e scrivi il motivo nelle Note di lavoro. Le decisioni di ARCHITECTURE.md §8 si cambiano solo aggiungendo una riga nuova lì.
- A sotto-tappa chiusa, le Note di lavoro utili a lungo passano in ARCHITECTURE.md o nelle schede; qui resta un riassunto.

### Riprendere una sessione interrotta

Il lavoro di una tappa si fa sul suo branch (`m3`, `m4`, ...), pubblicato su GitHub, e arriva su `main` solo quando la tappa si chiude: su `main` questo file può essere indietro di un'intera tappa. Il progetto si porta avanti su due macchine (ARCHITECTURE.md §5), quindi si riparte sempre dal branch della tappa in corso.

```sh
git fetch                    # i branch di tappa pubblicati dall'altra macchina
git branch -r                # c'è un origin/mN più avanti di main? Allora: git switch mN && git pull
git log --oneline -5         # ultima sotto-tappa chiusa
git status                   # lavoro non ancora salvato in un commit
grep -n "Stato:" TODO.md     # sotto-tappa in corso
cmake --workflow --preset debug
```

Poi leggi per intero la sotto-tappa in corso, comprese le Note di lavoro.

## Quadro

| Tappa | Sotto-tappa | Stato |
| --- | --- | --- |
| M2 | M2.1 Memoria GPU e buffer | fatto |
| | M2.2 Immagini, texture e bindless | fatto |
| | M2.3 Pipeline, comandi di disegno e cubo | fatto |
| | M2.4 Matematica, camera e controlli | fatto |
| M3 | M3.1 Tempi della GPU e della CPU | fatto |
| | M3.2 Render graph | fatto |
| | M3.3 ImGui | fatto |
| | M3.4 Pannello di debug e impostazioni | fatto |
| | M3.5 Limite agli fps | fatto |
| | M3.6 Ricompilazione degli shader con F5 | fatto |
| M4 | M4.1 Caricamento glTF | fatto |
| | M4.2 Modulo scene | fatto |
| | M4.3 Mesh e materiali sulla GPU, G-buffer | fatto |
| | M4.4 Ispezione dei target e stanza di prova | fatto |
| M5 | M5.1 Frame standard in render e costanti del frame | fatto |
| | M5.2 Pass di illuminazione e BRDF | fatto |
| | M5.3 Occlusione ambientale (GTAO) | fatto |
| | M5.4 Esposizione e tonemapping | fatto |
| | M5.5 Griglia di sfere e luci della stanza | fatto |
| M6 | M6.1 Volumi e frustum culling | fatto |
| | M6.2 Disegno di debug | fatto |
| | M6.3 Ombra della luce spot | fatto |
| | M6.4 Jitter e velocity buffer | fatto |
| | M6.5 TAA | fatto |
| | M6.6 MSAA | fatto |
| | M6.7 Istruzioni di build e v0.1 | fatto |
| M7 | M7.0 1080p nativi sulla Radeon 610M | fatto |
| | M7.1 Job system | fatto |
| | M7.2 Caricamento in parallelo | fatto |
| | M7.3 Tracy e storico dei frame | fatto |
| | M7.4 Memoria per categorie e allocazioni nel frame | fatto |
| | M7.5 CVar e console | fatto |
| | M7.6 Stack trace e marcatori della GPU | fatto |
| | M7.7 Comandi registrati su più thread | fatto |
| M8 | M8.1 Modulo io, JSON e impostazioni salvate | fatto |
| | M8.2 Cooker, database degli asset e mesh | fatta |
| | M8.3 Texture compresse BC in KTX2 | fatta |
| | M8.4 Pacchetti e thread di I/O | fatta |
| | M8.5 Caricamento asincrono sulla GPU | fatta |
| | M8.6 Ricarica a caldo dei contenuti | fatto |
| M9 | M9.1 Livello di più stanze, celle e portali | fatta |
| | M9.2 Culling attraverso i portali | fatta |
| | M9.3 Luci clustered | fatta |
| | M9.4 Pass dei trasparenti | fatta |
| M10 | M10.1 ECS: la scena diventa un mondo di entità | fatta |
| | M10.2 Modulo game e passo fisso | fatta |
| | M10.3 Gamepad e input ad azioni | fatta |
| | M10.4 Fisica con Jolt | fatta |
| | M10.5 Personaggio in prima e in terza persona, oggetti dinamici | fatta |
| M11 | M11.1 Modulo audio, dispositivo e mixer | fatta |
| | M11.2 Eventi, bus e voci | fatta |
| | M11.3 Suono 3D, streaming e collegamento al gioco | fatta |
| M12 | M12.1 Reflection | fatta il 1º gennaio 2027 |
| | M12.2 Serializzazione | fatta il 1º gennaio 2027 |
| | M12.3 Formato dei livelli | fatta il 1º gennaio 2027 |
| M13 | M13.1 Programma kay-editor | fatta il 1º gennaio 2027 |
| | M13.2 Selezione e gizmo | fatta il 1º gennaio 2027 |
| | M13.3 Annulla, ripeti e ispettore | fatta il 1º gennaio 2027, tranne i materiali |
| | M13.4 Gioca nell'editor | fatta il 1º gennaio 2027 |
| M14 | M14.1 UV delle lightmap e atlante | fatta il 1º gennaio 2027 |
| | M14.2 Strutture di accelerazione e path tracer | fatto, tranne la prova sulla RTX 4060 |
| | M14.3 Denoiser, cuciture e compressione | fatto, tranne la prova sulla RTX 4060 |
| | M14.4 Lightmap a runtime e calcolo dall'editor | fatto, tranne la prova sulla RTX 4060 |
| M15 | M15.1 Sonde di irradianza | fatta il 1º gennaio 2027 |
| | M15.2 Sonde di riflessione | fatta il 2 gennaio 2027 |
| | M15.3 Streaming delle texture per mip | fatta il 2 gennaio 2027 |
| M16 | M16.1 FXAA | fatta il 2 gennaio 2027 |
| | M16.2 SMAA | fatta il 2 gennaio 2027 |
| | M16.3 SSAA | fatta il 2 gennaio 2027 |
| | M16.4 Risoluzione dinamica | fatta il 2 gennaio 2027 |
| M17 | M17.1 Interfaccia degli upscaler e FSR 3.1 | fatta il 2 gennaio 2027 |
| | M17.2 SGSR 2 per le GPU deboli | fatta il 2 gennaio 2027 |
| | M17.3 Preset di qualità e riconoscimento dell'hardware | fatta il 2 gennaio 2027 |
| | M17.4 Attesa della presentazione e latenza | fatta il 2 gennaio 2027 |
| M18 | M18.1 Compilazione con MSVC e CI | da fare |
| | M18.2 Piattaforma Windows | da fare |
| | M18.3 Test, sandbox e misure su Windows | da fare |
| M19 | M19.1 Percorsi della camera e test di prestazioni | fatta il 2 gennaio 2027; restano i numeri della RTX 4060 |
| | M19.2 Test a immagini di riferimento | fatta il 2 gennaio 2027 |
| | M19.3 Chiusura della fase 1 e v0.4 | da fare |
| MR | MR.1 Modulo net e trasporto | fatta il 2 gennaio 2027; resta la prova tra due computer |
| | MR.2 Partite: chi ospita, chi entra, rete locale | fatta il 2 gennaio 2027; resta la prova tra due computer |
| | MR.3 Il mondo condiviso | fatta il 2 gennaio 2027 |
| | MR.4 Movimento senza ritardo | fatta il 2 gennaio 2027 |
| | MR.5 Quando chi ospita esce | da fare |
| | MR.6 Schermo diviso | da fare |
| | MR.7 Pronti per i negozi, e chiusura della tappa | da fare |
| M20 | Entità, eventi e gameplay ricaricabile (3 sotto-tappe) | proposta |
| M21 | Camera di gioco, salvataggi e streaming per celle (3) | proposta |
| M22 | Interfaccia di gioco, testo e localizzazione (4) | proposta |
| M23 | Audio delle stanze (3) | proposta |
| M24 | Culling sulla GPU e meshlet (3) | proposta |
| M25 | Robustezza e chiusura della v0.5 (3) | proposta |
| M26 | Animazione: scheletri, clip e skinning (3) | proposta |
| M27 | Grafo di animazione, IK e ragdoll (3) | proposta |
| M28 | Ombre in cache, ombre di contatto e subsurface scattering (3) | proposta |
| M29 | Editor completo (3) | proposta |
| M30 | Navigazione (3) | proposta |
| M31 | Percezione, comportamenti e coperture (4) | proposta |
| M32 | GTAO completo, SSR e luci ad area (3) | proposta |
| M33 | Nebbia volumetrica e post-processing, chiusura della fase 2 (3) | proposta |
| M34 | Sequencer e cinematiche (2) | proposta |
| M35 | Dialoghi, musica adattiva, lip-sync e video (3) | proposta |
| M36 | Particelle GPU e rifiniture del renderer (2) | proposta |
| M37 | Servizi di piattaforma e distribuzione (2) | proposta |
| M38 | Localizzazione dei contenuti e accessibilità completa (2) | proposta |
| M39 | Verifica su tutte le piattaforme e v1.0 (2) | proposta |

## Promemoria: ottimizzazioni rimandate

Le ottimizzazioni possibili di tutto l'engine, con le misure e le soluzioni, sono in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md), che dal 15 dicembre 2026 sta nel repository (decisione del progetto). Chi ne vede una la scrive lì, anche se non la farà. Si applicano quando il progetto lo decide, una alla volta, misurando prima e dopo. Quelle che aspettano:

- **L'occlusione ambientale (M5.3)** ([voce](Docs/ottimizzazioni.md#occlusione-ambientale)), da ottimizzare su richiesta del progetto (15 dicembre 2026). Con il frustum culling è il pass più caro su entrambe le macchine. Il primo passo è scegliere Alta a mezza risoluzione per le GPU deboli: 2,9 ms invece di 4,4 sulla Radeon 610M, già misurato. Si applica in M7.0, con le altre che servono ai 1080p nativi sulla 610M.

## Regole che valgono per ogni sotto-tappa

- **Requisiti minimi** (ARCHITECTURE.md §1 e §5): GPU dedicate da NVIDIA GTX 10 (Pascal) in su, GPU integrate della classe Radeon 610M (circa 1,7 GiB di memoria video), CPU della classe Ryzen 7 2700. Dal 16 dicembre 2026 l'obiettivo della macchina minima è 1920 × 1080 nativi a 40–45 fps, cioè 22–25 ms per frame. Ogni funzione o estensione Vulkan nuova deve esistere anche nel ramo di driver NVIDIA R580, l'ultimo che supporta le GTX 10.
- Texture fino a 1024×1024, finché il cooker non le comprime (M8.3). Nessuna dipendenza dalla Resizable BAR.
- Vulkan solo in `rhi`, SDL solo in `platform`; `assets` non conosce la GPU; `render` non conosce `scene`.
- Dipendenze: solo quelle della tabella di ARCHITECTURE.md §2 (VMA, GLM, stb_image, Dear ImGui e cgltf sono già approvate), scaricate con URL e SHA256 fissi in `cmake/KayDependencies.cmake`. Ogni altra va chiesta. Quelle previste dalle tappe M7–M11 sono in [Dipendenze da approvare](#dipendenze-da-approvare): entrano solo dopo una risposta esplicita.
- Ogni pass nuovo ha il suo costo in millisecondi, misurato sulla RTX 4060 a 2560 × 1440 e sulla Radeon 610M a 1920 × 1080 (fino a M6 a 1280 × 720), e si può spegnere. Da M7 vale anche per i sistemi della CPU: millisecondi, memoria e thread nel pannello.
- Ogni tappa si sviluppa sul suo branch (`m5`, `m6`, ...), creato da `main` all'inizio della tappa. L'unione a `main` e i tag delle release vanno chiesti. Da M7 ogni tappa chiusa è una release: la sua ultima sotto-tappa porta la versione del progetto a quella della release (`0.1.1`, `0.1.2`, ...).
- Lo Steam Deck si tiene in considerazione: una scelta che lo escluderebbe si segnala, purché tenerlo non rallenti il lavoro. Non ha prove né preset propri.
- Una decisione della tabella [Decisioni da prendere](#decisioni-da-prendere) ancora aperta alla sua scadenza si chiede prima di cominciare la tappa.
- Il codice di terze parti si include come `SYSTEM`, così i suoi warning non bloccano la build; i warning del nostro codice si correggono, non si nascondono.
- Ogni test che crea un device controlla `validationMessageCount() == 0` e `loaderMessageCount() == 0`.
- Da M2.1 in poi si prova anche il rasterizzatore software: se llvmpipe è installato, `ctest --preset debug` ripete da solo l'intera suite con `KAY_GPU=llvmpipe` (voce `kay-tests-llvmpipe`).
- Con le finestre `offscreen` dei test il driver NVIDIA non presenta, e i test con finestra girano su llvmpipe: per provare il ciclo dei frame sulla GPU NVIDIA si lancia anche `SDL_VIDEO_DRIVER=wayland ctest --preset debug`.

---

## Piano da M5 a M39

Scritto il 14 dicembre 2026, a M4 chiusa, ed esteso lo stesso giorno fino alla v1.0. Le fonti sono ARCHITECTURE.md §6 e §7, la roadmap del README e il documento sui sottosistemi dell'engine (`Docs/engine_sottosistemi_tecnologie.md`), che sta solo in locale. Le sue domande aperte sono citate come D1–D24; ogni decisione che serve è comunque riassunta qui.

- M5 e M6 chiudono la v0.1. Su richiesta del progetto vi entrano anche l'occlusione ambientale calcolata (GTAO, M5.3) e i due antialiasing con la priorità: TAA (M6.5) e MSAA (M6.6).
- La v0.2 conteneva sei sistemi grandi: le tappe da M7 a M11 la dividono in cinque parti, ognuna con un criterio verificabile. Dal 16 dicembre 2026 ognuna è una release: M7 la v0.1.1, M8 la v0.1.2, M9 la v0.1.3, M10 e M11 insieme la v0.2.0.
- La v0.3 (M12–M15) porta editor, lightmap e sonde. La v0.4 (M16–M19) porta gli altri antialiasing (FXAA, SMAA, SSAA), la risoluzione dinamica, gli upscaler, i preset di qualità, il port Windows e i test che chiudono la fase 1.
- Dalla v0.5 alla v1.0 (M20–M39) le tappe sono una proposta. Alternano gameplay e fase 2 del renderer, e si dettagliano dopo le decisioni sul tipo di gioco.

| Tappa | Release | Criterio | Dipendenze nuove |
| --- | --- | --- | --- |
| M5 · Luci, PBR, occlusione ambientale, esposizione e tonemapping | v0.1 | Una griglia di sfere con rugosità e metallo variabili è corretta: un test la confronta con la BRDF calcolata sulla CPU. La stanza di prova è illuminata dalle sue lampade, con l'occlusione della mappa e quella ambientale (GTAO) come voci distinte | Nessuna |
| M6 · Frustum culling, disegno di debug, ombra spot, antialiasing e istruzioni di build | v0.1 | Da un clone pulito si compila e si esplora la stanza, con la sua ombra e l'antialiasing a scelta tra TAA e MSAA, sulle due macchine: **v0.1** | Nessuna |
| M7 · 1080p sulla 610M, job system e profiling della CPU | v0.1.1 | La stanza gira a 40–45 fps a 1080p nativi sulla 610M. Si carica usando tutti i core, e i pass si registrano su più thread. Tracy mostra le zone della CPU e della GPU di ogni frame. La suite passa con ThreadSanitizer: **v0.1.1** | enkiTS, Tracy |
| M8 · Cooker, pacchetti e caricamento asincrono | v0.1.2 | Il gioco può caricare solo dati cotti: texture BC e mesh ottimizzate, in un pacchetto, caricate mentre i frame continuano: **v0.1.2** | yyjson, xxHash, zstd, meshoptimizer, bc7enc_rdo, stb_image_resize2 |
| M9 · Celle, portali, luci clustered e trasparenti | v0.1.3 | In un livello sci-fi di più stanze si disegnano solo quelle visibili attraverso i portali. Centinaia di luci restano nel budget. I materiali trasparenti si disegnano: **v0.1.3** | Nessuna |
| M10 · ECS, passo fisso, input ad azioni e fisica | v0.2 | La scena è un ECS. Si cammina in prima o in terza persona, con tastiera e mouse o con un gamepad, senza attraversare muri e mobili | Jolt Physics, da chiedere quando si arriva a M10.4 |
| M11 · Audio di base | v0.2 | Suoni 3D, musica in streaming e un mixer a bus, con il costo dell'audio nel pannello: **v0.2** | miniaudio 0.11.26 e stb_vorbis 1.25, approvate il 31 dicembre 2026 |
| M12 · Reflection e formato dei livelli | v0.3 | Un livello si salva in JSON e si cuoce in binario; dall'una e dall'altra forma si ricarica la stessa scena | Nessuna |
| M13 · Editor minimo | v0.3 | In `kay-editor` si apre un livello, si modificano oggetti e luci con i gizmo, si annulla, si salva e si gioca | ImGui nella variante *docking*, ImGuizmo |
| M14 · Baker delle lightmap | v0.3 | La stanza è illuminata da lightmap calcolate dall'editor; la prova della fornace dà il valore analitico | xatlas, Open Image Denoise (solo negli strumenti) |
| M15 · Sonde e streaming delle texture | v0.3 | Gli oggetti mobili prendono la luce dalle sonde, le superfici riflettono la stanza, e con lo streaming la stanza sta nel budget della 610M: **v0.3** | Nessuna |
| M16 · FXAA, SMAA, SSAA e risoluzione dinamica | v0.4 | Il selettore dell'antialiasing offre tutte le tecniche, ognuna con il suo costo, e la risoluzione scende da sola per restare nei 16,6 ms | SMAA |
| M17 · Upscaler, preset di qualità e latenza | v0.4 | Upscaler a scelta tra TAA, FSR 3.1 e SGSR 2; preset scelto dalla GPU al primo avvio; latenza misurata | Shader di FSR 3.1 e di SGSR 2 |
| M18 · Port Windows | v0.4 | Su Windows si compila con MSVC senza warning, i test passano e la sandbox apre la stanza. **Sospesa** dal 1º gennaio 2027: manca un PC con Windows, e si riprende quando lo dice il progetto, non prima del 6 gennaio | Nessuna |
| M19 · Test di prestazioni e di immagine | v0.4 | La stanza con la luce precalcolata gira a 60 fps a 1440p nativi sulla RTX 4060, misurata da un test: fine della fase 1, **v0.4** | NVIDIA FLIP |
| MR · Rete e coop | v0.5 | Quattro persone giocano la stessa partita, in rete o in due sullo stesso schermo, e chi fa il gioco non scrive codice di rete | GameNetworkingSockets, protobuf, OpenSSL |
| M20 · Entità, eventi e gameplay ricaricabile | v0.5 *(proposta)* | Entità, eventi e trigger in una libreria di gameplay che si ricarica senza chiudere il gioco, scritti per la coop in rete | Nessuna |
| M21 · Camera di gioco, salvataggi e streaming per celle | v0.5 *(proposta)* | Un livello più grande della memoria della 610M si attraversa senza caricamenti, e la partita si salva | Nessuna |
| M22 · Interfaccia di gioco, testo e localizzazione | v0.5 *(proposta)* | Menu con mouse, tastiera e gamepad, in due lingue, leggibili a 1280 × 800 | Clay o RmlUi (D15), msdf-atlas-gen |
| M23 · Audio delle stanze | v0.5 *(proposta)* | Riverbero per stanza, muri che attutiscono, suoni che arrivano dai portali | Nessuna |
| M24 · Culling sulla GPU e meshlet | v0.5 *(proposta)* | La GPU scarta istanze e meshlet, e il tempo della CPU non cresce con gli oggetti (fase 2) | Nessuna |
| M25 · Robustezza e chiusura della v0.5 | v0.5 *(proposta)* | Caricatori provati con il fuzzing, crash report, una sezione giocabile: **v0.5** | AFL++ (strumento); sentry-native, solo con D18 |
| M26 · Animazione: scheletri, clip e skinning | v0.6 *(proposta)* | Un personaggio animato cammina; pose nei job, skinning sulla GPU | ozz-animation |
| M27 · Grafo di animazione, IK e ragdoll | v0.6 *(proposta)* | Fusioni morbide, piedi sui gradini, ragdoll | imgui-node-editor o imnodes |
| M28 · Ombre in cache, ombre di contatto e subsurface scattering | v0.6 *(proposta)* | Più luci con l'ombra nel budget, ombre di contatto, pelle (fase 2) | Nessuna |
| M29 · Editor completo | v0.6 *(proposta)* | Un livello si costruisce tutto nell'editor, e le sue regole anche senza scrivere C++ (*visual scripting*): **v0.6** | Nessuna |
| M30 · Navigazione | v0.7 *(proposta)* | I personaggi trovano la strada, anche quando una porta si chiude | Recast e Detour |
| M31 · Percezione, comportamenti e coperture | v0.7 *(proposta)* | Un nemico vede, sente, cerca e si copre | Steam Audio, facoltativo |
| M32 · GTAO completo, SSR e luci ad area | v0.7 *(proposta)* | Occlusione, riflessi e luci ad area con un costo per preset (fase 2): **v0.7** | Nessuna |
| M33 · Nebbia volumetrica e post-processing | v0.8 *(proposta)* | Un livello intero a 1440p nativi sta nel budget: fine della fase 2 | Nessuna |
| M34 · Sequencer e cinematiche | v0.8 *(proposta)* | Una cinematica di un minuto nel renderer del gioco, costruita nell'editor | Nessuna |
| M35 · Dialoghi, musica adattiva, lip-sync e video | v0.8 *(proposta)* | Un dialogo con scelte, voci, sottotitoli e labiale: **v0.8** | inkcpp, Rhubarb, dav1d o pl_mpeg, secondo le decisioni |
| M36 · Particelle GPU e rifiniture del renderer | v1.0 *(proposta)* | Particelle sulla GPU e rifiniture, ognuna con costo e interruttore (fase 3) | Nessuna |
| M37 · Servizi di piattaforma e distribuzione | v1.0 *(proposta)* | Il gioco si installa e parte su ogni piattaforma, dentro e fuori da Steam | Steamworks, facoltativo e fuori dal repository |
| M38 · Localizzazione dei contenuti e accessibilità completa | v1.0 *(proposta)* | Tutte le lingue complete, lista dell'accessibilità verificata | FreeType, HarfBuzz e SheenBidi, solo con D16 |
| M39 · Verifica su tutte le piattaforme | v1.0 *(proposta)* | Prestazioni verificate su tutte le piattaforme: fine della fase 3, **v1.0** | Nessuna |

Perché quest'ordine:

- **M5 e M6** sono già fissate da ARCHITECTURE.md §6. M6 aggiunge il disegno di debug, che il documento sui sottosistemi propone per la v0.1: senza, non si vedono né il frustum del culling né quello dell'ombra. L'occlusione ambientale (M5.3) e i due antialiasing con la priorità, TAA (M6.5) e MSAA (M6.6), sono entrati nella v0.1 su richiesta del progetto, il 14 dicembre 2026.
- **I 1080p nativi sulla 610M (M7.0)** vengono prima di tutto, su richiesta del progetto (16 dicembre 2026): l'obiettivo della macchina minima è salito a 40–45 fps a 1920 × 1080, e il renderer della v0.1 ne fa circa 29.
- **Il job system (M7)** viene prima dei sistemi che lo useranno: cooker, caricamento asincrono, fisica, audio. La registrazione dei comandi su più thread (M7.7) chiude la tappa, perché ha bisogno del job system e di Tracy per essere misurata.
- **Il cooker (M8)** viene prima di celle e fisica, perché celle, portali e forme di collisione sono dati che si preparano una volta e si leggono già pronti.
- **Luci clustered e portali (M9)** servono entrambi a un livello di più stanze. Le luci delle stanze invisibili si scartano prima di distribuirle nei cluster.
- **L'ECS (M10.1)** viene prima di passo fisso, fisica e audio, che tengono i loro dati nei suoi componenti, e dopo il job system, che ne fa girare i sistemi in parallelo.
- **La fisica (M10)** si prova nel livello di M9.
- **L'audio (M11)** viene per ultimo, perché i suoni più utili, passi e urti, li produce la fisica.
- **Reflection e livelli prima dell'editor, editor prima del baker (M12–M14):** il baker si lancia e si guarda dall'editor, e l'editor salva livelli descritti dalla reflection.
- **Sonde e streaming (M15)** chiudono la v0.3. Le sonde usano il path tracer di M14; lo streaming serve alla 610M appena le texture crescono, perché M8.3 alza il limite a 2048.
- **Gli antialiasing:** TAA e MSAA hanno la priorità e arrivano con la v0.1 (M6); FXAA, SMAA e SSAA completano la scelta in M16. La TAA viene prima degli upscaler (M17), che ne riusano velocity e storia. Upscaler e preset, che il README mette nella fase 3, entrano nella v0.4 perché la macchina minima ne ha bisogno.
- **Windows (M18) prima della chiusura della fase 1 (M19):** così i test di prestazioni coprono le due piattaforme, e il codice non si allontana da MSVC.
- **Dalla v0.5 alla v1.0** l'ordine è quello del documento sui sottosistemi: gameplay, personaggi, intelligenza artificiale, narrazione, pubblicazione. Ogni release porta anche una tappa della fase 2 del renderer, così la grafica cresce insieme ai contenuti che la usano.

### Decisioni da prendere

Le decisioni spettano al progetto, non a chi esegue il piano.

- Ognuna ha una scadenza: la tappa prima della quale va presa.
- Chi riprende il lavoro e trova una decisione ancora aperta alla sua scadenza la chiede. Non segue la raccomandazione da solo.
- Una volta presa, la decisione si scrive qui ("*Decisa il ...*"). Se riguarda l'architettura, si scrive anche in ARCHITECTURE.md §8.

| Entro | Decisione | Raccomandazione | D |
| --- | --- | --- | --- |
| M5 | Chi costruisce il frame | *Decisa il 14 dicembre 2026:* `render::Renderer`, che possiede i pass e costruisce il frame standard da una `RenderView` (M5.1). La sandbox tiene finestra, input, scena, pannello e cattura | — |
| M5 | Le luci della stanza di prova, che il file non ha | *Decisa il 14 dicembre 2026:* un glTF di sole luci, scritto da noi e nel repository, accanto alla scena (`<nome>.lights.gltf`); la sandbox lo carica insieme alla scena | — |
| M5 | Tonemapper | *Decisa il 14 dicembre 2026:* Khronos PBR Neutral di default, ACES per confronto, nessuno per il debug | — |
| M5 | Occlusione | *Decisa il 14 dicembre 2026:* due voci distinte, ognuna con la sua vista. L'occlusione della mappa del materiale (glTF) e l'occlusione ambientale calcolata a ogni frame dal GTAO (M5.3). Il pass "Lighting" usa il minimo delle due, solo per la luce indiretta | — |
| M6 | Quale luce fa ombra | *Decisa il 15 dicembre 2026:* una spot scelta a mano nella finestra "Scene" (`RenderLight::castsShadow`). Finché nessuno la sceglie, nessuna luce fa ombra | — |
| M6 | Versione e tag | *Decisa il 15 dicembre 2026:* `0.1.0` alla fine di M6, nel progetto, nel log e in `--version`. Il tag `v0.1.0` su `main` si chiede dopo l'unione | — |
| M6 | Antialiasing | *Decisa il 14 dicembre 2026:* tutte le tecniche (TAA, MSAA, FXAA, SMAA, SSAA), ognuna nel selettore quando arriva. Prima TAA (M6.5) e MSAA (M6.6), poi FXAA, SMAA e SSAA (M16) | — |
| M6 | Antialiasing di default | *Decisa il 15 dicembre 2026:* la TAA; l'MSAA a 2, 4 o 8 campioni come alternativa; nessuno per il debug e per i test | — |
| M6 | Dove stanno le ottimizzazioni possibili | *Decisa il 15 dicembre 2026:* in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md), nel repository, ognuna con le soluzioni possibili. Si applicano quando il progetto lo decide | — |
| M7 | Dividere la v0.2 | *Decisa il 16 dicembre 2026:* in cinque tappe, M7–M11, ognuna una release: M7 la v0.1.1, M8 la v0.1.2, M9 la v0.1.3, M10 e M11 insieme la v0.2.0. L'unione a `main` e il tag si chiedono alla fine di ogni tappa | D22 |
| M7 | Piattaforme | *Decisa il 16 dicembre 2026:* come nel piano, Linux e Windows (M18). Oggi conta Linux in generale, che comprende lo Steam Deck: lo si tiene in considerazione, purché non rallenti il lavoro. Le console solo come progetto a parte | D1 |
| M7 | Obiettivo della macchina minima | *Decisa il 16 dicembre 2026:* almeno 40–45 fps a 1920 × 1080 nativi sulla Radeon 610M (22–25 ms per frame), non più 30 fps a 1280 × 720. Il lavoro per arrivarci viene subito, prima di M7 (M7.0). *Rivista il 17 dicembre 2026, a M7.0 finita:* sulla 610M basta 1280 × 720 a 60 fps, per ora. Non è più il riferimento della fascia bassa, perché è troppo debole per dimensionare su di lei le tecniche dell'engine, ma si continua a svilupparci e l'engine deve girarci: le ottimizzazioni che una tecnica chiede per girare sulla 610M si fanno, chiedendo ogni volta al progetto fino a che punto, per tenere la resa grafica migliore. M7.0 l'ha portata a 24–25 ms a 1080p e a 11–16 ms a 720p | D20 |
| M8 | Il nuovo requisito minimo dell'hardware | *Decisa il 31 dicembre 2026:* la classe del portatile in uso, la Radeon "Lucienne" integrata nella Ryzen 3 5300U, a 1280 × 720 e 60 fps. Si misura a ogni tappa. La 610M resta una macchina su cui l'engine deve girare | — |
| M8 | I livelli di dettaglio delle mesh e la doppia faccia delle mesh chiuse | *Decisa il 31 dicembre 2026:* tutti e due in M8.2. Il cooker calcola i livelli con meshoptimizer, e il renderer sceglie a ogni frame il più semplice con l'errore sotto un pixel, con un'impostazione per spegnerli. La doppia faccia si toglie solo alle parti opache chiuse, e si può tenere dal file `.meta` | — |
| M7 | Budget per sistema | *Decisa il 16 dicembre 2026:* i valori qui sotto, mostrati nel pannello e corretti con le misure | D20 |
| M7 | Modello dei thread | *Decisa il 16 dicembre 2026:* il thread principale distribuisce lavori in ogni fase del frame e ne esegue anche lui; il pool si dimensiona a runtime sui core della macchina, con un'impostazione per il massimo dei thread. L'opzione per riservare due o più thread, utile per le console e per certo hardware, si valuta più avanti. Un thread di rendering separato solo se le misure lo chiedono. Su Vulkan, come su D3D12, i pass pesanti non si registrano tutti su un thread: comandi su più thread in M7.7 | D19 |
| M7 | Job system | *Decisa il 16 dicembre 2026:* enkiTS dietro un'API nostra, con work stealing, il thread principale che partecipa e dipendenze esplicite | D6 |
| M7 | Profiler | *Decisa il 16 dicembre 2026:* Tracy, solo nel preset `profile` | D13 |
| M7 | Allocatore generale | *Decisa il 16 dicembre 2026:* quello del sistema; mimalloc solo per una misura in M7.4, e si adotta solo se il progetto lo decide dopo la misura. *Misurata il 30 dicembre 2026 e non adottata:* resta quello del sistema (note di M7.4) | D7 |
| M7 | LTO e `-march=x86-64-v3` | *Decisa il 16 dicembre 2026:* si misurano in M7.3 e si adotta solo ciò che aiuta. *Misurate il 30 dicembre 2026:* nessuna delle due adottata, da riprovare con M10 | — |
| M8 | Formato di testo | *Decisa il 16 dicembre 2026:* JSON con yyjson, per impostazioni, metadati degli asset e livelli | D8 |
| M8 | Compressione delle texture | *Decisa il 16 dicembre 2026:* BC7, BC5 e BC4 calcolate dal cooker, in file KTX2 scritti da noi con la supercompressione zstd; limite a 2048 × 2048, con `r.textureMaxSize` per le GPU deboli | D12 |
| M8 | Dipendenze del cooker | *Decisa il 16 dicembre 2026:* approvate tutte quelle che servono (yyjson, xxHash, zstd, meshoptimizer, bc7enc_rdo, stb_image_resize2). Se una rallenta o va in conflitto si cambia lei, o il cooker, secondo ciò che rende di più | — |
| M8 | Il glTF letto direttamente | *Decisa il 16 dicembre 2026:* lo sceglie chi fa il gioco. L'engine offre in ogni build sia i dati cotti (`assets`) sia la lettura del glTF (`kay::import`, una libreria a parte): un gioco che vuole solo dati cotti non collega `import`. La sandbox, programma di prova dell'engine, legge entrambi | — |
| M8 | `import` separato da `assets` | *Decisa il 16 dicembre 2026:* sì. `kay::import` legge i formati sorgente (glTF, PNG, JPEG) e contiene gli encoder; `kay::assets` legge i formati cotti | — |
| M9 | Livello di prova con più stanze | *Decisa il 16 dicembre 2026:* generato da uno script del progetto, con parametri per il numero di stanze e di luci, in stile sci-fi, texture comprese. I pezzi (stanze, corridoi, porte, luci) devono restare riusabili per le prove e le demo che verranno | — |
| M9 | Trasparenti nella v0.1.3 | *Decisa il 16 dicembre 2026:* sì, un pass forward con le luci clustered (M9.4) | — |
| M10 | Prima o terza persona | *Decisa il 16 dicembre 2026:* entrambe, con un interruttore. Si costruisce un engine, non un gioco: controller e camera sono componenti riusabili, e il gioco sceglie. Anche il contenuto delle prove deve essere riusabile | D2 |
| M10 | Modello delle entità | *Decisa il 16 dicembre 2026:* un ECS scritto da noi, da M10.1 (supera la decisione del 10 dicembre 2026). La scena diventa l'ECS: trasformazione, genitore, mesh, luce e camera sono componenti, e la gerarchia è un sistema. Il nucleo sta in `scene`, `game` aggiunge i suoi componenti e i sistemi nei lavori del job system. EnTT e flecs restano esclusi | D4 |
| M10 | Jolt | *Decisa il 31 dicembre 2026:* approvata, versione 5.7.0 | — |
| M10 | Forme di collisione | *Decisa il 31 dicembre 2026:* le calcola il cooker dalle mesh, e il gioco le legge già pronte. Mesh semplificate per ciò che non si muove, box o involucri convessi per ciò che si muove. Una mesh di Blender chiamata `<mesh>.collision` le sostituisce | — |
| M11 | Audio | *Decisa il 31 dicembre 2026:* miniaudio, con il modulo pronto a ricevere Steam Audio (HRTF e occlusione), che si misura e si aggiunge più avanti (M31.4). L'audio delle stanze lo scriviamo noi, nella v0.5 | D9 |
| M11 | Uscita audio | *Decisa il 31 dicembre 2026:* miniaudio parla direttamente con il sistema: PulseAudio, anche quella che offre PipeWire, o ALSA su Linux, e WASAPI su Windows | D10 |
| M11 | Formati audio | *Decisa il 31 dicembre 2026:* effetti in WAV, musica e voci in Vorbis, con stb_vorbis 1.25 da M11.3 | D11 |
| M11 | Suoni di prova | *Decisa il 31 dicembre 2026:* generati da uno script, per i test e per la sandbox (`content/sounds/make_sounds.py`) | — |
| M12 | Reflection | *Decisa il 1º gennaio 2027:* macro, con un formato della descrizione che la riflessione di C++26 potrà generare | D5 |
| M12 | Formato dei livelli | *Decisa il 1º gennaio 2027:* JSON scritto dall'editor (`content/levels/<nome>.level.json`), cotto in binario (`.klevel`) nei pacchetti; il glTF resta il formato di import, e le luci di `<nome>.lights.gltf` passano nel livello | — |
| M13 | Editor: programma separato o modalità del gioco | *Decisa il 1º gennaio 2027:* programma separato, `kay-editor` in `tools/editor/`, che contiene il gioco, con "gioca nell'editor" | D17 |
| M13 | Selezione nell'editor | *Decisa il 1º gennaio 2027:* un ID buffer, solo nell'editor. In M13.2 è diventato grande un pixel, con due pass suoi al posto di un target di "GBuffer" | — |
| M13 | Materiali modificati nell'editor | *Decisa il 1º gennaio 2027:* un file per materiale, con un GUID suo, come gli altri asset; il livello e le mesh lo indicano per GUID. Scartata la correzione scritta nel livello. Resta da pianificare il lavoro | — |
| M14 | Rappresentazione delle lightmap | *Decisa il 1º gennaio 2027:* irradianza direzionale, cioè il colore in BC6H più la direzione della luce in BC7, circa 2 byte per texel. Le normal map continuano a cambiare la luce indiretta | — |
| M14 | UV, densità e pagine delle lightmap | *Decise il 1º gennaio 2027:* seconde UV in un buffer a parte; 20 texel per metro di partenza, modificabili per livello e per oggetto; tutti gli oggetti fermi, con esclusioni; pagine da 2048 al massimo, o da 1024 | — |
| M14 | Denoiser | *Decisa il 1º gennaio 2027:* Open Image Denoise 2.5.1, pacchetto binario ufficiale, solo negli strumenti | — |
| M14 | Modi delle luci e pannelli luminosi | *Decisi il 1º gennaio 2027:* ogni lampada è *Mixed* (il default), *Baked* o *Realtime*; un oggetto può dire che la luce delle sue superfici non entra nelle lightmap | — |
| M14 | Dove si leggono le lightmap | *Decisa il 1º gennaio 2027:* nel pass "GBuffer", che scrive la loro luce in un target a parte, `indirect`; "Lighting" la moltiplica per l'occlusione ambientale | — |
| M14 | Codificatore BC6H | *Decisa il 1º gennaio 2027:* un compute shader nostro, senza altre dipendenze; i test misurano la qualità contro i valori non compressi | — |
| M15 | Sonde di irradianza | *Decise il 1º gennaio 2027:* una griglia per cella, o una sola su tutto il livello se non ha celle, con una sonda ogni 0,5 m di partenza; ogni oggetto mobile prende una luce sola, mescolata dalla CPU; ogni sonda sa quanto sono lontane le superfici attorno, e chi sta dietro un muro non la usa; niente sonde messe a mano | — |
| M15 | Sonde di riflessione | *Decise il 1º gennaio 2027:* una per cella, messa da sola, più quelle aggiunte a mano nell'editor, ognuna con la sua scatola; facce da 512 texel di partenza, che il livello e la sonda possono cambiare | — |
| M15 | Streaming delle mipmap | Immagine ricreata quando cambiano i mip residenti, senza sparse residency. Dettaglio tecnico, lasciato a chi la scrive | — |
| M16 | SMAA | *Decisa il 1º gennaio 2027:* ora il codice di riferimento; una versione nostra dopo le tappe ([Dopo le tappe](#dopo-le-tappe)) | — |
| M16 | Risoluzione dinamica | *Decisa il 1º gennaio 2027:* accesa di partenza, con un interruttore facile da trovare | — |
| M17 | Upscaler e latenza | *Decisa il 1º gennaio 2027:* TAA nostra, FSR 3.1 e SGSR 2, con gli shader compilati da Slang come pass del grafo; DLSS, Reflex e Anti-Lag facoltativi, fuori dal repository | D23 |
| M17 | Preset al primo avvio | *Decisa il 1º gennaio 2027:* un elenco delle GPU più una breve misura. L'elenco è un file del repository: la prova scrive il suo risultato, e chi sviluppa o prova lo aggiunge con un comando. Niente parte da solo verso internet | — |
| M18 | Port Windows | *Rimandata il 1º gennaio 2027:* le macchine del progetto non hanno Windows. Non si scrive niente finché il progetto non lo riprende, non prima del 6 gennaio 2027 | D1 |
| M19 | Dove girano i test | *Decisa il 1º gennaio 2027:* solo sui PC del progetto. Niente GitHub Actions | — |
| v0.5 | Tipo di gioco | *Decisa il 1º gennaio 2027:* infiltrazione (*stealth*) sul modello di MGS5, con un combattimento dinamico che usa l'ambiente: trappole, modi di spostare un nemico dove serve, stati come stordito, avvelenato, rallentato, in fiamme. L'engine dà sistemi che altri possono estendere per il loro gioco. I dettagli si approfondiscono a engine finito | D2 |
| v0.5 | Spazi | *Decisa il 1º gennaio 2027:* basi al chiuso con cortili e piccole zone aperte. Vegetazione e luce calcolata in tempo reale arrivano dopo le tappe | — |
| v0.5 | Multiplayer | *Decisa il 1º gennaio 2027:* **sì, in tutto l'engine.** Un gioco fatto con KayEngine deve poter diventare multiplayer, almeno su PC, senza riscrivere interi moduli, e l'engine gli dà gli strumenti. Si punta alla coop locale e online tra un gruppo di 4 persone; niente matchmaking né grandi server. Ogni scelta futura ne tiene conto. La tappa di rete è MR, prima di M20. *Precisato il 2 gennaio 2027:* "coop locale" vuol dire sia lo schermo diviso su un PC sia più PC sulla stessa rete | D3 |
| MR | Libreria di rete | *Decisa il 2 gennaio 2027:* GameNetworkingSockets, di Valve. Se più avanti serve qualcosa di fatto apposta, una nostra implementazione su una libreria più piccola | D3 |
| MR | Come ci si trova | *Decisa il 2 gennaio 2027:* elenco in rete locale e indirizzo IP. Un servizio nostro con un codice per entrare sarebbe meglio, ma oggi non ci sono i server: l'interfaccia gli lascia il posto. L'engine è pronto per i servizi di Steam, Epic e GOG | D3 |
| MR | Schermo diviso | *Decisa il 2 gennaio 2027:* 2 giocatori al massimo | D3 |
| MR | Chi ospita esce | *Decisa il 2 gennaio 2027:* sceglie chi fa il gioco. Di partenza la partita si salva e finisce; può anche continuare sul computer di un altro | D3 |
| v0.5 | Scripting | *Decisa il 1º gennaio 2027:* per ora solo C++ ricaricabile. Più avanti un *visual scripting* per chi disegna i livelli, cioè regole costruite collegando nodi, come i Blueprint di Unreal: M29.4 | D14 |
| v0.5 | Interfaccia di gioco | Clay con un renderer nostro se l'interfaccia è poca; RmlUi se le schermate sono molte | D15 |
| v0.5 | Lingue e scritture | Solo lingue latine all'inizio, con la struttura pronta per le altre | D16 |
| v0.5 | Modding | *Decisa il 2 gennaio 2027:* non è una priorità. Si lascia un terreno solido, cioè si evitano le scelte che lo impedirebbero, senza dedicargli sotto-tappe né strumenti | D24 |
| M20 | Sistemi di base del gioco | *Decisa il 1º gennaio 2027:* salute e danni, inventario, obiettivi e missioni, torcia e luci portatili, abbastanza ricchi da essere estesi da chi fa il gioco. Il Gameplay Ability System di Unreal è un esempio da tenere a mente, non da copiare. Per mostrarli bastano pillole: niente asset né animazioni da scaricare | — |
| M21 | Salvataggi | *Decisa il 1º gennaio 2027:* l'engine offre sia quelli automatici nei punti scelti dal livello, sia quelli a mano con più slot; chi fa il gioco sceglie. La scena dimostrativa li usa tutti e due | — |
| M25 | Crash report | sentry-native con il consenso esplicito, solo quando arrivano tester esterni | D18 |
| M25 | SDK proprietari | Moduli facoltativi, fuori dal repository e spenti di default | D21 |
| M31 | Decisioni dell'IA | Un behavior tree piccolo, o una utility AI per comportamenti più naturali | — |
| M35 | Formato dei dialoghi | ink con inkcpp, se il suo runtime regge; altrimenti un formato nostro | — |

**Budget di partenza (D20)**, decisi il 16 dicembre 2026 e da correggere con le misure. Quelli del desktop vengono dal documento sui sottosistemi; quelli della macchina minima ne sono circa 1,35 volte, perché il suo frame dura 22–25 ms. Le righe dell'animazione e dell'intelligenza artificiale servono dalla v0.6 (M26) e dalla v0.7 (M30).

| Budget | Ryzen 7 2700, 60 fps | Ryzen 5 7520U con la Radeon 610M, 40–45 fps a 1080p |
| --- | --- | --- |
| Frame della GPU | 16,6 ms a 2560 × 1440 | 22–25 ms a 1920 × 1080 |
| Logica di gioco, sul thread principale | 2 ms | 2,7 ms |
| Fisica, nei lavori del job system | 2 ms | 2,7 ms |
| Animazione, nei lavori del job system | 1,5 ms | 2 ms |
| Intelligenza artificiale, nei lavori del job system | 1 ms | 1,3 ms |
| Preparazione del rendering sulla CPU | 3 ms | 4 ms |
| Mixer audio, sul suo thread | meno del 10% di un core | meno del 15% di un core |
| Memoria di sistema del gioco | — | 3 GB |
| Memoria video | Si dimensiona sulla colonna accanto | 1,5 GiB |
| Passare da una stanza all'altra (dalla v0.5) | Nessuna schermata di caricamento | Nessuna schermata di caricamento |

### Dipendenze da approvare

Nessuna entra nel progetto senza una risposta esplicita (CLAUDE.md). All'approvazione:

- si fissano versione, URL e SHA256 in `cmake/KayDependencies.cmake`;
- si aggiorna ARCHITECTURE.md §2;
- si annota la licenza.

Versioni e licenze vengono dal documento sui sottosistemi, verificate il 14 dicembre 2026. Dove la versione manca, si sceglie l'ultima stabile al momento dell'approvazione.

| Tappa | Libreria | Licenza | A cosa serve | Note |
| --- | --- | --- | --- | --- |
| M7 | enkiTS | zlib | Job system | **Approvata il 16 dicembre 2026.** Un solo sorgente; work stealing, dipendenze, priorità, lavori legati a un thread; nessuna eccezione |
| M7 | Tracy 0.13 | BSD-3 | Profiler della CPU e della GPU | **Approvata il 16 dicembre 2026**, solo nel preset `profile`: in `debug` e `release` non c'è |
| M7, facoltativa | mimalloc v3 | MIT | Allocatore generale | **Approvata il 16 dicembre 2026 solo per una misura** (M7.4, D7), fatta il 30 dicembre: **non adottata** |
| M8 | yyjson | MIT | JSON | **Approvata il 16 dicembre 2026**, come le altre di M8: se una rallenta o va in conflitto si cambia. Scritta in C, veloce; legge e scrive, nessuna eccezione |
| M8 | xxHash | BSD-2 | Hash dei contenuti nel cooker | **Approvata.** XXH3 |
| M8 | zstd | BSD | Compressione dei pacchetti e delle texture KTX2 | **Approvata** |
| M8 | meshoptimizer 1.0 | MIT | Ordine di vertici e indici, codec, semplificazione (anche per le collisioni di M10) | **Approvata.** Nel cooker; a runtime solo i decodificatori |
| M8 | bc7enc_rdo | MIT o pubblico dominio | Encoder BC1–BC7 nel cooker | **Approvata.** Alternative: Compressonator, ISPC Texture Compressor |
| M8 | stb_image_resize2 | MIT o pubblico dominio | Mipmap di qualità nel cooker | **Approvata.** Dallo stesso repository di stb_image |
| M10 | Jolt Physics 5.7 o successiva | MIT | Fisica e controller del personaggio | Approvata il 31 dicembre 2026. Ha uno stato globale (factory, allocatore), chiuso in `physics::PhysicsLibrary`: è un'eccezione, scritta in ARCHITECTURE.md §8 |
| M11 | miniaudio | Pubblico dominio o MIT-0 | Dispositivo, mixer, decodifica, suono 3D | Approvata il 31 dicembre 2026 (0.11.26) |
| M11 | stb_vorbis | MIT o pubblico dominio | Musica e voci in Vorbis | Approvata il 31 dicembre 2026 (1.25), entra in M11.3. Ha avuto falle con i file malformati, oggi chiuse: `kay-cook` controlla ogni file prima del gioco |
| M13 | Dear ImGui, variante *docking* della stessa versione | MIT | Pannelli agganciabili dell'editor | **Approvata il 1º gennaio 2027.** Cambia solo il tag: da `v1.93.1` a `v1.93.1-docking` |
| M13 | ImGuizmo 1.10 | MIT | Gizmo di traslazione, rotazione e scala | **Approvata il 1º gennaio 2027.** Solo in `kay-editor`, dietro un nostro file: tiene il suo stato in una variabile globale e usa parti interne di ImGui, quindi si ricontrolla a ogni aggiornamento di ImGui |
| M14 | xatlas | MIT | UV delle lightmap dove Blender non le ha | **Approvata il 1º gennaio 2027.** Solo nel cooker |
| M14 | Open Image Denoise 2.5.1 | Apache 2.0 | Toglie il rumore dalle lightmap | **Approvata il 1º gennaio 2027.** Solo negli strumenti, mai nel gioco; pacchetto binario ufficiale, scaricato dalla build con URL e SHA256, che contiene TBB (Apache 2.0) |
| M16 | SMAA, implementazione di riferimento | MIT | Antialiasing morfologico (M16.2) | **Approvata il 1º gennaio 2027.** Shader HLSL e texture precalcolate `AreaTex` e `SearchTex`, compilati con Slang come pass del grafo. Dopo le tappe la sostituisce una versione nostra |
| M17 | FSR 3.1, shader del FidelityFX SDK | MIT | Upscaler per tutte le GPU | **Approvata il 1º gennaio 2027.** Shader compilati con Slang come pass del grafo |
| M17 | Snapdragon GSR 2 | BSD-3 | Upscaler economico per le GPU deboli | **Approvata il 1º gennaio 2027.** Come FSR 3.1 |
| M19 | NVIDIA FLIP | BSD-3 | Confronto delle immagini nei test | **Approvata il 1º gennaio 2027.** Solo nei test |
| MR | GameNetworkingSockets 1.6.1 | BSD-3 | Collegamento tra i giocatori: messaggi affidabili e no, cifrati | **Approvata il 2 gennaio 2027.** Di Valve, con la stessa interfaccia dell'SDK di Steam |
| MR | protobuf 21.12 | BSD-3 | Lo usa GameNetworkingSockets | **Approvata il 2 gennaio 2027.** Dai sorgenti; dalla 22 in poi porta con sé anche Abseil |
| MR | OpenSSL, 1.1.1 o successiva | Apache 2.0, dalla 3.0 | La cifratura di GameNetworkingSockets | **Approvata il 2 gennaio 2027.** Dal sistema (`openssl-devel`); su Windows basta BCrypt |
| M22 | Clay oppure RmlUi, secondo D15 | zlib; MIT | Interfaccia di gioco | |
| M22 | msdfgen e msdf-atlas-gen | MIT | Atlanti dei font | Solo nel cooker |
| M25 | AFL++ | Apache 2.0 | Fuzzing dei caricatori | Strumento esterno, non entra nel gioco |
| M25 | sentry-native | MIT | Crash report | Solo con D18 |
| M26 | ozz-animation 0.15 | MIT | Scheletri, campionamento, fusione | Modulo `anim` |
| M27 | imgui-node-editor oppure imnodes | MIT | Editor a nodi per animazione e IA | Solo nell'editor |
| M30 | Recast e Detour | zlib | Navmesh e percorsi | Modulo `nav` |
| M31 | Steam Audio | Apache 2.0 | HRTF, occlusione, riverbero precalcolato | Facoltativo, dopo le misure |
| M35 | inkcpp; Rhubarb Lip Sync; dav1d o pl_mpeg | MIT; MIT; BSD-2 o MIT | Dialoghi, labiale, video | Ognuna solo se la decisione della tappa la sceglie |
| M37 | Steamworks | Proprietaria | Servizi di Steam e Steam Input | Mai nel repository: modulo facoltativo (D21) |
| M38 | FreeType, HarfBuzz e SheenBidi | FreeType License; MIT; Apache 2.0 | Scritture non latine | Solo se D16 le comprende |

Restano fuori, perché basta il nostro codice:

- FXAA 3.11: lo shader lo scriviamo noi dall'algoritmo pubblicato (M16.1);
- XeGTAO: il GTAO lo scriviamo noi (M5.3), e XeGTAO serve solo come riferimento;
- libktx: scriviamo noi il sottoinsieme di KTX2 che serve;
- cpptrace: le stack trace le scriviamo noi;
- ImPlot: bastano i grafici di ImGui;
- SDL_GameControllerDB: SDL3 ha già il suo database dei gamepad.

---

## M2 · Cubo con texture esplorabile

Criterio della tappa (ARCHITECTURE.md §6): un cubo con texture si esplora con mouse e tastiera, con zero messaggi di validation.

**Chiusa il 13 dicembre 2026** con M2.4. Provata sulla Radeon 610M il 14 dicembre 2026 (note di lavoro di M3.6); resta da provarla a mano con mouse e tastiera.

### M2.1 · Memoria GPU e buffer

**Stato:** fatto (13 dicembre 2026)

**Obiettivo.** `rhi` alloca la memoria con VMA, crea buffer che gli shader leggono tramite indirizzo GPU, ci carica dati passando da un buffer di staging, li rilegge e li distrugge solo quando la GPU ha finito di usarli. Dice quanta memoria video usa l'engine e può simulare il budget della 610M.

**Leggi prima:** `engine/rhi/src/Device.cpp` (creazione del device, ciclo dei frame, timeline), `engine/rhi/include/kay/rhi/Device.h`, `engine/core/include/kay/core/Handle.h` (`HandlePool`), `cmake/KayDependencies.cmake`, ARCHITECTURE.md §4.

**Decisioni già prese**

- VMA 3.5.0 usata come libreria di soli header: l'implementazione si compila in un file di `rhi` (`VmaUsage.cpp`); le macro di configurazione stanno in un header privato (`Vma.h`) che tutti i file includono. Le funzioni Vulkan arrivano a VMA da volk (`vmaImportVulkanFunctionsFromVolk`).
- Allocatore creato con `BUFFER_DEVICE_ADDRESS` e, se il device ha `VK_EXT_memory_budget` (estensione opzionale, abilitata se presente), con `EXT_MEMORY_BUDGET`.
- Tre tipi di memoria negli header pubblici, che non includono Vulkan: `GpuOnly` (default), `Upload` (la CPU scrive, la GPU legge; sempre mappata), `Readback` (la GPU scrive, la CPU legge; sempre mappata).
- Ogni buffer ha gli usi `STORAGE_BUFFER`, `SHADER_DEVICE_ADDRESS`, `TRANSFER_SRC` e `TRANSFER_DST`; in più `INDEX_BUFFER` o `INDIRECT_BUFFER` se richiesti. Sui buffer questi usi non costano nulla.
- Handle: `BufferHandle = Handle<BufferTag>`, da un `HandlePool`. Usare un handle non valido o scaduto è un errore di programmazione (`KAY_ASSERT`); `isAlive` permette di controllarlo prima.
- Caricamento:
  - `uploadBuffer` copia i dati in un buffer di staging da 32 MiB e registra la copia.
  - `flushUploads()` invia le copie e **aspetta** la fine. È pensato per il caricamento, non per ogni frame: i dati che cambiano a ogni frame vanno in memoria `Upload`.
  - `beginFrame` chiama `flushUploads()` se ci sono copie in sospeso.
  - I dati più grandi dello staging vengono divisi in pezzi da soli.
- Distruzione differita:
  - `destroyBuffer` fa scadere subito l'handle e mette gli oggetti Vulkan in una coda, insieme al valore della timeline dei frame che li può ancora usare (frame già inviati, più uno se un frame è in registrazione).
  - La coda si svuota in `beginFrame`, quando la timeline ha superato quel valore. Se la GPU è già oltre, la distruzione è immediata. Il distruttore del device libera tutto.
- Variabili d'ambiente, lette con un helper nuovo di `core` (`Environment.h`):
  - `KAY_GPU=<testo>`: sceglie la prima GPU compatibile il cui nome contiene il testo, senza distinguere maiuscole e minuscole. Se nessuna corrisponde, `create` fallisce ed elenca le GPU disponibili.
  - `KAY_VRAM_BUDGET_MB=<n>`: budget simulato. Se la memoria video allocata dall'engine lo supera, scrive un errore nel log e incrementa `memoryBudgetOverruns()`. Test e sandbox falliscono come per la validation.

**Lavoro**

- [x] `core`: `Environment.h` con `environmentVariable(name) -> std::optional<std::string>` (su MSVC con `_dupenv_s`), con i test. `rhi` lo usa anche per `KAY_ALLOW_NO_VALIDATION`.
- [x] VMA in `KayDependencies.cmake`: target di interfaccia nostro, include `SYSTEM`.
- [x] Allocatore in `Device::Impl`: creato dopo il device, distrutto prima.
- [x] Header pubblico `kay/rhi/Buffer.h`: `BufferHandle`, `MemoryType`, `BufferDesc` (dimensione, memoria, `indexData`, `indirectArgs`, nome di debug).
- [x] Metodi di `Device`: `createBuffer`, `destroyBuffer`, `isAlive`, `bufferAddress`, `bufferSize`, `mappedMemory`, `uploadBuffer`, `flushUploads`, `readBuffer` (sincrono, per test e strumenti).
- [x] Nomi di debug con `vkSetDebugUtilsObjectNameEXT`, visibili in RenderDoc e nei messaggi della validation.
- [x] Coda di distruzione differita.
- [x] `memoryStats()`: memoria video allocata dall'engine, budget (reale da `VK_EXT_memory_budget` oppure simulato), buffer vivi, distruzioni in attesa.
- [x] `KAY_GPU` e `KAY_VRAM_BUDGET_MB`.
- [x] Sandbox: alla fine scrive nel log la memoria video usata; esce con codice 1 se `memoryBudgetOverruns() > 0`.

**Test** (`tests/rhi/BufferTests.cpp` e `tests/core/EnvironmentTests.cpp`)

- 1 MiB con un motivo noto caricato in un buffer `GpuOnly` e riletto identico.
- 40 MiB, più dello staging, caricati e riletti: verifica la divisione in pezzi.
- Buffer `Upload` e `Readback`: memoria mappata della dimensione giusta, contenuto riletto.
- Indirizzi GPU diversi da zero e diversi tra due buffer.
- Distruzione: l'handle scade subito; su un device con finestra, dopo qualche frame la coda è vuota.
- Voci di ctest con l'ambiente cambiato:
  - `KAY_VRAM_BUDGET_MB=16` e un buffer da 32 MiB: un superamento;
  - `KAY_GPU` con un nome inesistente: `create` fallisce;
  - l'intera suite con `KAY_GPU=llvmpipe`, registrata solo se il driver llvmpipe è installato.

**Fatto quando:** build e test verdi, anche con ASan e con `KAY_GPU=llvmpipe`; zero messaggi; la sandbox scrive la memoria video usata.

**Documenti:** `Docs/Moduli/rhi.md` (buffer, memoria, caricamento, variabili d'ambiente), `Docs/Moduli/core.md` (`Environment.h`), ARCHITECTURE.md §9, CLAUDE.md (variabili d'ambiente).

**Commit:** `M2.1: memoria GPU, buffer e caricamento con staging`

**Note di lavoro**

Fatto il 13 dicembre 2026 sulla RTX 4060, verificato anche con llvmpipe; non ancora provato sulla Radeon 610M.

Dove sta il codice:

- `Device::Impl` è in `engine/rhi/src/DeviceImpl.h`, condiviso da due file: `Device.cpp` (istanza, GPU, swapchain, frame) e `DeviceMemory.cpp` (VMA, buffer, caricamenti, distruzione differita, budget). Le texture di M2.2 possono stare in un terzo file, per esempio `DeviceTexture.cpp`.
- `Vma.h` va incluso al posto di `vk_mem_alloc.h`: definisce le macro di configurazione, uguali in tutti i file.
- `makeApiVersion` è in `VulkanCommon.h`; `kRequiredApiMajor` e `kRequiredApiMinor` sono in `DeviceImpl.h`, perché servono anche a VMA.
- La fixture dei test con finestra è in `tests/rhi/PresentFixture.h` (`kay::tests::PresentFixture`), pronta per i test di M2.2 e M2.3.
- Le voci di ctest con l'ambiente cambiato si aggiungono con `kay_add_environment_test(<voce> <caso di test> <VARIABILE=valore>...)` in `tests/CMakeLists.txt`.

Scelte prese durante il lavoro:

- Il comando buffer "immediato" (`beginImmediateCommands`, `submitImmediateCommandsAndWait` in `DeviceMemory.cpp`) registra, invia con una fence e aspetta. Inizia con una barriera globale, così le copie aspettano tutto il lavoro inviato prima, compresi i frame in volo, e finisce con una barriera che rende le scritture visibili al lavoro successivo e alla CPU. È uno stallo completo della GPU, accettabile finché i caricamenti sono sincroni (decisione in ARCHITECTURE.md §8). `submitImmediate` di M2.3 può costruirsi sopra queste due funzioni.
- `flushUploads()` restituisce `void`, non `bool`: un invio fallito è un errore irrecuperabile del device (`panic`), quindi non c'è un caso da gestire.
- `endFrame` chiama anche lui `flushUploads()` prima di inviare il frame: i dati caricati durante la registrazione di un frame arrivano alla GPU prima del frame stesso.
- `destroyBuffer` invia le copie in sospeso prima di mettere il buffer in coda: una copia registrata ma non inviata potrebbe avere quel buffer come destinazione.
- VMA alloca a blocchi di al massimo 64 MiB (`preferredLargeHeapBlockSize`; il default è 256 MiB), per una granularità più fine sulle GPU con poca memoria. I primi blocchi sono più piccoli: nel test del budget, un buffer da 1 MiB ha riservato 8 MiB e uno da 32 MiB altri 32 MiB, in tutto 40 MiB.
- La memoria `Upload` si chiede a VMA con `HOST_ACCESS_SEQUENTIAL_WRITE` e uso `AUTO`: dove c'è memoria video visibile dalla CPU (la BAR), VMA la può scegliere, ma non è un requisito. La memoria `Readback` preferisce la memoria di sistema con cache.
- Il budget simulato si confronta con la memoria *riservata* (i blocchi di VMA) negli heap `DEVICE_LOCAL`, non con quella occupata dai buffer: è quella che la GPU perde davvero. Ogni allocazione che lascia l'engine oltre il budget incrementa `memoryBudgetOverruns()`; il log riporta l'errore solo la prima volta che si supera la soglia.
- Il buffer di staging conta nel budget come gli altri; di solito sta in memoria di sistema, ma su llvmpipe tutta la memoria è `DEVICE_LOCAL`.

Problemi trovati:

- Il driver NVIDIA 620.85.02 non supporta le superfici di `VK_EXT_headless_surface`: con le finestre `offscreen` l'unica GPU adatta è llvmpipe. I test con finestra (compreso quello della distruzione differita) sono stati quindi lanciati anche con `SDL_VIDEO_DRIVER=wayland` e `x11` sulla RTX 4060. Annotato in ARCHITECTURE.md §9 e in CLAUDE.md.

Resta per dopo:

- Caricamento asincrono con una coda di trasferimento: non pianificato (vedi "Fuori dalle tappe").
- Nessuna funzione copia da buffer a buffer sulla GPU: arriverà con la `CommandList` di M2.3, se servirà.

### M2.2 · Immagini, texture e bindless

**Stato:** fatto (13 dicembre 2026)

**Obiettivo.** Nasce il modulo `assets`, che carica le immagini. `rhi` crea le texture, le carica sulla GPU e le registra nel descriptor set globale (bindless), insieme a un gruppo fisso di sampler.

**Leggi prima:** le Note di lavoro di M2.1, ARCHITECTURE.md §4 (bindless) e §5 (limite di 1024×1024), `Docs/Moduli/assets.md`.

**Decisioni già prese**

- `assets` dipende solo da `core`. Legge il file con `readBinaryFile` e lo decodifica da memoria con stb_image (commit `6b5799b`), con `STBI_NO_STDIO` e solo PNG e JPEG, i formati del glTF. L'implementazione di stb sta in un file a parte (`StbImage.cpp`).
- `Image`: larghezza, altezza, spazio colore (`Srgb` per i colori, `Linear` per i dati, come normal map e rugosità) e i livelli di mipmap in RGBA8, uno dopo l'altro.
- Le mipmap si generano **sulla CPU, in `assets`**, con un filtro box; per le immagini sRGB la media si fa in spazio lineare. Tre motivi:
  - lo stesso codice servirà al cooker della v0.2;
  - funziona su ogni GPU, senza controllare il supporto ai blit;
  - si prova senza GPU.
- Limite della v0.1: se un'immagine supera 1024 pixel per lato, si scartano i livelli più grandi, con un avviso nel log.
- Texture in `rhi`:
  - `TextureHandle` e `TextureDesc`: dimensioni, livelli, formato e usi (`Sampled`, `ColorAttachment`, `DepthAttachment`, `Storage`, `CopySource`).
  - Formati pubblici, senza Vulkan: `Rgba8Unorm`, `Rgba8Srgb`, `Bgra8Srgb`, `Rgba16Float`, `Rg16Snorm`, `D32Float`. Sono quelli di §5 più quello della swapchain.
  - Gli usi delle immagini, a differenza dei buffer, possono costare (sulle GPU AMD alcuni spengono la compressione): si chiede solo ciò che serve.
- Descriptor set globale, creato insieme al device:
  - binding 0 per le texture campionate, 1 per i sampler, 2 per le immagini storage;
  - flag `UPDATE_AFTER_BIND`, `PARTIALLY_BOUND` e `UPDATE_UNUSED_WHILE_PENDING`. L'ultimo richiede la funzione `descriptorBindingUpdateUnusedWhilePending`, aggiunta all'elenco di ARCHITECTURE.md §4.
- Indici bindless:
  - l'indice di una texture è l'indice del suo handle, e lo shader riceve un `uint`;
  - capienza di 16384 texture e 4096 immagini storage, ridotta ai limiti del device se sono più bassi;
  - uno slot torna libero solo quando la texture è davvero distrutta (coda differita), quindi la GPU non legge mai un descriptor riscritto mentre lo usa.
- Sampler fissi, con indici costanti condivisi con gli shader:
  - 0: lineare ripetuto, con anisotropia;
  - 1: lineare bloccato al bordo;
  - 2: nearest ripetuto;
  - 3: nearest bloccato al bordo.

  Anisotropia 8, ridotta al limite del device; in M3 diventerà un'impostazione di qualità.
- `rhi` tiene traccia del layout di ogni texture. In M2 le transizioni sono esplicite; da M3 le calcola il render graph.

**Lavoro**

- [x] stb in `KayDependencies.cmake`: archivio del commit `6b5799b`, SHA256 fisso.
- [x] Modulo `engine/assets` (target `kay::assets`): `Image.h` con `loadImage(path, ImageLoadOptions)`, `generateMips` e il limite di 1024.
- [x] `kay/rhi/Texture.h`: handle, formati, usi e descrizione. Metodi di `Device`: `createTexture`, `destroyTexture`, `uploadTexture(handle, livello, pixel)`, `readTexture(handle, livello)` (sincrono), `textureIndex`.
- [x] Descriptor set globale e pipeline layout unico (set 0 più 128 byte di push constant), creati con il device: servono in M2.3.
- [x] Sampler fissi.
- [x] `shaders/common/bindless.slang`: dichiarazioni del set globale e costanti dei sampler, specchio di `kay/rhi/Bindless.h`.

**Test**

- `tests/assets/ImageTests.cpp`:
  - decodifica di un PNG minuscolo creato da noi, in `tests/assets/data/`;
  - mipmap di un 2×2 sRGB con due pixel neri e due bianchi: l'1×1 è la media lineare, cioè 188 in sRGB;
  - un'immagine da 2048 pixel ha il livello più grande a 1024;
  - file mancante o corrotto: `nullopt`.
- `tests/rhi/TextureTests.cpp`:
  - creazione, caricamento di tutti i livelli, rilettura identica dei livelli 0 e 1;
  - due texture hanno indici diversi;
  - distruggendo e ricreando una texture, lo slot si riusa solo dopo che la GPU ha finito.

**Fatto quando:** build e test verdi, anche con `KAY_GPU=llvmpipe`; zero messaggi.

**Documenti:** scheda `Docs/Moduli/assets.md` da "Assente" a "Parziale"; `rhi.md`; `shader.md` (`bindless.slang`); tabella di stato in `Docs/Moduli/README.md`; ARCHITECTURE.md §4 (funzione aggiunta) e §9.

**Commit:** `M2.2: immagini in assets, texture e descriptor set bindless`

**Note di lavoro**

Fatto il 13 dicembre 2026 sulla RTX 4060, verificato anche con llvmpipe; non ancora provato sulla Radeon 610M.

Dove sta il codice:

- `engine/assets/`: `Image.h` è l'API, `Image.cpp` decodifica, genera le mipmap e riduce le immagini troppo grandi. stb_image si configura in `StbImage.h` (solo PNG e JPEG, niente `stdio`, `STBI_ASSERT` diventa `KAY_ASSERT`) e si compila in `StbImage.cpp`.
- Texture e bindless sono in `engine/rhi/src/DeviceTexture.cpp`: formati, controlli della descrizione, descriptor set, sampler, pipeline layout e transizioni di layout (`Impl::transitionTexture`).
- `kay/rhi/Bindless.h` contiene binding, capienze e indici dei sampler; `shaders/common/bindless.slang` li ripete per gli shader e va tenuto allineato a mano.
- I file usati dai test stanno in `tests/<modulo>/data/`, e i test li trovano con la macro `KAY_TEST_DATA_DIR` (la cartella `tests/`). Le immagini di `tests/assets/data/` si rigenerano con `make_test_images.py`; per il JPEG serve Pillow.
- `tests/ScopedLogLevel.h` (`ScopedLogLevel`, `ExpectedErrors`) toglie dal log gli errori che un test provoca di proposito; lo usano i test dei buffer, delle texture e delle immagini.

Scelte prese durante il lavoro:

- Oltre a `loadImage` ci sono `decodeImage`, che decodifica un PNG o JPEG già in memoria, e `imageFromPixels(larghezza, altezza, pixel, nome, opzioni)`, che parte da pixel RGBA8. Il nome serve solo ai messaggi del log.
- Le mipmap usano impronte intere: ogni pixel di un livello è la media di 2×2 pixel del livello sopra, o di 3 alla fine di un lato dispari, così nessun pixel va perso. I canali sRGB passano in lineare con una tabella di 256 valori; l'alfa è sempre lineare.
- `uploadTexture` vuole l'uso `Sampled`, che comprende la destinazione delle copie; `readTexture` vuole `CopySource` e restituisce `std::optional<std::vector<std::byte>>`. Una texture non ancora scritta si rilegge comunque, con contenuto indefinito.
- Una texture distrutta tiene il suo slot (`TextureRecord::destroyed`) finché la coda differita non la distrugge davvero; allora `PendingDestruction::textureSlot` libera l'handle. Un test con finestra lo verifica: l'indice torna libero solo dopo, con una generazione diversa.
- Le texture `Storage` hanno un solo livello (decisione in ARCHITECTURE.md §8), e le transizioni di layout spostano sempre tutti i livelli insieme.
- `MemoryStats` è passato da `Buffer.h` a `Device.h`, con il nuovo campo `liveTextures`.
- Profilo degli shader `spirv_1_6+sm_6_6` (ARCHITECTURE.md §8): con `spirv_1_6` Slang dava l'avviso E41012 ("profile implicitly upgraded") su ogni shader con texture, e gli avvisi sono errori. `fullscreen.spv` cambia solo nelle informazioni di debug.
- `descriptorBindingUpdateUnusedWhilePending` c'è su NVIDIA e su llvmpipe (verificato con `vulkaninfo`); su RADV, quindi sulla 610M, va confermata alla prima prova.

Resta per dopo:

- `bindless.slang` è stato compilato e validato con `spirv-val` solo con uno shader di prova fuori dalla build: un fragment shader che campiona e un compute che scrive una texture storage. Il primo uso vero è `mesh.slang` in M2.3.
- Le texture storage sono dichiarate negli shader solo come `rgba16f`: un altro formato richiede una dichiarazione in più in `bindless.slang`.
- La `transition` della `CommandList` di M2.3 può usare `Impl::transitionTexture`: `rhi` sa già il layout di ogni texture (`TextureRecord::layout`).
- Viste dei singoli livelli e texture storage con mipmap: quando un pass le chiede, per esempio la piramide di profondità.

### M2.3 · Pipeline, comandi di disegno e cubo

**Stato:** fatto (13 dicembre 2026)

**Obiettivo.** `rhi` crea pipeline grafiche dallo SPIR-V e offre una `CommandList` per disegnare. La sandbox disegna il cubo con la texture, ancora fermo, con il buffer di profondità.

**Leggi prima:** le Note di lavoro di M2.1 e M2.2, `engine/rhi/src/DeviceTexture.cpp` (pipeline layout, transizioni), `shaders/fullscreen.slang` (convenzioni degli shader) e `shaders/common/bindless.slang`, `cmake/KayShaders.cmake`, ARCHITECTURE.md §4 (Z invertita, viewport con altezza negativa).

**Decisioni già prese**

- `CommandList`, in un header pubblico senza Vulkan:
  - `beginRendering` e `endRendering`. `beginRendering` riceve i target di colore e profondità, con caricamento o pulizia, e imposta viewport e scissor sull'intera area. L'altezza del viewport è negativa, così Y va in alto;
  - `bindPipeline`, che lega anche il set globale;
  - `pushConstants`, al massimo 128 byte, con un controllo;
  - `bindIndexBuffer`, `draw`, `drawIndexed`;
  - `transition(texture, stato)`.
- Durante un frame la `CommandList` è `device.commandList()`. Anche l'immagine della swapchain è una texture (`device.backbuffer()`), quindi si disegna con la stessa API. `clearBackbuffer` resta, come scorciatoia costruita sulla nuova API.
- Senza finestra (test, strumenti) si usa `device.submitImmediate(funzione)`, che registra, invia e aspetta.
- `GraphicsPipelineDesc` contiene:
  - lo SPIR-V e i nomi degli entry point;
  - i formati dei target;
  - la profondità: test, scrittura e confronto (`GreaterOrEqual`, per la Z invertita);
  - culling delle facce posteriori, front face in senso antiorario, topologia;
  - il nome di debug.

  Il pipeline layout è unico (M2.2).
- I vertici si leggono nello shader tramite l'indirizzo GPU passato nelle push constant, senza vertex input. Il cubo ha posizione, normale e uv (32 byte per vertice, layout scalar) e indici a 16 bit.
- Cache delle pipeline su disco:
  - percorso in `DeviceDesc::pipelineCachePath`; vuoto vuol dire nessuna cache;
  - caricata alla creazione del device, dopo aver controllato l'intestazione (vendor, device e UUID della cache), e salvata nel distruttore;
  - la sandbox la mette nella cartella dei dati utente, data dal nuovo `Platform::userDataPath()` (`SDL_GetPrefPath`).
- Il buffer di profondità `D32Float` lo crea la sandbox, alla dimensione della swapchain, e lo ricrea quando la dimensione cambia.
- La texture del cubo è un PNG creato da noi in `content/textures/`, copiato accanto all'eseguibile (`bin/content/`) durante la build.
- Statistiche dei frame: con `--frames N` la sandbox stampa media, mediana, p95, p99 e massimo dei millisecondi per frame. Con il vsync misurano il monitor; con `--no-vsync`, la velocità reale.

**Lavoro**

- [x] `kay/rhi/CommandList.h`, `kay/rhi/Pipeline.h` e la loro implementazione.
- [x] Swapchain registrata come texture; `endFrame` la porta nello stato di presentazione.
- [x] `submitImmediate`.
- [x] Cache delle pipeline su disco; `Platform::userDataPath()`.
- [x] `shaders/mesh.slang`: vertici letti tramite puntatore, texture e sampler dal set globale, una luce semplice (N·L più ambiente) solo per distinguere le facce.
- [x] Sandbox:
  - cubo, texture e profondità;
  - matrice fissa scritta a mano, con la Z invertita: la camera arriva in M2.4;
  - statistiche dei frame.
- [x] Cartella `content/` e sua copia durante la build.

**Test**

- Disegno senza finestra in una texture 64×64, poi rilettura: un triangolo a schermo intero di colore noto riempie tutti i pixel.
- Profondità: con due triangoli sovrapposti vince il più vicino (Z invertita).
- Il cubo, con una matrice nota, copre il centro dell'immagine ma non gli angoli.
- Cache: dopo la distruzione del device il file esiste e non è vuoto; un file con l'intestazione sbagliata viene ignorato, con un messaggio.

**Fatto quando:** la sandbox mostra il cubo con la texture, fermo, su Wayland e su X11, con e senza vsync, con zero messaggi; test verdi, anche con `KAY_GPU=llvmpipe`.

**Documenti:** `rhi.md` (pipeline, comandi), `shader.md`, `sandbox.md`, `platform.md` (`userDataPath`), ARCHITECTURE.md §9.

**Commit:** `M2.3: pipeline, comandi di disegno e cubo con texture`

**Note di lavoro**

Fatto il 13 dicembre 2026 sulla RTX 4060, verificato anche con llvmpipe; non ancora provato sulla Radeon 610M. Sandbox provata su Wayland e su X11, con e senza vsync, con `KAY_GPU=llvmpipe`, con `KAY_VRAM_BUDGET_MB=1740` e con i sanitizer: zero messaggi, anche con la validazione della sincronizzazione.

Dove sta il codice:

- API pubblica in `kay/rhi/Pipeline.h` (descrizioni delle pipeline) e `kay/rhi/CommandList.h` (comandi, stati delle texture, target).
- `engine/rhi/src/DevicePipeline.cpp`: controlli sullo SPIR-V, creazione delle pipeline e cache su disco.
  - Lo SPIR-V si controlla prima di passarlo al driver: numero magico e presenza dell'entry point, letta dalle istruzioni `OpEntryPoint`. Un nome sbagliato dà un errore chiaro invece di un crash del driver.
  - La cache si carica solo se l'intestazione di 32 byte (vendor, device, UUID) è quella del device; si salva nel distruttore, scrivendo un file temporaneo e poi rinominandolo.
- `engine/rhi/src/CommandList.cpp`: i comandi, con i loro controlli (`KAY_ASSERT`), più `Device::commandList` e `Device::submitImmediate`.
- Le immagini della swapchain sono `TextureRecord` con `swapchainImage = true`, in `Impl::swapchainTextures`. Non contano in `MemoryStats::liveTextures` e `destroyTexture` le rifiuta. `beginFrame` porta l'immagine del frame nello stato `ColorAttachment`, `endFrame` in quello di presentazione.
- `kay/assets/Mesh.h`: `MeshVertex` (32 byte, lo stesso layout di `mesh.slang`) e `makeCube`.
- Shader dei test in `tests/shaders/` (`draw_test.slang`), compilati dal target `kay-test-shaders` in `build/<preset>/tests/shaders/`; i test li trovano con la macro `KAY_TEST_SHADER_DIR`.
- `content/`: i file del gioco di prova. `content/textures/checker.png` si rigenera con `python3 -I content/textures/make_textures.py`; il target `kay-content` copia la cartella in `bin/content/`.
- `Platform::userDataPath()` e il nuovo campo `PlatformDesc::organization`. Su Linux la cartella è `~/.local/share/KayEngine/KayEngine Sandbox/`.

Scelte prese durante il lavoro:

- Oltre al piano: pipeline compute (`createComputePipeline`, `CommandList::dispatch`). Costano poco e il test che scrive una texture storage con un compute shader prova finalmente `bindless.slang` dentro la build, cosa rimasta in sospeso da M2.2.
- I target di colore e di profondità e le texture storage hanno un solo livello: `createTexture` rifiuta di più (ARCHITECTURE.md §8).
- La profondità usa il layout `DEPTH_STENCIL_ATTACHMENT_OPTIMAL`, che non chiede funzioni in più al device e va bene anche per un formato senza stencil.
- `submitImmediate` non si chiama dentro un frame, e la funzione che registra non può caricare, rileggere o distruggere risorse (`KAY_ASSERT`, flag `Impl::insideSubmitImmediate`). Prima di registrare invia i caricamenti in sospeso.
- Il formato della swapchain si sceglie alla creazione del device (`B8G8R8A8_SRGB`, altrimenti `R8G8B8A8_SRGB`), così `backbufferFormat()` è noto prima del primo frame e le pipeline si creano subito.
- La sandbox porta la profondità nello stato `DepthAttachment` a ogni frame, anche se c'è già: la barriera ordina le scritture di questo frame dopo quelle del frame precedente, che usa la stessa texture.
- llvmpipe non mette nulla nella cache oltre all'intestazione: il file resta di 32 byte, e il test chiede solo che ci sia l'intestazione.
- La cache della sandbox è un solo file: cambiando GPU (per esempio con `KAY_GPU=llvmpipe`) viene scartata, con un messaggio di livello info, e riscritta.
- Le push constant di `mesh.slang` occupano 80 byte: matrice (64), indirizzo dei vertici (8), indice della texture (4), riempimento (4). Lo specchio C++ è `MeshPushConstants` nella sandbox.

Misure sulla RTX 4060, finestra 1280×720:

- creazione della pipeline del cubo: 30 ms la prima volta, 0,3 ms con la cache;
- tempo per frame senza vsync: 0,12 ms in Release (circa 8000 fps), 0,31 ms in Debug con la validazione;
- con il vsync la media segue il monitor: 6,9 ms a 144 Hz.

Test aggiunti: `tests/rhi/DrawTests.cpp` (7 casi), `tests/assets/MeshTests.cpp` (3), `tests/platform/PlatformTests.cpp` (1, solo con la voce `kay-tests-user-data-path`), più due controlli in `TextureTests.cpp`. In tutto 75 casi più 7 che cambiano l'ambiente, 1596 asserzioni, 10 voci di ctest.

Resta per dopo:

- Le matrici della sandbox (`lookAt`, `perspectiveReverseZ`, `multiply`) erano scritte a mano: in M2.4 le ha sostituite `kay::math`.
- Le pipeline non hanno ancora il blending, e lo scissor copre sempre tutto il target: ImGui (M3.3) li chiede entrambi.
- Le transizioni sono esplicite e conservano sempre il contenuto, anche quando il target verrà pulito: il render graph (M3.2) potrà partire dal layout indefinito e risparmiare lavoro alla GPU.

### M2.4 · Matematica, camera e controlli (chiude M2)

**Stato:** fatto (13 dicembre 2026)

**Obiettivo.** Nascono `math`, cioè GLM con le convenzioni del progetto, e `scene` con la sola `Camera`. Nella sandbox il cubo si esplora con mouse e tastiera.

**Leggi prima:** le Note di lavoro di M2.3, ARCHITECTURE.md §4 (convenzioni), `engine/platform/include/kay/platform/Input.h` e `Window.h` (`setRelativeMouseMode`), `sandbox/src/main.cpp` (le matrici scritte a mano da sostituire, `MeshPushConstants`).

**Decisioni già prese**

- `math` (target `kay::math`, namespace `kay::math`):
  - dipende da `core` e porta GLM 1.0.3;
  - le macro di GLM sono fissate sul target (`GLM_FORCE_DEPTH_ZERO_TO_ONE`, niente estensioni sperimentali), così ogni file le vede uguali;
  - offre i tipi `Vec2`, `Vec3`, `Vec4`, `Mat4`, `Quat`, la proiezione `perspectiveReverseZ(fovY, aspect, near)` con piano lontano infinito e `lookAt` destrorso;
  - le matrici sono per colonne, uguali in memoria a quelle degli shader;
  - nella tabella dei moduli sta subito dopo `core`.
- `scene` (target `kay::scene`):
  - dipende da `core` e `math`;
  - in M2 contiene solo `Camera` (posizione, yaw, pitch, campo visivo verticale, piano vicino; `viewMatrix`, `projectionMatrix(aspect)`) e il movimento libero: `applyFlyInput(camera, FlyCameraInput, dt)`;
  - non conosce `platform`: è la sandbox a tradurre tasti e mouse in `FlyCameraInput`.
- Controlli:
  - tasto destro del mouse tenuto premuto per guardarsi intorno (modalità relativa, già in `platform`);
  - WASD per muoversi, Q ed E per scendere e salire, Shift per andare più veloce, Esc per uscire;
  - Y è in alto; con yaw 0 si guarda verso -Z.

**Lavoro**

- [x] GLM in `KayDependencies.cmake`: archivio 1.0.3 con SHA256 fisso, target di interfaccia nostro, include `SYSTEM`.
- [x] Modulo `engine/math`, con i test.
- [x] Modulo `engine/scene` con `Camera`, con i test.
- [x] Sandbox: camera libera, matrice del cubo da `Camera`, fps e posizione nel titolo.

**Test**

- `tests/math`:
  - un punto sul piano vicino ha profondità 1;
  - uno lontanissimo tende a 0;
  - uno dietro la camera ha w negativo;
  - `lookAt` porta il punto osservato sull'asse -Z.
- `tests/scene`:
  - yaw e pitch danno la direzione attesa;
  - "avanti" segue la direzione dello sguardo;
  - il pitch si ferma a ±89°.

**Fatto quando:** vale il criterio di M2, il cubo con texture esplorabile, su questa macchina, con e senza vsync, su Wayland e X11, anche con `KAY_GPU=llvmpipe`; zero messaggi. Appena possibile si prova anche sulla 610M e si annota il risultato in §9.

**Documenti:**

- schede: nuova `Docs/Moduli/math.md`; `scene.md` passa a "Parziale"; `sandbox.md` (controlli); `Docs/Moduli/README.md`;
- ARCHITECTURE.md: §3 (riga di `math`), §6 (M2 fatta), §9;
- README.md: stato e roadmap;
- il Quadro di questo file.

**Commit:** `M2.4: math, camera e controlli, M2 chiusa`

**Note di lavoro**

Fatto il 13 dicembre 2026 sulla RTX 4060, verificato anche con llvmpipe; non ancora provato sulla Radeon 610M. Sandbox provata su Wayland e su X11, con e senza vsync, con `KAY_GPU=llvmpipe`, con `KAY_VRAM_BUDGET_MB=1740` e con i sanitizer: zero messaggi. I comandi sono coperti dai test della camera e da un rendering senza finestra della vista iniziale e di una vista spostata; la prova a mano con mouse e tastiera resta da fare.

Dove sta il codice:

- `engine/math/`: `Math.h` (alias dei tipi di GLM, `kPi`, `radians`, `degrees`) e `Math.cpp` (`perspectiveReverseZ`; `lookAt`, che chiama `glm::lookAtRH`).
- GLM in `cmake/KayDependencies.cmake`, target `kay-glm`. Il progetto CMake di GLM resta fuori dalla build perché `SOURCE_SUBDIR` punta a una cartella senza `CMakeLists.txt`: FetchContent chiama `add_subdirectory` solo se il file esiste.
- `engine/scene/`: `Camera.h` e `Camera.cpp`.
- Sandbox: `flyInputFrom` traduce tasti e mouse in `FlyCameraInput`; la modalità relativa del mouse si accende e si spegne quando cambia lo stato del tasto destro. Se la finestra perde il focus, `platform` rilascia tasti e pulsanti, quindi la camera non resta bloccata in movimento.

Scelte prese durante il lavoro:

- Oltre al piano: `GLM_FORCE_EXPLICIT_CTOR` tra le macro (decisione in ARCHITECTURE.md §8), `Camera::lookAt(punto)` per puntare la camera, `kMaxPitch` pubblico. La velocità sta in `FlyCameraInput::speed`, senza una struttura di impostazioni a parte: la sandbox passa 3 m/s, o 12 con Shift.
- Sensibilità del mouse: 0,0025 radianti per pixel. Il passo di tempo della camera è al massimo 0,1 s, così dopo un blocco la camera non salta via.
- Yaw positivo gira a sinistra (rotazione destrorsa attorno a +Y): il mouse verso destra dà uno yaw negativo.
- Lo yaw resta tra -π e π grazie a `std::remainder`, così non perde precisione dopo molti giri.
- Il parametro si chiama `nearPlane` e non `near`: su Windows `windows.h` definisce le macro `near` e `far`.
- GLM non ha una proiezione con la Z invertita e il piano lontano all'infinito: `perspectiveReverseZ` la scrive a mano.
- La vista calcolata dalla `Camera` (yaw e pitch, poi `lookAt`) differisce da quella scritta a mano in M2.3 solo per arrotondamento: 844 pixel su 518400, tutti sui bordi.

Test aggiunti: `tests/math/MathTests.cpp` (5 casi) e `tests/scene/CameraTests.cpp` (4). In tutto 84 casi più 7 che cambiano l'ambiente, 1763 asserzioni, 10 voci di ctest.

Misure sulla RTX 4060, finestra 1280×720, senza vsync: 0,12 ms per frame in Release, 0,30 ms in Debug, come prima della camera.

Resta per dopo:

- La prova a mano dei comandi, con mouse e tastiera, e la prova sulla Radeon 610M.
- Il test del cubo in `tests/rhi/DrawTests.cpp` scrive ancora la sua matrice a mano: va bene così, perché prova lo shader con valori noti, senza dipendere da `math`.

---

## M3 · Render graph, tempi della GPU e ImGui

Criterio della tappa: il cubo passa dal render graph e i millisecondi di ogni pass sono a schermo.

**Chiusa il 14 dicembre 2026** con M3.6. M3.1–M3.5 sono provate anche sulla Radeon 610M (note di lavoro di M3.6).

**Decisioni prese all'inizio di M3** (13 dicembre 2026): si seguono le due raccomandazioni del piano.

- **ImGui:** un renderer nostro sopra `rhi`, con i vertici letti tramite indirizzo e l'atlante dei font nel set globale. Il backend Vulkan ufficiale porta descriptor set e pipeline layout propri, contro la regola di un solo layout. L'input arriva da `platform::Input`, non dal backend SDL ufficiale, perché SDL si usa solo in `platform`.
- **F5:** la sandbox lancia la compilazione degli shader (`cmake --build <cartella di build> --target kay-shaders`), poi `rhi` ricrea le pipeline dallo SPIR-V nuovo e distrugge le vecchie con la coda differita. Solo per lo sviluppo.

Il lavoro di M3 si fa sul branch `m3`, unito a `main` quando la tappa si chiude (come M2 con il branch `m2`). Unito il 14 dicembre 2026.

### M3.1 · Tempi della GPU e della CPU

**Stato:** fatto (13 dicembre 2026)

**Obiettivo.** `rhi` misura quanto lavora la GPU in ogni frame e nelle sue parti, con timer che hanno un nome, e quanto lavora la CPU per preparare ogni frame. La sandbox mostra gli fps a schermo e quelli possibili (richiesta del 13 dicembre): con il vsync gli fps a schermo seguono il monitor, quelli possibili dicono quanti frame la macchina saprebbe preparare.

**Leggi prima:** `engine/rhi/src/Device.cpp` (`beginFrame`, `endFrame`, `createFrameResources`), `engine/rhi/src/DeviceImpl.h` (`FrameSlot`), `engine/rhi/src/CommandList.cpp`, `tests/rhi/PresentFixture.h`, `sandbox/src/main.cpp` (`logFrameStatistics` e il titolo della finestra).

**Decisioni già prese**

- Query di timestamp in `rhi`: un pool per slot di frame, con 2 query per il frame intero e 2 per ogni timer, al massimo `kMaxGpuTimers` (64) timer per frame. Il pool si azzera con `vkCmdResetQueryPool` all'inizio del command buffer del frame, così non serve la funzione `hostQueryReset`.
- I timestamp si scrivono con `vkCmdWriteTimestamp2` allo stadio `ALL_COMMANDS`: ogni timestamp aspetta la fine di tutto il lavoro registrato prima. Così i timer consecutivi non si sovrappongono e nessun timer supera il frame che lo contiene.
- I risultati si leggono in `beginFrame`, quando lo slot del frame torna libero: la GPU ha già finito quel frame, quindi la lettura non la ferma. Arrivano con `kFramesInFlight` frame di ritardo.
- Disponibilità: la famiglia della coda grafica deve avere `timestampValidBits` diverso da zero, e `timestampPeriod` deve essere positivo. Altrimenti il log lo dice una volta, i timer non registrano nulla e i tempi della GPU restano a zero. Il controllo per famiglia è più preciso di `timestampComputeAndGraphics`, che vale per tutte le code insieme.
- Timer solo nei frame, non in `submitImmediate`. Si possono annidare; ogni timer aperto va chiuso prima di `endFrame` (`KAY_ASSERT`).
- Tempo della CPU di un frame: dal ritorno dell'`endFrame` precedente all'invio del frame, meno le attese di `beginFrame` (slot del frame libero, immagine della swapchain). Cambia il piano, che diceva "dall'inizio del frame all'invio": così conta anche il lavoro dell'applicazione tra un frame e l'altro, come eventi e aggiornamento della scena, ma non i tempi morti del vsync. La presentazione resta fuori, perché con il vsync alcuni driver aspettano lì.
- fps possibili = `1000 / max(ms CPU, ms GPU)`. Vanno nel titolo della sandbox e poi nel pannello di M3.4.

**Lavoro**

- [x] Query pool per slot, lettura dei risultati, `FrameTimings`, `Device::frameTimings()` e `Device::gpuTimersSupported()`.
- [x] `CommandList::beginTimer(nome)` e `endTimer()`.
- [x] Tempo della CPU in `beginFrame` ed `endFrame`.
- [x] Sandbox: un timer attorno al cubo; nel titolo fps a schermo, fps possibili, millisecondi di CPU e GPU; con `--frames N` anche le statistiche dei tempi di CPU e GPU (la funzione `logFrameStatistics` di M2.3 già scrive media, percentili e massimo dei tempi tra un frame e l'altro).

**Test** (`tests/rhi/TimerTests.cpp`, con la finestra di `PresentFixture`)

- I tempi di un frame: il numero del frame avanza, i tempi di CPU e GPU non sono negativi, i timer arrivano nell'ordine, con il loro nome e la loro profondità.
- Un timer attorno a più lavoro misura di più: un compute shader con un ciclo lungo contro lo stesso con un ciclo corto. Un timer annidato non supera quello esterno, e il frame non è più corto dei suoi timer.
- Una pausa tra due frame conta nel tempo della CPU.

**Fatto quando:** build e test verdi, anche con llvmpipe e con `SDL_VIDEO_DRIVER=wayland`; zero messaggi; la sandbox mostra fps, fps possibili e tempi, con e senza vsync.

**Documenti:** `Docs/Moduli/rhi.md` (tempi), `Docs/Moduli/sandbox.md` (titolo e statistiche), ritocchi a `platform.md`, `render.md` e `Docs/Moduli/README.md`, ARCHITECTURE.md §8 e §9, README.md, il Quadro.

**Commit:** `M3.1: tempi della GPU e della CPU`

**Note di lavoro**

Fatto il 13 dicembre 2026 sulla RTX 4060, verificato anche con llvmpipe; non ancora provato sulla Radeon 610M. Sandbox provata su Wayland e su X11, con e senza vsync, con `KAY_GPU=llvmpipe`, con `KAY_VRAM_BUDGET_MB=1740`, con i sanitizer e riducendo a icona la finestra su X11: zero messaggi.

Dove sta il codice:

- API pubblica: `FrameTimings`, `GpuTimerResult` e `kMaxGpuTimers` in `kay/rhi/Device.h`, con `Device::frameTimings()` e `Device::gpuTimersSupported()`; `CommandList::beginTimer` ed `endTimer` in `kay/rhi/CommandList.h`.
- Stato privato in `Device::Impl::FrameSlot` (`DeviceImpl.h`): il pool dei timestamp, nomi e profondità dei timer, la pila dei timer aperti, il tempo della CPU del frame. `kFrameBeginQuery`, `kFrameEndQuery` e `timerBeginQuery(i)` dicono quale query misura cosa.
- `Device.cpp`: il supporto dei timestamp si legge in `createDevice` (`timestampValidBits` della famiglia della coda, `timestampPeriod`); i pool nascono in `createFrameResources`; `beginFrame` legge i risultati dello slot (`Impl::readFrameTimings`), azzera il pool e scrive il primo timestamp; `endFrame` scrive l'ultimo e calcola il tempo della CPU. `CommandList.cpp` ha `beginTimer` ed `endTimer`.
- Test in `tests/rhi/TimerTests.cpp`, con lo shader `tests/shaders/timer_test.slang`: un compute shader con un ciclo lungo quanto si vuole, per avere lavori di peso noto.
- Sandbox: `possibleFps`, `TimeSums` e `windowTitle` per il titolo; `FrameStatistics`, `logTimeStatistics` e `logFrameStatistics` per il riepilogo di `--frames`.

Scelte prese durante il lavoro:

- Il frame aspetta l'immagine della swapchain a ogni stadio (`ALL_COMMANDS`) e non solo all'uscita del colore (decisione in ARCHITECTURE.md §8). Sulla RTX 4060 il tempo della GPU con il vsync non era gonfiato neanche prima, ma la specifica non lo garantisce: un altro driver potrebbe cominciare il frame, e scriverne il primo timestamp, prima che l'immagine sia pronta.
- La presentazione resta fuori dal tempo della CPU (decisione in §8). Con una strumentazione temporanea, sulla RTX 4060: con il vsync la CPU aspetta il monitor nell'acquisizione dell'immagine e nell'attesa dello slot, e la presentazione costa 0,06–0,1 ms senza bloccare. Su Mesa va verificato (ARCHITECTURE.md §9).
- `beginFrame` salta da sé il frame quando la finestra è ridotta a icona: la sandbox prima controllava `isMinimized()` e non chiamava `beginFrame`, così tutta la pausa finiva nel tempo della CPU del frame successivo. Il device ora conserva il puntatore alla finestra (`Impl::window`).
- Le statistiche della sandbox scartano anche gli intervalli che comprendono frame saltati: prima, con la finestra ridotta a icona per tre secondi, il frame time massimo era di 2994 ms e gli fps a schermo scendevano a 109 invece di 144.
- `FrameTimings::gpuTimesAvailable` distingue un tempo zero da un tempo non misurato: la sandbox non mette nelle medie i frame senza tempi della GPU.
- I nomi dei timer si copiano, in `std::string` riusate di frame in frame: chi chiama può passare stringhe temporanee, come faranno i pass del render graph.
- I tempi di un frame si leggono una volta sola (`FrameSlot::timingsPending`), anche quando `beginFrame` li legge e poi salta il frame, e lo slot si riusa al giro dopo.
- Nella sandbox il primo frame resta fuori dalle statistiche di CPU e GPU, come già dal frame time, perché crea anche la swapchain.

Misure sulla RTX 4060, finestra 1280×720, su Wayland:

| Preset e vsync | Frame | CPU | GPU | fps a schermo | fps possibili |
| --- | --- | --- | --- | --- | --- |
| `debug`, vsync a 144 Hz | 6,93 ms | 0,42 ms | 0,01 ms | 144 | 2380 |
| `debug`, senza vsync | 0,43 ms | 0,26 ms | 0,01 ms | 2300 | 3800 |
| `release`, vsync a 144 Hz | 6,93 ms | 0,10 ms | 0,01 ms | 144 | 10300 |
| `release`, senza vsync | 0,11 ms | 0,05 ms | 0,01 ms | 8900 | 20700 |

Con llvmpipe il frame è limitato dalla GPU: 1,9 ms, circa 500 fps possibili contro i 380–440 reali senza vsync. Gli fps possibili sono più alti di quelli reali soprattutto con frame così leggeri, perché la stima lascia fuori presentazione e attese (circa 0,15 ms per frame in `debug`, 0,06 in `release`).

Test aggiunti: `tests/rhi/TimerTests.cpp` (2 casi). In tutto 86 casi più 7 che cambiano l'ambiente, 1874 asserzioni, 10 voci di ctest.

Resta per dopo:

- Il render graph (M3.2) mette un timer intorno a ogni pass; il pannello di M3.4 mostra i tempi dei pass, che oggi la sandbox non elenca.
- Tempi della GPU in `submitImmediate`, se serviranno.
- La prova sulla Radeon 610M: dove aspetta il driver con il vsync, su Wayland e su X11, e se i tempi tornano.

### M3.2 · Render graph, prima versione

**Stato:** fatto (13 dicembre 2026)

**Obiettivo.** Nasce il modulo `render` (target `kay::render`) con `RenderGraph`, come in ARCHITECTURE.md §5: `addPass(nome).read(...).write(...).colorAttachment(...).depthAttachment(...).execute(funzione)`. Il grafo calcola le barriere dagli usi dichiarati e gestisce le texture temporanee; i pass girano nell'ordine in cui sono dichiarati. Il cubo della sandbox passa dal grafo.

**Leggi prima:** `engine/rhi/include/kay/rhi/CommandList.h` (`TextureState`, `transition`, timer), `engine/rhi/src/CommandList.cpp` (`stateInfo`), `Device::Impl::transitionTexture` in `engine/rhi/src/DeviceTexture.cpp`, `TextureRecord::layout` in `engine/rhi/src/DeviceImpl.h`, il ciclo dei frame in `sandbox/src/main.cpp` (`updateDepthBuffer` e il pass del cubo).

**Decisioni già prese**

- **Barriere in `rhi`.** Nuovo `CommandList::barriers(span<TextureBarrier>)`, dove `TextureBarrier` è `{texture, stato nuovo, discard}`: registra più barriere in un solo `vkCmdPipelineBarrier2`. L'origine di ogni barriera la calcola `rhi` dal layout in cui la texture si trova (lo traccia già, `TextureRecord::layout`): aspetta solo gli stadi di quello stato e rende visibili solo le sue scritture. Per esempio, da ColorAttachment aspetta l'uscita del colore, e da ShaderRead basta l'attesa, senza memoria da rendere visibile. Oggi `transition` aspetta tutto il lavoro precedente; diventa una barriera sola di `barriers`.
- `discard`: il contenuto non serve più (target da pulire o da coprire interamente). La barriera parte dal layout indefinito e la GPU non deve conservare i dati, ma aspetta comunque il lavoro precedente: serve contro le scritture sovrapposte.
- `CommandList::textureState(texture)`: lo stato in cui la lasciano i comandi registrati finora. Il grafo lo usa per controllare, con un assert, lo stato dichiarato delle texture importate.
- **Etichette di debug in `rhi`.** `CommandList::beginDebugLabel(nome)` ed `endDebugLabel()`, con `vkCmdBeginDebugUtilsLabelEXT`; senza `VK_EXT_debug_utils` non fanno nulla. Le etichette aperte vanno chiuse prima di `endFrame` e della fine di `submitImmediate` (assert).
- **Timer in `submitImmediate`.** In M3.1 erano un errore (assert); ora non registrano nulla. Così un grafo gira uguale in un frame e in `submitImmediate`, che i test usano senza finestra.
- **Texture del grafo.** `GraphTexture` è un `Handle` con la generazione del grafo, che cresce a ogni `clear()`: una `GraphTexture` di un frame precedente fa scattare un assert.
  - `importTexture(texture, stato, nome)`: la texture è in quello stato quando il grafo esegue, e il grafo ve la riporta alla fine. Se lo stato è scrivibile (ColorAttachment, DepthAttachment, Storage), il grafo assume che il lavoro precedente l'abbia scritta, quindi il primo uso ha sempre una barriera.
  - `createTexture(desc)`: texture temporanea (larghezza, altezza, formato, usi in più, nome). Gli usi li ricava il grafo da come i pass la usano. Il primo uso deve scriverla: leggerla o caricarla con `LoadOp::Load` prima è un errore (assert).
- **Regole delle barriere** (`RenderGraph::compile`, logica pura):
  - nessuna barriera solo tra due letture nello stesso stato;
  - in tutti gli altri casi una barriera: cambio di stato, lettura dopo scrittura, scrittura dopo lettura, scrittura dopo scrittura;
  - `discard` al primo uso di una temporanea e per gli attachment con `Clear` o `DontCare`;
  - alla fine del grafo le importate tornano al loro stato;
  - la stessa texture due volte nello stesso pass è un errore (assert), come più di 4 attachment di colore.
- **Esecuzione.** `RenderGraph::execute(pool, commands)` prima prende le texture temporanee dal pool (se una non si crea, non registra nulla e restituisce false). Poi, per ogni pass: etichetta di debug, timer, barriere, `beginRendering` se il pass ha attachment, la funzione del pass, `endRendering`, fine del timer e dell'etichetta. Infine le barriere finali. `RenderGraph::texture(t)` dà la texture vera dentro le funzioni dei pass.
- **`TexturePool`.** Tiene le texture temporanee tra un'esecuzione e l'altra.
  - Le riusa se hanno uguali dimensioni, formato e usi; tra quelle adatte preferisce la texture creata con lo stesso nome, così RenderDoc mostra nomi giusti.
  - Dentro un'esecuzione ogni temporanea ha la sua texture: niente aliasing in questa versione.
  - Distrugge le texture che le ultime 3 esecuzioni non hanno usato, per esempio quelle della vecchia dimensione dopo un resize.
  - Va distrutto prima del device.
- Riuso tra frame in volo: una temporanea del frame N può servire al frame N+1 mentre la GPU lavora ancora al frame N. È corretto, perché la barriera del primo uso aspetta il lavoro precedente sulla stessa coda; la sandbox fa già così con il depth buffer.

**Lavoro**

- [x] `rhi`: `TextureBarrier`, `CommandList::barriers`, `transition` riscritto sopra, `textureState`, etichette di debug, timer muti in `submitImmediate`.
- [x] Modulo `render`: `RenderGraph`, `PassBuilder`, `TexturePool`; CMake (`engine/render/`, dopo `scene` in `engine/CMakeLists.txt`).
- [x] Sandbox: il cubo passa dal grafo. La backbuffer è importata in ColorAttachment, la profondità è una temporanea `D32Float`, e il pass "Cube" pulisce colore e profondità. Sparisce `updateDepthBuffer`.

**Test**

- `tests/render/RenderGraphTests.cpp`, logica pura senza GPU:
  - lettura dopo scrittura, lettura dopo lettura, scrittura dopo lettura, scrittura dopo scrittura (`Load` contro `Clear`);
  - storage;
  - texture importate e barriere finali;
  - usi ricavati per le temporanee;
  - `clear`.
- Con la GPU, senza finestra (`submitImmediate`):
  - un pass "Paint" disegna in una temporanea e un pass "Copy" la legge e la copia in una texture importata; la lettura dei pixel torna e la sync validation non dà messaggi;
  - il pool riusa la stessa texture tra due esecuzioni, ne crea una nuova quando cambia la dimensione e distrugge la vecchia dopo 3 esecuzioni.
- In un frame (`PresentFixture`): i timer dei pass arrivano in `frameTimings` con i nomi dei pass.
- Shader dei test: `tests/shaders/graph_test.slang`.

**Fatto quando:** build e test verdi, anche con llvmpipe, con `SDL_VIDEO_DRIVER=wayland` e con i sanitizer; zero messaggi; la sandbox disegna il cubo attraverso il grafo, con e senza vsync.

**Documenti:**

- schede: `render.md` (da "Assente" a "Parziale"), `rhi.md` (barriere, etichette, timer), `sandbox.md`, `Docs/Moduli/README.md`;
- ARCHITECTURE.md §5 (render graph), §8 (decisioni) e §9; la tabella dei moduli di §3 descriveva già `render`;
- README.md e il Quadro.

**Commit:** `M3.2: render graph, prima versione`

**Note di lavoro**

Fatto il 13 dicembre 2026 sulla RTX 4060, verificato anche con llvmpipe; non ancora provato sulla Radeon 610M. Sandbox provata su Wayland e su X11, con e senza vsync, con `KAY_GPU=llvmpipe`, senza display, con `KAY_VRAM_BUDGET_MB=1740`, con i sanitizer, in `release` e ridimensionando la finestra su X11 con `wmctrl`: zero messaggi. Dopo quattro resize restano vive due texture, la scacchiera e l'ultima profondità: il pool distrugge quelle vecchie.

Dove sta il codice:

- `rhi`, API pubblica in `kay/rhi/CommandList.h`: `TextureBarrier`, `CommandList::barriers`, `transition` (ora una barriera sola di `barriers`), `textureState`, `beginDebugLabel` ed `endDebugLabel`.
- `rhi`, privato: `sourceScope` in `CommandList.cpp` ricava l'origine della barriera dal layout della texture. `CommandRecording::openDebugLabels` conta le etichette aperte. `Impl::immediateReleases`, con `releaseLater` in `DeviceMemory.cpp`, rimanda le distruzioni chieste dentro `submitImmediate`.
- `render`, in `engine/render/`:
  - `RenderGraph.h` e `.cpp`: `GraphTexture`, `TransientTextureDesc`, `GraphBarrier`, `PassBuilder`, `RenderGraph` con `compile` (le regole delle barriere) ed `execute`;
  - `TexturePool.h` e `.cpp`: il pool delle temporanee.
- Test:
  - `tests/render/RenderGraphTests.cpp`: 6 casi senza GPU, con handle inventati;
  - `tests/render/RenderGraphGpuTests.cpp`: 3 casi sulla GPU (compute, copia e rettangolo con la rilettura dei pixel; il pool; i timer dei pass in un frame), con lo shader `tests/shaders/graph_test.slang`;
  - in `tests/rhi/DrawTests.cpp` un caso per `barriers`, `textureState`, etichette e timer in `submitImmediate`, e una texture distrutta dentro `submitImmediate` mentre i comandi la usano.
  I test di `render` includono `rhi/PresentFixture.h`.
- Sandbox: `RenderGraph` e `TexturePool` dichiarati dopo il device; il pass "Cube" nel ciclo dei frame. `updateDepthBuffer` non c'è più.

Scelte prese durante il lavoro:

- L'origine delle barriere la calcola `rhi` dal layout che già traccia, non il grafo: `TextureBarrier` non ha uno stato "prima". Il grafo decide solo se una barriera serve e se scarta il contenuto, e chi usa `rhi` direttamente ottiene barriere precise senza fare nulla.
- Con `discard` la barriera parte dal layout indefinito ma mantiene l'origine: due scritture una dopo l'altra vanno ordinate comunque, e la sync validation lo verifica.
- Le importate in uno stato scrivibile contano come già scritte, così il primo uso ha sempre una barriera. Costo: la swapchain riceve due barriere a frame, quella di `beginFrame` e quella del primo pass. Si può togliere rimandando la prima al primo uso; è annotato in `rhi.md`, "Cosa manca".
- La distruzione dentro `submitImmediate` era un assert per buffer e texture. Per le pipeline, invece, era immediata mentre il command buffer le usava ancora, un errore nascosto. Il pool ne ha bisogno: nei test senza finestra il grafo gira dentro `submitImmediate`, e il pool distrugge lì le texture inutilizzate. Ora tutto aspetta la fine dei comandi (decisione in ARCHITECTURE.md §8).
- Timer ed etichetta di un pass comprendono le sue barriere; le barriere finali stanno fuori da ogni pass.
- Una temporanea che nessun pass usa non riceve una texture: altrimenti il pool proverebbe a crearla senza usi.
- Importare due volte la stessa texture nello stesso grafo è un assert: i due ingressi seguirebbero lo stato ognuno per conto suo.

Misure sulla RTX 4060, finestra 1280×720, su Wayland:

| Preset e vsync | Frame | CPU | GPU | fps a schermo | fps possibili |
| --- | --- | --- | --- | --- | --- |
| `debug`, vsync a 144 Hz | 6,92 ms | 0,38 ms | 0,01 ms | 145 | 2630 |
| `debug`, senza vsync | 0,41 ms | 0,27 ms | 0,01 ms | 2430 | 3670 |
| `release`, senza vsync | 0,11 ms | 0,05 ms | 0,01 ms | 8600–9200 | 18100–20600 |

Rispetto a M3.1 il tempo della CPU non cambia in modo misurabile. In `release` gli fps possibili sono un po' più bassi (20700–22700 in M3.1): il tempo della CPU passa da 0,044–0,048 a 0,049–0,055 ms, cioè pochi microsecondi per frame per costruire ed eseguire il grafo (nomi, funzioni dei pass, vettori), al limite della variabilità tra un'esecuzione e l'altra. Con llvmpipe la GPU impiega 1,9 ms, come prima.

Test: 10 casi nuovi. In tutto 96 casi più 7 che cambiano l'ambiente, 1981 asserzioni, 10 voci di ctest.

Resta per dopo:

- Le etichette di debug sono provate solo indirettamente (i comandi passano la validation): manca una cattura con RenderDoc che le mostri.
- Una barriera in meno sulla swapchain, aliasing delle temporanee, stati più fini, temporanee con mipmap e buffer nel grafo: elencati nelle schede `render.md` e `rhi.md`, "Cosa manca".
- La prova sulla Radeon 610M.

### M3.3 · ImGui

**Stato:** fatto

**Obiettivo.** Dear ImGui 1.93.1 disegnata dal render graph sulla swapchain, con un renderer nostro sopra `rhi` e l'input da `platform::Input` (decisione all'inizio di M3). La sandbox mostra una finestra ImGui con fps e tempi, e a richiesta la demo di ImGui; mouse e tastiera vanno a ImGui quando la usano e alla camera altrimenti.

**Leggi prima:**

- `docs/BACKENDS.md` di ImGui, nell'archivio scaricato: "Rendering: Adding support for `ImGuiBackendFlags_RendererHasTextures`";
- `engine/rhi/src/DevicePipeline.cpp` (stato del blending) e `engine/rhi/src/CommandList.cpp` (`beginRendering`, viewport e scissor);
- `engine/platform/src/Platform.cpp` (`pumpEvents`) e `kay/platform/Input.h`;
- `kay/render/RenderGraph.h` e il ciclo dei frame in `sandbox/src/main.cpp`.

**Decisioni già prese**

- **Dipendenza.** `kay-imgui` è una libreria statica con i soli file del nucleo (`imgui.cpp`, `imgui_draw.cpp`, `imgui_tables.cpp`, `imgui_widgets.cpp`, `imgui_demo.cpp`), header inclusi come `SYSTEM`; nessun backend ufficiale. Macro sul target: `IMGUI_DISABLE_OBSOLETE_FUNCTIONS` e `IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS`, così ImGui non lancia programmi esterni (per esempio il browser dai link della demo).
- **`rhi`:**
  - `BlendMode` in `GraphicsPipelineDesc`: `Opaque` (predefinito) e `Alpha`, l'alpha "dritta" di ImGui. Colore = sorgente × alpha + destinazione × (1 − alpha); alpha = sorgente + destinazione × (1 − alpha). Vale per tutti i target di colore.
  - `CommandList::setScissor(x, y, larghezza, altezza)`: in pixel dall'angolo in alto a sinistra dei target, dentro un rendering. La parte del rettangolo che esce dai target viene tagliata (all'inizio era un assert: il motivo del cambio è nelle Note di lavoro). `beginRendering` lo riporta a tutti i target.
  - `kFramesInFlight` diventa pubblica, in `Device.h`: chi riscrive dati a ogni frame ne tiene altrettante copie.
- **`platform`:**
  - input di testo: `Window::setTextInput(bool)`, spento all'inizio come in SDL3, e `Input::text()`, il testo UTF-8 scritto nel frame (eventi `SDL_EVENT_TEXT_INPUT`);
  - `Window::size()`: la dimensione in coordinate della finestra, quelle del mouse, che su uno schermo HiDPI differisce da `pixelSize`;
  - i tasti del tastierino numerico e il tasto Menu entrano in `Key`.
- **`render`: `ImGuiRenderer`** (`kay/render/ImGuiRenderer.h`). `render` dipende ora anche da `platform`, che viene prima nella tabella dei moduli.
  - Un contesto ImGui alla volta per processo: ImGui tiene il contesto corrente in una sua variabile globale.
  - `create(device, desc)` riceve lo SPIR-V di `shaders/imgui.slang`, come le altre pipeline, il formato del target e il file `.ini` delle finestre (vuoto: nessun file).
  - `beginFrame(input, frame)` passa a ImGui la dimensione in coordinate della finestra, la scala verso i pixel, il tempo trascorso e se il mouse è disponibile, poi chiama `ImGui::NewFrame`.
  - `addPass(graph, target)` chiama `ImGui::Render`, aggiorna le texture, copia vertici e indici nel buffer del frame e aggiunge il pass "ImGui" con il target in `Load`. Se non c'è nulla da disegnare, nessun pass.
  - `wantsMouse()`, `wantsKeyboard()` e `wantsTextInput()` dicono al programma che cosa lasciare a ImGui.
- **Texture di ImGui.** Si usa il protocollo nuovo, `ImGuiBackendFlags_RendererHasTextures`: ImGui chiede di creare, aggiornare e distruggere le sue texture, e l'atlante dei font cresce con i glifi usati.
  - Formato `Rgba8Srgb`. Un aggiornamento ricarica tutta la texture con `uploadTexture`. Succede solo quando compaiono glifi nuovi, e il caricamento ferma la CPU finché la GPU non ha finito il frame precedente: accettabile per un'interfaccia di debug.
  - `ImTextureID` contiene i bit di un `rhi::TextureHandle`. `ImGui::Image` mostra qualunque texture `Sampled` del device che sia già nello stato ShaderRead (funzione `imguiTextureId`).
- **Vertici e indici.**
  - Un buffer `Upload` per ogni frame in volo: i vertici all'inizio, gli indici a 16 bit dopo. Il buffer raddoppia quando non basta.
  - Lo shader legge gli `ImDrawVert` (20 byte) tramite indirizzo, e `VtxOffset` si somma all'indirizzo (`ImGuiBackendFlags_RendererHasVtxOffset`). Il `vertexOffset` di `drawIndexed` resta 0, perché in Slang `SV_VertexID` non comprende il vertice base.
- **Colori.** I colori di ImGui sono sRGB: lo shader li converte in lineare, e il blending avviene in spazio lineare sulla swapchain sRGB. Bordi sfumati e trasparenze vengono un po' diversi dal riferimento di ImGui, che fonde in sRGB; per un'interfaccia di debug va bene.
- **Input.**
  - I tasti arrivano per posizione (scancode) e si traducono negli `ImGuiKey`. Le scorciatoie di ImGui (Ctrl+A, C, V, X, Z) seguono quindi la posizione fisica, che sulle tastiere QWERTY, compresa l'italiana, coincide con la lettera.
  - Pressione e rilascio nello stesso frame arrivano entrambi, e ImGui li distribuisce su due frame.
  - Gli appunti sono quelli interni di ImGui, non quelli del sistema: si aggiungono più avanti.
- **Sandbox.**
  - Finestra "KayEngine" con fps, fps possibili, tempi di CPU e GPU e posizione della camera, più una casella per la demo di ImGui.
  - Esc, Spazio e i tasti della camera non agiscono quando ImGui vuole la tastiera. Il tasto destro fa guardare intorno solo se premuto fuori dalle finestre di ImGui, e mentre si guarda ImGui non vede il mouse.
  - Il testo è attivo solo quando ImGui lo chiede. Il file `.ini` delle finestre sta nella cartella dei dati utente.

**Lavoro**

- [x] `kay-imgui` in `cmake/KayDependencies.cmake`.
- [x] `rhi`: `BlendMode`, `setScissor`, `kFramesInFlight` pubblica.
- [x] `platform`: input di testo, `Window::size`, tasti del tastierino.
- [x] `render`: `ImGuiRenderer`; shader `shaders/imgui.slang`.
- [x] Sandbox: finestra ImGui, demo, input diviso tra ImGui e camera.
- [x] Sandbox, aggiunto durante il lavoro: F1 nasconde l'interfaccia (`--no-interface` la nasconde dall'avvio) e `--frames` stampa anche il tempo della GPU di ogni pass, così il pass "ImGui" si spegne e il suo costo si misura.

**Test**

- `rhi` (`tests/rhi/DrawTests.cpp`): un rettangolo semitrasparente si fonde con il colore sotto; lo scissor limita i pixel disegnati.
- `platform`: il testo del frame in `Input` (`InputTests.cpp`); `Window::size` e l'input di testo su una finestra `offscreen` (`PlatformTests.cpp`).
- `render` (`tests/render/ImGuiRendererTests.cpp`):
  - senza finestra, in un target `Rgba8Srgb` riletto: una finestra ImGui con lo sfondo di un colore noto copre i pixel giusti; `ImGui::Image` di una texture nostra; una lista con più di 65536 vertici (`VtxOffset`) e il buffer che cresce;
  - l'input: un clic con pressione e rilascio nello stesso frame preme un bottone; senza mouse disponibile ImGui non vede né cursore né pulsanti, e un pulsante tenuto premuto mentre il mouse va o viene non fa clic; il testo scritto arriva in un `InputText`, e Backspace cancella; `wantsMouse`, `wantsKeyboard` e `wantsTextInput`;
  - in un frame (`PresentFixture`): la demo per qualche frame, un font di dimensione nuova (aggiornamento dell'atlante), il timer "ImGui", zero messaggi.

**Fatto quando:** build e test verdi, anche con llvmpipe, con `SDL_VIDEO_DRIVER=wayland` e con i sanitizer; zero messaggi; nella sandbox la finestra ImGui risponde a mouse e tastiera e la camera li ignora mentre servono a ImGui.

**Documenti:**

- schede: `rhi.md` (blending, scissor, `kFramesInFlight`), `platform.md` (testo, dimensione, tasti), `render.md` (ImGui), `sandbox.md` (interfaccia e comandi), `Docs/Moduli/README.md`;
- ARCHITECTURE.md §3 (`render` dipende anche da `platform`), §8 e §9;
- README.md e il Quadro.

**Commit:** `M3.3: ImGui`

**Note di lavoro**

Fatto il 13 dicembre 2026 sulla RTX 4060, verificato anche con llvmpipe; non ancora provato sulla Radeon 610M. Build e test verdi nei preset `debug`, `profile` e `release`, con ASan e UBSan e con finestre Wayland (`SDL_VIDEO_DRIVER=wayland ctest --preset debug`), senza warning. Sandbox provata su Wayland e X11, con e senza vsync, con e senza interfaccia, con `KAY_GPU=llvmpipe`, senza display, con `KAY_VRAM_BUDGET_MB=1740`, con i sanitizer e nei preset `profile` e `release`: zero messaggi.

Archivio di ImGui: `https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1.tar.gz`, SHA256 `ab054563b427b32d3096a1bd975813d355aaabecfeb537f13cfda9d1dedfe2af` (controllato: `IMGUI_VERSION "1.93.1"`).

Dove sta il codice:

- `cmake/KayDependencies.cmake`: il target `kay-imgui`.
- `rhi`:
  - `BlendMode` e `GraphicsPipelineDesc::blend` in `kay/rhi/Pipeline.h`; lo stato del blending in `DevicePipeline.cpp`;
  - `CommandList::setScissor` in `CommandList.cpp`, con la dimensione dei target che `beginRendering` salva in `CommandRecording` (`DeviceImpl.h`);
  - `kFramesInFlight` in `kay/rhi/Device.h`.
- `platform`:
  - `Input::onText` e `text` in `Input.cpp`;
  - `SDL_EVENT_TEXT_INPUT` e `SDL_EVENT_WINDOW_RESIZED` in `pumpEvents` (`Platform.cpp`), con gli `static_assert` sugli scancode dei tasti nuovi;
  - `Window::size`, `setTextInput` e `isTextInputEnabled` in `Window.cpp`.
- `render`, in `kay/render/ImGuiRenderer.h` e `src/ImGuiRenderer.cpp`. `ImGuiRenderer::Impl` tiene il contesto di ImGui, la pipeline, lo stato dell'input già mandato a ImGui, i buffer dei frame in volo e i comandi del frame. Le sue funzioni:
  - `sendInput` traduce l'input, con la tabella dei tasti di `makeKeyMappings` (105 voci);
  - `updateTexture` segue il protocollo delle texture;
  - `writeGeometry` e `buildDrawCommands` preparano il disegno;
  - `record` è la funzione del pass.
- Shader: `shaders/imgui.slang`.
- Sandbox: `showInterface` (la finestra "KayEngine"), `DisplayedTimes`, F1 e `--no-interface` (`interfaceShown`), le statistiche per pass (`PassTimes`, `FrameStatistics::addPassTime`).
- Test:
  - `tests/render/ImGuiRendererTests.cpp`, 5 casi:
    - una finestra di un colore noto;
    - `ImGui::Image`;
    - più di 65536 vertici, con il buffer che cresce;
    - l'input, in quattro sottocasi;
    - la demo in un frame, con il timer del pass;
  - in `tests/rhi/DrawTests.cpp`, blending e scissor;
  - in `tests/platform/InputTests.cpp`, il testo del frame; in `PlatformTests.cpp`, `Window::size` e l'input di testo.

Scelte prese durante il lavoro:

- **`setScissor` taglia invece di rifiutare** (decisione cambiata, ora in ARCHITECTURE.md §8). I rettangoli di ImGui escono dai target quando una finestra è in parte fuori dallo schermo, e Vulkan vuole che i disegni restino nell'area del rendering: tagliarli in `rhi` lo garantisce per ogni chiamante, senza chiedere a ognuno di conoscere la dimensione dei target.
- **Ordine degli eventi verso ImGui** (ARCHITECTURE.md §8). ImGui elabora la sua coda in ordine e si ferma al primo evento da rimandare, per esempio il cursore dopo un tasto cambiato. Il primo ordine, tasti prima del mouse, rimandava il mouse di un frame a ogni tasto premuto. Ora è testo, cursore, modificatori e tasti, pulsanti, rotellina.
- **Pulsanti tenuti premuti mentre il mouse non è di ImGui** (ARCHITECTURE.md §8). Se il mouse tornava disponibile con un pulsante ancora premuto, ImGui riceveva una pressione nel punto del cursore, e al rilascio un clic mai fatto. Ora quel pulsante resta del programma fino al rilascio. Il test "a button held while the mouse comes or goes does not click" fallisce senza questa regola (provato togliendola).
- **Finestre appena comparse nei test.** Un clic nel secondo frame di vita di una finestra veniva perso: in quel frame ImGui sposta la navigazione da tastiera sul primo elemento (`NavJustMovedToId`), dà al clic la tastiera come origine e lo annulla perché nessun tasto di attivazione è premuto. È il comportamento di ImGui, non un difetto del renderer: i test lasciano passare due frame prima di dare input (`kSettleFrames`), e aspettano il focus del campo di testo con un ciclo limitato invece di contare i frame. Spiegato in `render.md`, "Input".
- **F1 e `--no-interface`.** CLAUDE.md vuole che ogni pass si possa spegnere e abbia un costo misurato. Con l'interfaccia nascosta ImGui non riceve frame né input, e la sandbox fa come se non volesse nulla: altrimenti un campo di testo attivo al momento di F1 terrebbe la tastiera finché l'interfaccia resta nascosta. F1 funziona anche mentre ImGui ha la tastiera.
- Le statistiche della sandbox hanno ora 3 decimali: con 2, il pass "ImGui" sulla RTX 4060 risultava 0,00 ms.

Misure sulla RTX 4060, finestra 1280×720, su Wayland, con la sola finestra "KayEngine" di ImGui:

| Preset e prova | Frame | CPU | GPU | Pass "ImGui" | fps a schermo | fps possibili |
| --- | --- | --- | --- | --- | --- | --- |
| `debug`, vsync a 144 Hz | 6,93 ms | 0,65 ms | 0,014 ms | 0,004 ms | 144 | 1550 |
| `debug`, senza vsync | 0,55 ms | 0,40 ms | 0,012 ms | 0,004 ms | 1810 | 2490 |
| `debug`, senza vsync né interfaccia | 0,44 ms | 0,28 ms | 0,008 ms | — | 2270 | 3520 |
| `release`, senza vsync | 0,145–0,147 ms | 0,072–0,077 ms | 0,011 ms | 0,004 ms | 6790–6890 | 12900–13900 |
| `release`, senza vsync né interfaccia | 0,120–0,126 ms | 0,052–0,057 ms | 0,008 ms | — | 7970–8340 | 17400–19100 |
| llvmpipe, `debug`, senza vsync | 3,67 ms | 0,54 ms | 2,85 ms | 0,58 ms | 273 | 351 |
| llvmpipe, `debug`, senza vsync né interfaccia | 2,76 ms | 0,33 ms | 2,19 ms | — | 363 | 457 |

L'interfaccia costa circa 0,02 ms di CPU per frame in `release` (0,12 in `debug`) e 0,004 ms di GPU; su llvmpipe il pass prende 0,58 ms. La memoria video usata passa da 4,1 a 4,8 MiB: i due buffer dei vertici e l'atlante dei font. Senza interfaccia i numeri restano quelli di M3.2 (`release`: 0,11 ms per frame e 0,05 di CPU), entro la variabilità tra una prova e l'altra. La pipeline "ImGui" si crea in 30 ms la prima volta, in 0,2 ms con la cache.

Il 13 dicembre, durante il lavoro, due prove con il vsync hanno dato 20 fps su Wayland e meno di 5 su X11. Ripetute poco dopo, nelle stesse condizioni, la build di M3.2 e quella di M3.3 davano entrambe 76 fps sul monitor a 75 Hz, e si era pensato a una finestra non visibile. La spiegazione era un'altra (corretta in M3.4): i 20 fps su Wayland si riproducono con una condivisione dello schermo di Discord attiva, mentre una finestra coperta non rallenta. Nota tecnica e problema noto in ARCHITECTURE.md §9.

Test: 9 casi nuovi. In tutto 105 casi più 7 che cambiano l'ambiente, 2171 asserzioni, 10 voci di ctest.

Resta per dopo:

- Gli appunti del sistema, gli aggiornamenti parziali delle texture senza fermare la CPU, le temporanee del grafo in `ImGui::Image`, le forme del cursore, il gamepad e la composizione del testo (IME): elencati in `render.md` e `platform.md`, "Cosa manca".
- La prova a mano della sandbox con ImGui: trascinare la finestra, scrivere in un campo di testo della demo, la camera che ignora mouse e tastiera mentre servono a ImGui, F1.
- La prova sulla Radeon 610M, e la cattura con RenderDoc delle etichette dei pass (da M3.2).

### M3.4 · Pannello di debug e impostazioni

**Stato:** fatto

All'inizio M3.4 comprendeva anche F5. Il 13 dicembre 2026, prima di cominciare, è stata divisa in due: pannello e impostazioni restano qui, F5 passa a M3.5. Sono lavori indipendenti, e F5 chiede pezzi nuovi in `rhi` (ricaricare le pipeline) e in `platform` (lanciare la build): insieme avrebbero fatto un commit troppo grande da rivedere.

**Obiettivo.** La finestra ImGui della sandbox diventa il pannello di debug dell'engine, `render::DebugPanel`. Mostra:

- i millisecondi di ogni pass, sulla GPU e sulla CPU;
- gli fps a schermo e quelli possibili, e i tempi di CPU e GPU del frame;
- la memoria video usata e il budget;
- la GPU e il driver.

Il pannello cambia anche le impostazioni di `render::RenderSettings`: vsync, anisotropia, risoluzione dell'immagine 3D e interruttori dei pass. L'immagine 3D si disegna in una texture "Scene" alla risoluzione scelta, e un pass "Output" la porta sullo schermo. In M5 "Output" diventa il pass di tonemapping.

**Leggi prima:**

- `kay/rhi/Device.h` (`DeviceDesc::vsync`, `GpuInfo`, `MemoryStats`, `FrameTimings`) e, in `Device.cpp`, la creazione della swapchain (`recreateSwapchain`, modi di presentazione);
- in `DeviceTexture.cpp` i sampler fissi (`createBindlessResources`, `samplerSettings`) e `kay/rhi/Bindless.h`;
- `kay/render/RenderGraph.h` ed `execute` in `RenderGraph.cpp`;
- in `sandbox/src/main.cpp` `TimeSums`, `DisplayedTimes`, `showInterface` e il ciclo dei frame;
- `shaders/fullscreen.slang`.

**Decisioni già prese**

- **`rhi`:**
  - `Device::setVsync(bool)`: il modo di presentazione nuovo vale dal `beginFrame` successivo, che ricostruisce la swapchain (la GPU si ferma un istante, come in un resize). `isVsyncEnabled()` dice cosa è stato chiesto, `presentMode()` il modo della swapchain (`PresentMode`: `Fifo`, `FifoRelaxed`, `Mailbox`, `Immediate`). Con lo stesso valore non fa nulla.
  - `Device::setAnisotropy(u32)`: l'anisotropia del sampler `kSamplerLinearRepeat`, tra 1 (spenta) e il limite della GPU (`maxAnisotropy()`); `anisotropy()` dice quella in uso. Il sampler si ricrea dopo aver aspettato la GPU (`vkDeviceWaitIdle`), perché i frame in volo lo usano: un cambio di impostazione è raro. Con lo stesso valore non fa nulla. Il valore iniziale viene da `DeviceDesc::anisotropy` (8, come prima); la costante `kSamplerAnisotropy` sparisce.
- **`render`:**
  - `RenderSettings` (`kay/render/RenderSettings.h`), dati semplici: `vsync`, `anisotropy`, `resolutionScale` (tra 0,25 e 1, la frazione di ogni lato) e gli interruttori dei pass, per nome. Chi costruisce il frame dichiara i pass che si possono spegnere (`declarePass`) e chiede `isPassEnabled` prima di aggiungerli. Un pass mai dichiarato è sempre acceso. `sceneExtent(dimensioneUscita)` dà la dimensione dell'immagine 3D. `applyDeviceSettings(device, settings)` passa vsync e anisotropia al device.
  - `RenderGraph` misura il tempo della CPU di ogni pass: barriere, apertura del rendering e funzione. Lo dicono `passName(i)` e `passCpuMilliseconds(i)` dopo `execute`.
  - `DebugPanel` (`kay/render/DebugPanel.h`):
    - `update(device, graph)`, una volta per giro del ciclo, raccoglie i tempi: quelli del frame finito (`frameTimings`), i tempi CPU dei pass del grafo appena eseguito e il conto dei frame disegnati;
    - una volta al secondo calcola le medie (`figures()`), che la sandbox usa anche per il titolo. Il calcolo delle medie sta in una classe a parte, `TimingAverages`, provata senza GPU;
    - `draw(device, settings)` disegna la finestra con ImGui, tra `ImGuiRenderer::beginFrame` e `addPass`. La finestra si chiama `DebugPanel::kWindowName`: chi vuole aggiungere righe sue chiama `ImGui::Begin` con lo stesso nome, e ImGui le accoda.
  - Nella tabella dei pass ci sono quelli che hanno girato e quelli dichiarati in `RenderSettings`, anche se spenti: altrimenti un pass spento sparirebbe e non si potrebbe riaccendere.
- **Shader:** `fullscreen.slang` resta il triangolo a schermo intero, e il suo `psMain` ora copia una texture, indicata con l'indice bindless nelle push constant, con `kSamplerLinearClamp`: è il pass "Output".
- **Sandbox:**
  - Il cubo si disegna nella temporanea "Scene" (`Rgba16Float`, il formato di `hdr` in ARCHITECTURE.md §5) con la profondità, alla dimensione `sceneExtent`. "Output" la copia sulla backbuffer (in `DontCare`), filtrandola se è più piccola. Poi viene "ImGui".
  - "Cube" si può spegnere: spento, il pass resta ma pulisce soltanto, perché "Output" ha bisogno di "Scene". "Output" non si spegne. Per "ImGui" c'è F1.
  - `--no-vsync` imposta `RenderSettings::vsync`. Le impostazioni si applicano all'inizio di ogni giro, prima di `beginFrame`.
  - La casella "ImGui demo" passa nel pannello; la posizione della camera resta, aggiunta dalla sandbox alla finestra del pannello.
  - Il salvataggio delle impostazioni su file e i preset non fanno parte di M3.4.

**Lavoro**

- [x] `rhi`: `setVsync`, `isVsyncEnabled`, `presentMode`; `setAnisotropy`, `anisotropy`, `maxAnisotropy`, `DeviceDesc::anisotropy`.
- [x] `render`: `RenderSettings`; tempi CPU dei pass nel grafo; `DebugPanel` e `TimingAverages`.
- [x] Shader: `psMain` di `fullscreen.slang` copia una texture.
- [x] Sandbox: "Scene" e "Output", impostazioni applicate, pannello al posto della finestra di M3.3.
- [x] Misure: costo di "Output" e del pannello, effetto della risoluzione sul pass "Cube".

**Test**

- `rhi`:
  - in un frame (`PresentFixture`): `setVsync(false)` e poi `true` cambiano `presentMode` dal frame successivo, senza messaggi;
  - senza finestra: `setAnisotropy` resta tra 1 e `maxAnisotropy`. Un disegno con coordinate allungate su un solo asse, su una texture a righe con le mipmap, dà righe nette con anisotropia 16 e grigio con 1. Lo shader è `tests/shaders/sampling_test.slang`.
- `render`, senza GPU:
  - `RenderSettings`: dichiarazione e interruttori dei pass, `sceneExtent` con arrotondamenti e limiti;
  - `TimingAverages`: medie, fps, fps possibili, tempi GPU solo dai frame che li hanno, pass uniti per nome, un frame contato una volta sola.
- `render`, con la GPU:
  - il grafo misura i tempi CPU dei suoi pass, con i loro nomi;
  - il pannello si disegna in un target senza finestra, senza messaggi.

**Fatto quando:** build e test verdi, anche con llvmpipe, con `SDL_VIDEO_DRIVER=wayland` e con i sanitizer; zero messaggi; nella sandbox il pannello mostra i ms di ogni pass, e vsync, anisotropia, risoluzione e l'interruttore di "Cube" funzionano mentre la sandbox gira.

**Documenti:**

- schede: `render.md` (impostazioni, pannello, tempi CPU dei pass), `rhi.md` (vsync e anisotropia), `shader.md` (`fullscreen.slang`), `sandbox.md` (pannello, pass, comandi), `Docs/Moduli/README.md`;
- ARCHITECTURE.md §8 e §9;
- README.md e il Quadro.

**Commit:** `M3.4: pannello di debug e impostazioni`

**Note di lavoro**

Fatto il 14 dicembre 2026 sulla RTX 4060, verificato anche con llvmpipe; non ancora provato sulla Radeon 610M. Build e test verdi nei preset `debug`, `profile` e `release`, con ASan e UBSan e con finestre Wayland (`SDL_VIDEO_DRIVER=wayland ctest --preset debug`), senza warning. Sandbox provata su Wayland, con e senza vsync, con e senza pannello, al 25, 50 e 100% della risoluzione, con `KAY_GPU=llvmpipe`, senza display, con `KAY_VRAM_BUDGET_MB=1740`, con i sanitizer e nei preset `profile` e `release`: zero messaggi. `--resolution 10` viene rifiutato con un messaggio (codice di uscita 2).

I cambi di impostazione mentre la sandbox gira sono stati provati con una modifica temporanea del ciclo, non salvata, che cambiava `RenderSettings` a frame fissi: vsync spento e riacceso (la swapchain passa da "fifo" a "mailbox" e torna), anisotropia da 8 a 1 e poi a 16, risoluzione al 50%, al 25% e di nuovo al 100%, "Cube" spento e riacceso. Su Wayland con la RTX 4060 e senza display con llvmpipe: zero messaggi, uscita 0. Gli stessi campi li cambiano le caselle del pannello, che invece vanno ancora provate a mano.

Dove sta il codice:

- `rhi`:
  - `PresentMode` e `toString`, i metodi nuovi di `Device` e `DeviceDesc::anisotropy` in `kay/rhi/Device.h`;
  - `setVsync`, `isVsyncEnabled` e `presentMode` in `Device.cpp`: `setVsync` segna la swapchain come da ricostruire, come un ridimensionamento;
  - `createSampler`, `writeSamplerDescriptor`, `setAnisotropy`, `anisotropy` e `maxAnisotropy` in `DeviceTexture.cpp`; `kSamplerAnisotropy` non c'è più in `kay/rhi/Bindless.h`.
- `render`:
  - `RenderSettings` e `applyDeviceSettings` in `kay/render/RenderSettings.h` e `src/RenderSettings.cpp`;
  - `TimingAverages`, con `FrameFigures` e `PassFigures`, in `kay/render/TimingAverages.h` e `src/TimingAverages.cpp`;
  - `DebugPanel` in `kay/render/DebugPanel.h` e `src/DebugPanel.cpp`: `update`, `draw` e una funzione per sezione (`drawFrameFigures`, `drawPasses`, `drawSettings`, `drawMemory`, `drawGpu`);
  - il tempo della CPU dei pass in `RenderGraph::execute` (`Pass::cpuMilliseconds`), letto con `passName` e `passCpuMilliseconds`.
- Shader: `shaders/fullscreen.slang`.
- Sandbox, in `sandbox/src/main.cpp`: `kSceneFormat`, `kCubePass`, `--resolution` (`Options::resolutionPercent`), `createOutputPipeline` e `OutputPushConstants`, i pass "Cube", "Output" e "ImGui" nel ciclo, `windowTitle`, le statistiche per pass sulla GPU e sulla CPU (`PassTimes`, `FrameStatistics::pass`).
- Test: in `tests/rhi/DrawTests.cpp` la copia di `fullscreen.slang` e l'anisotropia, con lo shader `tests/shaders/sampling_test.slang`; in `tests/rhi/PresentTests.cpp` il vsync; in `tests/render/RenderGraphGpuTests.cpp` i tempi della CPU dei pass; `tests/render/RenderSettingsTests.cpp`, `TimingAveragesTests.cpp` e `DebugPanelTests.cpp`.

Scelte prese durante il lavoro:

- **Immagine capovolta.** Con il viewport ad altezza negativa (Y in alto, ARCHITECTURE.md §4) il primo `fullscreen.slang` metteva in alto la riga in basso della texture. Le uv ora sono capovolte in verticale nel vertex shader. Il test "fullscreen.slang copies a texture onto the target, the right way up" copia un gradiente e confronta ogni pixel: senza la correzione fallisce.
- **La prova dell'anisotropia** usa una texture 64×64 con righe bianche e nere larghe un texel al livello 0 e mipmap grigie, campionata con le coordinate allungate 16 volte in verticale. Con anisotropia 16 il sampler resta al livello 0 e vede le righe (contrasto 255 su entrambe le GPU), con 1 scende a una mipmap grigia (contrasto 0). Le soglie del test sono più larghe: sopra 128 e sotto 32.
- **I tempi della CPU dei pass si azzerano subito dopo la compilazione del grafo**, non dopo l'acquisizione delle texture: altrimenti un `execute` fallito lascerebbe i tempi del frame prima.
- **doctest e `toString`.** `CHECK(device.presentMode() == PresentMode::Fifo)` non compila: doctest, per stampare il valore, trova con l'ADL `kay::rhi::toString(PresentMode)`, che restituisce `std::string_view`, e non sa sommarlo alle sue stringhe. Il test confronta i nomi (`presentModeName`).
- **Il pannello ha `ImGuiWindowFlags_AlwaysAutoResize`**, e ImGui non mostra queste finestre nel loro primo frame, mentre ne misura il contenuto: il test del pannello disegna tre frame prima di leggere i pixel.
- **Le medie del titolo** le calcola il pannello anche quando è nascosto con F1: `update` gira sempre, `draw` solo con il pannello visibile.
- **"Cube" spento pulisce soltanto**: "Output" legge comunque "Scene", che deve avere un contenuto definito.
- **La risoluzione è un intero, in percento** (`SliderInt` da 25 a 100, con `ImGuiSliderFlags_AlwaysClamp`), così il valore scritto a mano resta nei limiti e `RenderSettings::resolutionScale` ha valori puliti.

Misure sulla RTX 4060, finestra 1280×720, su Wayland, senza vsync, con il pannello aperto se non indicato:

| Preset e prova | Frame | CPU | GPU | "Cube" GPU / CPU | "Output" GPU / CPU | "ImGui" GPU / CPU | fps a schermo / possibili |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `release` | 0,24–0,26 ms | 0,113–0,115 ms | 0,025 ms | 0,010 / 0,020 ms | 0,011 / 0,004 ms | 0,005 / 0,004 ms | 3840–4160 / 8700–8840 |
| `release`, senza pannello | 0,19 ms | 0,064–0,070 ms | 0,020 ms | | | — | 5270–5390 / 14300–15600 |
| `release`, risoluzione 50% | | | | 0,006 ms | | | 4050 |
| `release`, risoluzione 25% | | | | 0,005 ms | | | 4050 |
| `debug` | | 0,59 ms | | | | | 1290 |
| `debug`, senza pannello | | 0,37 ms | | | | — | 1740 |
| `debug`, vsync a 75 Hz | 13,3 ms | 0,77 ms | 0,115 ms | 0,042 / 0,147 ms | 0,049 / 0,070 ms | 0,025 / 0,059 ms | 75 / 1300 |
| `profile` | | 0,136 ms | | | | | 4470 |
| llvmpipe, `release` | | 0,168 ms | 5,93 ms | 1,90 ms | 2,19 ms | 1,26 ms | 161 |
| llvmpipe, `release`, 50% / 25% | | | | 1,06 / 0,78 ms | 2,10 / 2,07 ms | | 188 / 198 |

- Il pannello costa circa 0,045 ms di CPU per frame in `release`, 0,22 in `debug` e 0,1 su llvmpipe: il doppio della finestra di M3.3, per il testo e la tabella in più. La sua GPU è quella del pass "ImGui".
- "Output" costa 0,010 ms sulla RTX 4060 e circa 2,1 ms su llvmpipe, a ogni risoluzione, perché scrive tutti i pixel della finestra. Sulla Radeon 610M va misurato: è il costo minimo di un pass a schermo intero, come il tonemapping di M5.
- La risoluzione accorcia "Cube": al 25% su llvmpipe passa da 1,9 a 0,78 ms.
- Con il vsync la GPU lavora a frequenze più basse e i suoi tempi crescono: 0,115 ms per frame contro 0,025.
- La memoria video usata passa da 4,8 a 12,3 MiB: quasi tutto è "Scene", 1280×720 in `Rgba16Float` (7 MiB). Al 50% scende a 3,9 MiB, al 25% a 2,0.
- Rispetto a M3.3, in `release` gli fps a schermo scendono da 6800–6900 a circa 4000, più di quanto crescono CPU e GPU: a questi ritmi pesano anche le attese di `beginFrame` e la presentazione, che i tempi della CPU non comprendono.

**Vsync e condivisione dello schermo.** Durante il lavoro è emerso che, con una condivisione dello schermo di Discord attiva, la sandbox con il vsync scende a 20–30 fps (in qualche prova restava a 76). Misurato il 14 dicembre 2026, KWin 6.8.4 su Wayland, driver NVIDIA 620.85.02:

- `pw-dump` mostrava il flusso video di `kwin_wayland` e quello di Discord che lo riceveva, cioè una cattura in corso;
- in `debug` 20 fps con frame regolari di 50,4 ms, in `release` 20 fps, in un'altra prova 29: la CPU e la GPU lavorano meno di 1 ms per frame;
- cinque campioni dello stack con gdb mostravano tutti il thread principale in `Device::beginFrame` → `vkAcquireNextImageKHR` → `drmSyncobjTimelineWait` del driver NVIDIA: la sandbox aspetta che KWin restituisca un'immagine della swapchain;
- senza vsync (mailbox) nessun effetto: 3746 fps;
- senza cattura: finestra visibile 75 fps sul monitor a 75 Hz e 143 su quello a 144 Hz; finestra coperta del tutto da altre 145 fps; ridotta a icona circa 30 fps (mediana 34 ms).

Non è un errore dell'engine: KDE ha segnalazioni simili (ARCHITECTURE.md §9, "Problemi noti"). Il rimedio di oggi è spegnere il vsync dal pannello. Correggono la nota di M3.3, che attribuiva i 20 fps a una finestra non visibile. La soluzione nell'engine è la sotto-tappa M3.5, aggiunta dopo.

Test: 12 casi nuovi:

- `rhi`: la copia di `fullscreen.slang`, l'anisotropia, il vsync tra un frame e l'altro;
- `render`: i tempi della CPU dei pass nel grafo, 2 casi di `RenderSettings`, 4 di `TimingAverages`, 2 del pannello.

In tutto 117 casi più 7 che cambiano l'ambiente, 2477 asserzioni, 10 voci di ctest.

Resta per dopo:

- La prova a mano del pannello: le caselle del vsync e di "Cube", la scelta dell'anisotropia (si vede guardando di taglio una faccia del cubo), il cursore della risoluzione, F1.
- La prova sulla Radeon 610M, con il costo di "Output", e la cattura con RenderDoc delle etichette dei pass (da M3.2).
- Il salvataggio delle impostazioni, i preset, la storia dei tempi in un grafico e un filtro di upscaling migliore del bilineare: elencati in `render.md`, "Cosa manca".
- Un limite agli fps e la prova con più immagini nella swapchain durante una cattura: diventati la sotto-tappa M3.5.

### M3.5 · Limite agli fps

**Stato:** fatto

Aggiunta il 14 dicembre 2026, dopo la chiusura di M3.4, per risolvere il rallentamento durante la condivisione dello schermo (note di M3.4). La ricompilazione degli shader con F5, che era M3.5, diventa M3.6.

**Obiettivo.** Le impostazioni hanno un limite agli fps: spento, alla frequenza del monitor su cui sta la finestra, o a un valore scelto. Con il vsync spento e il limite alla frequenza del monitor si ha lo stesso ritmo del vsync anche mentre KWin cattura lo schermo, e senza vsync la GPU non disegna più migliaia di frame che nessuno vede.

**Perché questa soluzione.** Le prove del 14 dicembre 2026, con una condivisione di Discord attiva, sono in fondo, nelle Note di lavoro. In breve:

- KWin rallenta la presentazione FIFO solo sul monitor catturato;
- più immagini nella swapchain non cambiano nulla;
- senza vsync, con un limite, KWin mostra davvero i frame al ritmo del limite. Lo dicono i frame callback di Wayland che la sandbox riceve, letti con `WAYLAND_DEBUG`.

**Leggi prima:**

- in `Device.cpp`, `beginFrame` e `endFrame`: il tempo della CPU del frame (`cpuFrameStart`, `cpuFrameWaitNs`) e le attese che ne sono escluse;
- `kay/render/RenderSettings.h`, `applyDeviceSettings` e, in `DebugPanel.cpp`, `drawSettings`;
- in `sandbox/src/main.cpp` le opzioni e l'inizio del ciclo dei frame;
- `kay/platform/Window.h`.

**Decisioni** (prese all'inizio della sotto-tappa, con le misure):

- **`rhi`:**
  - `Device::setFrameRateLimit(f64 fps)` e `frameRateLimit()`: i frame cominciano al più `fps` volte al secondo; 0 toglie il limite, e i valori negativi o non validi valgono 0.
  - `Device::waitForFrameRateLimit()` aspetta l'inizio del frame successivo. Chi la chiama prima di leggere l'input toglie l'attesa dalla latenza dell'input; se non la chiama nessuno, la chiama `beginFrame`, una volta per frame. L'attesa non conta nel tempo della CPU, come quelle di `beginFrame`.
  - La scadenza avanza di un periodo alla volta, così il ritmo non si sposta. Un frame in ritardo di più di un periodo riparte da adesso, invece di recuperare con una raffica di frame veloci. Si aspetta con `std::this_thread::sleep_for`: su Linux sbaglia di circa 0,1 ms, che basta.
  - Il limite vale con e senza vsync. Con il vsync e un limite sotto la frequenza del monitor i frame non sono regolari (per esempio 60 su 144 Hz): è il comportamento solito dei giochi.
- **`rhi`, correzione:** `vkGetPhysicalDeviceSurfaceFormatsKHR` può rispondere `VK_INCOMPLETE` se la lista dei formati cambia tra le due chiamate. Una volta su Wayland, all'avvio, ha impedito di creare il device (note di lavoro). Le query a due chiamate di `Device.cpp` ora si ripetono finché la lista non è completa, al massimo qualche volta.
- **`platform`:** `Window::displayRefreshRate()`, la frequenza in Hz del monitor su cui sta la finestra (`SDL_GetDisplayForWindow` e `SDL_GetCurrentDisplayMode`), 0 se non si conosce. Si chiede a ogni frame, perché la finestra può passare a un altro monitor.
- **`render`:**
  - `RenderSettings::frameRateLimit`, di tipo `FrameRateLimit` (`Off`, `Display`, `Custom`), e `customFrameRate`, tra 10 e 1000 (di default 60). Il default è `Off`: senza vsync la sandbox resta libera, come oggi, per misurare.
  - `frameRateLimitFor(displayRefreshRate)` dà il valore da passare al device: 0 con `Off`, e anche con `Display` se la frequenza non si conosce.
  - `applyDeviceSettings(device, settings, displayRefreshRate)` passa anche il limite.
  - Nel pannello, sotto il vsync, la scelta "Frame limit": Off, Display (con la frequenza), 30, 60, 120, 240. Un valore diverso, arrivato dalle opzioni, compare come anteprima.
- **Sandbox:**
  - `--fps-limit N` (da 10 a 1000) e `--fps-limit display`;
  - `waitForFrameRateLimit` all'inizio del giro, prima di `pumpEvents`;
  - le statistiche dicono anche il limite, per esempio "(vsync off, limit 144 fps)".
- Il rallentamento della cattura non si riconosce da solo: vsync e limite si cambiano a mano, e la scheda della sandbox spiega quando.

**Lavoro**

- [x] `rhi`: limite agli fps, attesa esclusa dal tempo della CPU; query a due chiamate ripetute su `VK_INCOMPLETE`.
- [x] `platform`: `Window::displayRefreshRate`.
- [x] `render`: `FrameRateLimit` nelle impostazioni, `applyDeviceSettings`, scelta nel pannello.
- [x] Sandbox: `--fps-limit`, attesa prima dell'input, statistiche.
- [x] Misure: precisione del limite, frame mostrati durante una cattura, costo.

**Test**

- `rhi`, in un frame (`PresentFixture`), senza vsync:
  - con un limite di 100 fps, 21 frame durano almeno 0,19 s, e il tempo della CPU di un frame resta sotto il periodo: l'attesa non conta;
  - la stessa prova chiamando `waitForFrameRateLimit` prima di ogni `beginFrame`: l'attesa non si ripete, e 21 frame non durano il doppio;
  - `setFrameRateLimit` con valori negativi o non validi toglie il limite.
- `platform`: `displayRefreshRate` è un numero finito, non negativo.
- `render`, senza GPU: `frameRateLimitFor` con `Off`, `Display` con e senza frequenza nota, `Custom` dentro e fuori dai limiti.

**Fatto quando:** build e test verdi, anche con llvmpipe, con `SDL_VIDEO_DRIVER=wayland` e con i sanitizer; zero messaggi; nella sandbox, con il vsync spento e il limite alla frequenza del monitor, gli fps seguono il monitor anche durante una condivisione dello schermo.

**Documenti:**

- schede: `rhi.md` (limite), `platform.md` (frequenza del monitor), `render.md` (impostazione e pannello), `sandbox.md` (opzione, pannello e condivisione dello schermo), `Docs/Moduli/README.md`;
- ARCHITECTURE.md §8 e §9, con il problema noto aggiornato;
- README.md, CLAUDE.md (opzione della sandbox) e il Quadro.

**Commit:** `M3.5: limite agli fps`

**Note di lavoro**

Prove del 14 dicembre 2026, prima di scrivere il codice:
- KWin 6.8.4 su Wayland, RTX 4060 con il driver 620.85.02, preset `debug`;
- una condivisione dello schermo di Discord attiva, con il monitor DP-1 (144 Hz) catturato;
- il secondo monitor, HDMI-A-1, a 75 Hz;
- per le prove, una modifica temporanea, non salvata, aggiungeva una variabile per il numero di immagini della swapchain e un limite grezzo agli fps (`sleep_until` all'inizio del ciclo).

| Prova | Modo | Immagini | Limite | Monitor | Risultato |
| --- | --- | --- | --- | --- | --- |
| Base | fifo | 3 | — | DP-1 | 20 fps, frame da 50,4 ms |
| Più immagini | fifo | 4 e 5 | — | DP-1 | 20 fps, come prima |
| Finestra spostata | fifo | 3 | — | DP-1 → HDMI-A-1 → DP-1 | 20 → 75 → 29 fps |
| Limite alla frequenza | mailbox | 3 | 144 | DP-1 | 144 fps presentati, frame da 6,94 ms (p99 8,1); 123 frame callback al secondo |
| Limite poco sopra | mailbox | 3 | 150 | DP-1 | 150 fps presentati; 124 frame callback al secondo |
| Metà frequenza | mailbox | 3 | 72 | DP-1 | 72 fps presentati; 72,2 frame callback al secondo, ogni 13–14 ms |

- KWin rallenta il FIFO (il protocollo `wp_fifo_v1`, che il driver NVIDIA usa con le barriere `set_barrier` e `wait_barrier`) solo sul monitor catturato: sull'altro la sandbox va a 75 fps pieni. Spiega le prove di M3.4 in cui gli fps restavano quelli del monitor: la finestra era su HDMI-A-1.
- Il numero di immagini della swapchain non conta: non è una questione di immagini trattenute.
- Senza vsync il monitor catturato non è rallentato. I frame callback, che KWin manda quando ridisegna la superficie, arrivano 123 volte al secondo con il limite a 144 e 72 con il limite a 72: i frame si vedono davvero. A 144 circa un frame su sette salta un aggiornamento dello schermo (intervalli di 14 ms al 90° percentile); a 72 sono tutti regolari.
- Durante una prova a 72 fps, la creazione del device è fallita una volta con "vkGetPhysicalDeviceSurfaceFormatsKHR failed: VK_INCOMPLETE". La lista dei formati della superficie era cambiata tra la chiamata che la conta e quella che la legge; ripetuta subito, la prova è andata. Correzione nelle decisioni.

Fatto il 14 dicembre 2026 sulla RTX 4060, verificato anche con llvmpipe; non ancora provato sulla Radeon 610M. Build e test verdi nei preset `debug`, `profile` e `release`, con ASan e UBSan e con finestre Wayland (`SDL_VIDEO_DRIVER=wayland ctest --preset debug`), senza warning. Sandbox provata:
- su Wayland con il limite, anche durante la condivisione dello schermo, spostando la finestra da un monitor all'altro e con i sanitizer;
- senza display su llvmpipe, in `release`: con `--fps-limit 60` va a 60 fps; con `--fps-limit display` la frequenza non si conosce e non c'è limite (169 fps);
- con valori sbagliati di `--fps-limit` (5, `abc`, nessun valore): codice di uscita 2, con il motivo.

Zero messaggi in ogni prova.

Dove sta il codice:

- `rhi`:
  - `DeviceDesc::frameRateLimit`, `setFrameRateLimit`, `frameRateLimit` e `waitForFrameRateLimit` in `kay/rhi/Device.h`;
  - in `Device.cpp`, le funzioni omonime, l'attesa all'inizio di `beginFrame` e la sua esclusione dal tempo della CPU (`frameRateWaitNs`, sommato a `cpuFrameWaitNs`);
  - `validFrameRateLimit`, `frameIntervalNanoseconds` e `queryList`, quest'ultima usata da `chooseSurfaceFormat` e da `hasLoaderInstanceExtension`;
  - lo stato del limite in `DeviceImpl.h`.
- `platform`: `Window::displayRefreshRate` in `Window.cpp`.
- `render`:
  - `FrameRateLimit`, i campi nuovi, `frameRateLimitFor` e `applyDeviceSettings` in `kay/render/RenderSettings.h` e `src/RenderSettings.cpp`;
  - la scelta "Frame limit" in `DebugPanel::drawSettings`.
- Sandbox: `--fps-limit` in `parseOptions`, `waitForFrameRateLimit` all'inizio del ciclo, il limite nelle statistiche (`logFrameStatistics`).
- Test:
  - in `tests/rhi/PresentTests.cpp`, `setFrameRateLimit` e il limite in un frame;
  - in `tests/platform/PlatformTests.cpp`, `displayRefreshRate`;
  - in `tests/render/RenderSettingsTests.cpp`, `frameRateLimitFor`;
  - in `tests/render/DebugPanelTests.cpp`, il limite resta com'è anche dopo che il pannello è stato disegnato.

Scelte prese durante il lavoro:

- **L'attesa conta una volta sola.** `waitForFrameRateLimit` segna che ha aspettato, e `beginFrame` toglie il segno. Così la sandbox aspetta prima di `pumpEvents` e `beginFrame` non aspetta di nuovo. Il test lo controlla due volte: una seconda chiamata torna in meno di mezzo periodo, e 21 frame non durano il doppio.
- **Dopo un frame saltato** il tempo della CPU riparte da `beginFrame`, e l'attesa del limite, che viene prima, non si toglie: altrimenti il tempo del frame dopo risulterebbe più corto del vero.
- **Il limite segue il monitor.** La sandbox chiede `displayRefreshRate` a ogni giro, e `setFrameRateLimit` non fa nulla se il periodo non cambia. Spostando la finestra da DP-1 a HDMI-A-1 e ritorno, il log dice "Frame-rate limit: 74.97" e poi "143.86", e il titolo 144 → 75 → 144 fps.
- **Il driver `offscreen` dei test dice 0 Hz:** con `Display` lì non c'è limite, e il pannello lo scrive ("display rate unknown: no limit").
- **I test con finestra riprovano i frame saltati.** Nella verifica su Wayland, con la condivisione dello schermo ancora attiva, il test del vsync di M3.4 è fallito una volta su cinque. Dopo aver riacceso il vsync, un'immagine della swapchain non è arrivata entro i 100 ms di `beginFrame`, che ha saltato il frame: è il comportamento voluto dell'engine, ma il test esigeva ogni frame. `PresentFixture::beginFrame` ora riprova un frame saltato fino a 10 volte (`kFrameAttempts`), come farebbe un ciclo dei frame. Il test della dimensione zero chiama `Device::beginFrame` direttamente, quindi controlla ancora i salti. Dopo la correzione, 8 prove su 8 con la cattura attiva.
- **Nessun riconoscimento automatico della cattura.** Si potrebbe passare da soli al limite quando, con il vsync, gli fps restano molto sotto la frequenza del monitor mentre CPU e GPU sono ferme. Ma lo stesso succede con la finestra ridotta a icona, e scegliere al posto dell'utente può sorprendere: per ora decide l'utente, e la scheda della sandbox spiega quando.

Misure con il limite vero, il 14 dicembre 2026, durante la stessa condivisione di Discord, con la finestra su DP-1 (143,86 Hz), preset `debug`:

| Impostazioni | Modo | fps | Frame | CPU | Frame callback |
| --- | --- | --- | --- | --- | --- |
| `--fps-limit display`, con vsync | fifo | 20 | 50,5 ms | 0,95 ms | 6 al secondo, quelli che SDL chiede |
| `--no-vsync --fps-limit display` | mailbox | 144 | mediana 6,946 ms (obiettivo 6,951), p99 8,0 | 0,78 ms | 140 al secondo, 90% entro 8 ms |
| `--no-vsync --fps-limit 72` | mailbox | 72 | mediana 13,882 ms, p99 14,4 | 0,82 ms | 71 al secondo, 13–14 ms |

- Con il vsync il limite non aiuta: è la presentazione FIFO a essere frenata.
- Senza vsync il limite vero va meglio di quello grezzo delle prove (140 frame mostrati al secondo contro 123): segue la frequenza esatta del monitor, 143,86 Hz invece di 144.
- L'attesa non entra nel tempo della CPU: 0,78 ms per frame a 144 fps, come senza limite.
- Nei test il limite di 100 fps dà 21 frame in 0,2007 s su llvmpipe e 0,2008 s sulla RTX 4060 con Wayland, con 0,2–0,3 ms di CPU per frame.

Test: 4 casi nuovi (`setFrameRateLimit`, il limite in un frame con due sottocasi, `displayRefreshRate`, `frameRateLimitFor`), più i controlli del limite nel test del pannello. In tutto 121 casi più 7 che cambiano l'ambiente, 2586 asserzioni, 10 voci di ctest.

Resta per dopo:

- La prova a mano della scelta "Frame limit" nel pannello.
- La prova sulla Radeon 610M e su X11: fatta il 14 dicembre 2026, con Wayland, X11 e senza display (note di lavoro di M3.6).
- Il riconoscimento automatico della cattura, se servirà (sopra).
- Un aggancio dei frame al refresh anche senza vsync, per esempio con `VK_KHR_present_wait`: toglierebbe i frame che restano per due refresh. Da verificare che esista nel driver R580.

### M3.6 · Ricompilazione degli shader con F5 (chiude M3)

**Stato:** fatto (14 dicembre 2026)

**Obiettivo.** Con la sandbox aperta, F5 ricompila gli shader e le pipeline passano allo SPIR-V nuovo senza riavviare. La decisione è dell'inizio di M3 (ARCHITECTURE.md §8): F5 lancia `cmake --build <cartella di build> --target kay-shaders`, poi `rhi` ricrea le pipeline dallo SPIR-V nuovo e distrugge le vecchie con la coda differita. Serve solo per lo sviluppo.

**Decisioni.** La proposta del piano, confermata all'inizio della sotto-tappa (14 dicembre 2026) e seguita così com'era; i dettagli sono stati decisi durante il lavoro (Note di lavoro).

- `platform`: `Process` lancia un programma senza bloccare il ciclo dei frame e ne raccoglie l'output, standard output ed errori insieme, con l'API dei processi di SDL3.
  - `Process::start(arguments)`, poi `poll()` a ogni frame, o `wait()` nei test;
  - `exitCode()` e `output()`, con l'output tenuto fino a 4 MiB (`kMaxOutputBytes`);
  - il distruttore chiede al programma di terminare e dopo 2 s lo termina d'autorità.
- `rhi`:
  - `GraphicsPipelineDesc` e `ComputePipelineDesc` hanno `shaderPath`, il file da cui viene lo SPIR-V;
  - `Device::reloadShaders()` rilegge i file e restituisce `ShaderReloadResult` (`checked`, `reloaded`, `failed`). Una pipeline il cui SPIR-V è cambiato (hash FNV-1a a 64 bit) si ricrea con lo stesso stato sotto lo stesso handle, e la vecchia va nella coda differita. Se la creazione fallisce resta la vecchia, con il motivo nel log. Non si chiama mentre si registrano comandi (assert).
- `render`: `ImGuiRendererDesc::shaderPath`, così F5 ricarica anche la pipeline di ImGui.
- Sandbox:
  - F5, o il pulsante "Rebuild (F5)" nella sezione "Shaders" del pannello, lancia la build con il CMake e la cartella di build passati dalla build stessa (`KAY_CMAKE_COMMAND` e `KAY_BUILD_DIR`, definizioni di `sandbox/CMakeLists.txt`);
  - mentre la build gira, il pannello dice da quanti secondi;
  - alla fine, prima del `beginFrame` successivo, ricarica le pipeline, oppure mostra l'output del compilatore nel pannello e nel log.

**Lavoro**

- [x] `platform`: `Process`.
- [x] `rhi`: `shaderPath`, `reloadShaders`, creazione delle pipeline divisa in `buildPipeline` (usata da creazione e ricarica).
- [x] `render`: `ImGuiRendererDesc::shaderPath`.
- [x] Sandbox: F5, sezione "Shaders" del pannello, errori nel pannello e nel log.
- [x] Prova sulla Radeon 610M di M2 e M3.1–M3.5 (note di lavoro).

**Test**

- `platform` (`tests/platform/ProcessTests.cpp`), con `cmake -E` come programma:
  - `echo` dà il suo output e il codice 0;
  - `cat` di un file che non esiste dà il codice 1 e l'errore, che arriva dallo standard error;
  - un programma che non esiste non parte;
  - un output di 1 MiB, più di quanto tiene una pipe, arriva intero, e uno oltre `kMaxOutputBytes` si tronca con la nota;
  - distruggere un `Process` che esegue `cmake -E sleep 60` lo ferma in meno di 2 s;
  - un `Process` spostato tiene il programma.
- `rhi` (`tests/rhi/ShaderReloadTests.cpp`), con `tests/shaders/reload_red.slang` e `reload_green.slang`, uguali tranne il colore, copiati a turno su un file temporaneo:
  - un file riscritto cambia il colore disegnato con lo stesso handle; lo stesso file non ricrea nulla;
  - un file che non è SPIR-V, uno senza gli entry point della pipeline e un file mancante lasciano la pipeline com'era;
  - una pipeline distrutta non si controlla più;
  - le pipeline compute si ricaricano, e due pipeline dello stesso file si ricaricano entrambe; una pipeline senza file no;
  - una pipeline ricaricata tra un frame e l'altro, 8 volte, mentre i frame in volo la usano: la validation segnalerebbe una pipeline distrutta mentre la GPU la usa (provato con una mutazione temporanea, note di lavoro).
- `render`: con `shaderPath`, `reloadShaders` controlla la pipeline di ImGui; senza, no.

**Fatto quando:** build e test verdi, anche con llvmpipe, con `SDL_VIDEO_DRIVER=wayland` e con i sanitizer; zero messaggi; nella sandbox F5 ricompila uno shader cambiato e il frame dopo lo usa, e un errore di compilazione lascia le pipeline com'erano e si vede nel pannello.

**Documenti:**

- schede `platform.md`, `rhi.md`, `render.md`, `sandbox.md`, `shader.md`, `Docs/Moduli/README.md`;
- ARCHITECTURE.md §5 (CPU della macchina minima), §6, §8 e §9 (M3 chiusa, prova sulla 610M);
- README.md, CLAUDE.md e il Quadro.

A sotto-tappa chiusa, `m3` si unisce a `main`: fatto il 14 dicembre 2026, senza commit di merge (fast-forward), come per M2. La correzione del test del ridimensionamento su X11 ha un commit a parte, prima di quello di M3.6.

**Commit:** `M3.6: ricompilazione degli shader con F5, M3 chiusa`

**Note di lavoro**

*Prova sulla Radeon 610M di M2 e M3.1–M3.5*, il 14 dicembre 2026, prima di scrivere il codice di M3.6. La macchina:

- portatile con Ryzen 5 7520U (Zen 2, 4 core e 8 thread) e Radeon 610M (RADV, Mesa 26.2.8);
- 7 GB di RAM, di cui all'inizio solo 1,3 GiB liberi;
- Fedora 44 con KDE Plasma su Wayland e un monitor esterno 2560×1440 a 120 Hz (scala 1);
- si compila con `--parallel 2`.

Risultati:

- Build `debug` senza warning.
- `ctest --preset debug` verde: la suite gira sulla 610M, anche con le finestre `offscreen` (RADV le supporta), 121 casi e 2580 asserzioni; poi su llvmpipe.
- `SDL_VIDEO_DRIVER=wayland ctest --preset debug` verde.
- **Su X11 un test falliva a metà delle prove:** "rebuilds the swapchain when the window is resized". Su X11 la superficie Vulkan conosce la dimensione nuova prima che SDL consegni l'evento: RADV ricostruisce la swapchain a 400×300 dopo 3 frame, il ciclo del test si fermava appena il backbuffer era 400, e il controllo su `Window::pixelSize` scattava prima di `pumpEvents`. Un programma di diagnosi (solo SDL, e poi con `rhi`) riceveva sempre l'evento in 10–25 ms. Il test ora aspetta entrambe le dimensioni: 6 prove su 6, e la suite su X11 è verde. Sulla RTX 4060 l'ordine era evidentemente l'opposto.
- **Dove aspetta il vsync su Mesa** (la verifica chiesta da M3.1): 10 campioni dello stack con gdb, a 120 Hz.
  - Su Wayland 7 campioni su 10 sono in `vkAcquireNextImageKHR` → `wsi_wl_swapchain_acquire_next_image_explicit` → `drmSyncobjTimelineWait`, cioè nell'attesa che KWin rilasci un'immagine (sincronizzazione esplicita); gli altri sono nel lavoro del frame.
  - Su X11 9 su 10 sono in `x11_acquire_next_image` → `drmSyncobjTimelineWait`.
  - La presentazione non blocca: come sulla RTX 4060, l'attesa del vsync è nell'acquisizione, che il tempo della CPU di `rhi` esclude. I tempi tornano: con il vsync la mediana è di 1,1–1,2 ms di CPU su frame di 8,33 ms.
- **Sandbox in `debug`**, finestra 1280×720, zero messaggi in ogni prova:

  | Prova | fps | Frame | CPU | GPU | "Output" (GPU) |
  | --- | --- | --- | --- | --- | --- |
  | Wayland, vsync | 121 | 8,29 ms | 1,28 ms | 0,90 ms | 0,24 ms |
  | Wayland, senza vsync | 399 | mediana 0,91 ms | 1,17 ms | 0,68 ms | 0,17 ms |
  | `--no-vsync --fps-limit display` | 120 | 8,33 ms (p99 10,1) | 1,14 ms | 1,13 ms | 0,33 ms |
  | `--no-vsync --fps-limit 60` | 60 | 16,59 ms (p99 17,6) | 1,14 ms | 0,94 ms | 0,27 ms |
  | `--resolution 50 --no-interface`, vsync | 120 | 8,30 ms | 0,81 ms | 0,25 ms | 0,14 ms |
  | `offscreen` | 1256 | 0,80 ms | 0,64 ms | 0,44 ms | 0,15 ms |

  - Senza vsync la media del frame (2,5 ms) è molto sopra la mediana, con un massimo di 379 ms: sulla macchina girava anche il resto del desktop, con la memoria quasi piena.
  - Con il driver `offscreen` RADV non segue il vsync: la superficie senza display presenta subito.
  - I comandi a mano (mouse, tastiera, pannello) non sono stati provati: servono una persona alla tastiera.

- **Sandbox in `release`**, a M3.6 finita, su Wayland, finestra 1280×720, zero messaggi in ogni prova. A metà sessione si era acceso anche lo schermo del portatile (eDP-1, 1920×1080 a 60 Hz), diventato principale: la sandbox si apriva lì, quindi con il vsync va a 60 fps.

  | Prova | fps | CPU | GPU | "Cube" | "Output" | "ImGui" |
  | --- | --- | --- | --- | --- | --- | --- |
  | vsync, 60 Hz | 60 | 0,44 ms | 0,62 ms | 0,36 ms | 0,19 ms | 0,057 ms |
  | senza vsync | 2523 (3104 possibili) | 0,134 ms | 0,322 ms | 0,134 ms | 0,152 ms | 0,033 ms |
  | senza vsync, `--no-interface` | 2925 | 0,060 ms | 0,282 ms | 0,131 ms | 0,148 ms | — |
  | senza vsync, `--resolution 50` | 3400 | 0,099 ms | 0,236 ms | 0,071 ms | 0,129 ms | 0,032 ms |
  | senza vsync, `--resolution 25` | 4224 | 0,100 ms | 0,171 ms | 0,020 ms | 0,114 ms | 0,034 ms |

  - Il costo di "Output", chiesto da M3.4: 0,15 ms a 1280×720, circa 15 volte quello della RTX 4060 (0,010 ms) e un quattordicesimo di llvmpipe (2,1 ms). È il costo minimo di un pass a schermo intero; a 2560×1440, con quattro volte i pixel, si può stimare circa 0,6 ms. Con la risoluzione più bassa scende un poco (0,11 ms al 25%), perché l'immagine letta è più piccola e resta nella cache; sulla RTX 4060 restava costante.
  - Sulla 610M il limite è la GPU, sulla RTX 4060 era la CPU. Il pannello costa circa 0,07 ms di CPU e 0,04 di GPU per frame.
  - Con il vsync la GPU lavora a frequenze basse: 0,62 ms invece di 0,32.

*M3.6*

Scelte prese durante il lavoro:

- **Hash, non data del file né copia.** `reloadShaders` confronta un hash dello SPIR-V (FNV-1a a 64 bit) con quello della pipeline: un file riscritto con lo stesso contenuto non ricrea nulla, e il record non tiene una copia dello SPIR-V. Il record tiene invece una copia del desc senza lo span (`PipelineSource`), solo per le pipeline con un file.
- **`buildPipeline`** in `Device::Impl` crea l'oggetto Vulkan da un desc e uno SPIR-V: la usano `createGraphicsPipeline`, `createComputePipeline` e la ricarica, che così fa gli stessi controlli (entry point, formati) della creazione.
- **`Process` legge senza bloccare.** L'errore standard va nello standard output, così l'ordine delle righe resta quello del compilatore e c'è un solo flusso da leggere. `poll` legge tutto ciò che è arrivato a ogni chiamata; `wait` non usa l'attesa bloccante di SDL, perché un programma che riempie la pipe aspetterebbe per sempre una lettura.
- **Il distruttore** di `Process` manda prima SIGTERM, poi SIGKILL dopo 2 s. `cmake -E sleep 60` si ferma subito, e il test lo controlla.
- **La sandbox ricarica prima di `beginFrame`.** L'aggiornamento di F5 gira all'inizio del giro, dopo gli eventi: `reloadShaders` non si chiama dentro un frame.
- **Inizializzatori designati:** il primo tentativo di adattare i test di ImGui al campo nuovo usava `{.shader = ..., .targetFormat = ...}`, ma GCC 16 segnala anche lì i campi omessi (`-Wmissing-field-initializers`). I test usano una funzione di aiuto (`rendererDesc`), come già consigliava la scheda di `platform`.
- **`tests/ScratchDirectory.h`:** la cartella temporanea di `FileTests.cpp` è passata in un header comune, usato anche dai test di `Process` e della ricarica.

Prove della sandbox, con una modifica temporanea, non salvata, che a frame 30 faceva ciò che fa F5 (nessuno strumento per premere tasti da script, come `xdotool`, è installato):

- con la luce ambiente di `mesh.slang` cambiata da 0,25 a 0,9: build in 0,5 s, "1 of 3 pipelines reloaded", la pipeline "Mesh" ricreata in 6,9 ms e la ricarica intera in 9,3 ms;
- con un errore di sintassi in `fullscreen.slang`: codice di uscita 2, l'errore di slangc nel log e le pipeline invariate;
- con `psMain` rinominato in `fullscreen.slang`: lo shader compila, ma la pipeline "Output" tiene il suo shader ("the shader has no fragment entry point called 'psMain'") e il risultato è "0 of 3 pipelines reloaded, 1 kept their shader".

Zero messaggi in ogni prova; gli shader sono tornati com'erano.

**Mutazione:** con `destroyNow` al posto di `releaseLater` nella ricarica, il test dei frame in volo fallisce con "vkDestroyPipeline(): can't be called on VkPipeline … that is currently in use by VkCommandBuffer": il test coglie davvero l'errore che deve prevenire.

Test: 10 casi nuovi (6 di `Process`, 3 della ricarica, 1 di ImGui). In tutto 131 casi più 7 che cambiano l'ambiente, 2819 asserzioni sulla 610M, 10 voci di ctest. Build senza warning nei preset `debug`, `profile` e `release` e con ASan e UBSan; test verdi in tutti e quattro, con `offscreen`, che usa la 610M e poi llvmpipe, e in `debug` e `release` anche con Wayland e con X11. La sandbox gira pulita anche con i sanitizer.

**Problema dell'ambiente:** verso le 07:55 KWin ha smesso di mostrare le finestre X11 nuove (XWayland). Il server risponde (`xprop` funziona), ma `SDL_CreateWindow` resta fermo in `X11_ShowWindow`, che aspetta un `MapNotify` senza limite di tempo; succede anche a un programma che usa solo SDL. La suite su X11 di M3.6 si è bloccata al primo test con una finestra, già esistente (`PlatformTests.cpp:25`), e alle 08:13 il problema c'era ancora; la stessa suite era passata alle 07:52. Più o meno nello stesso momento si è acceso lo schermo del portatile (eDP-1), accanto al monitor esterno: forse è la causa, ma non è dimostrato. Non è l'engine. Alle 08:17 X11 funzionava di nuovo, senza nessun intervento: la suite su X11 con M3.6 è verde in `debug` e in `release`, e la sandbox su X11 rispetta il limite agli fps (60 fps con `--fps-limit display` sullo schermo a 60 Hz, e con `--fps-limit 60`). Inoltre `timeout` non ferma un programma SDL, che trasforma SIGTERM in un evento di uscita: serve `timeout -s KILL`.

Resta per dopo:

- La prova a mano di F5 con la tastiera, del pulsante "Rebuild (F5)" e del riquadro degli errori nel pannello, e i comandi della sandbox sulla 610M.
- La verifica di M3.6 sulla RTX 4060, anche con `SDL_VIDEO_DRIVER=wayland`.

---

## M4 · Stanza da glTF, scene e G-buffer

Criterio della tappa: la stanza è visibile e ogni target del G-buffer si può ispezionare a schermo.

**Chiusa il 14 dicembre 2026** con M4.4: la stanza di prova si esplora nella sandbox (`--scene`), e il pannello ("View") o `--view` mostrano ogni target del G-buffer. Provata sulla Radeon 610M e su llvmpipe; resta da provare sulla RTX 4060 (ARCHITECTURE.md §9).

Il lavoro di M4 si fa sul branch `m4`, da creare da `main` all'inizio di M4.1, pubblicare su GitHub a ogni sotto-tappa e unire a `main` quando la tappa si chiude, come M2 e M3. Unito il 14 dicembre 2026.

**Decisioni da prendere prima di M4**, con la raccomandazione:

- **La stanza di prova.** Va deciso chi la crea, con quali contenuti e con quale licenza; consigliata CC0, oppure creata da noi. Vincoli:
  - texture fino a 1024×1024;
  - memoria video entro il budget della 610M: per esempio la stanza intera deve passare con `KAY_VRAM_BUDGET_MB=1024`;
  - posizione: `content/scenes/`.

  *Decisa in M4.4 (14 dicembre 2026):* la "Shapespark example room", CC0 1.0, scaricata dalla fonte con `content/scenes/download.cmake` e non messa nel repository. Le texture più grandi di 1024 pixel le riduce il caricatore; con `KAY_VRAM_BUDGET_MB=1024` la stanza passa, con 207 MiB usati. Dettagli in M4.4.
- **Tangenti.** *Raccomandato:* esportarle da Blender, con l'opzione del glTF exporter, invece di calcolarle con MikkTSpace, che sarebbe una dipendenza nuova. *Deciso all'inizio di M4.1 (14 dicembre 2026), come raccomandato:* il caricatore legge le tangenti del file e non le calcola; dove mancano restano a zero, con un avviso se servono a una normal map.

### M4.1 · Caricamento glTF in assets

**Stato:** fatto (14 dicembre 2026)

- cgltf 1.15, già approvato, con l'implementazione in un file a parte.
- `loadGltf(path) -> std::optional<SceneAsset>` carica:
  - le mesh: posizioni, normali, tangenti, uv, indici;
  - i materiali PBR metallic-roughness, con texture e fattori: colore base, metallo e rugosità, normal, occlusione, emissivo;
  - i nodi con le trasformazioni;
  - le luci (`KHR_lights_punctual`);
  - le immagini, con `loadImage`: sRGB per colore base ed emissivo, lineari le altre.
- Solo `.gltf` con file esterni e `.glb`; niente compressione Draco o meshopt.
- Test con un glTF minimo scritto a mano, in `tests/assets/data/`.

**Decisioni prese durante il lavoro** (ARCHITECTURE.md §8):

- **`MeshVertex` cresce a 48 byte**, con la tangente in coda (posizione 0, normale 12, uv 24, tangente 32): un solo formato di vertice per il cubo e per le mesh dei file, quello che il G-buffer di M4.3 leggerà per le normal map. I primi tre campi restano agli stessi offset; `mesh.slang` e il cubo, che ora ha le tangenti, sono aggiornati.
- **Mesh:** una `SceneMesh` per mesh del glTF, con i vertici e gli indici di tutte le sue primitive in un solo array, e una `MeshPart` (intervallo di indici e materiale) per primitiva. Indici a 32 bit, riferiti direttamente ai vertici della mesh: una parte si disegna con `drawIndexed(indexCount, 1, firstIndex)`.
- **Tangenti mancanti:** restano a zero (`w == 0` vuol dire "nessuna tangente"), con un avviso se il materiale ha una normal map. **Normali mancanti:** normali piatte, come chiede glTF, con tre vertici per triangolo. **Uv mancanti:** zero.
- **Nodi:** solo quelli della scena di default, o della prima; in un ordine in cui i genitori vengono prima dei figli, con le matrici locale e del mondo (per colonne). Mesh, materiali e luci restano tutti e nell'ordine del file, così gli indici del glTF valgono anche nella `SceneAsset`.
- **Immagini:** una per ogni coppia di immagine del file e spazio colore, caricata la prima volta che un materiale la usa. Un'immagine che non si carica dà un errore nel log, ma la scena si carica lo stesso, senza quella texture.
- **Estensioni:** lette `KHR_lights_punctual`, `KHR_materials_emissive_strength` e `KHR_mesh_quantization`. Se il file ne richiede un'altra (`extensionsRequired`), il caricamento fallisce; se la usa soltanto, si ignora (`KHR_texture_transform` con un avviso).
- **File letti con `readBinaryFile`**, attraverso le callback di cgltf: i percorsi sono UTF-8 su ogni sistema e il log dice quale file manca.

**Lavoro**

- [x] cgltf 1.15 in `cmake/KayDependencies.cmake` (URL e SHA256 fissi), target `kay-cgltf`, implementazione in `engine/assets/src/Cgltf.cpp`.
- [x] `kay/assets/SceneAsset.h` e `SceneAsset.cpp`: `loadGltf`.
- [x] `MeshVertex` con la tangente, cubo e `mesh.slang` aggiornati.
- [x] Dati di prova e test.

**Test**

- `tests/assets/data/make_test_gltf.py` scrive `scene.gltf` con `scene.bin`, la stessa scena come `scene.glb` (con un PNG dentro il buffer) e `requires_draco.gltf`. Il JSON è scritto a mano nello script, che calcola solo il buffer binario; i file sono nel repository, e lo script serve a rigenerarli.
- La scena (`tests/assets/SceneAssetTests.cpp`), uguale da `.gltf` e da `.glb`:
  - nodi in ordine, con un nodo fuori dalla scena scartato, trasformazioni locali (anche date come matrice) e del mondo;
  - un quad con tutti gli attributi e indici a 16 bit, un triangolo senza normali né indici (normale piatta), una linea scartata, una mesh con indici a 32 bit senza uv né tangenti;
  - un materiale con tutti i fattori e tutte le texture, e uno con i default del glTF;
  - tre immagini: la stessa in sRGB e in lineare, con pixel uguali a quelli di `loadImage`, anche dal `.glb`;
  - tre luci, una non collocata da nessun nodo.
- Senza le immagini, le texture restano vuote e il resto della scena c'è.
- Falliscono: un file che non esiste, un `.gltf` senza il suo buffer, un file che non è glTF, uno che richiede Draco.
- Il cubo: tangenti lunghe 1, ortogonali alla normale, lungo u, con `cross(normal, tangent) * w` verso l'alto dell'immagine.

**Note di lavoro**

- cgltf 1.15: archivio `https://github.com/jkuhlmann/cgltf/archive/refs/tags/v1.15.tar.gz`, SHA256 `84e35209…ef25a` (completo in `cmake/KayDependencies.cmake`), licenza MIT. Si compila come C++ senza warning, con l'header tra le include di sistema come stb_image.
- cgltf rifiuta già in lettura un nodo con due genitori e una radice di scena con un genitore: la gerarchia è sempre fatta di alberi, e la visita dalle radici non può girare in tondo.
- cgltf scrive i default di glTF (fattori a 1, luci bianche, coni da 0 e π/4), ma la `scale` di una texture vale 1 solo se la texture c'è: il caricatore la legge solo in quel caso.
- `cgltf_accessor_read_index` restituisce 0, invece di un errore, per gli indici sparse: una primitiva con indici sparse si scarta con un avviso.
- Nel log, la scena dei test si carica in 0,5 ms (`.gltf`) e 0,2 ms (`.glb`) in `debug`, sulla Radeon 610M.
- Il percorso dell'opzione delle tangenti nell'esportatore di Blender cambia tra le versioni: l'avviso dice solo che l'esportatore ha un'opzione Tangents tra quelle delle mesh.

Test: 5 casi nuovi (4 di `loadGltf`, 1 del cubo). In tutto 136 casi più 7 che cambiano l'ambiente, 3303 asserzioni sulla 610M. Build senza warning e test verdi nei preset `debug`, `profile` e `release` e con ASan e UBSan, con `offscreen` (610M e llvmpipe); in `debug` anche con Wayland. I casi di `assets`, lanciati da soli con i sanitizer, non danno segnalazioni. La sandbox disegna il cubo con i vertici nuovi senza messaggi.

**Commit:** `M4.1: caricamento glTF in assets`

### M4.2 · Modulo scene

**Stato:** fatto (14 dicembre 2026)

- Trasformazioni con gerarchia, istanze di mesh, luci e camera, in array con handle (`HandlePool`), senza ECS (ARCHITECTURE.md §8).
- La scena si costruisce da un `SceneAsset`.
- `RenderView`, definita in `render`: camera, istanze, luci. Ogni frame la sandbox la riempie a partire dalla scena, perché `render` non conosce `scene`.
- Test di logica: trasformazioni nel mondo, copia nella `RenderView`.

**Decisioni prese durante il lavoro** (ARCHITECTURE.md §3 e §8):

- **`scene::Scene`:** tre `HandlePool`, per nodi, istanze di mesh e luci, e la camera della scena.
  - Un nodo ha una matrice locale e una nel mondo. Il genitore si fissa alla creazione, quindi l'ordine di creazione mette i genitori prima dei figli.
  - `updateTransforms` percorre quell'ordine e ricalcola solo i nodi spostati e i loro discendenti, con i flag di modifica consigliati dal documento sui sottosistemi.
  - `destroyNode` distrugge il sottoalbero, con le istanze e le luci che colloca.
- **Istanze:** portano un numero di mesh deciso dal programma; i materiali restano nelle parti della mesh, in `assets`. **Luci:** descritte da `assets::Light`, nell'origine del nodo, lungo il suo -Z.
- **`scene` dipende da `assets`:** `Scene::addAsset(asset, placement)` aggiunge nodi, istanze e luci di una `SceneAsset`, sotto un nodo o come radici, con i numeri delle mesh spostati di `firstMesh`. Permesso dall'ordine dei moduli; la tabella di §3 è aggiornata.
- **`render::RenderView`** (`kay/render/RenderView.h`): soli dati, camera (vista, proiezione, posizione), istanze (numero della mesh e matrice nel mondo) e luci nel mondo (tipo, posizione, direzione, colore, intensità, portata, coni). `render` ora dipende da `math` e `assets` anche negli header.
- **La copia dalla scena** sta nella sandbox, `sandbox/src/SceneView.cpp` (`fillRenderView`): `render` non conosce `scene`, e `scene` viene prima di `render`, quindi la copia sta sopra entrambi. I test compilano lo stesso file (`tests/sandbox/`).
- **La sandbox** tiene il cubo come istanza di una `Scene`, con la camera della scena; a ogni frame aggiorna le trasformazioni, riempie la `RenderView` e il pass "Cube" disegna le sue istanze. La texture temporanea del grafo prima chiamata `scene` diventa `sceneImage`, per non confondersi con la scena.
- **ECS:** il documento sui sottosistemi dell'engine (`Docs/`, fuori dal repository) consiglia un ECS (flecs o EnTT) e lo mette tra le decisioni della fase 1. Il piano di M4, scritto dopo, dice "senza ECS", e la decisione del 10 dicembre resta: la scelta è segnata in ARCHITECTURE.md §9, tra le cose da decidere.

**Test**

- `tests/scene/SceneTests.cpp`, senza GPU:
  - trasformazioni nel mondo di tre livelli di nodi: subito alla creazione, e dopo `updateTransforms` quando si sposta o si gira un genitore, quando si sposta un figlio, quando un nodo nasce sotto un genitore spostato ma non ancora aggiornato;
  - istanze e luci con la trasformazione del loro nodo, luci modificabili, handle scaduti ignorati;
  - distruzione di un sottoalbero con istanze e luci, e di una radice;
  - `addAsset` con la scena glTF di M4.1: nomi, genitori e trasformazioni nel mondo uguali a quelle di `loadGltf`, istanze e luci sui nodi giusti; sotto un nodo spostato, con le mesh numerate da `firstMesh`.
- `tests/sandbox/SceneViewTests.cpp`: `fillRenderView` copia camera, istanze e luci (posizione, direzione lunga 1 anche con un nodo scalato, colore, coni), svuota ciò che restava del frame prima e segue un nodo spostato.

**Note di lavoro**

- `HandlePool::forEach` permette di rimuovere l'oggetto che sta visitando: `destroyNode` lo usa per togliere istanze e luci del sottoalbero, cercato con una ricerca binaria sui suoi handle.
- La sandbox misura il pass "Cube" come prima: 0,4–0,5 ms di GPU in `debug` sulla Radeon 610M.

Test: 5 casi nuovi (4 di `scene`, 1 della copia). In tutto 141 casi più 7 che cambiano l'ambiente, 3545 asserzioni sulla 610M. Build senza warning e test verdi nei preset `debug`, `profile` e `release` e con ASan e UBSan (nessuna segnalazione), con `offscreen` (610M e llvmpipe); in `debug` anche con Wayland. La sandbox gira senza messaggi.

**Commit:** `M4.2: modulo scene e RenderView`

### M4.3 · Mesh e materiali sulla GPU, G-buffer

**Stato:** fatto (14 dicembre 2026)

- `render` carica le mesh (vertici e indici in buffer letti tramite indirizzo) e i materiali (una tabella in un buffer della GPU, le texture nel set globale).
- Un pass "GBuffer" nel grafo, con i target di ARCHITECTURE.md §5:

  | Target | Formato |
  | --- | --- |
  | `gbufferAlbedo` | RGBA8_SRGB |
  | `gbufferNormal` | RG16_SNORM, normale ottaedrica |
  | `gbufferMaterial` | RGBA8_UNORM |
  | `hdr` | RGBA16_SFLOAT |
  | `depth` | D32_SFLOAT |

- Nessun culling: arriva in M6. Si disegnano tutte le istanze, una chiamata di disegno per istanza.
- Il costo del pass in millisecondi è visibile nel pannello.

**Decisioni prese durante il lavoro** (ARCHITECTURE.md §4 e §8):

- **`render::GpuAssets`:** `addAsset(SceneAsset)` porta sulla GPU mesh (un buffer dei vertici e uno degli indici a 32 bit ciascuna), immagini (texture del set bindless, sRGB o lineari, con le mipmap) e materiali (una tabella `GpuMaterial` da 72 byte in un buffer, riscritta intera a ogni asset). Le mesh si numerano nell'ordine di arrivo e `addAsset` restituisce il numero della prima, da passare a `Scene::addAsset` come `firstMesh`. Il materiale 0 è quello di default del glTF. Se qualcosa non si crea, si distrugge ciò che era stato creato per quell'asset.
- **`render::GBufferPass`:**
  - `createGBufferTargets` dichiara i cinque target come temporanee del grafo;
  - `addPass` scrive i dati delle istanze (matrice nel mondo e matrice delle normali) in un buffer `Upload` del frame, che ruota sui frame in volo e cresce quando serve;
  - una chiamata di disegno per parte di ogni istanza, ordinate per pipeline. Le push constant (104 byte) portano la matrice di vista e proiezione, gli indirizzi di istanze, vertici e materiali e gli indici;
  - sei varianti di pipeline dalla stessa `gbuffer.slang`: culling delle facce dietro, delle facce davanti (istanze con determinante negativo, che rendono orarie le facce visibili) o nessuno (materiali a doppia faccia), ognuna opaca (`psMain`) o con alpha mask (`psMainMasked`, con `discard`, separata perché `discard` toglierebbe il test di profondità anticipato anche agli opachi).
- **Contenuto dei target:** albedo con l'occlusione nell'alpha; normale nel mondo in codifica ottaedrica, con la normal map applicata dove la mesh ha le tangenti; rugosità, metallo e modello di shading (0) nel target dei materiali; in `hdr` la luce emessa più una luce ambiente costante (`GBufferPassParams::ambient`, di default 1) per albedo e occlusione, come prevede §5 al posto delle future lightmap.
- **Istanze specchiate:** oltre al culling invertito, nello shader si inverte l'orientamento dello spazio tangente, altrimenti le normal map risultano capovolte. Il test lo controlla, e una mutazione lo prova (note di lavoro).
- **Materiali `Blend`:** disegnati come maschere con soglia 0,5, con un avviso, finché non ci sarà il pass dei trasparenti.
- **`math`:** `Mat3` e `normalMatrix`, l'inversa trasposta della parte 3×3, per le normali con scale non uniformi.
- **`rhi`:** il device chiede sempre `shaderDemoteToHelperInvocation`. La validation l'ha chiesta alla prima prova: in SPIR-V 1.6 Slang traduce `discard` in `OpDemoteToHelperInvocation`, e ogni device Vulkan 1.3 ha questa funzione.
- **Sandbox:** il cubo diventa una piccola `SceneAsset` (`makeCubeAsset`), caricata con `GpuAssets` e aggiunta alla scena come una stanza. Il pass "Cube" lascia il posto a "GBuffer", e "Output" copia `hdr`. Senza luci il cubo si vede piatto, finché non arriva M5. `shaders/mesh.slang` passa agli shader dei test, come `tests/shaders/mesh_test.slang`, per il test del cubo di `rhi`.

**Test** (`tests/render/GBufferTests.cpp`, sulla GPU, con i target riletti):

- `GpuAssets` con la scena glTF di M4.1: numerazione delle mesh e dei materiali, parti e materiali, due asset di fila, una mesh senza triangoli; tutto distrutto con lei.
- Un quadrato che riempie i target: albedo, normale, rugosità e metallo, `hdr` (emissivo più ambiente) e profondità; il pass spento pulisce soltanto; un'istanza di una mesh sconosciuta si salta.
- La texture del colore di base; una normal map lungo la tangente; nessuna normal map senza tangenti; la normale di un'istanza ruotata; un'istanza specchiata, disegnata, con la normal map orientata giusta.
- Una faccia dietro scartata, un materiale a doppia faccia con la normale girata, l'alpha mask sopra e sotto la soglia, un materiale `Blend` disegnato come maschera.
- Sei frame veri con il buffer delle istanze che cresce da 1 a 201 istanze mentre ci sono frame in volo.
- In `math`: `normalMatrix` con una rotazione, una scala non uniforme e una trasformazione che schiaccia.

**Note di lavoro**

- Gli offset delle strutture sono controllati sullo SPIR-V (`spirv-dis`): `Instance` ha un passo di 100 byte, con la `float3x3` fatta di tre colonne da 12 byte come `glm::mat3`; `Material` 72 byte, `Vertex` 48, push constant 104.
- **Mutazione:** senza l'inversione dell'orientamento per le istanze specchiate, il test della normal map specchiata dà una normale a -0,996 invece di +1, capovolta.
- Le sei pipeline si creano in circa 40 ms la prima volta sulla Radeon 610M in `debug`, poi dalla cache. Il pass "GBuffer" del cubo costa 0,28 ms di GPU in `debug` senza display, 0,64 ms con il vsync (GPU a frequenze basse).
- In `release`, su Wayland, senza vsync, finestra 1280×720: il pass "GBuffer" costa 0,18 ms di GPU (mediana 0,16) e 0,02 di CPU, contro 0,13 ms del pass "Cube" di M3, che scriveva un solo target; al 50% della risoluzione resta a 0,19 ms, perché con il solo cubo il costo è quasi tutto fisso. Il frame: 0,16 ms di CPU, 0,37 di GPU, circa 2200 fps, limitato dalla GPU. Il costo vero del G-buffer si misurerà con la stanza di M4.4.

Test: 6 casi nuovi (5 del G-buffer, 1 di `math`). In tutto 147 casi più 7 che cambiano l'ambiente, 3976 asserzioni sulla 610M. Build senza warning e test verdi nei preset `debug`, `profile` e `release` e con ASan e UBSan (nessuna segnalazione), con `offscreen` (610M e llvmpipe); in `debug` anche con Wayland. La sandbox gira senza messaggi.

**Commit:** `M4.3: mesh e materiali sulla GPU, G-buffer`

### M4.4 · Ispezione dei target e stanza di prova (chiude M4)

**Stato:** fatto (14 dicembre 2026)

- Un pass di debug mostra a schermo il target scelto nel pannello: albedo, normale, materiale, profondità linearizzata o hdr.
- Sandbox: `--scene <file>` carica la stanza da `content/scenes/`.
- Misure sulla 4060 e, appena possibile, sulla 610M: millisecondi del G-buffer e memoria video, da scrivere in §9.
- **Documenti:**
  - schede: `assets.md`, `scene.md`, `render.md`, `sandbox.md`;
  - ARCHITECTURE.md §6 e §9;
  - README.md.

**Decisioni prese durante il lavoro** (ARCHITECTURE.md §8):

- **La stanza di prova:** la "Shapespark example room" del repository [shapespark/shapespark-assets](https://github.com/shapespark/shapespark-assets), CC0 1.0. È un soggiorno con balcone di circa 8 × 14 m, esportato da Blender: 64 mesh, 1,15 milioni di triangoli, 74 materiali, 31 immagini dentro un `.glb` da 63 MB. Scartata Sponza, la cui licenza (Crytek) non è chiara.
  - Non entra nel repository, per il peso e perché alcune foto dei quadri vengono da Unsplash, che non è CC0. `cmake -P content/scenes/download.cmake` la scarica da un URL fisso al commit `0e55e423` e ne controlla lo SHA256.
  - Lo script scarica in un file `.part`. Se la connessione si ferma, chiede al server i byte mancanti (`RANGE_START` di `file(DOWNLOAD)`), fino a 10 volte, e rilanciato riprende allo stesso modo. Se lo SHA256 è sbagliato cancella il file.
  - La build copia `content/scenes/` in `bin/content/scenes/` come il resto di `content/`. `.gitignore` esclude la cartella, tranne lo script e il `README.md`, che dice fonte, licenza, contenuto e limiti.
- **`render::GBufferViewPass`**, il pass "GBufferView" (`shaders/gbuffer_view.slang`):
  - disegna il target scelto in un'immagine nuova del grafo, grande come il G-buffer e nel formato di `hdr`, che la sandbox mostra al posto di `hdr`: "Output" la copia sulla swapchain come prima. Così la risoluzione ridotta e la cattura funzionano allo stesso modo per ogni vista;
  - legge un texel per pixel (`Load`, senza filtri), perché la normale ottaedrica non si può interpolare dove l'ottaedro si piega;
  - le viste (`GBufferView`) sono `Final` (nessun pass), `Albedo`, `Occlusion`, `Normal`, `Roughness`, `Metallic` e `Depth`;
  - i valori escono decodificati da sRGB, così lo schermo, che li codifica, mostra il valore memorizzato: una rugosità di 0,5 è grigio medio, e la normale va da -1 a 1 come colore da 0 a 1. L'albedo esce lineare, e lo schermo mostra il colore memorizzato;
  - la profondità torna distanza (`near / depth`, con la Z invertita e il piano lontano all'infinito) e si mostra in grigio, nero alla camera e bianco da `RenderSettings::depthViewRange` in poi (20 m di default; nel pannello da 1 a 1000 m);
  - dove il G-buffer è vuoto (profondità 0) ogni vista è nera, tranne la profondità, bianca;
  - non ha un interruttore: c'è solo quando una vista è scelta, e allora costa 0,25–0,56 ms sulla 610M a 1280×720.
- **`RenderSettings`:** `gbufferView` (l'enum `GBufferView` con `kGBufferViews`, `toString` e `gbufferViewFromString`, che non distingue maiuscole e minuscole) e `depthViewRange`. Il pannello ha la scelta "View" e, per la profondità, "Depth range".
- **`GBufferTargets::size`:** la misura dei target, che il pass della vista usa per la sua immagine.
- **`math::halfToFloat`** (con `glm::unpackHalf1x16`), per rileggere i target RGBA16F. La usano la cattura della sandbox e i test, che prima ne avevano una copia loro.
- **Sandbox:**
  - `--scene FILE`: un percorso, o il nome di un file in `bin/content/scenes/` (`sandbox::resolveScenePath`); senza, il cubo. Il file si legge prima di aprire la finestra. Dopo il caricamento sulla GPU e nella scena, la copia nella memoria della CPU si libera.
  - La camera parte da `sandbox::startingView`, calcolata sul box della scena (`sandbox::sceneBounds`, i box delle mesh portati dai nodi):
    - in una scena alta, larga e profonda almeno 2 m, una stanza, sta al centro del box, che in una stanza è circa all'altezza degli occhi, e guarda lungo il lato orizzontale più lungo, verso -Z o -X;
    - davanti a un oggetto più piccolo sta fuori, alla distanza a cui la sfera attorno al box riempie il campo verticale.
  - `--view NAME` sceglie la vista all'avvio.
  - `--capture FILE` scrive alla fine, in un PPM binario, l'immagine 3D dell'ultimo frame, quella che "Output" copia, senza interfaccia, in sRGB a 8 bit. Serve a confrontare macchine e versioni e a guardare un cambiamento senza display.
    - La swapchain non si può rileggere (ha solo l'uso `COLOR_ATTACHMENT`): si rilegge l'immagine del grafo, creata con `CopySource` solo quando si cattura.
  - Il log dà i tempi di lettura e di caricamento sulla GPU, i numeri della scena e il suo box; il pannello mostra il nome della scena.
  - `sandbox/src/SceneSetup.cpp` si compila anche nei test, come `SceneView.cpp`.

**Test:**

- `tests/render/GBufferViewTests.cpp`, sulla GPU. I target si puliscono a valori noti, poi ogni vista si rilegge e si confronta con il valore memorizzato, come lo mostrerebbe lo schermo:
  - albedo, occlusione, rugosità e metallo;
  - una normale con z negativa, ripiegata dall'ottaedro;
  - la profondità con tre intervalli diversi;
  - dove non c'è niente, nero, e bianco per la profondità;
  - tutti i pixel uguali, alpha 1, l'immagine grande come i target.
- `RenderSettingsTests`: i nomi delle viste, nell'ordine dell'enum, letti anche con maiuscole e minuscole diverse.
- `tests/sandbox/SceneSetupTests.cpp`:
  - il percorso della scena;
  - il box di una scena con un nodo spostato e uno ruotato e scalato, e un nodo senza mesh che non conta;
  - la vista iniziale in due stanze, davanti a un oggetto e senza niente.
- `math::halfToFloat`: valori normali, subnormali, infiniti e NaN.

**Note di lavoro**

- **Mutazioni:** senza la decodifica sRGB dei valori falliscono i controlli di occlusione, rugosità, metallo, normale e profondità. Con la profondità linearizzata al contrario (`depth / near`) falliscono 6 asserzioni.
- **doctest e `toString`:** doctest stampa i valori di una `CHECK` con la `toString` che trova accanto al tipo (ricerca ADL). Per `GBufferView` trova `render::toString`, che restituisce una `std::string_view` che doctest non sa stampare, e una `CHECK(a == b)` tra due viste non compila. I test confrontano le viste con una funzione d'aiuto.
- **Il vetro delle finestre** ha alpha 0,1, ma nel file è `OPAQUE`, come lo esporta Blender: si disegna opaco, come vuole glTF. Lo stesso per i bicchieri. I 9 materiali `BLEND` (quadri, cornici, lampade) si disegnano come maschere, con un avviso ciascuno; le 17 immagini più grandi di 1024 pixel si riducono, con un avviso ciascuna.
- **La prima prova dello script di download** sulla connessione del portatile (circa 70 KB/s) si è fermata dopo 14 minuti, a 48 MB su 63, con "Timeout was reached", e la versione senza ripresa avrebbe ricominciato da zero. Da qui la ripresa con le richieste a intervalli. `file(DOWNLOAD)` fermato tiene i byte ricevuti: un inizio corretto del file, verificato. Ripresa provata: dal file parziale di 48 MB lo script ha continuato dal byte 48.237.954 e ha finito in 6 minuti e 20 secondi, con lo SHA256 atteso.
- **Misure sulla Radeon 610M** (finestra 1280×720 senza display, senza vsync, 600 frame):

  | | `debug` | `release` |
  | --- | --- | --- |
  | Lettura del file | 7,5 s | 2,1–2,3 s |
  | Caricamento sulla GPU | 0,36 s | 0,17–0,37 s |
  | Pass "GBuffer", GPU | 7,6 ms | 7,3 ms (mediana 7,1) |

  - La lettura è quasi tutta decodifica delle 31 immagini e generazione delle mipmap.
  - In `release` il pass "GBuffer" costa 6,4 ms al 50% della risoluzione e 4,7 al 25%: circa 4,7 ms sono di geometria, perché si disegnano tutti gli 1,15 milioni di triangoli e il culling arriva in M6. Il resto cresce con i pixel.
  - La CPU lavora 0,35 ms per frame, 0,11 dei quali nel pass "GBuffer". 130 fps, limitati dalla GPU; "Output" 0,31 ms.
  - Su Wayland, in una finestra vera di 1280×720 con il pannello aperto (`release`, 600 frame): 131 fps, pass "GBuffer" 7,2 ms di GPU (mediana 7,1), CPU 0,62 ms per frame. Per la GPU è come senza display.
  - Memoria video 206 MiB: 131 buffer e 36 texture, con l'interfaccia nascosta. Con `KAY_VRAM_BUDGET_MB=1024` nessun superamento.
  - Obiettivo della 610M (ARCHITECTURE.md §5): 30 fps a 1280×720, cioè 33 ms per frame. Il G-buffer ne usa 7,3: c'è margine, ma mancano ancora luci, ombre e post-processing.
- **RTX 4060:** le misure sono da fare sull'altra macchina, come la prova di M4.2–M4.4.

Test: 7 casi nuovi (2 della vista del G-buffer, 1 delle impostazioni, 3 della sandbox, 1 di `math`). In tutto 154 casi più 7 che cambiano l'ambiente, 5080 asserzioni sulla 610M. Build senza warning e test verdi nei preset `debug`, `profile` e `release` e con ASan e UBSan (nessuna segnalazione, anche per la sandbox con la stanza), con `offscreen` (610M e llvmpipe) e con finestre Wayland (`SDL_VIDEO_DRIVER=wayland ctest --preset debug`). La sandbox gira senza messaggi, con la stanza e con ogni vista, senza display e su Wayland.

**Commit:** `M4.4: ispezione dei target del G-buffer e stanza di prova`

---

## M5 · Luci, PBR, occlusione ambientale, esposizione e tonemapping

Criterio della tappa (ARCHITECTURE.md §6): una griglia di sfere con rugosità e metallo variabili è corretta. Lo controlla un test (M5.5): i pixel delle sfere, letti dalla GPU, coincidono entro una tolleranza con la BRDF calcolata sulla CPU. Inoltre:

- la stanza di prova è illuminata dalle sue lampade;
- l'occlusione della mappa e l'occlusione ambientale calcolata (GTAO) sono due voci distinte, ognuna con la sua vista;
- ogni pass nuovo ha il suo costo nel pannello e si può spegnere.

Il lavoro di M5 si fa sul branch `m5`, come per M2–M4:

- si crea da `main` all'inizio di M5.1;
- si pubblica su GitHub a ogni sotto-tappa;
- si unisce a `main` quando la tappa si chiude. L'unione va chiesta.

**Decisioni prese prima di M5**, il 14 dicembre 2026: in tutte e tre è stata scelta la raccomandazione (riassunte anche nella tabella delle decisioni in cima al piano).

- **Chi costruisce il frame.** Oggi la sandbox costruisce da sola il grafo di ogni frame: `sandbox/src/main.cpp` ha 1152 righe, e M5 e M6 aggiungono sette pass (illuminazione, occlusione ambientale e il suo filtro, esposizione, ombra, disegno di debug, TAA).
  - *Deciso:* `render::Renderer`, che possiede i pass e aggiunge al grafo il frame standard a partire da una `RenderView`, dalle `GpuAssets` e dalle `RenderSettings`.
  - La sandbox, e ogni programma futuro, tiene finestra, input, scena, pannello e cattura.
  - Il `Renderer` nasce in M5.1 senza cambiare l'immagine.
- **Le luci della stanza di prova.** Il file non ne ha: niente `KHR_lights_punctual`, e un solo materiale emissivo, "White Ball" (controllato il 14 dicembre 2026).
  - *Deciso:* un glTF di sole luci scritto da noi, `content/scenes/shapespark-example-room.lights.gltf`. La sandbox lo carica insieme alla scena quando esiste: `<nome>.lights.gltf` accanto a `<nome>.glb`.
  - Sta nel repository, perché è nostro: `.gitignore` gli fa un'eccezione.
  - Alternative scartate: luci create nel codice della sandbox, che non si riusano per altre scene; la stanza modificata in Blender, che però non è nostra e si scarica dalla fonte.
- **Il tonemapper.**
  - *Deciso:* Khronos PBR Neutral di default. Conserva i colori fino a circa 0,8, tolto un termine uguale per i tre canali, di 0,04 al massimo, e comprime solo le luci forti: le sfere mostrano il colore del materiale.
  - ACES (l'approssimazione di Hill) per confronto.
  - "Nessuno" (un taglio a 1) per il debug.

### M5.1 · Frame standard in render e costanti del frame

**Stato:** fatto

**Obiettivo.** La costruzione del frame passa dalla sandbox a `render::Renderer`, e i pass leggono la camera da un buffer di costanti del frame. L'immagine non cambia: questa sotto-tappa prepara il posto ai pass di M5 e M6.

**Leggi prima:**

- `sandbox/src/main.cpp`, dalla dichiarazione dei pass (`settings.declarePass`) alla fine del frame;
- `engine/render/include/kay/render/GBufferPass.h`, `GBufferViewPass.h` e `RenderSettings.h`;
- `engine/render/src/GBufferPass.cpp` e `GpuTypes.h`;
- `shaders/gbuffer.slang`, `gbuffer_view.slang` e `fullscreen.slang`;
- la scheda [render](Docs/Moduli/render.md).

**Decisioni già prese**

- `render` non conosce `scene`: il `Renderer` riceve una `RenderView` (ARCHITECTURE.md §3).
- Un solo pipeline layout, con al massimo 128 byte di push constant (ARCHITECTURE.md §4).
- I dati che cambiano a ogni frame stanno in memoria `Upload`, un buffer per frame in volo, come le istanze del pass "GBuffer".

**Decisioni da prendere**, con la raccomandazione:

- **API del `Renderer`:**
  - `Renderer::create(device, desc)`: la descrizione indica la cartella degli shader compilati (`bin/shaders/`). Da lì il `Renderer` legge gli SPIR-V dei suoi pass e ne ricorda i percorsi per F5.
  - `declarePasses(settings)` dichiara gli interruttori dei pass.
  - `addFrame(graph, output, view, assets, settings)` aggiunge i pass e restituisce l'immagine finale del frame e le statistiche.
  - ImGui resta fuori dal `Renderer`, perché appartiene al programma.
- **Costanti del frame:** la struttura `FrameConstants`, in `GpuTypes.h` e in un modulo `shaders/common/frame.slang`.
  - Contiene vista e proiezione con le loro inverse, la posizione della camera, le dimensioni dell'immagine 3D e il numero del frame.
  - Si scrive una volta per frame, e i pass ne ricevono l'indirizzo nelle push constant.
  - M5.4 vi aggiunge l'esposizione.
- **Cattura:** `--capture` legge l'immagine finale restituita da `addFrame`, come oggi.

**Lavoro**

- [x] `kay/render/Renderer.h` e `Renderer.cpp`: il `Renderer` possiede `GBufferPass`, `GBufferViewPass` e il pass "Output", che oggi sta nella sandbox.
- [x] `FrameConstants` e `shaders/common/frame.slang`; i pass leggono la camera da lì.
- [x] La sandbox usa il `Renderer`, e `main.cpp` perde la costruzione del grafo.

**Test**

- `tests/render/RendererTests.cpp`, sul frame standard del cubo disegnato in un'immagine del test:
  - ha gli stessi pixel del frame costruito a mano dai pass;
  - con "GBuffer" spento resta solo lo sfondo;
  - con una vista del G-buffer mostra il target scelto.
- I test di `GBufferPass` e `GBufferViewPass` passano senza cambiare i valori attesi.

**Fatto quando:** la cattura del cubo e della stanza (`--capture`) è identica, byte per byte, a quella di prima sulla stessa macchina; i test sono verdi e non ci sono messaggi di validation.

**Documenti:**

- schede `render.md` (il `Renderer` e le costanti del frame), `sandbox.md` (il programma minimo si accorcia) e `shader.md` (`common/frame`);
- ARCHITECTURE.md §5 e §9.

**Commit:** `M5.1: frame standard in render e costanti del frame`

**Note di lavoro**

Fatta il 15 dicembre 2026, sul branch `m5`.

- **Decisioni prese:** le raccomandazioni del piano, con questi nomi.
  - `render::Renderer` (`kay/render/Renderer.h`): `create(device, RendererDesc)`, con `shaderFolder`, `outputFormat` ed `extraUsage`; `declarePasses(settings)`; `addFrame(graph, FrameOutput{texture, size}, view, assets, settings)`, che restituisce `std::optional<FrameResult>` con l'immagine mostrata (`image`) e la sua dimensione (`imageSize`). `drawCount()` e `skippedInstances()` riguardano il pass "GBuffer". `extraUsage` vale per il G-buffer e per l'immagine della vista, come prima `captureUsage` nella sandbox. ImGui resta fuori.
  - `render::FrameConstantsBuffer` (`kay/render/FrameConstantsBuffer.h`) è pubblico, perché i test e chi costruisce un frame suo usano i pass uno per uno: `create(device)` e `write(camera, sceneSize, frameNumber)`, che restituisce l'indirizzo del buffer. Un buffer `Upload` per frame in volo, come le istanze del pass "GBuffer".
  - `FrameConstants`, 412 byte in layout scalar, in `GpuTypes.h` e `shaders/common/frame.slang`: `viewFromWorld`, `clipFromView`, `clipFromWorld`, le tre inverse, `cameraPosition`, `nearPlane`, `sceneSize`, `frameNumber`. `worldFromClip` è il prodotto delle due inverse, non l'inversa di `clipFromWorld`.
  - Lo sfondo passa dalla sandbox alla `RenderView` (`background`, colore lineare, che `clear()` riporta a nero). La camera porta il suo piano vicino (`RenderCamera::nearPlane`), copiato da `SceneView.cpp`; `GBufferViewParams::nearPlane` non c'è più, perché la vista lo legge dalle costanti del frame.
  - Le push constant di "GBuffer" scendono da 104 a 48 byte, perché l'indirizzo delle costanti prende il posto della matrice; quelle di "GBufferView" passano da 28 a 32. Per convenzione l'indirizzo delle costanti è il primo campo.
  - La sandbox legge ancora `imgui.spv` prima di aprire la finestra; gli shader del frame li legge il `Renderer`, dopo. Una build senza shader si ferma comunque prima della finestra, perché manca anche `imgui.spv`.
- **Sandbox:** `main.cpp` scende da 1152 a 1089 righe; `createOutputPipeline` e `OutputPushConstants` sono passati nel `Renderer` e in `GpuTypes.h`.
- **Test:** 4 casi nuovi in `tests/render/RendererTests.cpp`.
  - Le costanti del frame lette sulla GPU, campo per campo, da `tests/shaders/frame_test.slang`, con le inverse controllate e la rotazione dei buffer.
  - Il frame del cubo: uguale byte per byte al frame costruito a mano dai pass; solo sfondo con "GBuffer" spento; la vista della rugosità; l'immagine al 50% della risoluzione, stirata sull'uscita.
  - F5: in una cartella del test, le 8 pipeline del `Renderer` ricordano i loro file, e cambiando `fullscreen.spv` se ne ricostruisce una.
  - `create` senza shader restituisce `nullopt`.
  - I test di `GBufferPass` e `GBufferViewPass` hanno un loro `FrameConstantsBuffer` e gli stessi valori attesi. Quello di `fillRenderView` controlla anche il piano vicino e lo sfondo.
- **Mutazioni:** sei, tutte scoperte dai test: `worldFromClip` moltiplicato nell'ordine sbagliato, i lati di `sceneSize` scambiati, l'interruttore di "GBuffer" ignorato, l'immagine della vista non mostrata, i canali dello sfondo scambiati, la vista della profondità che legge un altro campo delle costanti.
- **L'immagine non cambia:** 17 catture (`--capture`, build `release`) confrontate con quelle di `main` (6d16e69) sulla stessa macchina. Sono il cubo e la stanza in ogni vista su llvmpipe senza display, e il cubo, la stanza e la profondità della stanza sulla RTX 4060 con Wayland. Tutte identiche byte per byte. Nel cubo cambia solo lo sfondo, che dipende dal tempo, come tra due esecuzioni della build di prima: il confronto accetta come unica differenza un colore uniforme che occupa la stessa regione nelle due immagini.
- **Misure sulla RTX 4060**, stanza di prova, `release`, finestra Wayland 1280×720 senza vsync e senza pannello, 1200 frame, due prove per build:

  | | Prima (M4.4) | Dopo (M5.1) |
  | --- | --- | --- |
  | CPU per frame | 0,086–0,087 ms | 0,086–0,088 ms |
  | Pass "GBuffer", GPU | 0,334 ms (mediana 0,329) | 0,339–0,340 ms (mediana 0,334–0,337) |
  | Pass "Output", GPU | 0,014 ms | 0,014 ms |
  | Buffer vivi all'uscita | 131 | 133 |

  - "GBuffer" costa 0,005 ms in più, l'1,5%, in entrambe le prove: il vertex shader legge `clipFromWorld` dalla memoria invece che dalle push constant. È il prezzo delle costanti in un buffer; da rimisurare sulla Radeon 610M.
  - Gli altri numeri della stanza sulla RTX 4060, che mancavano dopo M4.4: lettura del `.glb` 2,5 s, caricamento sulla GPU 63 ms, 201 MiB di memoria video, circa 2100 fps (0,47 ms per frame). Sulla 610M il pass "GBuffer" costa 7,3 ms.
- **Verifica:** build `debug`, `profile` e `release` senza warning. `ctest --preset debug` è verde con finestre `offscreen`, con finestre Wayland (`SDL_VIDEO_DRIVER=wayland`) e su llvmpipe; l'intera suite è verde anche con ASan e UBSan. La sandbox `debug` gira senza messaggi di validation sulla RTX 4060 con Wayland (il cubo, la stanza, la stanza con la vista della profondità al 50%) e su llvmpipe senza display. Provata il 15 dicembre 2026 anche sulla Radeon 610M, insieme a M5.2: test verdi, e "GBuffer" a circa 6,0 ms (7,3 con M4.4, misurati il giorno prima). Tra le due misure è cambiato anche il kernel, quindi la differenza non si può attribuire alle costanti del frame.

158 casi di test nella suite, più 7 che cambiano l'ambiente.

### M5.2 · Pass di illuminazione e BRDF

**Stato:** fatto

**Obiettivo.** Il pass "Lighting" somma a `hdr` la luce diretta di fino a 32 luci della `RenderView` (puntiformi, spot e direzionali) e una luce ambiente costante. Usa la BRDF metallic-roughness della specifica glTF. Il pass "GBuffer" scrive in `hdr` solo la luce emessa.

**Leggi prima:**

- M5.1 e le sue note;
- `engine/render/include/kay/render/RenderView.h`: `RenderLight` è già in candele e lux;
- `sandbox/src/SceneView.cpp`: la copia delle luci dalla scena;
- `shaders/common/gbuffer.slang`: la codifica del G-buffer;
- `engine/rhi/include/kay/rhi/Pipeline.h`: oggi `BlendMode` ha solo `Opaque` e `Alpha`;
- ARCHITECTURE.md §4 (unità di misura) e §5 (pass 4).

**Decisioni già prese** (ARCHITECTURE.md §4 e §5)

- Rendering deferred. Il pass è un triangolo a schermo intero, con un ciclo su al massimo 32 luci, e si somma a `hdr`.
- Luci in candele (puntiformi e spot) e in lux (direzionali), colore lineare.

**Decisioni da prendere**, con la raccomandazione:

- **BRDF:** quella dell'appendice B della specifica glTF 2.0.
  - Diffusione di Lambert, distribuzione GGX, visibilità di Smith con le altezze correlate, Fresnel di Schlick.
  - α = rugosità²; f0 = mix(0,04, colore base, metallo); colore diffuso = colore base × (1 − metallo).
  - La rugosità ha un minimo, per esempio 0,045 percettiva come in Filament: con una luce puntiforme, una superficie a rugosità zero darebbe un riflesso infinito.
  - Niente compensazione dell'energia per lo scattering multiplo: richiede la tabella DFG, che arriva con le sonde della v0.3.
- **Attenuazione:**
  - l'inverso del quadrato della distanza, con la finestra sul `range` raccomandata da `KHR_lights_punctual`;
  - per le spot, l'attenuazione angolare della stessa estensione, tra il cono interno e quello esterno.
- **Luci in un buffer per frame:** struttura `GpuLight` con il layout scalar, indirizzo nelle push constant.
  - Oltre 32 luci si usano le prime 32 nell'ordine della `RenderView`, con un avviso nel log quando il numero cambia.
  - Il pannello mostra quante luci ci sono e quante ne usa il pass.
- **Luce ambiente:** un ambiente uniforme, con la luminanza in cd/m² nelle `RenderSettings`. La applica il pass "Lighting", non più il pass "GBuffer".
  - Diffusione: colore diffuso × luminanza × occlusione della mappa, cioè l'alpha di `gbufferAlbedo`. M5.3 vi aggiunge l'occlusione ambientale calcolata.
  - Riflesso: l'approssimazione analitica della DFG di Karis, così i metalli non restano neri.
  - Sarà sostituita dalle lightmap e dalle sonde della v0.3.
  - Cambia la decisione di M4.3 sul contenuto di `hdr`: serve una riga nuova in ARCHITECTURE.md §8.
- **Fusione additiva:** `rhi::BlendMode::Additive` (uno più uno), nuova. Il pass disegna su `hdr` con `LoadOp::Load`, e dove la profondità vale 0 (niente disegnato) non aggiunge nulla.
- **Posizione dei pixel:** ricostruita dalla profondità con l'inversa di vista e proiezione, presa dalle costanti del frame.
- **Pronto per l'MSAA (M6.6):** il calcolo della luce di un campione sta in una funzione a parte, che riceve i valori del G-buffer già letti e decodificati. Con l'MSAA il pass la chiamerà per ogni campione dei pixel sui bordi.
- **Interruttore "Lighting":** spento, `hdr` contiene solo la luce emessa.
- **Sandbox:** finché M5.5 non porta le luci della stanza, se la scena non ha luci ne aggiunge una direzionale dall'alto e lo scrive nel log.

**Lavoro**

- [x] Shader: `shaders/common/brdf.slang` (BRDF e attenuazioni) e `shaders/lighting.slang` (il pass).
- [x] `rhi`: `BlendMode::Additive`.
- [x] `render`:
  - `GpuLight` e il pass "Lighting", dentro il `Renderer`;
  - `RenderSettings::ambientLuminance`;
  - l'interruttore e le statistiche.
- [x] `gbuffer.slang`: `hdr` riceve solo la luce emessa.
- [x] Pannello: numero delle luci e luce ambiente.

**Test**

- `tests/render/BrdfTests.cpp`:
  - un compute shader dei test (`tests/shaders/brdf_test.slang`) calcola la BRDF del modulo `common/brdf` su una tabella di casi: angoli, rugosità, metallo, colore;
  - i risultati coincidono, entro 1e-4 relativo, con un'implementazione C++ di riferimento scritta nei test;
  - sulla sola CPU: la riflettanza direzionale, integrata numericamente, non supera 1 per nessuna rugosità; scambiando luce e vista la BRDF non cambia; a incidenza normale il termine di Fresnel vale f0.
- `tests/render/LightingTests.cpp`, sulla GPU. Il G-buffer si riempie con valori noti (normale, materiale, profondità costante). Si accende una luce alla volta, si rileggono alcuni pixel di `hdr` e si confrontano con il riferimento della CPU:
  - luce direzionale;
  - luce puntiforme a due distanze, con il rapporto 1/d²;
  - nessun contributo oltre il `range`;
  - spot: dentro il cono interno, tra i due coni e fuori;
  - con 33 luci contano solo le prime 32;
  - luce ambiente;
  - interruttore spento.

**Fatto quando:**

- test verdi, anche su llvmpipe, e nessun messaggio di validation;
- la sandbox mostra la stanza illuminata, con la luce di riserva;
- il costo di "Lighting" è nel pannello, misurato sulle due macchine con 1, 8 e 32 luci.

**Documenti:**

- schede `render.md` (luci, `RenderSettings`), `rhi.md` (fusione additiva), `shader.md` (`common/brdf`) e `sandbox.md`;
- ARCHITECTURE.md §5 (pass 4 fatto), §8 e §9.

**Commit:** `M5.2: pass di illuminazione e BRDF`

**Note di lavoro**

Fatta il 15 dicembre 2026, sul branch `m5`.

- **Decisioni prese:** le raccomandazioni del piano, con questi dettagli.
  - `render::LightingPass` (`kay/render/LightingPass.h`): `create(device, LightingPassDesc{shader, shaderPath})`, `addPass(graph, targets, frameConstants, lights, LightingParams{ambientLuminance})` e `lightCount()`; `kName` è "Lighting", `kMaxLights` 32. Il `Renderer` lo aggiunge dopo "GBuffer" quando l'interruttore è acceso, anche mentre una vista del G-buffer è scelta, così il costo resta nel pannello. `Renderer::lightCount()` e `shadedLightCount()` danno le luci della vista e quelle usate. Le due righe del pannello sulle luci le aggiunge la sandbox, come la posizione della camera, perché `DebugPanel` non conosce il `Renderer`.
  - `GpuLight`, 52 byte in layout scalar (posizione, 1/range², direzione, `spotScale`, colore × intensità, `spotOffset`, tipo), in un buffer `Upload` di 32 luci per frame in volo. Le push constant del pass misurano 40 byte. `GBufferPassParams::ambient` non c'è più; le push constant di "GBuffer" restano di 48 byte, con il campo libero scritto esplicitamente.
  - Attenuazioni come in `KHR_lights_punctual`. I due fattori della rampa degli spot li calcola la CPU, con la differenza dei coseni non sotto 0,001; la distanza non scende sotto 1 cm.
  - `shaders/common/brdf.slang`: `brdfMaterial`, `brdfView` (i termini della vista, una volta per pixel), `evaluateBrdf`, i termini separati (`fresnelSchlick`, `distributionGgx`, `smithGgxTerm`, `visibilitySmithGgxCorrelated`), `distanceAttenuation`, `spotAttenuation`, `ambientSpecularAlbedo` e `ambientRadiance`. La D di GGX riceve 1 − (n·h)² calcolato come |n × h|², che resta preciso vicino al picco dei materiali lisci; n·v non scende sotto 1e-4.
  - **Luce ambiente, cambiata rispetto al piano:** il piano diceva "colore diffuso × luminanza × occlusione". La diffusione è invece pesata per la luce che il riflesso (la DFG di Karis, `f0 × A + B`) non prende, come nella BRDF: così un materiale bianco rimanda esattamente la luminanza dell'ambiente, e il test del forno bianco torna esatto. L'occlusione della mappa scurisce sia la diffusione sia il riflesso; M5.3 darà al riflesso l'occlusione speculare.
  - `RenderSettings::ambientLuminance` vale 0,25 cd/m² di default, da 0 a `kMaxAmbientLuminance` (10000), con il cursore "Ambient" su una scala logaritmica. Finché manca l'esposizione (M5.4) `hdr` arriva allo schermo così com'è, con 1 bianco: il default dà una stanza leggibile. Va rivisto con M5.4, che ha ora una voce per questo nel suo Lavoro.
  - `rhi::BlendMode::Additive` somma uno più uno, il colore e l'alpha. Il pass esce con alpha 0, quindi l'alpha di `hdr` non cambia.
  - **Sandbox.** La luce di riserva è una direzionale di 2,5 lux (`addFallbackLight` in `sandbox/src/SceneView.h`), inclinata in modo che le tre facce del cubo abbiano luminosità diverse; il log dice quando c'è. **Fuori dal piano:** `--lights N` (da 1 a 64 luci puntiformi su un cerchio di 0,5 m attorno alla camera, 20 candele in tutto) e `--window LARGHEZZAxALTEZZA`. Servono a misurare il pass con 1, 8 e 32 luci e alla risoluzione della macchina di riferimento.
- **Test:** 15 casi nuovi.
  - `tests/render/BrdfTests.cpp`, 4 casi:
    - la riflettanza direzionale integrata (campionamento per importanza di GGX su una griglia 128 × 128, del coseno per la diffusione), per un metallo bianco e un dielettrico bianco, sei rugosità e cinque angoli, con la forma chiusa 1 − ln 2 del metallo più ruvido a incidenza normale;
    - la reciprocità;
    - il Fresnel a incidenza normale e il forno bianco della luce ambiente;
    - la GPU contro il riferimento in C++ (`tests/render/BrdfReference.h`, in double) su 1536 casi, con `tests/shaders/brdf_test.slang`, entro 1e-4 relativo più 1e-7.
  - **Cambiato rispetto al piano:** "la riflettanza direzionale non supera 1" vale per ciascun lobo, non per la somma. Integrando la BRDF di glTF, un dielettrico bianco a incidenza radente rimanda fino a circa 1,14 volte la luce che riceve: il peso (1 − F) della diffusione usa il Fresnel di h, non l'energia che il riflesso toglie davvero. È una proprietà del modello della specifica, scritta nel test e nella scheda shader.
  - `tests/render/LightingTests.cpp`, 7 casi. Un pass del test (`tests/shaders/gbuffer_fill_test.slang`) riempie il G-buffer con un muro a 2 m, poi gira "Lighting", e `hdr` si confronta con il riferimento entro 1e-3 relativo più 5e-4:
    - luce direzionale;
    - puntiforme a 0,5 e a 1 m, con il rapporto 4 entro 3e-3;
    - nessun contributo oltre il `range`;
    - spot nelle tre zone;
    - 33 luci;
    - luce ambiente, con il forno bianco e un metallo;
    - nessun contributo dove la profondità è 0.
  - L'interruttore spento si prova in `RendererTests.cpp`, perché sta nel `Renderer`: acceso, il cubo riceve la luce riflessa; spento, resta la luce emessa. Lo stesso file prova F5 con le 9 pipeline del `Renderer`.
  - `tests/rhi/DrawTests.cpp`: la fusione additiva somma i colori e supera 1 su un target `Rgba16Float`.
  - `tests/sandbox/SceneViewTests.cpp`: la luce di riserva e il cerchio di luci.
  - **llvmpipe:** decodifica le texture sRGB con un'approssimazione, fino a circa lo 0,2% lontano dalla curva esatta, e tre casi fallivano. I test leggono quindi l'albedo già decodificato dalla GPU, con un compute pass (`tests/shaders/texel_read_test.slang`), invece di decodificarlo sulla CPU. La nota è in ARCHITECTURE.md §9.
  - **Precisione del riferimento:** i vettori dei casi, arrotondati a float, non sono lunghi esattamente 1. Usati così, la reciprocità non teneva a 1e-12, e l'1 − (n·h)² del riferimento perdeva precisione vicino al picco dei materiali lisci (fino al 7% su 24 dei 1536 casi). Il riferimento li normalizza in double.
- **Mutazioni:** otto, tutte scoperte dai test:
  - occlusione tolta dalla luce ambiente;
  - rampa dello spot non elevata al quadrato;
  - finestra del `range` tolta;
  - Fresnel con l'esponente 4;
  - y non capovolta nella ricostruzione della posizione;
  - `spotOffset` calcolato dal cono interno;
  - visibilità dimezzata;
  - limite delle luci portato a 33.
- **Misure sulla RTX 4060:** stanza di prova, `release`, Wayland senza vsync e senza pannello, 1200 frame. Mediana del pass "Lighting":

  | Luci | 2560×1366 | 1280×720 |
  | --- | --- | --- |
  | Luce di riserva (1 direzionale) | 0,155 ms | 0,040 ms |
  | 1 puntiforme | 0,170 ms | 0,045 ms |
  | 8 puntiformi | 0,608 ms | 0,164 ms |
  | 32 puntiformi | 2,205 ms | 0,574 ms |

  - KWin non concede più di 2560×1366 a una finestra sul monitor 2560×1440, per il pannello di Plasma: il 95% dei pixel. Riportati a 1440p, i costi sono circa 0,16, 0,18, 0,64 e 2,32 ms.
  - Con 32 luci il pass prende 2,3 dei 16,6 ms del budget a 60 fps. Va bene per la v0.1; le luci clustered (M9.3) lo ridurranno. `BrdfView`, che calcola una volta i termini della vista, ha tolto circa il 4% con 32 luci (da 2,29 a 2,20 ms, due prove per versione).
  - Nella stessa prova "GBuffer" costa circa 0,61 ms e "Output" 0,051 ms a 2560×1366; a 1280×720 "GBuffer" costa 0,33 ms.
- **Misure sulla Radeon 610M**, lo stesso giorno: stanza di prova, `release`, finestra Wayland 1280×720 senza vsync e senza pannello, 1200 frame, mediana:

  | Luci | "Lighting" | "GBuffer" | fps |
  | --- | --- | --- | --- |
  | Luce di riserva (1 direzionale) | 0,922 ms | 6,004 ms | 138 |
  | 1 puntiforme | 1,049 ms | 6,219 ms | 132 |
  | 8 puntiformi | 3,969 ms | 5,876 ms | 97 |
  | 32 puntiformi | 14,189 ms | 5,982 ms | 48 |

  - Il pass costa circa 23–25 volte più che sulla RTX 4060. 32 luci che illuminano tutta l'immagine prendono 14 dei 33 ms dell'obiettivo (30 fps a 1280×720): sulla macchina minima le luci clustered (M9.3) servono prima che sul riferimento.
- **Verifica:**
  - build `debug`, `profile` e `release` senza warning;
  - `ctest --preset debug` verde con finestre `offscreen`, con finestre Wayland e su llvmpipe, e l'intera suite verde con ASan e UBSan;
  - sandbox `debug` senza messaggi di validation sulla RTX 4060 con Wayland: il cubo, la stanza, la stanza con 33 luci (con l'avviso), con la vista delle normali e con 8 luci al 50%;
  - sandbox `debug` senza messaggi anche su llvmpipe senza display: il cubo e la stanza con 4 luci;
  - le catture mostrano il cubo con le tre facce illuminate in modo diverso e la stanza illuminata dalla luce di riserva.
- **Documenti:** in ARCHITECTURE.md §4 l'unità delle luci diceva "lumen e candele". Dal codice di M4.1 le luci sono in candele e lux, come in `KHR_lights_punctual`, e il testo è stato corretto.

173 casi di test nella suite, più 7 che cambiano l'ambiente.

### M5.3 · Occlusione ambientale (GTAO)

**Stato:** fatto

**Obiettivo.** Le occlusioni diventano due voci distinte:

- l'occlusione della mappa: quella scritta nel materiale glTF (`occlusionTexture`), che oggi il pannello chiama "Occlusion";
- l'occlusione ambientale: si calcola a ogni frame dalla profondità e dalle normali con il GTAO (*Ground Truth Ambient Occlusion*, Jimenez e altri, 2016), e vede anche gli oggetti vicini, che la mappa non conosce.

Il pass "Lighting" le combina e le applica alla sola luce ambiente.

**Leggi prima:**

- M5.2: la luce ambiente nel pass "Lighting";
- `shaders/gbuffer.slang` (l'occlusione della mappa nell'alpha di `gbufferAlbedo`) e `shaders/gbuffer_view.slang`;
- `engine/render/include/kay/render/RenderSettings.h`: la vista `Occlusion`, descritta per errore come occlusione ambientale;
- Jimenez, Wu, Pesce e Jarabo, *Practical Real-Time Strategies for Accurate Indirect Occlusion* (SIGGRAPH 2016);
- XeGTAO di Intel (MIT), come implementazione di riferimento.

**Decisioni già prese** (14 dicembre 2026, nella tabella delle decisioni)

- Due voci distinte, ognuna con la sua vista: "Map occlusion" e "Ambient occlusion".
- Il GTAO è codice nostro: XeGTAO serve solo a controllare i dettagli, e non entra come dipendenza.

**Decisioni da prendere**, con la raccomandazione:

- **Nomi:**
  - la vista `Occlusion` diventa `MapOcclusion`: `--view map-occlusion`, "Map occlusion" nel pannello;
  - si aggiunge `AmbientOcclusion`: `--view ambient-occlusion`, "Ambient occlusion";
  - il nome vecchio `occlusion` non resta come alias.
- **Target:** `ambientOcclusion`, `R8Unorm`, grande come l'immagine 3D. Vale 1 dove niente occlude e 0 dove tutto è occluso.
- **Pass:**
  - "AmbientOcclusion": un triangolo a schermo intero, come "Lighting", che legge profondità e normale. Per ogni pixel esplora alcune fette (*slice*) del suo intorno, trova i due orizzonti di ogni fetta entro un raggio e integra in forma chiusa la parte visibile, pesata con il coseno;
  - "AmbientOcclusionFilter": un filtro 3 × 3 che rispetta i salti della profondità e toglie il rumore del primo pass;
  - un solo interruttore, "Ambient occlusion", spegne entrambi i pass; spenti, "Lighting" usa 1 al posto del target;
  - un compute shader al posto del triangolo solo se le misure lo giustificano.
- **Rumore:** la direzione delle fette ruota da un pixel all'altro con uno schema 4 × 4, che il filtro toglie. Lo schema non cambia nel tempo, così senza TAA l'immagine resta ferma. L'accumulo nel tempo con la TAA è in M32.1.
- **Risoluzione:** piena o metà, nelle impostazioni.
  - A metà risoluzione il filtro riporta il risultato a piena risoluzione, pesando i campioni con la profondità (*upsampling* bilaterale).
  - Niente piramide della profondità per ora: richiede temporanee con mipmap, che il grafo non ha.
- **Impostazioni** (`RenderSettings`):
  - raggio in metri, 0,5 di default;
  - intensità, un esponente sul risultato, 1 di default;
  - qualità, cioè fette e passi per lato: Bassa 1 × 2, Media 2 × 2 (default), Alta 3 × 3, Ultra 9 × 3, come i livelli di XeGTAO;
  - mezza risoluzione;
  - rimbalzi multipli (qui sotto), accesi di default.
- **Combinazione nel pass "Lighting":**
  - occlusione = min(occlusione della mappa, occlusione ambientale), come in Filament: il prodotto scurirebbe due volte gli angoli che la mappa e il GTAO vedono entrambi;
  - rimbalzi multipli: l'approssimazione di Jimenez 2016, una cubica nell'occlusione con i coefficienti ricavati dal colore diffuso. Schiarisce l'occlusione sui materiali chiari, che nella realtà rimandano luce negli angoli;
  - si applica solo alla luce ambiente, cioè alla luce indiretta: le luci dirette avranno le loro ombre (M6.3);
  - sul riflesso della luce ambiente, l'occlusione speculare di Lagarde e de Rousiers (2014), ricavata dall'occlusione, da N·V e dalla rugosità.
- **Con l'MSAA (M6.6):** il pass legge la profondità risolta e il campione 0 della normale.

**Lavoro**

- [x] Shader: `shaders/ambient_occlusion.slang` (calcolo e filtro); i rimbalzi multipli e l'occlusione speculare in `shaders/common/brdf.slang`.
- [x] `render`: i due pass, il target, le impostazioni e la combinazione nel pass "Lighting".
- [x] Viste: `MapOcclusion` e `AmbientOcclusion` in `GBufferView` e in `gbuffer_view.slang`; `--view map-occlusion` e `--view ambient-occlusion` nella sandbox.
- [x] Pannello: le impostazioni dell'occlusione ambientale.

**Test**

- `tests/render/AmbientOcclusionTests.cpp`, sulla GPU, con scene del test disegnate dal pass "GBuffer" e la qualità più alta:
  - un pavimento visto dall'alto: l'occlusione ambientale vale 1, entro 0,02, lontano dai bordi dell'immagine;
  - lo spigolo tra il pavimento e un muro: vicino allo spigolo vale 0,5 entro 0,05, perché il muro nasconde metà dell'emisfero pesato con il coseno; oltre il raggio dal muro torna a 1;
  - il filtro lascia invariata un'immagine costante e non mescola i pixel attraverso un salto della profondità;
  - con l'interruttore spento il pass non gira, e "Lighting" dà lo stesso risultato di M5.2.
- In `LightingTests`, senza rimbalzi multipli: con l'occlusione della mappa a 0,6 e quella ambientale a 0,8, la luce ambiente diffusa si moltiplica per 0,6. Con l'occlusione a 1 l'occlusione speculare vale 1.
- Sulla CPU: i rimbalzi multipli non scendono mai sotto l'occlusione di partenza, e con l'occlusione a 1 valgono 1, entro 0,001.

**Fatto quando:**

- test verdi, anche su llvmpipe, e nessun messaggio di validation;
- nella stanza le due viste si distinguono:
  - la mappa mostra i dettagli dei materiali;
  - il GTAO mostra gli angoli, i mobili sul pavimento e i quadri sul muro;
- il costo dei due pass è nel pannello, misurato sulle due macchine a ogni qualità, a piena e a mezza risoluzione.

**Documenti:**

- schede `render.md` (le due occlusioni, il target, le impostazioni), `shader.md` e `sandbox.md` (`--view`);
- CLAUDE.md e README.md: i nomi di `--view`;
- ARCHITECTURE.md §5 (pass 3 fatto) e §9.

**Commit:** `M5.3: occlusione ambientale (GTAO)`

**Note di lavoro**

Fatta il 15 dicembre 2026, sul branch `m5`, sulla macchina con la Radeon 610M.

- **Decisioni prese:** le raccomandazioni del piano, con questi dettagli.
  - `render::AmbientOcclusionPass` (`kay/render/AmbientOcclusionPass.h`): `create(device, AmbientOcclusionPassDesc{shader, shaderPath})` e `addPasses(graph, targets, frameConstants, AmbientOcclusionSettings, extraUsage)`, che aggiunge i due pass e restituisce l'immagine filtrata. Il `Renderer` li mette tra "GBuffer" e "Lighting".
  - L'interruttore si chiama "AmbientOcclusion", come il primo pass, e non "Ambient occlusion": così la sua casella sta sulla riga del pass, nella tabella del pannello.
  - Le impostazioni stanno in `RenderSettings::ambientOcclusion` (`AmbientOcclusionSettings`): raggio da 0,05 a 5 m, intensità da 0 a 4, `AmbientOcclusionQuality`, mezza risoluzione, rimbalzi multipli. I rimbalzi multipli valgono anche per l'occlusione della mappa, quindi restano attivi con il pass spento.
  - `LightingParams::ambientOcclusion` e `GBufferViewParams::ambientOcclusion` sono texture del grafo; non valide, "Lighting" usa la sola mappa e la vista è bianca.
  - `rhi` ha due formati nuovi: `R8Unorm`, per il risultato, e `Rg16Float`, per l'immagine prima del filtro. Il secondo serviva comunque a `velocity` (M6.4).
  - **Sandbox, fuori dal piano:** `--ambient-occlusion off|low|medium|high|ultra`, con `-half` in fondo per la mezza risoluzione. Serve alle misure. In `--view` il trattino vale uno spazio.
- **Come calcola:**
  - ogni fetta contiene la direzione verso la camera e una direzione dello schermo. Il campione si legge dal texel più vicino, che sta un po' a lato della fetta: la sua profondità si corregge con la pendenza del piano del punto. Un piano quindi non si nasconde mai da solo, qualunque sia la sua inclinazione, e i conti di ogni campione sono in due dimensioni. La prima versione prendeva il centro del texel com'era, e un pavimento libero scendeva fino a 0,58;
  - il risultato si divide per ciò che le stesse fette darebbero senza occlusione: con poche fette quel valore non è 1, e senza la divisione una superficie libera mostrerebbe lo schema;
  - l'effetto di una superficie è pieno fino al 40% del raggio e cala fino a zero al raggio, sul quadrato della distanza;
  - l'arcocoseno è approssimato (Abramowitz e Stegun 4.4.45, errore sotto 5e-5);
  - oltre il bordo dell'immagine i campioni tornano sull'ultimo pixel. `rhi` non accende `robustImageAccess`, quindi leggere fuori dall'immagine sarebbe indefinito. Nessun test può accorgersene, perché questi driver restituiscono 0.
- **Cambiato rispetto al piano:**
  - lo schema delle direzioni è di **3 × 3 pixel, non 4 × 4**: la finestra del filtro, anch'essa di 3 × 3, contiene sempre tutte le direzioni e lo cancella. Su uno spigolo il rumore che resta è 0,004 a ogni qualità, un livello degli 8 bit; con il 4 × 4 era 0,106 a qualità Bassa, 0,063 Media, 0,051 Alta e 0,031 Ultra;
  - il filtro legge la profondità dall'immagine del primo pass, non dal G-buffer, e con i `Gather`: 10 letture al posto di 23 a piena risoluzione e 37 a metà. Costa circa 1 ms invece di 2 e di 3;
  - la profondità che il filtro si aspetta da un vicino segue la pendenza della superficie, con una tolleranza del 2%: così non scarta i vicini di un pavimento visto di taglio;
  - l'occlusione speculare di Lagarde vale anche per la mappa del materiale: in M5.2 la mappa moltiplicava il riflesso.
- **Limiti noti:**
  - occlude solo ciò che è sullo schermo, quindi i bordi dell'immagine sono più chiari;
  - un oggetto sottile occlude come se fosse spesso;
  - **la stanza di prova non ha mappe di occlusione** (0 materiali su 74), e nemmeno normal map. La vista "Map occlusion" è tutta bianca, e il criterio "la mappa mostra i dettagli dei materiali" non si può vedere lì. Lo coprono solo i test: quello della vista e quelli di "Lighting" con una mappa a 0,6.
- **Immagini:** nella vista "Ambient occlusion" si vedono gli angoli, i libri, il divano, i quadri e le gambe delle sedie. Nell'immagine finale l'effetto è leggero, perché la luce di riserva, che l'occlusione non tocca, pesa più della luce ambiente.
- **Test:** 14 casi nuovi.
  - `tests/render/AmbientOcclusionTests.cpp`, 8 casi. Cinque disegnano la scena con il pass "GBuffer":
    - un pavimento libero, dall'alto, di sbieco, di taglio fino all'orizzonte e a mezza risoluzione: ovunque almeno 0,98, bordi compresi;
    - lo spigolo tra pavimento e muro, da due punti di vista, a piena e a mezza risoluzione: a 4 mm dallo spigolo 0,5 entro 0,05 (0,1 a metà, dove la finestra del filtro copre 6 × 6 pixel); a 10 cm 0,79 entro 0,06, il valore dell'integrale con infinite fette; oltre il raggio almeno 0,98;
    - le quattro qualità, che concordano entro 0,08, e le impostazioni: intensità, raggio, immagine con i lati dispari;
    - lo schema delle direzioni, che non si deve vedere: tra 12 colonne vicine dello stesso spigolo lo scarto è al massimo 0,02;
    - un palo a 1 m da un muro, che non lo scurisce.
  - Gli altri tre danno al filtro un'immagine del test: costante, con uno schema 3 × 3, con un salto della profondità.
  - `LightingTests.cpp`: con la mappa a 0,6 la luce ambiente si moltiplica per 0,6 se l'occlusione ambientale è 0,8, per 0,4 se è 0,4; con l'ambientale a 1 l'immagine non cambia; le luci non si scuriscono.
  - `BrdfTests.cpp`: i rimbalzi multipli e l'occlusione speculare, con i loro limiti, e la GPU contro il riferimento in C++.
  - `RendererTests.cpp`: un cubo su un pavimento. Il pavimento si scurisce vicino al cubo, la vista lo mostra, e con l'interruttore spento i due pass non girano e il frame è identico a quello costruito a mano senza occlusione.
  - Casi più piccoli per la vista senza occlusione, i nomi delle qualità e i formati da un byte.
- **Mutazioni:** 22 difetti messi apposta negli shader, 20 scoperti dai test. Il primo dei due sfuggiti era lo schema 4 × 4, e ora lo prende un test scritto per questo ("the pattern of the directions does not show"). L'altro è il limite ai bordi dell'immagine, che qui non si può vedere (sopra).
- **Misure sulla Radeon 610M:** stanza di prova, `release`, finestra Wayland 1280×720 senza vsync e senza pannello, 1200 frame, mediana. Lo scarto da Ultra è quello quadratico medio tra le immagini della vista:

  | Qualità | "AmbientOcclusion" | "AmbientOcclusionFilter" | fps | Scarto da Ultra |
  | --- | --- | --- | --- | --- |
  | spenta | – | – | 141–145 | |
  | Bassa | 2,374 ms | 1,016 ms | 93 | 0,043 |
  | Media (default) | 3,298 ms | 1,073 ms | 82 | 0,035 |
  | Alta | 5,485 ms | 1,078 ms | 71 | 0,009 |
  | Ultra | 13,640 ms | 1,029 ms | 45 | – |
  | Bassa, metà | 1,070 ms | 1,024 ms | 106 | 0,049 |
  | Media, metà | 1,803 ms | 1,055 ms | 97 | 0,043 |
  | Alta, metà | 1,969 ms | 0,935 ms | 98 | 0,026 |
  | Ultra, metà | 3,880 ms | 0,972 ms | 80 | 0,024 |

  - "Lighting" sale da 1,0 a 1,2 ms con l'occlusione accesa. La memoria video da 205,8 a 210,6 MiB, 207,7 a mezza risoluzione. La CPU registra i due pass in 0,017 ms.
  - Alta a mezza risoluzione costa meno di Media a piena (2,9 ms contro 4,4) ed è più vicina a Ultra: è la candidata per il preset della macchina minima (M17.3). Il default resta Media a piena risoluzione, come nel piano.
  - Il primo pass è limitato dai calcoli, non dalla memoria: accorciare la distanza dei campioni o togliere lo schema non ne cambia il costo. Riscrivere i conti in due dimensioni lo ha portato da 3,8 a 3,3 ms a qualità Media e da 21,0 a 13,6 a Ultra. Un compute shader non è servito.
  - Sulla RTX 4060 i due pass sono stati misurati in M6.1 (scheda [render](Docs/Moduli/render.md#costo-dellocclusione-ambientale)).
- **Verifica**, sulla Radeon 610M:
  - build `debug`, `profile`, `release` e con ASan e UBSan senza warning;
  - suite verde in tutte e quattro, ogni volta anche su llvmpipe; in `debug` anche con finestre Wayland;
  - sandbox `debug` su Wayland senza messaggi di validation: il cubo, con e senza pannello; la stanza; le due viste dell'occlusione; Alta a mezza risoluzione con l'immagine 3D al 50%; Ultra a mezza risoluzione; l'occlusione spenta. Un livello sbagliato e il nome vecchio `--view occlusion` escono con 2 e l'elenco dei valori;
  - la sezione nuova del pannello guardata in un'immagine disegnata da un test temporaneo, con il pass acceso e spento. I comandi con il mouse vanno ancora provati da una persona;
  - **non provata su X11:** quel giorno KWin non mostrava le finestre X11 nuove (ARCHITECTURE.md §9, "Problemi noti"). Non provata sulla RTX 4060.

187 casi di test nella suite, più 7 che cambiano l'ambiente.

### M5.4 · Esposizione e tonemapping

**Stato:** fatto

**Obiettivo.** Il pass "Output" diventa "Tonemap": moltiplica `hdr` per l'esposizione, applica la curva di tonemapping e scrive la swapchain. L'esposizione si può fissare a mano, in EV100 oppure con apertura, tempo e ISO della camera, o calcolare in automatico dall'istogramma della luminanza.

**Leggi prima:**

- M5.1 e M5.2;
- `shaders/fullscreen.slang`, allora usato dal pass "Output";
- `engine/scene/include/kay/scene/Camera.h`;
- `RenderView.h` (`RenderCamera`) e `RenderSettings.h`;
- la scheda [render](Docs/Moduli/render.md), riga "Le viste del G-buffer e il tonemapping" di "Cosa manca".

**Decisioni già prese** (ARCHITECTURE.md §4): esposizione in EV100; colore lineare ovunque, sRGB solo in uscita.

**Decisioni da prendere**, con la raccomandazione:

- **Convenzione dell'esposizione**, da Lagarde e de Rousiers, *Moving Frostbite to PBR* (2014):
  - EV100 = log2(N² / t × 100 / S), con N l'apertura, t il tempo in secondi e S la sensibilità ISO;
  - esposizione = 1 / (1,2 × 2^EV100).
- **Camera fisica in `scene::Camera`:** apertura, tempo, ISO e compensazione, con un metodo `ev100()`.
  - I valori di default danno circa EV 6, quello di un interno illuminato: f/2,8, 1/60 s, ISO 800.
  - La `RenderCamera` porta l'EV100.
- **Esposizione automatica**, nel pass compute "Exposure":
  - un istogramma a 256 classi del logaritmo della luminanza di `hdr`;
  - la media, senza le code più scure e più chiare (percentili regolabili);
  - un adattamento nel tempo, con velocità diverse verso il chiaro e verso lo scuro.
  - Il risultato sta in un piccolo buffer della GPU, che il pass "Tonemap" legge senza passare dalla CPU. Il pannello ne legge una copia con qualche frame di ritardo.
  - In `RenderSettings`: modo (manuale o automatico), compensazione, EV minimo e massimo, velocità. Con il modo manuale il pass non c'è.
- **Tonemapper** (`RenderSettings::tonemapper`): Khronos PBR Neutral (default), ACES (approssimazione di Hill), nessuno (taglio a 1).
- **Dithering:** un rumore di ±½ livello prima della scrittura a 8 bit, contro le bande nelle sfumature scure. Si spegne nelle impostazioni, e i test lo spengono.
- **Viste del G-buffer:** escono già come lo schermo deve mostrarle, quindi saltano esposizione e tonemapping.
- **Unità dell'emissivo:** glTF non le fissa. Si decide durante il lavoro, con le misure sulla stanza; per esempio, colore emissivo × forza come luminanza in cd/m², moltiplicata per un fattore delle `RenderSettings`.
- **Cattura:** la swapchain non si può rileggere. Con `--capture` il `Renderer` scrive il risultato del tonemapping anche in un'immagine del grafo che si può rileggere.

**Lavoro**

- [x] Shader:
  - `shaders/tonemap.slang` prende il posto della copia di `fullscreen.slang`: esposizione, curve, dithering, scala della risoluzione;
  - `shaders/exposure.slang`: istogramma e media.
- [x] Camera: la camera fisica in `scene::Camera`, `RenderCamera::ev100` e la copia in `SceneView.cpp`.
- [x] Impostazioni: esposizione e tonemapper in `RenderSettings`. Il pannello mostra modo, EV, compensazione, curva ed EV misurato.
- [x] Sandbox: `--exposure auto|EV`, perché le catture siano ripetibili.
- [x] Rivedere, con l'esposizione, i valori che M5.2 ha scelto per uno schermo che mostra `hdr` così com'è: `RenderSettings::ambientLuminance` (0,25 cd/m²) e la luce di riserva della sandbox (2,5 lux, `kFallbackLightIlluminance`).

**Test**

- `tests/render/TonemapTests.cpp`:
  - le curve calcolate dalla GPU coincidono con un riferimento C++;
  - PBR Neutral lascia invariati i valori sotto l'inizio della compressione;
  - ogni curva è crescente.
- `tests/scene/CameraTests.cpp`, l'EV100 di valori noti:
  - f/1, 1 s, ISO 100 → 0;
  - f/16, 1/125 s, ISO 100 → circa 15.
- Sulla GPU:
  - un `hdr` uniforme di luminanza nota porta l'esposizione automatica al valore atteso entro pochi frame, alla velocità attesa;
  - le classi dell'istogramma sommano al numero dei pixel;
  - con il dithering spento, il pass "Tonemap" scrive in un'immagine del test il valore atteso, con un errore massimo di un livello.

**Fatto quando:**

- test verdi e nessun messaggio di validation;
- nella stanza l'esposizione automatica si adatta quando la camera passa dalla finestra all'angolo più buio;
- il costo di "Exposure" e di "Tonemap" è misurato sulle due macchine.

**Documenti:**

- schede `render.md`, `scene.md` (camera fisica), `shader.md` e `sandbox.md`;
- ARCHITECTURE.md §5 (pass 6 fatto), §8 e §9;
- README.md (opzioni della sandbox).

**Commit:** `M5.4: esposizione e tonemapping`

**Note di lavoro**

Fatta il 15 dicembre 2026, sul branch `m5`, sulla macchina con la Radeon 610M.

- **Decisioni prese:** le raccomandazioni del piano, con questi dettagli.
  - `render::TonemapPass` (`kay/render/TonemapPass.h`): `create(device, TonemapPassDesc{shader, shaderPath, outputFormat})` e `addPass(graph, source, output, TonemapParams, name)`. I parametri di default mostrano un'immagine com'è: così passano le viste del G-buffer.
  - `render::ExposurePass` (`kay/render/ExposurePass.h`): `addPass(graph, hdr, size, ExposureSettings, deltaSeconds)` restituisce l'indirizzo dell'esposizione sulla GPU, da dare a `TonemapParams::automaticExposure`; `reset()`; `reading()`, la copia per la CPU di `rhi::kFramesInFlight` frame prima.
  - `RenderSettings`: `exposure` (`ExposureSettings`), `tonemapper`, `dithering`, `emissiveScale`. `ExposureMode` ha tre valori, non due: `Automatic`, `Camera` (l'EV100 della camera fisica) e `Manual`.
  - `Renderer::exposure()` dà l'EV100 in uso al pannello e alla sandbox. "Exposure" non ha una casella nella tabella dei pass: si spegne cambiando modo.
  - Tutta la luce in `hdr` è ora in cd/m², sfondo compreso. I pass non vi scrivono più di 32752 (`kMaxHdr`): prima il riflesso di una luce forte su un metallo liscio diventava infinito.
  - Il dithering è fermo nel tempo, e un colore già esatto su 8 bit non cambia.
- **Cambiato rispetto al piano:**
  - **la compensazione non è nella camera.** Ce n'è una sola, in `ExposureSettings`, e vale in ogni modo: con due non si saprebbe quale agisce;
  - **la media va al 18% del bianco**, non al 10% dell'esposimetro di una macchina fotografica (K = 12,5), che lasciava scura la stanza dalle pareti chiare: da EV 7,28 a 6,49 nella vista iniziale. È una costante, `kMiddleGray`: per correggere c'è la compensazione;
  - **l'istogramma conta un pixel ogni quattro**: stesso EV100, un terzo del costo (misure più sotto);
  - **l'unità dell'emissivo la fissa glTF**, al contrario di quanto diceva il piano: la specifica 2.0 dice "una luminanza di una candela per metro quadro". `emissiveScale` vale 1 di default; la sandbox usa 100 con `--scene`, perché il globo della lampada vale 1 e accanto a luci vere sembrerebbe spento;
  - `shaders/fullscreen.slang` non serve più all'engine ed è diventato uno shader dei test, `tests/shaders/fullscreen_test.slang`;
  - in `rhi`, fuori dal piano, `CommandList::bufferBarriers`: il render graph conosce solo le texture, e questo è il primo pass che scrive buffer.
- **Valori rivisti:** luce ambiente da 0,25 a 20 cd/m², luce di riserva da 2,5 a 200 lux, `--lights` da 20 a 1500 candele in tutto. Con l'esposizione della camera (f/2,8, 1/60 s, ISO 800: EV 5,9) la stanza è esposta bene.
- **Sandbox:** `--exposure auto|camera|EV`, automatica con `--scene`, della camera per il cubo, il cui sfondo scuro ingannerebbe la misura. `--tonemapper`. `--capture` scrive l'immagine finale, grande come la finestra, da un pass "Capture" che c'è solo con quell'opzione. All'uscita il log dice l'EV100 dell'ultimo frame.
- **Trappole trovate:**
  - llvmpipe legge tramite un puntatore anche dietro un `if (puntatore != nullptr)`, e il programma muore con un SIGSEGV. `TonemapPass` ha quindi un piccolo buffer con un'esposizione di 1, per quando quella automatica non c'è;
  - la sync validation non segue gli accessi per indirizzo: una barriera dimenticata non darebbe messaggi;
  - la 610M arrotonda la codifica sRGB in modo approssimato: la media dei pixel con il dithering è fuori di 0,085 passi.
- **L'adattamento nella stanza**, provato con una passeggiata della camera scritta apposta e poi tolta: 3 secondi fermi davanti alla vista più chiara (EV 7,17), 4 di cammino fino alla più buia (5,55), sosta e ritorno, 1183 frame. Da fermi il valore chiesto non cambia di un millesimo; in cammino quello in uso si muove al massimo di 0,065 EV per frame, e inverte direzione solo dove cambia ciò che si inquadra. Senza ombre la stanza ha poco contrasto: la prova va rifatta con le lampade di M5.5.
- **Test:** 23 casi nuovi, 210 in tutto.
  - `tests/render/TonemapTests.cpp`, 7 casi: le tre curve e le formule dell'esposizione calcolate dalla GPU su 2197 colori contro il riferimento in C++ (`TonemapReference.h`); PBR Neutral sotto l'inizio della compressione; ogni curva cresce; il pass scrive il valore atteso, con un errore massimo di un livello; immagine stirata; dithering.
  - `tests/render/ExposureTests.cpp`, 7 casi: immagini uniformi da 0,002 a 20000 cd/m²; ritardo della copia per la CPU; velocità, uguali a ogni frame rate; percentili; limiti, con pixel neri, infiniti e non numerici; l'esposizione usata nello stesso frame.
  - `RendererTests.cpp`: i tre modi e la compensazione, l'esposizione automatica nel frame, la cattura uguale all'uscita, il fattore dell'emissivo, le viste che non cambiano.
  - Casi più piccoli per le barriere dei buffer, la camera, le impostazioni, il pannello, i limiti di `hdr`.
- **Mutazioni:** 40 difetti messi uno alla volta negli shader e nel codice. I test ne scoprivano 37; mancavano i pixel non numerici contati come i più chiari, le luminanze oltre la classe più alta dell'istogramma e la luce emessa senza limite. Ora c'è un controllo per ognuno, e tutti e 40 vengono scoperti.
- **Misure sulla Radeon 610M:** stanza di prova, `release`, finestra Wayland 1280×720 senza vsync e senza pannello, 1200 frame, mediana.

  | Esposizione e curva | "Lighting" | "Exposure" | "Tonemap" | fps |
  | --- | --- | --- | --- | --- |
  | automatica, PBR Neutral (default) | 1,22 ms | 0,19 ms | 0,25 ms | 74–79 |
  | della camera, PBR Neutral | 1,22 ms | – | 0,25 ms | 75–79 |
  | automatica, ACES | 1,20 ms | 0,19 ms | 0,35 ms | 73 |
  | automatica, nessuna curva | 1,21 ms | 0,19 ms | 0,22 ms | 73 |
  | automatica, immagine 3D al 50% | 0,38 ms | 0,10 ms | 0,24 ms | 143 |

  - Il pass "Output", che "Tonemap" sostituisce, costava 0,18 ms: l'esposizione automatica e la curva aggiungono quindi 0,26 ms al frame. La differenza tra esposizione automatica e della camera si perde nella variazione degli fps da una prova all'altra.
  - Contare tutti i pixel costava da 0,52 a 0,56 ms; farlo senza la memoria del gruppo, con le atomiche dirette sul buffer, 1,8; un blocco 8 × 8 ogni quattro costa poco meno della griglia scelta, 0,17, ma salta interi dettagli.
  - La memoria video resta 210,6 MiB. La CPU registra i due pass in 0,010 ms.
  - Sulla RTX 4060, misurati in M6.1: "Exposure" 0,016 ms e "Tonemap" 0,015 a 1280×720, 0,05 ognuno a 2560×1440.
- **Verifica**, sulla Radeon 610M:
  - build `debug`, `profile`, `release` e con ASan e UBSan senza warning;
  - suite verde in tutte e quattro, ogni volta anche su llvmpipe; in `debug` anche con finestre Wayland;
  - sandbox `debug` su Wayland senza messaggi di validation: il cubo, con e senza pannello; la stanza con i tre modi dell'esposizione e le tre curve, al 50% e al 25%, con 64 luci, con le sette viste e con `--capture`. I valori mancanti o sbagliati di `--exposure` e `--tonemapper` escono con 2 e l'elenco dei valori;
  - la sezione nuova del pannello guardata in un'immagine disegnata da un test temporaneo, nei tre modi. I comandi con il mouse vanno ancora provati da una persona;
  - **non provata su X11** (come M5.3) né sulla RTX 4060.

210 casi di test nella suite, più 7 che cambiano l'ambiente.

### M5.5 · Griglia di sfere e luci della stanza (chiude M5)

**Stato:** fatto

**Obiettivo.** Una scena di verifica, con il test che la controlla sulla GPU contro la BRDF della CPU: è il criterio della tappa. È una griglia di 7 × 7 sfere: la rugosità cresce da sinistra a destra, il metallo dal basso in alto. La stanza di prova riceve le sue luci, e la sandbox permette di modificarle e di salvarle.

**Leggi prima:**

- M5.2 e M5.4;
- `engine/assets/include/kay/assets/Mesh.h` (`makeCube`);
- `sandbox/src/SceneSetup.cpp` (`resolveScenePath`, `startingView`);
- `content/scenes/README.md` e `.gitignore`.

**Decisioni da prendere**, con la raccomandazione:

- **La griglia** si genera nel codice, in `assets`, come il cubo: `makeSphere` crea una sfera con normali, uv e tangenti.
  - La sandbox la apre con `--scene spheres`.
  - Il colore base è saturo, per esempio arancio, così il riflesso colorato dei metalli si distingue da quello bianco dei dielettrici.
  - Due luci: una direzionale alle spalle della camera e una puntiforme di lato.
- **Le luci della stanza:**
  - una puntiforme in ognuna delle cinque lampade (`Lamp_01`…`Lamp_05`), con l'intensità di una lampadina vera: circa 800 lumen, cioè circa 64 candele;
  - una spot, che in M6.3 farà l'ombra.
  - Le posizioni si leggono dai nodi della stanza e si correggono a vista: alcune lampade hanno l'origine alla base, una non ha traslazione.
- **Modificare e salvare le luci:**
  - una finestra "Scene" della sandbox elenca le luci e ne cambia tipo, colore, intensità, raggio, coni, posizione e direzione. Sta nella sandbox perché modifica la scena, che `render` non conosce;
  - "Save lights" riscrive il file delle luci con `cgltf_write`, che fa parte di cgltf, già approvata.

**Lavoro**

- [x] `assets`: `makeSphere` e la scena della griglia.
- [x] Sandbox:
  - `--scene spheres`;
  - caricamento di `<nome>.lights.gltf`;
  - finestra "Scene" e salvataggio delle luci.
- [x] Contenuti: `content/scenes/shapespark-example-room.lights.gltf`, l'eccezione in `.gitignore`, `content/scenes/README.md`.
- [x] Misure del frame completo nella stanza, sulle due macchine (quelle sulla RTX 4060 fatte in M6.1, in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#dove-va-il-tempo-oggi)).

**Test**

- `tests/assets`: la sfera ha normali lunghe 1 e uguali alla posizione normalizzata, tangenti ortogonali alle normali, uv tra 0 e 1.
- `tests/render/SphereGridTests.cpp`, sulla GPU, anche su llvmpipe. La griglia passa attraverso il `Renderer` con una luce direzionale dalla camera, senza luce ambiente, con l'esposizione manuale e il tonemapper "nessuno". In `hdr`:
  - il pixel al centro di ogni sfera coincide con la BRDF della CPU, calcolata con la normale di quel pixel, entro il 2%;
  - in ogni riga il picco del riflesso cala al crescere della rugosità;
  - i metalli non hanno diffusione.
- `tests/sandbox`: il file delle luci si salva e si rilegge uguale.

**Fatto quando:**

- `SphereGridTests` è verde su llvmpipe, sulla RTX 4060 e sulla Radeon 610M;
- la stanza è illuminata dalle sue lampade;
- nessun messaggio di validation;
- il branch `m5` è pronto per l'unione a `main`, che va chiesta.

**Documenti:**

- schede `assets.md`, `render.md`, `scene.md` e `sandbox.md`;
- `content/scenes/README.md`;
- ARCHITECTURE.md §6 e §9;
- README.md (stato, roadmap, `--scene spheres`);
- il Quadro.

**Commit:** `M5.5: griglia di sfere e luci della stanza`

**Note di lavoro**

Fatta il 15 dicembre 2026, sul branch `m5`, sulla macchina con la Radeon 610M.

- **Decisioni prese:** le raccomandazioni del piano, con questi dettagli.
  - `assets::makeSphere(radius, slices, stacks)` (`Mesh.h`) e `assets::makeSphereGrid()` (`kay/assets/SphereGrid.h`): sfere di 10 cm di raggio, a 25 cm l'una dall'altra, arancio (240, 140, 40 in sRGB). La rugosità va da 0,2 a 1 e il metallo da 0 a 1, in multipli di 1/255, che il G-buffer conserva esatti.
  - `assets::PlacedLight` (una luce con posizione e direzione) e `assets::saveLights` (`kay/assets/LightsFile.h`): un `.gltf` di sole luci, una riga per luce. Salvarlo di nuovo senza modifiche dà gli stessi byte.
  - Nella sandbox, `setUpScene` (`SceneSetup.h`) prepara ciò che `--scene` chiede, cubo, sfere o file; `SceneLights.h` sposta le luci e le salva; `SceneWindow.h` è la finestra "Scene". I test li compilano tutti: in `main.cpp` restano le opzioni e il ciclo dei frame.
  - Ogni luce sta su un nodo radice suo, così spostarla non sposta altro.
  - Le luci di `<nome>.lights.gltf` prendono il posto di quelle della scena. Se il file è rovinato la sandbox esce con 1: partire con altre luci porterebbe a salvarle sopra quelle da recuperare.
  - Le scene di `bin/content/scenes/` sono copie: le loro luci si salvano prima in `content/scenes/` del repository (`KAY_CONTENT_DIR`), poi accanto alla copia, altrimenti la build successiva riporterebbe quelle di prima.
- **Cambiato rispetto al piano:**
  - **il file delle luci lo scrive codice nostro, non `cgltf_write`**, che copia i nomi senza proteggere le virgolette e dà nove cifre a ogni numero (`0.779999971` per 0,78): un nome con le virgolette darebbe un file rotto, e `git diff` non si leggerebbe;
  - **`--lights N` prende il posto delle luci della scena**, invece di aggiungersi: con sei luci nella stanza, `--lights 1` ne misurerebbe sette;
  - **la luce ambiente di default scende da 20 a 5 cd/m².** A 20 gli aloni delle lampade e la macchia della spot sparivano. Una stima: circa 3900 lumen su 386 m² di superfici che riflettono in media la metà lasciano 10 lux, cioè 3 cd/m². Il 5 è scelto a occhio tra 3, 5 e 20;
  - la griglia si guarda con un campo visivo di 20° (`sandbox::frontView`): con 60° le sfere negli angoli sembravano ovali.
- **Fuori dal piano**, perché servivano qui:
  - `core`: `replaceBinaryFile`, che cambia un file tutto in una volta. Il codice c'era già nella cache delle pipeline, che ora la usa;
  - `math`: `matrixFromColumns`, al posto di tre cicli uguali;
  - `assets`: `srgbToLinear` e `linearToSrgb` diventano pubbliche, per il colore della finestra "Scene"; `loadGltf` decodifica le sequenze JSON (`\"`, `\u00e8`) nei nomi e nei percorsi delle immagini, che prima restavano com'erano nel file.
- **Le luci della stanza:** una puntiforme da 64 candele (800 lumen) in ognuna delle cinque lampade, colore (1; 0,78; 0,55), e una spot da 900 candele dal soffitto verso il divano, coni a 22° e 38°, che farà l'ombra di M6.3. Le posizioni vengono dai box delle parti di ogni lampada, corrette guardando nove viste.
  - Senza ombre la luce attraversa paralumi, mobili e muri, e i paralumi non si illuminano da dentro. Per quelli servirebbe un materiale che lascia passare la luce, o un po' di emissivo: da riprendere quando ci sarà un pass per le superfici trasparenti.
- **L'adattamento dell'esposizione**, rifatto con le lampade (M5.4 lo chiedeva), con una passeggiata della camera scritta apposta e poi tolta: 3 secondi fermi accanto a `Lamp_05` (EV 5,17), 4 di cammino fino a `Lamp_01` (3,92), sosta e ritorno, 899 frame. Da fermi il valore chiesto non cambia; in cammino quello in uso si muove al massimo di 0,016 EV per frame e non oscilla. Il valore chiesto va da 3,60 a 5,17: 1,6 EV, come senza lampade.
- **Trappole trovate:**
  - nel test della griglia la camera sta a 600 m: a 60 i raggi non erano abbastanza paralleli alla luce, e il riflesso dei metalli lisci non cadeva al centro della sfera;
  - cgltf accetta nei nomi i caratteri di controllo, che JSON vieta: rileggere il file non basta a controllare che sia giusto, e il test guarda anche il testo;
  - una luce verticale non dice da sola il suo yaw: `lightPlacement` lo legge dall'asse X del nodo, altrimenti il cursore della finestra "Scene" salterebbe.
- **Test:** 19 casi nuovi, 229 in tutto.
  - `tests/render/SphereGridTests.cpp`, 3 casi, sulla GPU e su llvmpipe. Dieci pixel per sfera contro la BRDF calcolata sulla CPU a partire dalla sola scena, cioè dal raggio del pixel e dai triangoli della mesh, non dal G-buffer: la differenza massima è lo 0,3% sulla Radeon e l'1,1% su llvmpipe, con una tolleranza del 2%. I riflessi calano con la rugosità in ogni riga; i metalli non hanno luce diffusa.
  - `MeshTests.cpp`: la sfera ha normali e tangenti giuste, è chiusa e rivolta verso fuori.
  - `LightsFileTests.cpp`, `SceneLightsTests.cpp`: il file delle luci si salva e si rilegge uguale, anche con nomi difficili e luci verticali; una luce che non si può scrivere lascia il file di prima.
  - `SceneWindowTests.cpp`: la finestra "Scene" disegnata senza GPU, con i pulsanti premuti dal test. Guardare una luce non la cambia di un bit; aggiungere, spostare, togliere e salvare fanno ciò che dicono.
  - Casi più piccoli per `replaceBinaryFile`, `matrixFromColumns`, i nomi del glTF, `frontView` e `setUpScene`.
- **Mutazioni:** 43 difetti messi uno alla volta, 38 nel codice e 5 negli shader. Ne sfuggivano due: i caratteri di controllo nei nomi salvati e la direzione con "Move to the camera". Ora c'è un controllo per entrambi, e vengono scoperti tutti; i 5 degli shader li trova la griglia di sfere da sola.
- **Misure sulla Radeon 610M:** stanza di prova, `release`, finestra Wayland 1280×720 senza vsync e senza pannello, 1200 frame, mediana. Il portatile andava a batteria: i pass che non sono cambiati costano fino al 10% in più che in M5.4.

  | Luci e impostazioni | "GBuffer" | Occlusione, due pass | "Lighting" | "Exposure" | "Tonemap" | fps |
  | --- | --- | --- | --- | --- | --- | --- |
  | le sei della stanza (default) | 6,0–6,8 ms | 4,7–5,0 ms | 3,0–3,1 ms | 0,19–0,24 ms | 0,25 ms | 57–62 |
  | `--lights 1` | 6,3 ms | 4,7–4,8 ms | 1,34 ms | 0,19–0,21 ms | 0,25 ms | 69 |
  | `--lights 6` | 6,3–6,5 ms | 4,6 ms | 3,3 ms | 0,20–0,22 ms | 0,25 ms | 59–61 |
  | le sei, senza occlusione ambientale | 6,3 ms | – | 3,0 ms | 0,20 ms | 0,25 ms | 88 |
  | le sei, occlusione Alta a mezza risoluzione | 6,2 ms | 3,5 ms | 3,0 ms | 0,22 ms | 0,25 ms | 67 |
  | le sei, immagine 3D al 50% | 4,7 ms | 1,0 ms | 0,77 ms | 0,10 ms | 0,24 ms | 124 |

  - Ogni luce puntiforme in più costa circa 0,4 ms. Il frame intero sta in 16–18 ms, circa la metà dei 33 dell'obiettivo della 610M.
  - La CPU lavora 0,49 ms per frame. La memoria video resta 210,6 MiB.
  - Sulla RTX 4060, provata e misurata in M6.1: "Lighting" con le sei luci 0,13 ms a 1280×720, 0,51 a 2560×1440.
- **Verifica**, sulla Radeon 610M:
  - build `debug`, `profile`, `release` e con ASan e UBSan senza warning;
  - suite verde in tutte e quattro, ogni volta anche su llvmpipe; in `debug` anche con finestre Wayland;
  - sandbox `debug` su Wayland senza messaggi di validation: le sfere, il cubo e la stanza, con le opzioni di M5.4, con `--lights` e con ogni vista. Una scena che non esiste esce con 1, un'opzione sbagliata con 2;
  - "Save lights" premuto nel programma vero: i due file scritti, uguali, e quello del repository identico byte per byte a prima;
  - guardate le immagini della griglia, della stanza da nove viste e della finestra "Scene". Con il mouse la finestra va ancora provata da una persona;
  - **non provata su X11** (come M5.3 e M5.4) né sulla RTX 4060.

229 casi di test nella suite, più 7 che cambiano l'ambiente.

---

## M6 · Frustum culling, disegno di debug, ombra spot, antialiasing e v0.1

Criterio della tappa (ARCHITECTURE.md §6): da un clone pulito si compila e si esplora la stanza: è la **v0.1**. In concreto:

- la stanza con le sue luci e l'ombra di una spot;
- il frustum culling e il disegno di debug;
- l'antialiasing a scelta tra TAA, il default, e MSAA;
- le istruzioni del README verificate su un clone pulito e in un container Fedora vuoto;
- le misure di ogni pass sulle due macchine.

Branch `m6`, come per M5.

> **Il branch `m6` del portatile è superato.** Sulla macchina con la Radeon 610M c'era un `m6` locale, mai pubblicato. Il 15 dicembre 2026 il progetto ha deciso di rifare la tappa da M6.1, e il branch pubblicato è questo. Il 16 dicembre il vecchio è diventato `m6-portatile`, solo locale, e il suo `Docs/ottimizzazioni.md` è stato unito a quello pubblicato (note di lavoro di M6.5).

**Decisioni prese prima di M6**, il 15 dicembre 2026 (ARCHITECTURE.md §8):

- **Disegno di debug nella v0.1** (M6.2), come nel piano del 14 dicembre: serve subito per vedere il frustum del culling, i box delle mesh e il cono della spot che fa ombra.
- **Quale luce fa ombra:** una spot scelta a mano. glTF non ha un'opzione per le ombre, quindi la scelta sta in un campo nostro, `RenderLight::castsShadow`.
  - Finché nessuno la sceglie nella finestra "Scene", nessuna luce fa ombra.
  - Nella v0.1 una sola luce alla volta fa ombra (ARCHITECTURE.md §5).
- **Versione 0.1.0** alla fine della tappa: `project(KayEngine VERSION 0.1.0)`, con la versione scritta nel log e stampata da `--version`. Il tag `v0.1.0` va su `main` dopo l'unione, e va chiesto come l'unione.
- **Antialiasing di default:** la TAA (M6.5), che toglie anche il tremolio dei riflessi. L'MSAA (M6.6) resta l'alternativa per chi preferisce bordi netti senza scie; "nessuno" serve al debug e ai test.

### M6.1 · Volumi e frustum culling

**Stato:** fatto sulla RTX 4060; misure sulla Radeon 610M da fare

**Obiettivo.** Il pass "GBuffer" non disegna le parti delle mesh fuori dall'inquadratura. `math` ha box, sfere, piani e frustum; `assets` calcola il box di ogni mesh e di ogni sua parte.

**Leggi prima:**

- `engine/math/include/kay/math/Math.h`;
- `engine/assets/include/kay/assets/SceneAsset.h` (`SceneMesh`, `MeshPart`);
- `engine/render/src/GBufferPass.cpp` e `GpuAssets.h`;
- `sandbox/src/SceneSetup.cpp` (`sceneBounds`, che oggi calcola da sé i box delle mesh);
- le misure di M4.4: 4,7 ms di geometria nel pass "GBuffer" sulla 610M.

**Decisioni da prendere**, con la raccomandazione:

- **Tipi**, in `kay/math/Bounds.h`:
  - `Aabb`, vuoto alla creazione, con `expand` e `merge`;
  - `transform(Mat4, Aabb)`, con il metodo di Arvo;
  - `Sphere`, `Plane` e `Frustum::fromViewProjection`. Con la Z invertita e il piano lontano all'infinito i piani sono 5: il sesto non esiste.
- **Granularità:** un test per ogni parte di ogni istanza, con il box della parte portato nel mondo, sulla CPU. La stanza ha 64 mesh e 138 parti: pochi test per frame. Il culling sulla GPU arriva con la fase 2.
- **Dove:** in `render`, che ha i box delle mesh in `GpuAssets`. La `RenderView` non cambia.
- **Impostazioni:**
  - `frustumCulling`: acceso di default; spento serve a misurare;
  - `freezeCulling`: tiene il frustum dell'ultimo frame mentre la camera si muove. Con il disegno di debug di M6.2 si guarda il culling dall'esterno.
- **Sandbox:** `sceneBounds` usa i box nuovi.

**Lavoro**

- [x] `math`: `Bounds.h`.
- [x] `assets`: box delle mesh e delle parti in `loadGltf`, `makeCube` e `makeSphere`.
- [x] `render`:
  - i box in `GpuAssets`;
  - il culling nel pass "GBuffer";
  - le statistiche (parti disegnate e scartate);
  - le impostazioni e il pannello.

**Test**

- `tests/math/BoundsTests.cpp`:
  - il box trasformato contiene gli otto spigoli trasformati, ed è il più piccolo box che li contiene;
  - i piani di una proiezione nota: punti dentro e fuori, anche lontanissimi davanti alla camera;
  - un confronto con box casuali contro il test esatto sugli spigoli: il frustum non scarta mai un box visibile.
- `tests/assets`: i box del cubo, della sfera e delle parti della scena di prova.
- `tests/render`:
  - le istanze fuori dal frustum non si disegnano (`drawCount`);
  - con `freezeCulling` il conteggio non cambia mentre la camera gira.

**Fatto quando:**

- test verdi;
- nella stanza il pass "GBuffer" costa meno, misurato sulle due macchine dalla vista iniziale e guardando una parete;
- il culling costa meno di 0,1 ms di CPU.

**Documenti:**

- schede `math.md`, `assets.md`, `render.md` e `sandbox.md`;
- ARCHITECTURE.md §9.

**Commit:** `M6.1: volumi e frustum culling`

**Note di lavoro**

Fatta il 15 dicembre 2026, sul branch `m6`, sulla macchina con la RTX 4060.

- **Decisioni prese:** le raccomandazioni del piano, con questi dettagli.
  - `render::FrameGeometry` (`kay/render/FrameGeometry.h`) prepara una volta per frame le parti delle mesh: pipeline, istanza e box nel mondo. `partsInside(frustum, visible)` sceglie quelle da disegnare. La shadow map di M6.3 la riuserà con il frustum della luce.
  - Una parte con il box vuoto si disegna sempre: meglio un disegno di troppo che un oggetto sparito.
  - `Renderer::culledCount`, `cullingMilliseconds` e `skippedInstances` danno le statistiche al pannello e al log.
- **Fuori dal piano**, perché serviva alle misure: `--camera X,Y,Z[,YAW,PITCH]` e `--no-culling` nella sandbox; con `--capture` lo sfondo resta fermo, così due catture uguali sono uguali byte per byte.
- **Misure sulla RTX 4060:** stanza di prova, `release`, senza vsync e senza pannello, 1200 frame, mediana più bassa di tre prove, "GBuffer" senza e con il culling:

  | Vista | Parti disegnate | 1280×720 | 2560×1440 |
  | --- | --- | --- | --- |
  | iniziale, verso il divano | 56 su 140 | 0,336 → 0,179 ms (−47%) | 0,636 → 0,497 ms (−22%) |
  | una parete | 22 su 140 | 0,322 → 0,117 ms (−64%) | 0,582 → 0,426 ms (−27%) |
  | dall'angolo, quasi tutta la stanza | 115 su 140 | 0,403 → 0,387 ms (−4%) | 0,870 → 0,853 ms (−2%) |

  - Il culling costa 0,008–0,010 ms di CPU, 0,006–0,007 dei quali servono comunque a preparare le parti. La registrazione di "GBuffer" scende da 0,033 ms (140 parti) a 0,019 (22).
  - Un secondo test sugli assi del box non serve: su 300 camere a caso toglierebbe 0,2 parti su 42.
  - **Sulla Radeon 610M**, misurato il 16 dicembre 2026 (note di lavoro di M6.5): "GBuffer" scende da 6,05–6,38 a 3,25–3,49 ms dalla vista iniziale (−46%), da 5,75–5,99 a 2,23–2,31 dalla parete (−61%) e da 8,01–8,05 a 7,59–7,66 dall'angolo (−5%). Il frame della GPU scende da 14,3–14,9 a 11,2–11,7 ms dalla vista iniziale e da 14,7–15,1 a 10,4–10,5 dalla parete. Il culling costa 0,035–0,044 ms di CPU.
- **Ottimizzazioni:** su richiesta del progetto quelle possibili sono in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md), con costi e soluzioni. Nessuna, tranne il culling, è applicata.
- **Trappola trovata:** le misure in una sessione virtuale grande quanto la finestra erano a 2560×1412, per la barra del titolo di KWin. Lo schermo virtuale deve essere più grande.
- **Test:** 12 casi nuovi. Le catture della stanza da 9 viste, con e senza culling, sono uguali. 13 difetti messi apposta nel codice, tutti scoperti.
- **Resta da fare a mano:** le caselle "Frustum culling" e "Freeze its view" del pannello, con il mouse.

241 casi di test nella suite, più 7 che cambiano l'ambiente.

### M6.2 · Disegno di debug

**Stato:** fatto

**Obiettivo.** Linee, box, sfere, frustum, frecce e coni disegnati sopra l'immagine 3D, nascosti dalla geometria che sta davanti. Si chiamano da qualunque punto del programma e restano per un frame o per qualche secondo.

**Leggi prima:**

- M6.1;
- `engine/render/src/ImGuiRenderer.cpp`: vertici in un buffer `Upload` per frame;
- `engine/rhi/include/kay/rhi/Pipeline.h`: `Topology::LineList` esiste già, come `depthTest` e `depthWrite` separati;
- `shaders/tonemap.slang` (M5.4).

**Decisioni da prendere**, con la raccomandazione:

- **`render::DebugDraw`:** un oggetto del programma, passato a chi disegna, senza stato globale.
  - Raccoglie i segmenti, con colore e durata.
  - `addFrame` del `Renderer` li disegna e scarta quelli scaduti.
  - Un mutex lo rende già sicuro per i lavori di M7.
- **Il pass "DebugDraw":**
  - linee di 1 pixel: Vulkan non garantisce le linee più larghe;
  - test di profondità senza scrittura, contro la profondità della scena;
  - disegna in un'immagine `Rgba8` grande come l'immagine 3D, che il pass "Tonemap" sovrappone dopo il tonemapping: così i colori restano quelli chiesti, senza esposizione;
  - il pass e la sua immagine esistono solo nei frame che hanno qualcosa da disegnare.
- **Etichette di testo:** si disegnano con ImGui, nella lista di disegno in primo piano, alla posizione proiettata del punto. Solo con l'interfaccia visibile.
- **Cosa disegna la sandbox**, scelto nella sezione "Debug" del pannello:
  - i box delle istanze;
  - il frustum fermato con `freezeCulling` (M6.1);
  - le luci: sfera del raggio, cono delle spot, freccia delle direzionali.

**Lavoro**

- [x] `render`: `DebugDraw` e il pass, shader `shaders/debug_draw.slang`.
- [x] Il pass "Tonemap" sovrappone l'immagine del disegno di debug.
- [x] Sandbox: sezione "Debug" del pannello.

**Test**

- Sulla CPU:
  - il numero dei vertici di ogni forma;
  - la durata: un segmento di 2 secondi sparisce dopo 2 secondi del tempo dato al `DebugDraw`;
  - lo svuotamento dopo il frame.
- Sulla GPU:
  - una linea orizzontale accende i pixel attesi in un'immagine del test;
  - dietro una profondità più vicina la linea non si vede.

**Fatto quando:**

- test verdi;
- nella sandbox box, frustum e luci si vedono e si spengono;
- il costo del pass è misurato.

**Documenti:**

- schede `render.md`, `shader.md`, `sandbox.md` e `prototipazione.md` (il disegno di debug ora c'è);
- ARCHITECTURE.md §9.

**Commit:** `M6.2: disegno di debug`

**Note di lavoro**

Fatta il 15 dicembre 2026, sul branch `m6`, sulla macchina con la RTX 4060.

- **Decisioni prese:** le raccomandazioni del piano, con questi dettagli.
  - `render::DebugDraw` (`kay/render/DebugDraw.h`): `line`, `box` (anche portato da una matrice), `sphere`, `cone`, `arrow`, `frustum`, `label`, `clear`. La durata è in secondi, 0 vale un frame; il tempo lo dà `RenderView::deltaSeconds` attraverso `beginFrame`, che `Renderer::addFrame` chiama. Al massimo 262.144 linee e 4096 etichette, con un avviso ogni volta che il limite si raggiunge.
  - `render::DebugDrawPass`: le linee vanno in un buffer del frame e si disegnano come `LineList` in un'immagine `Rgba8Srgb` pulita a nero trasparente, con la profondità del G-buffer in sola lettura. `TonemapParams::overlay` la sovrappone dopo la curva e il dithering. Il pass "DebugDraw" si spegne dal pannello.
  - `Renderer::addFrame` prende un `DebugDraw*` facoltativo; `Renderer::cullingClipFromWorld()` dà la matrice del frustum del culling, per disegnarlo.
  - Le linee sono avvicinate alla camera dello 0,2% della distanza (`kTowardCamera` in `debug_draw.slang`): senza, una linea appoggiata a una superficie ne resta nascosta a metà.
  - Nella sandbox, `sandbox/src/DebugShapes.h`: la sezione "Debug" del pannello e l'opzione `--debug-draw`.
- **Cambiato rispetto al piano:**
  - **le etichette stanno nella lista di disegno dello sfondo** di ImGui, non in quella in primo piano: così le finestre dell'interfaccia le coprono, invece di esserne coperte;
  - **i box sono quelli delle parti, non delle istanze**, cioè quelli che il culling confronta, verdi se la parte si disegna e rossi se il culling la lascia fuori;
  - le luci hanno anche una piccola sfera dove stanno e il loro nome, e prendono il colore della loro luce.
- **Fuori dal piano:**
  - `FrameUploadBuffer` (privato di `render`): il buffer `Upload` che cresce, uno per frame in volo. Lo usano il pass "DebugDraw", `FrameGeometry` e `ImGuiRenderer`, che prima avevano ognuno la stessa copia del codice;
  - `kNoTexture` passa da `common/gbuffer.slang` a `common/bindless.slang`, perché ora serve anche a `tonemap.slang`;
  - nella sandbox, `renderLight` (`SceneView.h`), che porta una luce della scena nella `RenderView`, ora usato anche dalle forme delle luci.
- **Misure sulla RTX 4060:** stanza di prova, `release`, senza vsync e senza pannello, 1200 frame, mediana di due prove, con `--debug-draw boxes,lights` (circa 2300 linee):

  | | 1280×720 | 2560×1440 |
  | --- | --- | --- |
  | "DebugDraw", GPU | 0,006–0,007 ms | 0,009–0,011 ms |
  | "Tonemap", in più | 0,002 ms | 0,011–0,014 ms |
  | CPU del frame, in più | 0,08–0,10 ms | 0,08–0,11 ms |

  - La CPU in più è quasi tutta delle forme che la sandbox calcola a ogni frame. Memoria video: 3,9 MiB in più a 1280×720, solo con delle linee.
  - **Sulla Radeon 610M**, il 16 dicembre 2026 a 1280×720, dalla vista iniziale: "DebugDraw" 0,058–0,068 ms, "Tonemap" 0,16–0,22 ms in più per la sovrapposizione, CPU del frame 0,13–0,16 ms in più, memoria video 3,9 MiB in più.
- **Test:** 13 casi nuovi.
  - `tests/render/DebugDrawTests.cpp`, 8 casi senza GPU: le linee di ogni forma, gli spigoli del box portato da una matrice, le misure di sfera e cono, gli angoli del frustum, la durata, il limite, più thread insieme, le etichette disegnate da ImGui.
  - `RendererTests.cpp`, 2 casi sulla GPU: una linea davanti al cubo lo copre con il suo colore esatto, una dietro è nascosta dove c'è il cubo e si vede sullo sfondo, una appoggiata alla faccia del cubo si vede; il pass c'è solo con delle linee, e spento il frame è identico byte per byte a quello senza.
  - `tests/sandbox/DebugShapesTests.cpp`, 3 casi: la lista di `--debug-draw`, le forme e i nomi delle luci, i colori dei box secondo il frustum.
- **Verifica:**
  - build `debug`, `profile` e `release` senza warning;
  - `ctest` verde in ogni preset, con finestre `offscreen` e su llvmpipe; in `debug` anche con finestre Wayland, in una sessione virtuale di KWin (con `VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1`: "Problemi noti" in ARCHITECTURE.md §9), e con ASan e UBSan;
  - sandbox `debug` senza messaggi di validation sulla RTX 4060, in una sessione virtuale: la stanza con `--debug-draw all` e con `boxes,lights`, il cubo con `--debug-draw all`; su llvmpipe senza display, il cubo con `--debug-draw all`;
  - `--debug-draw` con una parola sconosciuta esce con codice 2;
  - nelle catture i box delle parti sono verdi e spariscono dietro i mobili, si vedono il cono della spot e i segni delle lampade, e il cubo ha gli spigoli del suo box.
- **Resta da fare a mano:** la sezione "Debug" del pannello con il mouse, e il frustum fermato visto da fuori ("Freeze its view" e poi "Frustum of the culling").

254 casi di test nella suite, più 7 che cambiano l'ambiente.

### M6.3 · Ombra della luce spot

**Stato:** fatto

**Obiettivo.** Il pass "Shadow" disegna la profondità della scena, vista dalla spot che fa ombra, in una shadow map. Il pass "Lighting" la usa con un filtro PCF. Risoluzione, filtro e bias si regolano nel pannello.

**Leggi prima:**

- M6.1: `FrameGeometry::partsInside`, con il frustum della luce, dà le parti da disegnare nella shadow map, già divise per `PartVariant`;
- M5.2: `brdf.slang` e `lighting.slang`;
- `engine/rhi/include/kay/rhi/Bindless.h` (i quattro sampler fissi) e `engine/rhi/src/DeviceTexture.cpp`;
- `GBufferPass.cpp`, con le sei varianti delle pipeline;
- ARCHITECTURE.md §5, pass 1: `D32`, 2048 × 2048.

**Decisioni già prese:** una sola spot, shadow map `D32` 2048 × 2048 (ARCHITECTURE.md §5). La spot si sceglie a mano nella finestra "Scene", e finché nessuno la sceglie nessuna luce fa ombra (§8, 15 dicembre 2026).

**Decisioni da prendere**, con la raccomandazione:

- **Proiezione della luce:** prospettica, con l'angolo del cono esterno più un margine, la Z invertita e il piano lontano all'infinito, come la camera.
- **Confronto in hardware:** un nuovo sampler di confronto tra quelli fissi del set bindless, con `GREATER_OR_EQUAL` per la Z invertita. Così ogni campione filtra già 2 × 2 texel.
- **Filtro:** PCF a 3 × 3 campioni (default), oppure a 1 campione, più economico, per la 610M. Si sceglie nelle impostazioni.
- **Contro l'acne:**
  - bias di profondità costante e proporzionale alla pendenza, nella pipeline, con il segno invertito per la Z invertita. `rhi` oggi non ha il bias: va aggiunto alla descrizione delle pipeline;
  - un offset lungo la normale nel pass "Lighting";
  - tutti regolabili nel pannello.
- **Materiali:**
  - quelli con l'alpha mask fanno ombra rispettando la maschera;
  - quelli a doppia faccia si disegnano senza culling;
  - gli altri con il culling delle facce dietro.
- **Impostazioni:** interruttore "Shadow", risoluzione (512, 1024 o 2048), filtro e bias. Con l'ombra spenta la luce illumina senza ombra.
- **Vista di debug:** la shadow map in grigio, tra le viste del G-buffer ("Shadow map").
- **Ricordare la scelta:** "Save lights" scrive quale luce fa ombra nel `.lights.gltf`, in `extras`, il posto che glTF lascia ai dati dei programmi. Così la scelta fatta a mano una volta vale anche al prossimo avvio.
- **Per le misure e le catture**, dove nessuno può premere un pulsante: un'opzione `--shadow NOME`, che sceglie la luce con quel nome.

**Lavoro**

- [x] `rhi`: il sampler di confronto e il bias di profondità.
- [x] `render`:
  - il pass "Shadow", con lo shader `shaders/shadow.slang`;
  - l'ombra nel pass "Lighting";
  - `RenderLight::castsShadow`;
  - le impostazioni e la vista di debug.
- [x] Sandbox: la scelta a mano della luce che fa ombra, nella finestra "Scene"; il suo frustum nel disegno di debug.

**Test**, sulla GPU, con una scena del test: un pavimento, un cubo sospeso e una spot dall'alto.

- Il pixel sotto il centro del cubo è in ombra (riceve solo la luce ambiente); uno lontano non lo è.
- Il bordo dell'ombra cade dove lo prevede la geometria, entro 2 pixel.
- Niente acne: con la luce a 60° dalla normale, i pixel illuminati del pavimento valgono quanto con l'ombra spenta, entro l'1%.
- Con l'interruttore spento nessun pixel è in ombra.

**Fatto quando:**

- test verdi;
- nella stanza la spot fa ombra senza acne e senza ombre staccate dagli oggetti (peter panning) visibili;
- il costo di "Shadow" e del filtro è misurato sulle due macchine, alle tre risoluzioni.

**Documenti:**

- schede `render.md`, `rhi.md`, `shader.md` e `sandbox.md`;
- ARCHITECTURE.md §5 (pass 1 fatto), §8 e §9.

**Commit:** `M6.3: ombra della luce spot`

**Note di lavoro**

Fatta il 15 e 16 dicembre 2026, sul branch `m6`, sulla macchina con la RTX 4060.

- **Decisioni prese:** le raccomandazioni del piano, con questi dettagli.
  - La camera della luce (`render::shadowCamera`): mezzo angolo pari al cono esterno più 0,02 rad, tra 0,02 rad e 80° (`kMaxShadowHalfAngle`); il vettore "su" è (0, 1, 0), oppure (1, 0, 0) se la luce guarda quasi in verticale; il piano vicino è a 5 cm (`kShadowNearPlane`).
  - Il sampler di confronto sta al binding 3 del set bindless (`kBindlessComparisonSamplersBinding`), non tra i sampler fissi del binding 1: Slang rifiuta due dichiarazioni sullo stesso binding (E39001). Fuori dalla texture vale profondità 0, quindi lì il punto è illuminato.
  - Il bias è uno stato dinamico: `GraphicsPipelineDesc::depthBias` e `CommandList::setDepthBias(costante, pendenza)`. Un assert controlla che sia stato dato prima di disegnare; legare una pipeline senza bias lo dimentica, come in Vulkan.
  - Default: shadow map 2048, PCF 3 × 3, bias costante 2000, bias sulla pendenza 2, offset lungo la normale 1,5 texel. Con tutti e tre a zero il test dell'acne fallisce su ogni pixel illuminato.
  - L'offset lungo la normale si conta in texel della shadow map alla distanza del punto dalla luce, lungo il suo asse: lo stesso valore funziona vicino e lontano.
  - Una sola luce: la prima spot con `castsShadow` tra le 32 che "Lighting" usa. La sandbox ne tiene accesa al massimo una (`chooseShadowLight`).
  - "Shadow" c'è solo se "Lighting" è acceso o la vista è "Shadow map".
- **Cambiato rispetto al piano:**
  - **"Shadow" gira dopo "GBuffer"**, non prima come nella tabella di ARCHITECTURE.md §5. Il risultato è lo stesso, e così `FrameGeometry::update` prepara le parti una volta sola per i due pass. Anche nel pannello "Shadow" viene dopo "GBuffer".
  - `castsShadow` sta in `assets::Light`, e `loadGltf` lo legge dagli `extras` di qualsiasi glTF, non solo dai file delle luci.
- **Fuori dal piano:**
  - `shaders/common/mesh.slang`: `Vertex` e `Instance` escono da `gbuffer.slang`, perché servono anche a `shadow.slang`;
  - `--shadow-map LATO[-single]`, per misurare risoluzioni e filtri da riga di comando;
  - il numero delle parti della shadow map nel pannello ("Shadow map parts") e nel log di `--frames` (`Renderer::shadowDrawCount`).
- **Misure sulla RTX 4060:** stanza di prova, `release`, senza vsync e senza pannello, 1200 frame, mediana di due prove, `--shadow "Ceiling spot"`, con la camera rivolta alla zona che la spot illumina (`--camera 1.5,1.6,2.0,41,-12`):

  | | 1280×720 | 2560×1440 |
  | --- | --- | --- |
  | "Shadow" a 2048 | 0,186 ms | 0,198–0,199 ms |
  | "Shadow" a 1024 | 0,118–0,119 ms | |
  | "Shadow" a 512 | 0,108 ms | |
  | "Lighting" senza ombra | 0,130–0,131 ms | 0,525–0,526 ms |
  | "Lighting", PCF 3 × 3 | 0,133 ms | 0,532–0,538 ms |
  | "Lighting", un confronto | 0,132 ms | 0,528–0,530 ms |
  | GPU del frame, senza e con l'ombra a 2048 | 0,55 e 0,74 ms | 2,03 e 2,24 ms |

  - Il pass disegna 36 parti delle 140 della stanza; la sua CPU vale 0,009–0,010 ms. Memoria video in più: 16 MiB a 2048, 4 a 1024, 1 a 512.
  - **Sulla Radeon 610M**, il 16 dicembre 2026 a 1280×720, dalla stessa camera, con `--aa none`: "Shadow" 2,64–2,79 ms a 2048, 1,38–1,45 a 1024 e 1,02–1,05 a 512; "Lighting" 3,00–3,05 ms senza ombra, 3,33–3,39 con il PCF 3 × 3 a 2048, 3,03–3,15 con un confronto a 2048, 3,02–3,13 con il PCF a 1024 o a 512; frame della GPU da 11,7–12,0 ms senza ombra a 15,1–15,5 con la mappa a 2048 e a 13,5–13,6 con quella a 1024. La CPU del pass vale 0,018–0,019 ms. Lì pesa la risoluzione più della geometria.
- **Test:** 9 casi nuovi.
  - `tests/rhi/DrawTests.cpp`, 2 casi: `setDepthBias` sposta la profondità scritta; il sampler di confronto dà la parte dei texel in cui il punto è illuminato.
  - `tests/render/ShadowTests.cpp`, 4 casi sulla GPU, con un pavimento, un cubo sospeso e una spot dall'alto: il pavimento sotto il cubo è in ombra e i bordi cadono dove dice la geometria, entro 2 pixel, con i due filtri; niente acne con la luce a 60° dalla normale; con il pass spento, senza luce scelta o con una puntiforme nessun pixel è in ombra; la vista "Shadow map" mostra la distanza giusta.
  - `tests/assets/LightsFileTests.cpp`, 1 caso: `castsShadow` letto dagli `extras`, con spazi diversi, falso, sotto un'altra chiave e senza `extras`. In più il flag fa il giro di `saveLights` e `loadGltf` e compare nel testo atteso.
  - `tests/sandbox/SceneLightsTests.cpp`, 1 caso: `chooseShadowLight` per nome e per handle, solo con le spot, una luce alla volta.
  - `tests/sandbox/DebugShapesTests.cpp`, 1 caso: il frustum giallo della shadow map insieme alle luci.
- **Verifica:**
  - build `debug`, `profile` e `release` senza warning;
  - `ctest` verde in ogni preset, con finestre `offscreen` e su llvmpipe; in `debug` anche con finestre Wayland, in una sessione virtuale di KWin (con `VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1`), e con ASan e UBSan;
  - sandbox `debug` senza messaggi di validation sulla RTX 4060, in una sessione virtuale: la stanza con `--shadow "Ceiling spot"` nella vista finale, con `--view shadow-map` e con `--debug-draw lights`; su llvmpipe la stanza con `--shadow "Ceiling spot" --debug-draw all`;
  - `--shadow` con un nome che la scena non ha esce con codice 1, con un nome vuoto con codice 2; `--shadow-map` con un lato sbagliato esce con codice 2;
  - nelle catture le sedie, il tavolino, il divano e il lampadario fanno ombra sul tappeto, senza acne e con le ombre attaccate alle gambe degli oggetti; la differenza con l'ombra spenta sta solo dentro il cono della spot; la vista "Shadow map" mostra la stanza vista dalla spot; il frustum giallo racchiude il cono.
- **Resta da fare a mano:** la sezione "Shadow" del pannello e la casella "Casts the shadow" della finestra "Scene", con il mouse; poi "Save lights" e un nuovo avvio, che deve partire con la stessa luce.

263 casi di test nella suite, più 7 che cambiano l'ambiente.

### M6.4 · Jitter e velocity buffer

**Stato:** fatto

**Obiettivo.** Ogni pixel sa di quanto si è mosso sullo schermo dall'ultimo frame, per la camera e per l'oggetto. La proiezione si sposta di una frazione di pixel a ogni frame (*jitter*). Sono gli ingressi della TAA (M6.5), e più avanti degli upscaler (M17) e del motion blur (M33.2).

**Leggi prima:**

- il pass "GBuffer" (`GBufferPass.cpp`, `gbuffer.slang`) e le costanti del frame (M5.1);
- `RenderView.h` (istanze e camera) e `sandbox/src/SceneView.cpp`;
- `engine/math/include/kay/math/Math.h`: la proiezione con la Z invertita.

**Decisioni da prendere**, con la raccomandazione:

- **Trasformazioni precedenti:**
  - la `RenderView` porta, per ogni istanza, anche la matrice del mondo del frame prima, e per la camera vista e proiezione del frame prima;
  - le fornisce chi copia la scena, che sa cosa si è mosso: `render` non tiene memoria della scena tra i frame;
  - da M10.2 la copia usa le trasformazioni interpolate del passo fisso.
- **Target:** `velocity`, `Rg16Float` (il formato c'è già in `rhi`, da M5.3): lo spostamento in coordinate dello schermo (da 0 a 1), scritto dal pass "GBuffer" come target in più.
- **Jitter:**
  - la sequenza di Halton (2, 3), di 8 campioni, nella matrice di proiezione delle costanti del frame;
  - la velocity si calcola con le matrici senza jitter, così un'immagine ferma ha velocity zero.
- **Quando c'è:** velocity e jitter si calcolano solo quando qualcuno li usa. La velocity serve alla vista "Velocity" e alla TAA, il jitter solo alla TAA, quindi in questa sotto-tappa lo accendono solo i test. Senza, il pass "GBuffer" usa le varianti delle pipeline senza velocity, e l'immagine resta quella di prima.
- **Viste e disegno di debug:** con una vista del G-buffer accesa il jitter si spegne, così la vista resta ferma. Il disegno di debug usa le matrici senza jitter.
- **Oggetti senza velocity** (trasparenti di M9.4, particelle): la TAA li tratterà a parte, quando arrivano.

**Lavoro**

- [x] `RenderView`: le trasformazioni precedenti delle istanze e della camera; `SceneView.cpp` le copia.
- [x] `render`: il target `velocity` nel pass "GBuffer", il jitter nelle costanti del frame, la vista di debug "Velocity" (`--view velocity`).

**Test**

- Camera e scena ferme: velocity zero, anche con il jitter acceso.
- Movimento noto della camera: la velocity coincide, entro una tolleranza, con quella calcolata sulla CPU.
- Un oggetto che si muove ha la sua velocity; lo sfondo fermo no.
- Il jitter: gli 8 valori di Halton (2, 3), centrati sul pixel, spostano la proiezione della frazione di pixel attesa.

**Fatto quando:** la vista "Velocity" è corretta nella stanza mentre la camera si muove; il costo in più del pass "GBuffer" è misurato sulle due macchine.

**Documenti:**

- schede `render.md` (velocity, jitter, vista), `shader.md` e `sandbox.md`;
- ARCHITECTURE.md §5 (target `velocity`) e §9.

**Commit:** `M6.4: jitter e velocity buffer`

**Note di lavoro**

Fatta il 16 dicembre 2026, sul branch `m6`, sulla macchina con la RTX 4060.

- **Decisioni prese:** le raccomandazioni del piano, con questi dettagli.
  - Il jitter (`render::jitterOffset`) è il punto `frameNumber % 8 + 1` delle sequenze di Halton in base 2 e 3 (`math::halton`), meno 0,5: in pixel, x a destra e y in basso; il primo è (0, -1/6). `jitterProjection` lo applica come una traslazione in NDC dopo la proiezione, così sposta allo stesso modo i punti a ogni profondità.
  - Le costanti del frame (548 byte) portano la proiezione spostata in `clipFromView`, `clipFromWorld` e nelle loro inverse, e a parte `unjitteredClipFromWorld`, `previousClipFromWorld` e `jitter`. Il disegno di debug usa `unjitteredClipFromWorld`.
  - Il frame prima arriva come una sola matrice per la camera, `RenderCamera::previousClipFromWorld` (proiezione × vista, senza jitter; `nullopt` vuol dire camera ferma), invece di vista e proiezione separate: alla velocity basta il prodotto. Per le istanze, `RenderInstance::previousWorld` (`nullopt`: come `world`), copiato in `GpuInstance::previousWorldFromObject` (164 byte).
  - La velocity è in uv, adesso meno prima: il punto stava a uv − velocity. Vale 2 dove il frame prima il punto stava dietro la camera (w ≤ 1e-6), così la TAA scarterà la storia, e 0 dove non si disegna nulla.
  - Si calcola con `RenderSettings::jitter` (spento di default: lo accenderà la TAA) o per la vista "Velocity", con le sei pipeline in più `vsMainVelocity` / `psMain[Masked]Velocity`. Il jitter si spegne mentre una vista del G-buffer è mostrata.
  - La vista "Velocity" mostra i pixel per frame in rosso (x) e verde (y) attorno al grigio medio, pieni a 8 pixel (`kVelocityViewPixels`).
- **Cambiato rispetto al piano:**
  - `rhi::kMaxColorTargets` sale da 4 a 8: con la velocity il G-buffer ha 5 target di colore. `Device` scarta le GPU con meno di 8 target (`maxColorAttachments`, `maxFragmentOutputAttachments`); le GPU minime ne hanno 8.
  - `RenderInstance` ha un costruttore, `{mesh, world}` o `{mesh, world, previousWorld}`: con il campo in più, `RenderInstance{mesh, world}` diventava un inizializzatore parziale, che GCC 16 segnala.
  - La scena ricorda la trasformazione del frame prima (`scene::Scene::previousWorldTransform`): `updateTransforms` la salva prima di ricalcolare.
- **Fuori dal piano:**
  - `--camera-move X,Y,Z[,YAW]`: sposta e gira la camera di un passo fisso a ogni frame, per controllare la vista "Velocity" nella stanza con la camera in movimento, e domani le scie della TAA (M6.5);
  - la guida e il messaggio d'errore di `--view` elencano anche `shadow-map`, dimenticata in M6.3;
  - `math::halton` calcola in double e resta sotto 1 anche per indici enormi.
- **Misure sulla RTX 4060:** stanza di prova, `release`, senza vsync e senza pannello, 1200 frame, mediana di due prove, `--camera 1.5,1.6,2.0,41,-12`: il pass "GBuffer" con la velocity (`--view velocity`) e senza (`--view depth`).

  | | 1280×720 | 2560×1440 |
  | --- | --- | --- |
  | "GBuffer" senza velocity | 0,228–0,230 ms | 0,515–0,517 ms |
  | "GBuffer" con la velocity | 0,268–0,269 ms | 0,620 ms |
  | In più | +0,04 ms (+17%) | +0,10 ms (+20%) |
  | Memoria video in più | 3,7 MiB | 15 MiB |

  - La CPU del pass non cambia (0,025 ms). Senza jitter e senza la vista "Velocity" il pass costa come in M6.3.
  - **Sulla Radeon 610M**, il 16 dicembre 2026 a 1280×720: "GBuffer" 3,69–3,80 ms senza velocity e 4,27–4,36 con (+0,57 ms, +15%), con 3,8 MiB di memoria video in più.
- **Test:** 9 casi nuovi.
  - `tests/render/VelocityTests.cpp`, 6 casi: gli 8 punti del jitter, diversi, dentro il pixel, che si ripetono; `jitterProjection` sposta i punti a tre profondità del numero di pixel chiesto, senza cambiarne la profondità. Sulla GPU, con il `Renderer` e un pavimento con un cubo sospeso: con camera e scena ferme e il jitter acceso la velocity è 0 in ogni pixel per 3 frame, mentre il jitter cambia; senza jitter, o con un'altra vista, non c'è; con la camera spostata la velocity di oltre 1000 pixel del pavimento coincide con quella calcolata sulla CPU per il centro del pixel, entro il 2%; un cubo spostato di 0,2 m ha la sua velocity sulla faccia di sopra e il pavimento 0; la vista "Velocity" mostra grigio medio il pavimento, più rosso il cubo, nero lo sfondo, senza jitter.
  - `tests/render/RendererTests.cpp`: il test del layout delle costanti del frame legge sulla GPU anche le due matrici nuove e il jitter, con e senza jitter.
  - `tests/math/MathTests.cpp`, 1 caso: `halton` nelle basi 2 e 3.
  - `tests/scene/SceneTests.cpp`, 1 caso: `previousWorldTransform` di un nodo nuovo, di un figlio il cui genitore si è mosso e di un nodo creato dopo.
  - `tests/sandbox/SceneViewTests.cpp`, 1 caso: `fillRenderView` copia la trasformazione del frame prima.
- **Verifica:**
  - build `debug`, `profile` e `release` senza warning;
  - `ctest` verde in ogni preset, con finestre `offscreen` e su llvmpipe; in `debug` anche con finestre Wayland, in una sessione virtuale di KWin (con `VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1`), e con ASan e UBSan, senza segnalazioni;
  - sandbox `debug` senza messaggi di validation sulla RTX 4060, in una sessione virtuale: la stanza con `--shadow "Ceiling spot"`, con `--view velocity` a camera ferma e con `--camera-move`, che con `--frames 30` finisce ogni volta nello stesso punto;
  - la cattura della stanza con `--shadow "Ceiling spot"` è identica byte per byte a quella di M6.3: senza jitter l'immagine non cambia;
  - con `--view velocity` e la camera ferma tutta la stanza è grigio medio (128, 128, 128); con `--camera-move 0,0,0,0.2` il centro dell'immagine vale rosso 162, cioè 2,2 pixel per frame, quanto dà il calcolo per una rotazione di 0,2° con la camera inclinata di 12°; con `--camera-move 0.01,0,0` gli oggetti vicini si muovono più di quelli lontani.
- **Resta da fare a mano:** la vista "Velocity" scelta dal pannello mentre la camera si muove con mouse e tastiera.

272 casi di test nella suite, più 7 che cambiano l'ambiente.

### M6.5 · TAA

**Stato:** fatto

**Obiettivo.** Il pass "TAA" fonde il frame corrente con la storia riproiettata: toglie le seghettature dei bordi e il tremolio dei riflessi. È il primo antialiasing dell'engine e quello di default. Nasce il selettore dell'antialiasing, che le tecniche successive riempiono man mano.

**Leggi prima:**

- M6.4: velocity e jitter;
- M5.4: il pass "Tonemap" e il buffer dell'esposizione, che resta tra un frame e l'altro;
- la scheda [render](Docs/Moduli/render.md): `importTexture`, per le texture che restano tra i frame;
- Karis, *High Quality Temporal Supersampling* (SIGGRAPH 2014); Salvi, *An Excursion in Temporal Supersampling* (GDC 2016).

**Decisioni già prese** (14 dicembre 2026, nella tabella delle decisioni): il renderer offrirà tutte le tecniche di antialiasing, ognuna nel selettore quando arriva. Prima la TAA e l'MSAA (M6.6), poi FXAA, SMAA e SSAA (M16).

**Decisioni da prendere**, con la raccomandazione:

- **Selettore:** `RenderSettings::antiAliasing`, con i valori `None` e `Taa`.
  - M6.6 aggiunge `Msaa`, M16.1 e M16.2 aggiungono `Fxaa` e `Smaa`.
  - L'SSAA (M16.3) non è un valore del selettore: è la scala della risoluzione oltre il 100%, e si combina con gli altri.
  - Il pannello ha una scelta "Antialiasing"; la sandbox ha `--aa none|taa`.
- **Default:** la TAA. "Nessuno" serve al debug e ai test che confrontano pixel esatti.
- **Dove:** in HDR lineare, dopo "Lighting" e prima di "Exposure" e "Tonemap". I campioni si pesano con l'inverso della luminanza (Karis 2014), presa con l'esposizione del frame prima, così le luci forti non lasciano aloni.
- **Storia:**
  - due immagini `Rgba16Float` che restano tra i frame (`importTexture`): una si legge, l'altra si scrive, e a ogni frame si scambiano;
  - riproiezione con la velocity del pixel più vicino alla camera in un intorno 3 × 3 (Karis 2014), così i bordi degli oggetti seguono il loro movimento;
  - lettura con un filtro di Catmull-Rom in 5 letture bilineari, contro la sfocatura;
  - la storia si limita alla varianza dei vicini nello spazio YCoCg (*variance clipping*, Salvi 2016);
  - il frame corrente pesa circa 0,1.
- **Storia da buttare:** al primo frame, a ogni ridimensionamento o cambio di scala, a un taglio di camera (segnalato dalla `RenderView`), al cambio di scena e quando la TAA si riaccende.
- **Nitidezza:** un filtro leggero dopo la TAA, regolabile, che recupera il dettaglio perso nella fusione.
- **Bias delle mipmap:** negativo solo quando la TAA sale di risoluzione (M16.4): log2 del rapporto tra la risoluzione dell'immagine 3D e quella dello schermo. A risoluzione piena vale 0.
- **Spenta:** niente jitter né velocity, e l'immagine torna quella di prima, pixel per pixel.

**Lavoro**

- [x] `shaders/taa.slang` e il pass "TAA" nel `Renderer`, con la sua storia.
- [x] `RenderSettings`: `antiAliasing` e nitidezza; la scelta nel pannello; `--aa` nella sandbox.
- [x] Il segnale del taglio di camera nella `RenderView`.

**Test**

- Una scena del test ferma converge, dopo 32 frame, a un riferimento con 64 campioni per pixel (64 frame con il jitter, mediati senza TAA), entro una soglia.
- Un oggetto che si muove su uno sfondo fermo non lascia scie oltre una soglia.
- Con la TAA spenta l'immagine coincide, byte per byte, con quella senza il pass.
- Ridimensionare e cambiare scala buttano la storia, senza messaggi di validation.

**Fatto quando:**

- nella stanza non ci sono seghettature né tremolii con la camera ferma, né scie visibili con la camera in movimento;
- il costo di "TAA" è nel pannello, misurato sulle due macchine.

**Documenti:**

- schede `render.md` (TAA e selettore), `shader.md` e `sandbox.md` (`--aa`);
- CLAUDE.md e README.md: `--aa`;
- ARCHITECTURE.md §5 (pass 5 fatto) e §9.

**Commit:** `M6.5: TAA`

**Note di lavoro**

Fatta il 16 dicembre 2026, sul branch `m6`, sulla macchina con la RTX 4060.

- **Decisioni prese:** le raccomandazioni del piano, con questi dettagli.
  - `RenderSettings::antiAliasing` ha i valori `AntiAliasing::None` e `Taa` (`kAntiAliasings`, `toString`, `antiAliasingFromString`); il default è `Taa`. `TaaSettings::sharpness` vale 0,25, da 0 a 1. Nel pannello, "Antialiasing" e, con la TAA, "Sharpness"; nella sandbox, `--aa taa|none`.
  - Con la TAA il frame usa il jitter e la velocity da sé; `RenderSettings::jitter` resta per i test, che guardano i frame grezzi. Una vista del G-buffer spegne la TAA, come già il jitter.
  - Il pass "TAA" (`TaaPass`, `shaders/taa.slang`): intorno 3 × 3, velocity del pixel più vicino alla camera, storia letta con Catmull-Rom in 5 letture e riportata verso il centro del box media ± 1 deviazione, in YCoCg, su colori compressi con 1/(1 + luminanza × esposizione). Il frame nuovo pesa il più grande tra 1/n e 0,1, con n i frame dalla ripartenza.
  - L'esposizione dei pesi è quella con cui "Tonemap" ha portato a schermo il frame prima, compensazione compresa; al primo frame, quella della camera.
  - La storia sono due immagini `Rgba16Float` del `TaaPass`, che si scambiano a ogni frame. Quella scritta è l'immagine del frame (`FrameResult::image`), e "Exposure" misura lei.
  - La storia riparte con una dimensione nuova, con `RenderView::cameraCut` (nuovo) e dopo i frame senza TAA o con una vista (`TaaPass::reset`).
  - Lo sharpening sta in "Tonemap", le cui push constant passano da 28 a 32 byte, e c'è solo nei frame in cui la TAA ha girato.
  - Bias delle mipmap: 0, perché la TAA lavora alla risoluzione dell'immagine 3D; quello negativo arriverà con M16.4.
  - La TAA non ha una casella nella tabella dei pass del pannello: la spegne il selettore. Il suo tempo compare nella tabella come quello degli altri pass.
- **Cambiato rispetto al piano:**
  - Il render graph porta nello stato dichiarato le texture importate che non ne hanno ancora uno, con una barriera che ne scarta il contenuto: la storia nasce dentro il frame, dove `submitImmediate` non si può chiamare. Prima era un assert.
  - Il test di convergenza confronta con la media degli 8 frame con il jitter, non di 64: gli 8 punti si ripetono, quindi 64 frame danno la stessa media.
  - Il cambio di scena: la sandbox non cambia scena mentre gira; un programma che lo fa accende `cameraCut`.
- **Fuori dal piano:**
  - `Renderer::taaHistoryFrames()`, per i test;
  - i test che confrontano pixel esatti (renderer, ombra, velocity, sfere) spengono la TAA;
  - la guida della sandbox nomina l'antialiasing tra ciò che il pannello cambia; [sandbox.md](Docs/Moduli/sandbox.md) elenca tutti gli shader del `Renderer` e conta le texture con la TAA; lo stato del [README](README.md) arriva a M6.5.
- **Misure sulla RTX 4060:** stanza di prova, `release`, senza vsync e senza pannello, 1200 frame, mediana di due prove concordi, `--camera 1.5,1.6,2.0,41,-12 --exposure 4.3`: `--aa taa` contro `--aa none`.

  | | 1280×720 | 2560×1440 |
  | --- | --- | --- |
  | "TAA" | 0,067 ms | 0,308 ms |
  | "Tonemap", senza e con lo sharpening | 0,015 → 0,028 ms | 0,070 → 0,112 ms |
  | "GBuffer", senza e con la velocity | 0,223 → 0,273 ms | 0,518 → 0,645 ms |
  | Frame della GPU, senza e con la TAA | 0,556 → 0,688 ms (+0,13) | 2,05 → 2,55 ms (+0,50) |
  | Memoria video in più | 18,8 MiB | 75 MiB |

  - La CPU registra il pass in 0,003–0,004 ms.
  - **Sulla Radeon 610M**, il 16 dicembre 2026 a 1280×720: "TAA" 3,27–3,42 ms, cioè 50 volte la RTX 4060, mentre gli altri pass lì costano da 15 a 23 volte tanto; "Tonemap" da 0,26–0,28 a 0,53–0,55 ms; "GBuffer" da 3,64–3,71 a 4,41–4,62 ms; frame della GPU da 11,5–11,9 a 16,2–16,3 ms (+4,5); memoria video 18,8 MiB in più. È la voce da guardare per prima in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#il-pass-della-taa).
  - Come ridurre il costo è in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#il-pass-della-taa).
- **Test:** 5 casi nuovi, 4 in `tests/render/TaaTests.cpp`, con un cubo bianco su sfondo nero o grigio, e uno del render graph.
  - Con la camera ferma, dopo 32 frame l'immagine della TAA differisce dalla media degli 8 frame con il jitter per meno del 30% di quanto ne differisce quella senza antialiasing (misurato l'8%, sulla RTX 4060 e su llvmpipe); il centro del cubo e lo sfondo non cambiano.
  - Un cubo che si muove di 1,5 pixel per frame su uno sfondo grigio non lascia scie: oltre 3 pixel dietro il suo bordo i pixel differiscono dallo sfondo per meno del 5% del contrasto (misurato lo 0,03%).
  - Spenta dopo 5 frame, l'immagine è identica byte per byte a quella di prima di accenderla, e `taaHistoryFrames()` torna a 0.
  - `taaHistoryFrames()` conta 1, 2, 3 e torna a 1 con una scala nuova, un taglio della camera, una vista del G-buffer (0 mentre è mostrata) e la TAA spenta e riaccesa, senza messaggi di validation.
  - `tests/render/RenderGraphGpuTests.cpp`, 1 caso: una texture appena creata, importata in `ShaderRead` e scritta da un pass, entra nel suo stato senza messaggi di validation e ha i pixel giusti.
  - Il test di F5 conta una pipeline in più, quella della TAA (27).
- **Verifica:**
  - build `debug`, `profile` e `release` senza warning;
  - `ctest` verde in ogni preset, con finestre `offscreen` e su llvmpipe; in `debug` anche con finestre Wayland, in una sessione virtuale di KWin (con `VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1`), e con ASan e UBSan, senza segnalazioni;
  - sandbox `debug` senza messaggi di validation sulla RTX 4060, in una sessione virtuale: la stanza con la TAA a camera ferma e con `--camera-move 0.01,0,0,0.2`, con l'esposizione automatica, con `--resolution 50` e con `--view velocity`; il cubo e le sfere;
  - la cattura della stanza con `--aa none --shadow "Ceiling spot"` è identica byte per byte a quella di M6.4;
  - nelle catture con la TAA i bordi dei libri, del paralume e della poltrona vicina non hanno più scalini e i fili del lampadario, spezzati senza antialiasing, sono continui; con la camera in movimento non ci sono scie, e la luminosità media non cambia (89,7 su 255 con e senza).
- **Resta da fare a mano:** la stanza esplorata con mouse e tastiera, con la TAA, per cercare scie e tremolii in un movimento libero; il selettore e la nitidezza dal pannello.

277 casi di test nella suite, più 7 che cambiano l'ambiente.

**Verifica di M6.1–M6.5 sulla Radeon 610M**, il 16 dicembre 2026, sul portatile (Ryzen 5 7520U, RADV con Mesa 26.2.8), prima di M6.6:

- Il vecchio `m6` del portatile è ora il branch locale `m6-portatile`, mai pubblicato. Il suo promemoria delle ottimizzazioni è unito a [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md): la scomposizione del costo dell'occlusione ambientale, le soluzioni nel dettaglio, alcune voci nuove e le fonti.
- **Misure:** stanza di prova, `release`, finestra Wayland 1280×720, senza vsync e senza pannello, 1200 frame, tre prove alternate con l'alimentatore collegato: 17 configurazioni, 51 prove, tutte uscite con codice 0. Le cifre sono nelle note di ogni sotto-tappa qui sopra e in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#dove-va-il-tempo-oggi).
  - Con tutto acceso, la TAA e l'ombra della spot a 2048, dalla vista iniziale: frame della GPU 19,4–19,6 ms, cioè 50 fps, CPU 0,52–0,53 ms, 245,7 MiB di memoria video. I pass più cari sono l'occlusione ambientale (4,8 ms), "GBuffer" (4,5), "TAA" (3,5), "Lighting" (3,2) e "Shadow" (2,7).
  - Sulla 610M "TAA" costa 50 volte quanto sulla RTX 4060, gli altri pass da 15 a 23 volte: è la prima voce da guardare quando il progetto deciderà di ottimizzare.
- **Corretto:** nella sandbox le etichette delle luci restavano visibili con il pass "DebugDraw" spento dal pannello, mentre le linee sparivano. Ora `drawDebugLabels` si chiama solo con il pass acceso.
- **Test:** 3 casi nuovi, che premono i controlli attraverso ImGui come farebbe il mouse (`ImGui::ActivateItemByID`; per una lista, la voce del suo popup aperto), ognuno con un suo contesto di ImGui.
  - `tests/render/DebugPanelTests.cpp`: "Frustum culling" e "Freeze its view", disabilitata senza culling; il selettore "Antialiasing"; risoluzione e filtro dell'ombra. Ogni controllo cambia solo l'impostazione che nomina.
  - `tests/sandbox/DebugShapesTests.cpp`: la sezione "Debug" parte chiusa; aperta, ogni casella accende e spegne solo la sua forma.
  - `tests/sandbox/SceneWindowTests.cpp`: la casella "Casts the shadow" fa della spot scelta la sola che fa ombra; scegliendone un'altra la prima smette, una seconda pressione la spegne, e una luce puntiforme non ha la casella.
  - 16 difetti messi apposta nel pannello, nella sezione e nella finestra: tutti scoperti.
- **Verifica:**
  - build `debug`, `profile` e `release` e con ASan e UBSan senza warning;
  - `ctest` verde in ogni preset, con finestre `offscreen` (sulla 610M) e su llvmpipe; in `debug` anche con finestre Wayland;
  - sandbox `debug` senza messaggi di validation su Wayland: il cubo, con e senza TAA, le sfere, la stanza con `--shadow "Ceiling spot"`, con `--shadow-map 512-single`, con `--debug-draw all` e `boxes,lights`, con `--camera-move`, con `--resolution 50`, con le viste `velocity`, `shadow-map` e `depth`, con `--no-culling`, e le catture con e senza TAA;
  - `--shadow` con una luce che non c'è esce con codice 1; `--shadow` vuoto, `--shadow-map 300`, `--aa msaa`, `--debug-draw boxes,nothing` e `--view nothing` con codice 2;
  - su X11 la sandbox resta ferma in `SDL_CreateWindow`: è il problema della sessione di "Problemi noti" in ARCHITECTURE.md §9, già visto il 14 dicembre; da riprovare dopo un nuovo accesso.
- **Resta da fare a mano:** le prove con mouse e tastiera elencate in ogni sotto-tappa, anche sulla 610M. I test nuovi controllano che i controlli cambino le impostazioni giuste, non come appaiono.

280 casi di test nella suite, più 7 che cambiano l'ambiente.

**Dopo la chiusura: il tremolio e il costo della TAA**, il 16 dicembre 2026, sulla Radeon 610M, su richiesta del progetto: a camera ferma gli oggetti lontani tremavano con la TAA, e senza no.

- **Misura del tremolio:** otto frame consecutivi a camera ferma, uno per punto del jitter (con `--capture` la sandbox è deterministica, quindi `--frames 120` ... `127`), e per ogni pixel di quanto cambia la luminanza dell'immagine finale. Senza TAA nulla; con la TAA l'1,44% dei pixel dall'angolo e l'1,21% dal divano cambiava di almeno 8 livelli su 255, fino a 95 e 123, su tutti i bordi e soprattutto sulle cose sottili e lontane: le sedie della stanza in fondo, i fili del lampadario, le cornici, la pianta.
- **Cause:**
  - il frame nuovo pesava 0,1, e la media mobile degli 8 punti del jitter lasciava un'increspatura;
  - il frame nuovo era il solo campione del pixel, in un punto diverso a ogni frame;
  - un dettaglio più sottile di un pixel, nei frame in cui il jitter non lo vede in nessuno dei 3 × 3 vicini, cade fuori dal box, e la storia lo perdeva.
- **Correzioni**, ognuna misurata da sola:

  | | ≥ 8 livelli, angolo | ≥ 16 livelli, angolo |
  | --- | --- | --- |
  | Prima | 1,44% | 0,27% |
  | Frame nuovo al 5% | 0,39% | 0,065% |
  | Frame nuovo ricostruito al centro del pixel, exp(−2,29 d²) | 0,39% | 0,08% |
  | Le due insieme | 0,17% | 0,037% |
  | E il box a 1,5 deviazioni, filtro exp(−8 d²) | 0,18% | 0,026% |
  | E il blocco dei dettagli sottili: la versione adottata | 0,105% | 0,009% |

  - Il filtro largo, quello di Unreal, sfocava oltre la soglia del test di convergenza (54% dell'errore senza antialiasing, contro il 30% ammesso); con exp(−4 d²) il 34%; con exp(−8 d²) passa.
  - Il blocco viene dai *lock* di FSR 2, ridotto: un pixel fermo con un dettaglio più chiaro o più scuro di entrambi i vicini in una direzione blocca la storia per 16 frame, e nei frame in cui il dettaglio manca la storia non viene riportata nel box. Sta nell'alfa della storia.
  - Con la camera che gira la nitidezza scende un poco: il gradiente medio è l'83,7% di quello dell'immagine senza antialiasing, contro l'85,5% di prima; a camera ferma sale, dall'88,8 al 90,6%. Nelle catture in movimento nessuna scia.
- **Costo:** misurato togliendo un pezzo alla volta, il pass era limitato dai calcoli più che dalle letture (452 istruzioni vettoriali per pixel secondo RADV). Diventa un compute shader a gruppi di 8 × 8 pixel, con il riquadro nella memoria condivisa, i pesi del filtro dalla CPU e la storia ferma letta con un `Load`: da 3,30–3,38 a 2,26–2,28 ms a camera ferma e da 3,44–3,48 a 2,59–2,60 con la camera che gira, senza display, 600 frame. La versione in due passate, righe e colonne, era più lenta (3,34 ms). Dettagli in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#il-pass-della-taa).
- **Test:** 2 casi nuovi in `tests/render/TaaTests.cpp`: una barra ferma di un terzo di pixel non trema (negli 8 frame nessun pixel cambia più del 15% del più chiaro; misurato il 10%, prima il 100%); i pesi del filtro sommano a 1 e favoriscono il vicino disegnato più vicino al centro.
- **Sulla RTX 4060 il pass nuovo non è ancora misurato.**

282 casi di test nella suite, più 7 che cambiano l'ambiente.

### M6.6 · MSAA

**Stato:** fatto (16 dicembre 2026)

**Obiettivo.** L'antialiasing a campioni multipli (MSAA), a 2, 4 o 8 campioni dove la GPU li supporta, come alternativa alla TAA: bordi netti, senza storia e senza scie, al prezzo di memoria e banda. Il renderer è deferred, quindi sono i target del G-buffer ad avere più campioni, e il pass "Lighting" calcola la luce per campione solo dove i campioni di un pixel differiscono.

**Leggi prima:**

- M5.2: la funzione che calcola la luce di un campione, pensata per questa sotto-tappa;
- M5.3 (GTAO) e M6.5 (selettore dell'antialiasing);
- `engine/rhi/include/kay/rhi/Texture.h` e `Pipeline.h`;
- `engine/rhi/src/DeviceTexture.cpp` e `DevicePipeline.cpp`, dove oggi il numero dei campioni è fisso a 1;
- il dynamic rendering di `CommandList`, dove si aggiungono i resolve;
- Lauritzen, *Deferred Rendering for Current and Future Rendering Pipelines* (SIGGRAPH 2010), per l'MSAA in un renderer deferred.

**Decisioni già prese** (14 dicembre 2026): l'MSAA è la seconda tecnica, dopo la TAA. Le due si escludono: con l'MSAA non ci sono né jitter né velocity.

**Decisioni da prendere**, con la raccomandazione:

- **`rhi`:**
  - un campo `samples` (1, 2, 4 o 8) in `TextureDesc` e nella descrizione delle pipeline grafiche;
  - il resolve nel rendering dinamico: per ogni attachment, una texture di destinazione e un modo, la media per il colore e il campione 0 per la profondità;
  - `Device::supportedSampleCounts(format)`: i conteggi che il device supporta per quel formato, sia come attachment sia come texture letta dagli shader. Li danno i limiti `framebufferColorSampleCounts`, `framebufferDepthSampleCounts`, `sampledImageColorSampleCounts` e `sampledImageDepthSampleCounts` e le proprietà del formato. Vulkan garantisce 1 e 4 campioni.
  - Le texture a più campioni si leggono come `Texture2DMS` dallo stesso binding bindless delle altre. *Da verificare*, con Slang e con la validation, all'inizio della sotto-tappa; se non funziona, un binding a parte nel set bindless.
- **Target a più campioni:** quelli del pass "GBuffer": albedo, normale, materiale, profondità e `hdr`, che lì riceve la luce emessa. L'emissivo si risolve con la media nell'`hdr` a un campione, dove poi "Lighting" somma la luce.
- **Il pass "Lighting" con l'MSAA:**
  - confronta i campioni di ogni pixel (profondità, normale, materiale): se coincidono calcola la luce una volta, altrimenti per ogni campione;
  - i campioni di un pixel sul bordo si mediano con il peso dell'inverso della luminanza, come nella TAA, così i bordi molto luminosi non tornano seghettati;
  - la vista di debug "MSAA edges" mostra i pixel calcolati per campione;
  - un pass a parte per i bordi, con una maschera nello stencil o con tile in compute, solo se le misure lo chiedono.
- **Profondità a un campione:** si risolve con il campione 0, un modo sempre supportato, per i pass che leggono la profondità: GTAO, disegno di debug, viste del G-buffer. Il GTAO legge anche il campione 0 della normale.
- **Alpha mask:** *alpha to coverage* per i materiali con l'alpha mask, così anche i bordi ritagliati, come foglie e griglie, hanno le sfumature dell'MSAA.
- **Campioni:**
  - 4 di default;
  - il pannello offre solo i conteggi supportati da tutti i formati del G-buffer;
  - un conteggio non supportato, chiesto da `--aa` o dalle impostazioni, scende al più vicino supportato, con un avviso nel log;
  - la sandbox ha `--aa msaa2|msaa4|msaa8`.
- **Memoria:** il G-buffer cresce con i campioni.
  - A 2560 × 1440 passa da circa 85 MiB a circa 340 MiB con 4 campioni.
  - A 1280 × 720, da circa 21 a circa 85 MiB.
  - Il pannello la mostra.
- **Trasparenti:** come si disegnano con l'MSAA lo decide il pass forward di M9.4.

**Lavoro**

- [x] `rhi`: campioni in texture e pipeline, resolve, `supportedSampleCounts`; l'alpha to coverage sta nello shader (note).
- [x] Shader:
  - `Texture2DMS` nel modulo `bindless`;
  - il ramo per campione in `lighting.slang`;
  - il campione 0 in `ambient_occlusion.slang` e in `gbuffer_view.slang`.
- [x] `render`: il G-buffer a più campioni, i resolve, `Msaa` nel selettore, la vista "MSAA edges".
- [x] Sandbox: `--aa msaa2|msaa4|msaa8`.

**Test**

- `rhi`, con un triangolo disegnato con 4 campioni e risolto:
  - dentro il triangolo i pixel valgono quanto con un campione;
  - sul bordo i pixel hanno valori intermedi;
  - la profondità risolta è quella del campione 0.
- `render`, con una scena del test che ha un bordo netto tra un oggetto illuminato e lo sfondo:
  - con 4 campioni i pixel del bordo hanno valori intermedi, gli altri coincidono con quelli senza MSAA;
  - la vista "MSAA edges" segna i pixel del bordo, e solo quelli;
  - un pixel con quattro campioni uguali dà lo stesso valore del calcolo per campione;
  - un conteggio non supportato scende al più vicino supportato.

**Fatto quando:**

- test verdi, anche su llvmpipe, che supporta 4 campioni, e nessun messaggio di validation;
- nella stanza, con 4 campioni, i bordi delle mesh e delle parti con l'alpha mask non sono seghettati;
- la stanza con 4 campioni a 1280 × 720 sta nel budget simulato della 610M (`KAY_VRAM_BUDGET_MB=1740`);
- costo e memoria misurati sulle due macchine con 2 e 4 campioni, e con 8 dove ci sono.

**Documenti:**

- schede `rhi.md` (campioni e resolve), `render.md`, `shader.md` e `sandbox.md`;
- CLAUDE.md e README.md: `--aa`;
- ARCHITECTURE.md §5 e §9.

**Commit:** `M6.6: MSAA`

**Note di lavoro**

- Prima di partire, il 16 dicembre 2026: con slangc 2026.24 un array `Texture2DMS<float4>` sullo stesso binding 0 di `gTextures` dà il warning E39001 (*explicit binding overlap*), che la build tratta come errore; al binding 4 compila e passa `spirv-val`. Le texture a più campioni stanno quindi in un binding loro, la seconda strada prevista.
- **`rhi`:**
  - `TextureDesc::samples` e `GraphicsPipelineDesc::samples`, entrambi ultimi campi con default 1, così gli inizializzatori aggregati esistenti restano validi aggiungendo un campo in fondo. Una texture a più campioni: un livello, un target, niente `Storage` né `CopySource` (quindi niente upload e rilettura), uso `TRANSFER_DST` tolto.
  - `supportedSampleCounts(formato)`: l'intersezione dei limiti `framebuffer*SampleCounts` e `sampledImage*SampleCounts` con `vkGetPhysicalDeviceImageFormatProperties` per gli usi del G-buffer.
  - Binding 4, `gTexturesMultisampled`, con gli indici del binding 0; la capienza dei due si divide il limite delle immagini campionate per stadio, che su tutte le GPU supportate lascia 16384.
  - Resolve in `ColorTarget::resolve` (media) e `DepthTarget::resolve` (campione 0, `SAMPLE_ZERO`, sempre supportato). Vulkan fa i resolve, anche della profondità, nello stadio `COLOR_ATTACHMENT_OUTPUT` con l'accesso degli attachment di colore: gli stati `DepthAttachment` ora aspettano anche quello, altrimenti la sync validation segnalava la scrittura del resolve.
  - `checkDraw` controlla che la pipeline abbia i campioni del rendering.
- **Render graph:** `TransientTextureDesc::samples` e `PassBuilder::resolve(attachment, destinazione)`, che aggiunge la destinazione come attachment dello stesso tipo con `DontCare`; il pool distingue i campioni e ha `pixelBytes()`.
- **Alpha to coverage nello shader**, non nella pipeline: l'alpha di albedo porta l'occlusione della mappa, e l'alpha to coverage della pipeline userebbe quella. `psMainMaskedCoverage` scrive `SV_Coverage` (SPIR-V `SampleMask`, senza capability in più) con l'alpha resa netta sulla larghezza di un pixel (Golus): `saturate((a − soglia) / fwidth(a) + 0,5)`, poi tanti campioni quanti ne dice.
- **Bordi:** il pass "GBuffer" segna nell'alpha di `material` i frammenti la cui copertura (`SV_Coverage` in ingresso, con quella scritta dall'alpha mask) non è tutto il pixel. Il segno da solo marca tutti gli spigoli dei triangoli: nella vista "MSAA edges" la stanza era una trama di fili, il 13% dei pixel. Così un pixel segnato è un bordo solo se i campioni differiscono in albedo, rugosità o metallo (oltre 0,02), normale (oltre 0,01 in ottaedrica) o distanza (2%, dalla profondità invertita); un pixel non segnato solo se differiscono normali o materiali, il caso delle mesh che si incrociano. Risultato: il 5,1% dei pixel, i bordi veri.
- **"Lighting" con l'MSAA.** Il piano diceva un ramo per campione nello stesso pass, e un pass a parte per i bordi solo se le misure lo chiedevano. Le misure sulla Radeon 610M, stanza a 1280×720, 4 campioni, ms di "Lighting" (3,08 senza MSAA):

  | Versione | ms |
  | --- | --- |
  | Un pass, con il ciclo sui campioni dei bordi (primo test dei bordi su albedo, normale, materiale, profondità) | 9,3 |
  | Lo stesso, senza calcolare i bordi (solo il campione 0) | 3,55–3,76 |
  | Solo il test dei bordi, senza il ciclo | 4,8–5,0 |
  | Compute a gruppi di 8 × 8 con i pixel dei bordi raccolti in memoria condivisa e ridistribuiti | 16–18 (72 registri, occupazione dimezzata; wave32 non aiuta) |
  | Due pass, con il segno da solo | 4,2 + 3,9 = 8,1 |
  | **Due pass, con il confronto dei campioni: la versione adottata** | **4,95 + 1,96 = 6,9** |
  | Tre pass, con la maschera in un pass a parte | 2,13 + 3,43 + 1,92 = 7,5 |

  Nel pass unico una wave con un solo pixel sul bordo aspetta i suoi campioni, e le wave toccate dai bordi sono molte più dei pixel. Nei due pass, "Lighting" scrive il campione 0 di ogni pixel e in `SV_Depth` la maschera (una `D32` a un campione, perché `rhi` non ha lo stencil); "LightingEdges" disegna il triangolo alla profondità 0,5 con `Less` e `[earlydepthstencil]`, così le sue wave hanno solo pixel di bordo. Il compute e il terzo pass scartati.
- **Pesi dei campioni:** 1/(1 + luminanza × esposizione), con l'esposizione del frame prima (`Renderer` la ricorda), come nella TAA.
- **Posizioni dei campioni:** quelle standard di Vulkan (`standardSampleLocations` è vero su RADV e su llvmpipe; sulla RTX 4060 da controllare con `vulkaninfo`), in tabella in `common/msaa.slang`.
- **Pipeline del G-buffer** per conteggio, create al primo frame che lo usa (`GBufferPass::preparePipelines`), con lo SPIR-V tenuto in memoria e riletto da `shaderPath` se c'è; F5 le ricarica come le altre.
- **Cambiato rispetto al piano:** l'alpha to coverage nello shader; il pass dei bordi con una maschera nella profondità invece dello stencil; un pixel con un segno ma campioni uguali non è un bordo. Il test "un conteggio non supportato scende al più vicino" è un test di `nearestSampleCount`, perché llvmpipe e la 610M supportano 1, 2, 4 e 8 per tutti i formati del G-buffer.
- **Fuori dal piano:**
  - la TAA senza tremolio e in compute, chiesta dal progetto dopo M6.5 (note di M6.5, "Dopo la chiusura");
  - `MsaaSettings::everySample` e la casella "Every sample", per i test e per misurare il caso peggiore;
  - il test dei nomi dell'antialiasing in `RenderSettingsTests.cpp`;
  - `beginRendering` in [rhi.md](Docs/Moduli/rhi.md) diceva ancora 4 target di colore: sono 8 da M6.4.
- **Misure sulla Radeon 610M**, stanza di prova, `release`, 1280×720, senza display, `--camera 1.5,1.6,2.0,41,-12 --exposure 4.3`, mediana di due prove di 600 frame, in ms:

  | | Senza | TAA | MSAA 2× | MSAA 4× | MSAA 8× |
  | --- | --- | --- | --- | --- | --- |
  | "GBuffer" | 4,15 | 4,6 | 7,25 | 10,5 | 16,3 |
  | "AmbientOcclusion" | 3,5 | 3,5 | 3,95 | 4,1 | 4,6 |
  | "Lighting" | 3,08 | 3,1 | 3,96 | 4,95 | 7,29 |
  | "LightingEdges" | — | — | 0,82 | 1,96 | 5,10 |
  | "TAA" | — | 2,25 | — | — | — |
  | Frame della GPU | 12,1 | 15,2 | 17,5 | 23,0 | 34,9 |
  | Memoria video | 210,6 MiB | 229,3 MiB | 252,1 MiB | 295,8 MiB | 395,8 MiB |

  - Il G-buffer (`gbufferBytes`) a 1280×720: 21,1 MiB con un campione, 52,7 con due, 94,9 con quattro, 179,3 con otto. Il piano stimava 85 MiB con quattro: in più ci sono `hdr` e la profondità a un campione.
  - Con `RADV_DEBUG=nodcc` "GBuffer" scende di 2,5 ms con 4 campioni ma "Lighting" sale; con `nofmask` "GBuffer" sale a 12,8. È il driver: nell'engine non c'è nulla da cambiare.
  - **Sulla RTX 4060 l'MSAA non è ancora misurato.**
- **Test:** 9 casi nuovi.
  - `tests/rhi/DrawTests.cpp`: un rettangolo con 4 campioni fino a metà della colonna 32, risolto: la colonna 32 vale 127 o 128, le altre bianco o nero; la profondità risolta è quella del campione 0, coperto anche nella colonna 32; `supportedSampleCounts` contiene 1 e 4. Le texture a più campioni sbagliate (3 o 16 campioni, senza attachment, con `Storage` o `CopySource`) e una pipeline con 3 campioni falliscono con un messaggio.
  - `tests/render/RenderGraphTests.cpp`: un pass che risolve colore e profondità mette le destinazioni negli stati degli attachment, senza il contenuto, e dà loro gli usi; `RenderGraphGpuTests.cpp` controlla `pixelBytes()`.
  - `tests/render/MsaaTests.cpp`, con un cubo bianco su sfondo nero: con 4 campioni l'errore rispetto alla media degli 8 frame del jitter è meno della metà di quello senza antialiasing (misurato il 44%: il riferimento ha 8 punti in posti diversi dai 4 campioni), il centro e lo sfondo non cambiano e lungo il bordo più di 20 pixel sono intermedi; `everySample` dà la stessa immagine entro 0,002; la vista "MSAA edges" segna il bordo di una faccia di fronte alla camera e non la diagonale tra i suoi due triangoli, e con due facce anche lo spigolo tra loro; `nearestSampleCount` e `gbufferBytes`.
  - `tests/render/RenderSettingsTests.cpp`: i nomi dell'antialiasing, e la vista `msaa-edges`.
  - Il test di F5 conta 29 pipeline, due in più per "Lighting".
- **Verifica**, sulla Radeon 610M:
  - build `debug`, `profile`, `release` e con ASan e UBSan senza warning;
  - `ctest` verde in ogni preset, con finestre `offscreen` e su llvmpipe (che supporta 1, 2, 4 e 8 campioni); in `debug` anche con finestre Wayland;
  - sandbox `debug` su Wayland, con la validation e la sync validation, senza messaggi: il cubo e le sfere con l'MSAA; la stanza con 2, 4 e 8 campioni, con `--camera-move`, `--resolution 50`, `--debug-draw all`, `--shadow "Ceiling spot"`, `--ambient-occlusion medium-half` e le viste `msaa-edges`, `velocity`, `normal`, `ambient-occlusion` e `depth`; il cubo e la stanza con la TAA;
  - la stanza con 4 campioni a 1280×720 e `KAY_VRAM_BUDGET_MB=1740`: 296,6 MiB, nel budget;
  - nella cattura con 4 campioni i bordi dei libri, del paralume, delle poltrone e degli scaffali non hanno scalini, e spariscono i puntini chiari lungo i bordi degli scaffali che si vedono senza antialiasing; la vista "MSAA edges" segna solo i bordi veri;
  - `--aa msaa3` esce con codice 2 e il messaggio delle scelte valide.
- **Resta da fare a mano:** la stanza con l'MSAA esplorata con mouse e tastiera, il selettore dei campioni e "Every sample" dal pannello; le misure sulla RTX 4060.

291 casi di test nella suite, più 7 che cambiano l'ambiente.

### M6.7 · Istruzioni di build e v0.1 (chiude M6)

**Stato:** fatto (16 dicembre 2026), salvo la prova a mano e le misure sulla RTX 4060, che restano a una persona

**Obiettivo.** Chi clona il repository compila, prova e lancia la sandbox con la stanza seguendo solo il README: sulle due macchine e in un container Fedora vuoto. Le misure della v0.1 sono scritte. È la release **v0.1**.

**Leggi prima:**

- README.md: "Compilare" e "La stanza di prova";
- ARCHITECTURE.md §2 ("Preparare la macchina") e §9 ("Da verificare");
- `CMakeLists.txt`, oggi alla versione `0.0.1`;
- `engine/core/include/kay/core/Log.h`: le destinazioni del log.

**Decisioni da prendere**, con la raccomandazione:

- **Prova da zero:**
  - un clone nuovo in una cartella vuota, su ogni macchina;
  - un container `fedora:44` (con podman) con i soli pacchetti del README, che compila e lancia ctest su llvmpipe. Trova i pacchetti che mancano nel README, che sulle macchine di sviluppo sono già installati.
- **Log su file** (oggi tra i lavori "Fuori dalle tappe"): la sandbox scrive anche `kay-sandbox.log` nella cartella dei dati utente e tiene il precedente come `.old`. Chi prova la v0.1 su un'altra macchina può mandarlo.
- **Versione:** CMake genera `kay/core/Version.h` con la versione e il commit; la sandbox ha `--version`.
- **Prova a mano**, fatta da una persona su entrambe le macchine: un elenco dei comandi della sandbox e dei controlli del pannello, da spuntare nelle note di lavoro. Chiude i "Da verificare" di ARCHITECTURE.md §9.

**Lavoro**

- [x] Prova da zero e correzioni del README.
- [x] Log su file, versione e `--version`.
- [x] Elenco delle licenze: uno script CMake copia i file di licenza delle dipendenze in `bin/licenses/`, così ogni build porta con sé i testi che MIT, zlib e BSD chiedono.
- [x] Tabella delle misure della v0.1, sulla RTX 4060 a 2560 × 1440 e sulla Radeon 610M a 1280 × 720: ogni pass, anche con la TAA e con l'MSAA a 2 e 4 campioni, memoria video, tempi di caricamento. Fatta sulla Radeon 610M; la RTX 4060 resta a una persona.
- [ ] Prova a mano: l'elenco è in fondo alle note di lavoro, per una persona.

**Test:**

- la destinazione su file del log: scrittura, e il file precedente conservato;
- la versione.

**Fatto quando:**

- il README, eseguito alla lettera, funziona senza errori nei tre ambienti;
- i test sono verdi ovunque;
- la prova a mano è fatta;
- le misure sono in ARCHITECTURE.md §9.

L'unione di `m6` a `main` e il tag `v0.1.0` vanno chiesti.

**Documenti:**

- README.md: stato della v0.1 e istruzioni;
- ARCHITECTURE.md §6, §9 e la tabella dei requisiti;
- tutte le schede toccate e `Docs/Moduli/README.md`.

**Commit:** `M6.7: istruzioni di build verificate, v0.1`

**Note di lavoro**

Fatta il 16 dicembre 2026 sulla Radeon 610M, salvo la prova a mano e le misure sulla RTX 4060, che restano a una persona (elenco qui sotto).

Decisioni prese (dette al progetto):

- **Versione 0.1.0**, in `project()`. `kay/core/Version.h` è un header scritto a mano con `engineVersion()`, `versionString()` e `buildCommit()`; CMake genera a ogni build solo il file sorgente con i valori (`cmake/KayVersion.cmake`, dal modello `engine/core/src/Version.cpp.in`), e lo riscrive solo quando cambia. Il piano diceva un header generato: a ogni commit avrebbe fatto ricompilare tutto ciò che lo include, così invece si ricompila un file e si ricollegano i programmi. Il commit è quello della build, non della configurazione, con `-dirty` se ci sono file modificati; `unknown` senza git o se la cartella dell'engine non è la radice del clone, per non prendere il commit di un altro progetto. Sparisce la macro `KAY_VERSION_STRING`.
- **Log su file in `core`**: `kay::LogFile`, perché servirà anche al gioco. Una destinazione del log che scrive ogni riga come stderr senza colori (`kay::formatLogLine`, nuova) e la manda subito su disco, con una prima riga che dice quando il file è stato aperto, in UTC. Il file che c'era diventa `.old`. La sandbox lo apre in `kay-sandbox.log` nella cartella dei dati utente prima di creare la piattaforma, con il nuovo `Platform::userDataPath(desc)` statico, così il file ha anche versione, commit e le righe di SDL.
- **Licenze**: `cmake/KayLicenses.cmake` con `kay_add_license`, chiamata accanto a ogni dipendenza in `cmake/KayDependencies.cmake`, copia i testi in `bin/licenses/<nome>/` quando CMake configura e scrive un indice, `bin/licenses/README.txt`, con versione e licenza di ognuna e i font di Dear ImGui. Un file mancante ferma la configurazione, così un aggiornamento che sposta una licenza si nota. SDL3 solo quando è compilato dalla build; doctest no, perché non finisce nei programmi. Il parametro della licenza si chiama `TERMS`: `LICENSE` si confondeva con il file che si chiama così.
- **Prova da zero** in un container `fedora:44` vuoto (podman), con i soli comandi del README e il clone del repository locale con le modifiche al posto di GitHub.

Cosa ha trovato la prova da zero, tutto corretto nel README:

- mancava il comando `git clone`, e git non era tra i pacchetti: l'immagine di Fedora non lo ha;
- Slang si scaricava a mano dal browser: ora `curl` con il controllo dello SHA256, provato nel container;
- nella sezione della stanza `cmake --build --preset release` falliva, perché nessun passo prima configurava il preset `release`: ora c'è `cmake --preset release`;
- senza GPU serve `mesa-vulkan-drivers`, per llvmpipe, e serve caricare solo llvmpipe: il driver PowerVR e gli altri driver Mesa delle schede vere, senza `/dev/dri`, scrivono errori e avvisi che hanno fatto fallire 133 casi di test su 297 ("Problemi noti" di ARCHITECTURE.md §9). Con `export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json` le 10 voci di ctest passano;
- con 8 GB di RAM o meno conviene `CMAKE_BUILD_PARALLEL_LEVEL=2`, usato nel container.

Nel container, con le correzioni: build `debug` senza warning, ctest 10 voci su 10 su llvmpipe; poi i passi della stanza: lo script ha controllato e tenuto il file (scaricarlo a 80 KB/s avrebbe richiesto un'ora, quindi è stato copiato nel container a metà del download; lo scaricamento stesso è quello provato in M4.4), `cmake --preset release` e la build `release` senza warning, la sandbox con la stanza su llvmpipe per 10 frame (codice 0, 249 MiB di memoria video), `--version`, `bin/licenses/` e il file di log. Un primo tentativo della configurazione `release` si era fermato scaricando Vulkan-Headers ("Stream error in the HTTP/2 framing layer"), perché il container era stato messo in pausa durante il download: ripetuto, è passato.

Misure della v0.1 sulla Radeon 610M, in ARCHITECTURE.md §9: la stanza a 1280 × 720, la migliore di tre prove alternate di 600 frame per riga, perché sulla macchina carica le altre prove sono più lente fino al 30%. Frame della GPU: 11,9 ms senza antialiasing, 15,1 con la TAA, 17,3 con l'MSAA a 2 campioni, 22,8 a 4, 18,4 con la TAA e l'ombra a 2048, 15,1 con la TAA e il pannello (ImGui 0,08 ms). Memoria video da 210,6 a 295,8 MiB, RAM al massimo 420 MiB, lettura della stanza 2,2–2,4 s, copia sulla GPU 0,15–0,54 s. Una prima serie, non alternata, dava i primi due casi più lenti del 20%: è stata scartata.

Test: 297 casi nella suite, più 7 che cambiano l'ambiente. Nuovi: il log su file (le righe arrivano e il file è completo mentre è aperto, il file precedente diventa `.old` e il terzo avvio sostituisce il primo, un `LogFile` spostato continua a scrivere, una cartella che non c'è dà un errore), la versione uguale a quella di `project()` (macro `KAY_TEST_PROJECT_VERSION` dei test) e la forma del commit; il test di `userDataPath` prova anche la versione statica.

Verifica sulla Radeon 610M, con le modifiche:

- un clone nuovo in `build/clean-clone/` con `CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --workflow --preset debug`: build senza warning, ctest 10 voci su 10, anche con `SDL_VIDEO_DRIVER=wayland`; `--version` dà il commit del clone;
- nella cartella di lavoro build `release`, `profile` e con ASan senza warning, ctest 10 voci su 10 in ognuna;
- sei avvii della sandbox `debug` del clone su Wayland con la validation, tutti con codice 0 e senza messaggi: il cubo, le sfere con l'MSAA, la stanza con la TAA, con l'MSAA a 4 campioni, con la vista `msaa-edges` e con l'ombra, il disegno di debug e la camera in movimento;
- due avvii della `release`: `kay-sandbox.log` ha le stesse righe di stderr, e il secondo avvio ha lasciato il primo in `kay-sandbox.log.old`; una seconda build senza modifiche non ricompila nulla, perché il file della versione non cambia.

**Prova a mano della v0.1**, da fare su ciascuna macchina, su Wayland, con la build `release` e la stanza; per ogni voce, la macchina e la data. Sulla RTX 4060 la finestra a 2560 × 1440 (`--window 2560x1440`), sulla 610M a 1280 × 720.

Avvio e uscita:

- [ ] `kay-sandbox --version` scrive `0.1.0` e il commit.
- [ ] `kay-sandbox --scene shapespark-example-room.glb` apre la stanza; il titolo mostra fps, CPU e GPU; Esc chiude. In `~/.local/share/KayEngine/KayEngine Sandbox/` c'è `kay-sandbox.log`, e dopo un secondo avvio anche `kay-sandbox.log.old`.
- [ ] La finestra si ridimensiona, si riduce a icona e torna, passa da un monitor all'altro (sul desktop: 144 e 75 Hz, con il vsync gli fps seguono il monitor): nessun errore nel log.

Movimento:

- [ ] Tasto destro e mouse girano la camera, W A S D e Q E la muovono, Shift accelera; lasciato il tasto destro, il cursore torna libero. Nel pannello i tasti scrivono nei campi di testo e non muovono la camera.

Pannello (F1 lo nasconde e lo mostra):

- [ ] Vsync, limite agli fps (un numero e "Display"), anisotropia, risoluzione dal 25 al 100%.
- [ ] Gli interruttori dei pass "GBuffer", "Shadow", "AmbientOcclusion" e "Lighting": spenti, l'immagine cambia come ci si aspetta; riaccesi, torna com'era.
- [ ] "View": ogni vista del G-buffer; con l'MSAA anche "MSAA edges", che segna i bordi degli oggetti e non le diagonali dei triangoli.
- [ ] Antialiasing: "None"; "TAA" con "Sharpness", senza tremolio sugli oggetti lontani a camera ferma e senza scie muovendosi; "MSAA" con i campioni che la GPU offre e "Every sample", con i bordi morbidi e la memoria del G-buffer scritta sotto.
- [ ] Luce ambiente; occlusione ambientale, con qualità e mezza risoluzione; ombra, con risoluzione, filtro e bias; esposizione automatica, della camera e fissa; le tre curve di tonemapping.
- [ ] Sezione "Debug": i box delle parti, verdi e rossi, il frustum fermo, le luci con il nome.

Finestra "Scene":

- [ ] Cambiare colore e intensità di una luce; "Casts the shadow" su "Ceiling spot", con l'ombra che compare; "Save lights" scrive `content/scenes/shapespark-example-room.lights.gltf`, e al riavvio le luci sono quelle salvate. Alla fine `git checkout content/scenes/` rimette il file com'era.

F5:

- [ ] Cambiare uno shader, per esempio un colore in `shaders/tonemap.slang`, e premere F5 (o il pulsante del pannello): dal frame dopo l'immagine cambia. Con un errore di sintassi il riquadro degli errori lo mostra e l'immagine resta quella di prima. Alla fine `git checkout shaders/`.

Solo sulla RTX 4060:

- [ ] La tabella delle misure della v0.1 a 2560 × 1440, come quella della 610M qui sopra: `--frames 600 --no-vsync --no-interface --camera 1.5,1.6,2.0,41,-12 --exposure 4.3 --window 2560x1440` con `--aa none`, `taa`, `msaa2`, `msaa4` e `msaa8`, poi con `--shadow "Ceiling spot"` e con il pannello. I numeri vanno in ARCHITECTURE.md §9 e nella scheda di [render](Docs/Moduli/render.md).
- [ ] `vulkaninfo | grep standardSampleLocations` (pacchetto `vulkan-tools`) dice `true`: i bordi dell'MSAA usano le posizioni standard dei campioni.
- [ ] `SDL_VIDEO_DRIVER=x11 ctest --preset debug` dopo un nuovo login (ARCHITECTURE.md §9, "Problemi noti").
- [ ] Il README alla lettera, da un clone nuovo.

---

## M7 · 1080p sulla 610M, job system e profiling della CPU

Criterio della tappa:

- sulla Radeon 610M la stanza gira a 40–45 fps a 1920 × 1080 nativi, con la TAA;
- la CPU lavora su tutti i core: la stanza si carica in parallelo e i pass si registrano su più thread;
- Tracy mostra le zone della CPU e della GPU di ogni frame;
- la suite di test passa anche con ThreadSanitizer.

È la prima delle cinque tappe della v0.2 e chiude la release **v0.1.1**. Branch `m7`.

Le decisioni sono state prese il 16 dicembre 2026 (tabella delle decisioni in cima al piano): divisione della v0.2 (D22), piattaforme (D1), obiettivo della macchina minima e budget (D20), modello dei thread (D19), job system (D6), profiler (D13), allocatore (D7), LTO e x86-64-v3. enkiTS e Tracy sono approvate, mimalloc solo per una misura.

### M7.0 · 1080p nativi sulla Radeon 610M

**Stato:** fatto il 17 dicembre 2026, con l'obiettivo rivisto dal progetto (Note di lavoro)

**Obiettivo.** La stanza a 1920 × 1080 nativi, con la TAA e le altre impostazioni di default, sta in 22–25 ms di GPU sulla Radeon 610M, cioè 40–45 fps. Oggi ne costa circa 33,5 (29 fps). L'immagine resta la stessa, oppure ogni differenza si guarda e si accetta.

Misure di partenza, sulla 610M il 16 dicembre 2026, build `release`, finestra `offscreen` 1920 × 1080, dalla camera `1.5,1.6,2.0,41,-12` con l'esposizione fissa a 4,3 EV, mediane di due prove da 600 frame:

| Pass | Nessun antialiasing | TAA |
| --- | --- | --- |
| "GBuffer" | 6,7–7,3 | 8,0–8,9 |
| "AmbientOcclusion" + "AmbientOcclusionFilter" | 8,6–11,4 + 2,5–3,3 | 8,8–9,3 + 2,7–3,0 |
| "Lighting" | 6,7–8,7 | 6,8–7,1 |
| "TAA" | — | 5,3–5,4 |
| "Tonemap", con lo sharpening della TAA | 0,76–0,85 | 1,73–1,75 |
| **Frame della GPU** | **25,5–31,9** | **33,5–35,8** |

**Leggi prima:**

- [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md): come si misura, e le voci dell'occlusione ambientale, del pass della TAA, delle luci che non arrivano, della velocity di ciò che sta fermo, dell'ordine dei disegni e dell'anisotropia;
- la scheda [render](Docs/Moduli/render.md) e `engine/render/include/kay/render/RenderSettings.h`;
- le misure della v0.1 in ARCHITECTURE.md §9.

**Decisioni da prendere**, con la raccomandazione:

- **Un'ottimizzazione alla volta**, misurata prima e dopo con tre prove alternate, dalla vista qui sopra e da quelle di [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#come-si-misura). L'ordine segue il guadagno atteso:
  1. l'occlusione ambientale: Alta a mezza risoluzione sulle GPU deboli, poi i conti tolti dallo shader, poi lo schema che cambia a ogni frame con la TAA;
  2. il pass della TAA e lo sharpening;
  3. "Lighting";
  4. "GBuffer": la velocity di ciò che sta fermo, l'ordine dei disegni, l'anisotropia.
  Ci si ferma quando l'obiettivo è raggiunto con margine; ciò che resta rimane in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md). I livelli di dettaglio delle mesh restano in M8.2, perché chiedono meshoptimizer.
- **Default per le GPU deboli:** finché non arrivano i preset (M17.3), le impostazioni di default dipendono da una regola semplice, per esempio GPU integrata o poca memoria video, scritta in un solo punto di `render`. Si sceglie lavorando e si scrive in ARCHITECTURE.md §8.
- **Ciò che cambia l'immagine** si mostra al progetto con due catture prima di adottarlo.
- **La RTX 4060 non deve peggiorare:** ciò che cambia anche per lei si misura sul desktop, oppure resta solo sulle GPU deboli.

**Lavoro**

- [x] Misure di partenza: tre prove alternate, con e senza TAA, anche con l'ombra della spot.
- [x] Le ottimizzazioni, una alla volta, ognuna con la sua misura.
- [x] I default per le GPU deboli: lo stesso default su ogni GPU, deciso dal progetto (Note di lavoro).

**Test**

- I test di ogni pass toccato restano verdi; un'ottimizzazione che cambia i conti ha un test che confronta il risultato con la versione di prima, entro una tolleranza.
- La regola dei default: GPU integrata e dedicata danno le impostazioni attese.

**Fatto quando:**

- sulla 610M, a 1920 × 1080 con la TAA, la mediana del frame della GPU sta sotto i 25 ms in tutte e tre le prove, e possibilmente sotto i 22;
- la tabella prima e dopo è in ARCHITECTURE.md §9;
- le voci applicate sono in [Già fatte](Docs/ottimizzazioni.md#già-fatte), quelle che non rendono in [Provate e scartate](Docs/ottimizzazioni.md#provate-e-scartate);
- test verdi, zero messaggi della validation.

**Documenti:**

- scheda `render.md` (costi a 1080p, default per le GPU deboli) e `sandbox.md`, se cambiano le opzioni;
- [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md);
- ARCHITECTURE.md §5 (macchina minima), §8 e §9.

**Commit:** `M7.0: 1080p nativi sulla Radeon 610M`

**Note di lavoro**

Misure sulla 610M: build `release`, finestra `offscreen`, dalla camera della spot (`1.5,1.6,2.0,41,-12`) con l'esposizione a 4,3 EV dove non è scritto altro, mediana di 600 frame. "Prima" è il commit `31f6783`, ricostruito da un archivio di git; le prove si alternano tra le due build.

**Risultato.** A 1920 × 1080 con la TAA il frame della GPU scende al 78% circa, in ogni prova, ma il valore assoluto dipende dallo stato del portatile. Con l'alimentatore, il 17 dicembre alle 8, tre prove alternate:

| Vista | Prima | Dopo |
| --- | --- | --- |
| spot, TAA | 31,2–32,1 ms | 24,4–25,0 ms |
| spot, senza antialiasing | 22,9–25,3 | 18,4–19,2 |
| divano, TAA | 30,9–31,8 | 24,1–24,5 |
| angolo, TAA | 38,4–40,2 | 29,3–29,8 |
| spot, TAA, ombra della spot | 34,2–35,6 | 27,7–30,9 |
| spot, TAA, esposizione automatica | 30,9–31,8 | 24,9–25,9 |
| spot, TAA, camera che gira (`--camera-move 0,0,0,0.2`) | 34,3–35,7 | 27,3–29,1 |

La build "dopo" di queste prove ordinava ancora le parti per distanza (sotto, scartato): dalla spot non cambia nulla, dall'angolo 0,8 ms in meno, con la camera che gira 1,4 in più in "GBuffer". Un'ora dopo, con la batteria in carica e il profilo "balanced", la stessa prova dava 33,9–38,2 ms prima e 28,3–28,9 dopo. A 1280 × 720, tre prove alternate con l'alimentatore: spot con la TAA da 13,8–16,8 a 11,3–12,0 ms, divano da 13,4–17,6 a 11,4–12,2, angolo da 18,6–22,1 a 16,0–16,5, con l'ombra da 17,6–19,2 a 14,9–16,5, senza antialiasing da 10,3–12,9 a 9,1–9,8: 60 fps o più da ogni vista.

**L'obiettivo rivisto.** Il 17 dicembre 2026 il progetto ha deciso che la 610M non è più il riferimento della fascia bassa: è troppo debole per dimensionare su di lei le tecniche che l'engine vuole, e farlo lo limiterebbe. 1280 × 720 a 60 fps sulla 610M va bene per ora, e il requisito minimo dell'hardware va rivisto (ARCHITECTURE.md §8 e "Da decidere" in §9). Si continua però a sviluppare anche per lei, e l'engine deve girarci: quando una tecnica chiede delle ottimizzazioni per la 610M si fanno, chiedendo ogni volta fino a che punto, per tenere la resa grafica migliore. I 1080p a 40–45 fps, l'obiettivo del 16 dicembre, non sono più un obiettivo.

**Applicato, nell'ordine** (i guadagni nel dettaglio in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#già-fatte)):

1. **Occlusione ambientale Alta a mezza risoluzione come default**, su ogni GPU: costa meno di Media a piena anche sulla RTX 4060 ed è più vicina a Ultra, quindi una regola per le GPU deboli non serve (decisione del progetto, ARCHITECTURE.md §8). Per farla rendere: il pass nuovo "AmbientOcclusionDepth" copia profondità e normale di ogni blocco di 2 × 2 pixel in immagini piccole (`R32Float` e `Rg16Snorm`), il filtro lavora a mezza risoluzione (`R16Float`) e "AmbientOcclusionUpsample" riporta l'immagine a quella piena seguendo i bordi. Tutta l'occlusione da 10,6–11,6 a 5,2–5,5 ms a 1080p. In `rhi` i formati `R16Float` e `R32Float`.
2. **Un difetto trovato guardando le catture:** lungo le fessure larghe un pixel, come tra le ante della porta, l'occlusione a mezza risoluzione disegnava una fila di puntini. Venivano dal pixel in alto a sinistra di ogni blocco, che finiva sulla fessura in alcuni blocchi e non in altri. Ora "AmbientOcclusionDepth" sceglie la superficie che copre più pixel del blocco (profondità entro il 2%, normali entro circa 35°), a pari pixel la più rivolta alla camera. Resta una tratteggiatura leggera lungo le fessure orizzontali larghe circa due pixel, che si vede anche a piena risoluzione.
3. **La velocity solo per ciò che si muove.** Con la TAA le parti ferme usano pipeline che lasciano com'è il target della velocity (`rhi::GraphicsPipelineDesc::keptColorTargets`, con la funzione `independentBlend` del device), pulito a `kVelocityFromDepth`; la TAA ricava la loro velocity dalla profondità con una matrice di 3 righe calcolata dalla CPU nelle push constant (`TaaParams::previousClipFromClip`), nessuna a camera ferma. "GBuffer" −0,5 ms dalla spot, −1,5 dall'angolo; l'immagine a camera ferma resta identica byte per byte. La prima versione leggeva per ogni pixel tre matrici delle costanti del frame e costava 3 ms in "TAA": la segnalazione del progetto di uno scatto quando si inizia a muoversi è arrivata con quella build, mentre la GPU era divisa anche con le misure in corso.

**Provato e scartato** (numeri in [Provate e scartate](Docs/ottimizzazioni.md#provate-e-scartate)): lo schema del GTAO che cambia a ogni frame con la TAA; una regola per i pixel isolati nel filtro; le parti di "GBuffer" ordinate per distanza, per l'angolo più lontano o per il punto più vicino del box (+1,4–1,8 ms con la camera che gira); la salita dell'occlusione a piena risoluzione dentro "Lighting", che cresceva quanto il pass tolto; lo sharpening letto con il campionamento nearest.

**Dove va il tempo oggi, a 1080p dalla spot con la TAA:** "GBuffer" 6,2–6,5 ms, occlusione 5,2–5,5, "Lighting" 6,6–6,9 (limitato dai calcoli: circa 150 istruzioni per luce, sei luci), "TAA" 4,9–5,2, "Tonemap" 1,2–1,4 (lo sharpening ne vale circa 0,9). Il passo successivo più grande sono i conti a 16 bit in "Lighting" e "TAA": decisa il 17 dicembre come sotto-tappa M7.0b e rimandata lo stesso giorno, prima di scrivere codice, è in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#conti-a-16-bit-in-lighting-e-taa) con la base di partenza e il piano della prova.

**Test nuovi:** in `rhi`, una pipeline che lascia com'è un target e i formati nuovi; in `render`, la regola `FramePart::moving`, il default dell'occlusione, il cubo fermo con la camera che si sposta che dà la stessa immagine del cubo che si sposta con la camera ferma (con la ricostruzione rotta di proposito fallisce), il conteggio delle pipeline di F5 (38, con le sei di "GBuffer" che lasciano la velocity com'è). `ctest --preset debug` verde, anche su llvmpipe; la sandbox `debug` senza messaggi della validation con la TAA, l'MSAA a 4 e 8 campioni, le viste dell'occlusione e della velocity, l'occlusione a piena risoluzione, la risoluzione ridotta, la camera in movimento e l'ombra.

**Da verificare** sulla RTX 4060, da una persona: la catena nuova dell'occlusione e la velocity ricostruita a 2560 × 1440.

### M7.1 · Job system

**Stato:** fatto il 17 dicembre 2026

**Obiettivo.** `core` ha un job system: il programma ne crea uno, con un thread per core, e i sistemi gli affidano lavori, cicli paralleli e gruppi di lavori con dipendenze. Una configurazione con ThreadSanitizer prova che non ci sono corse sui dati condivisi.

**Leggi prima:**

- `engine/core/include/kay/core/Log.h` e `Handle.h`, per lo stile delle API;
- `cmake/KayDependencies.cmake` e `cmake/KayCompilerOptions.cmake` (sanitizer);
- `tests/CMakeLists.txt`: `kay_add_environment_test` e l'uso di `lsan.supp`.

**Decisioni da prendere**, con la raccomandazione:

- **enkiTS dietro un'API nostra** (`kay/core/JobSystem.h`, con l'implementazione nascosta): nessun header di enkiTS fuori da `core`.
  - `JobSystem::create(desc)` crea il job system.
  - `parallelFor(count, minBatch, fn(begin, end, thread))` divide un ciclo tra i thread.
  - I gruppi di lavori hanno un `wait`: chi aspetta esegue intanto altri lavori. Un gruppo può dipendere da altri.
  - `threadIndex()` serve per i dati di ogni thread.
  - Alcuni lavori girano solo sul thread principale (i *pinned task* di enkiTS): servono per le chiamate che SDL vuole lì.
- **Thread:** il pool si dimensiona a runtime: di default uno in meno dei thread hardware, perché anche il thread principale lavora, e mai più di `maxThreads`, un'impostazione (da M7.5 una CVar). Con `threadCount = 1` tutto gira sul thread principale: serve ai test e ai confronti.
  - Work stealing: ogni thread ha la sua coda e, quando è vuota, prende lavori dalle altre; enkiTS lo fa già.
  - L'opzione per riservare due o più thread (console, certo hardware) si valuta più avanti; l'API non deve impedirla.
- **Regole per i lavori:** niente `rhi` (non è thread-safe), niente finestra né input. Il log si può usare: ha un mutex.
- **ThreadSanitizer:** `KAY_SANITIZERS` accetta anche il valore `thread`; oggi `ON` vuol dire ASan e UBSan.
  - Cartella di build: `build/tsan`.
  - Se i driver danno falsi allarmi, le soppressioni vanno in `tests/tsan.supp`.
- **Stato globale:** enkiTS potrebbe tenere il numero del thread in una variabile per thread (da verificare). In quel caso l'eccezione si scrive in ARCHITECTURE.md §8, come per volk.

**Lavoro**

- [x] enkiTS in `KayDependencies.cmake`.
- [x] `JobSystem.h` e la sua implementazione, con i nomi dei thread (visibili in gdb e in Tracy).
- [x] La configurazione con ThreadSanitizer.

**Test** (`tests/core/JobSystemTests.cpp`)

- `parallelFor` visita ogni indice esattamente una volta.
- Funzionano i lavori annidati e le dipendenze.
- `wait` con un solo thread non si blocca.
- 100.000 lavori minuscoli finiscono tutti.
- La distruzione aspetta i lavori in corso.
- Tutto passa anche in `build/tsan`.

**Fatto quando:**

- test verdi, anche con ThreadSanitizer;
- costo di un lavoro vuoto e accelerazione di un `parallelFor` misurati sulla Ryzen 7 2700 (16 thread) e sulla Ryzen 5 7520U (8 thread).

**Documenti:**

- scheda `core.md` (job system);
- ARCHITECTURE.md §2 (enkiTS), §8 e §9;
- CLAUDE.md (build con ThreadSanitizer).

**Commit:** `M7.1: job system`

**Note di lavoro**

- **Fatto il 17 dicembre 2026.** enkiTS 1.12 (zlib, uscita a luglio 2026) da `FetchContent`, senza interfaccia C né esempi, legato solo a `kay-core` e compilato con i sanitizer quando sono accesi. `kay/core/JobSystem.h`: `JobSystem::create(desc)`, `Job` (una funzione su un intervallo di indici, a gruppi di almeno `minBatch`), `dependsOn`, `submit`, `wait`, `parallelFor`, `MainThreadJob` con `runMainThreadJobs`, `threadIndex` e `threadCount`, `waitForAll`. I thread si chiamano `kay-job-N` (`pthread_setname_np` dalla callback di avvio di enkiTS; su Windows `SetThreadDescription`, in M18.2). L'API scelta segue le raccomandazioni qui sopra.
- **enkiTS e lo stato globale:** il numero di ogni thread sta in una variabile `static thread_local` di `TaskScheduler.cpp` (`gtl_threadNum`). Quindi un solo job system alla volta per processo, come per il `rhi::Device`; l'eccezione è scritta in ARCHITECTURE.md §8.
- **Dipendenze in enkiTS:** si inviano solo le radici; inviando una radice enkiTS segna come in corso tutti i lavori che ne dipendono, anche indiretti, quindi `wait` sull'ultimo della catena funziona subito. Reinviare una radice fa ripartire tutta la catena. Chi aspetta sul thread principale esegue anche i `MainThreadJob` in coda (`TryRunTask` chiama `RunPinnedTasks`).
- **Con un thread solo** (`threadCount = 1`) enkiTS non crea thread e i lavori girano dentro `wait` e `parallelFor`, sul thread chiamante: provato dai test.
- **Misure**, build `release`, Ryzen 5 7520U (4 core, 8 thread), alimentatore collegato, tre prove: un lavoro vuoto inviato e aspettato da solo 0,53–0,81 µs; 100.000 lavori vuoti inviati insieme 134–140 ns l'uno; un `parallelFor` di 4 milioni di indici, 64 operazioni ciascuno, da 72–74 ms su un thread a 12,7–14,6 ms su tutti, cioè 5,0–5,7 volte più veloce. Il test che misura è saltato di default (`--test-case='core::JobSystem: cost*' --no-skip -s`). Sulla Ryzen 7 2700 la misura va fatta da una persona.
- **ThreadSanitizer:** `KAY_SANITIZERS` è diventata una stringa: `OFF`, `ON` (ASan e UBSan, come prima) o `thread`; ctest passa `tests/tsan.supp` alle build con il sanitizer. Sul portatile mancava la libreria `libtsan` (`sudo dnf install libtsan`, installata dal progetto il 17 dicembre). La build completa in `build/tsan` è stata fermata: sul portatile, con 7 GB, va stretta. Il job system è stato provato con una build mirata, `core`, enkiTS e `tests/core/JobSystemTests.cpp` compilati con `-fsanitize=thread`: tutti i casi verdi, ma in 2 prove su 3 il sanitizer segnalava corse dentro enkiTS. Quando un lavoro finisce, `TaskComplete` legge i `Dependency` dei lavori che ne dipendono e poi conta con `fetch_add(memory_order_release)`: chi fa l'ultimo conto esegue il dipendente senza un *acquire*, e il sanitizer non vede l'ordine tra quelle letture e la distruzione dei `Dependency` quando il dipendente ha finito. Le letture vengono sempre prima, perché il dipendente non può partire prima del conto che le segue; la correzione spetta a enkiTS (`memory_order_acq_rel`). La soppressione, solo per quella funzione di enkiTS, è in `tests/tsan.supp`; con lei sei prove di fila senza segnalazioni. GCC avvisa anche che il sanitizer non vede `atomic_thread_fence`, che enkiTS usa altrove.
- **Da verificare:** la suite intera in `build/tsan`, sulla macchina con più memoria; la misura sulla Ryzen 7 2700.
- **Test:** `tests/core/JobSystemTests.cpp`, otto casi: ogni indice una volta sola con 1, 2 e 4 thread e gruppi da 1, 7 e 1000; una catena a rombo di dipendenze e lavori annidati; un thread solo; 100.000 lavori; i `MainThreadJob` inviati da un altro thread; la distruzione che aspetta; lo spostamento. Verdi cinque volte di fila, anche su llvmpipe con la suite intera.

### M7.2 · Caricamento in parallelo

**Stato:** fatto il 17 dicembre 2026

**Obiettivo.** `loadGltf` decodifica le immagini e ne calcola le mipmap in parallelo. Oggi la stanza si legge in 2,1–2,3 s sulla 610M (`release`), e quasi tutto il tempo va nelle 31 immagini: con il job system deve bastarne una frazione.

**Leggi prima:**

- `engine/assets/src/SceneAsset.cpp` (`loadGltf`, decodifica delle immagini);
- `engine/assets/src/Image.cpp` (mipmap);
- le misure di M4.4 nelle sue note di lavoro.

**Decisioni da prendere**, con la raccomandazione:

- `loadGltf(path, jobs)`: senza job system il caricamento resta in serie.
- Un lavoro per immagine; le mipmap delle immagini grandi si dividono per righe.
- Il risultato è identico a quello in serie.
- Il caricamento sulla GPU resta sul thread principale; diventa asincrono in M8.5.
- La sandbox ha `--threads N`: con 1 il caricamento è in serie, per i confronti.

**Lavoro**

- [x] `assets`: decodifica e mipmap nei lavori.
- [x] Sandbox: crea il job system all'avvio; `--threads`.

**Test**

- Il caricamento in parallelo dà lo stesso risultato di quello in serie (vertici e pixel di ogni livello), con 1 e con più thread.
- Nessuna segnalazione di ThreadSanitizer.

**Fatto quando:** la stanza è misurata in serie e in parallelo sulle due macchine; sulla 610M si carica in meno di 1 s.

**Documenti:**

- schede `assets.md` e `sandbox.md`;
- ARCHITECTURE.md §9.

**Commit:** `M7.2: caricamento in parallelo`

**Note di lavoro**

- **Fatto il 17 dicembre 2026.** `loadGltf(path, jobs)`, con `jobs` facoltativo: le decisioni sono quelle raccomandate qui sopra, tranne le mipmap divise per righe, non fatte, perché un lavoro per immagine basta finché le immagini sono più dei thread (31 nella stanza, 8 thread sulla 7520U); si rivalutano se una scena ha poche immagini grandi.
- **Come:** `ImageLoader` lavora in due fasi. I materiali chiedono le loro texture, e ogni coppia immagine e spazio colore riceve un numero di richiesta, nell'ordine del primo uso, come prima l'indice; poi `decode` carica tutte le richieste, con `parallelFor` quando c'è un job system, e le aggiunge a `SceneAsset::images` nell'ordine delle richieste, saltando quelle fallite; infine gli indici delle texture dei materiali passano dai numeri di richiesta agli indici veri, prima delle mesh, che guardano le normal map. Il risultato è lo stesso di prima, byte per byte; cambia solo l'ordine di alcune righe del log quando un'immagine non si carica. stb_image tiene il motivo dell'errore in una variabile per thread (`STBI_THREAD_LOCAL`) e non ha altro stato globale che `Image.cpp` tocchi; la tabella sRGB di `Image.cpp` è una statica locale, inizializzata una volta.
- **Sandbox:** crea il job system prima di caricare la scena, `--threads N` (1–256) ne sceglie i thread, il log dice quanti sono.
- **Test:** `assets::loadGltf: with a job system the images decode in parallel and the scene is the same`, con `scene.gltf` e `scene.glb`, con 1 e con 4 thread: stesse immagini (nomi, dimensioni, pixel di ogni livello), stessi indici delle texture, stesse mesh; e senza le immagini accanto al `.gltf` ogni slot resta vuoto anche in parallelo.
- **Misure**, build `release`, Ryzen 5 7520U (8 thread), alimentatore collegato, tre prove alternate con `--frames 1`: la stanza si legge in 2011–2035 ms con `--threads 1` e in 562–578 ms con 8 thread, 3,5 volte più veloce, sotto l'obiettivo di 1 s; il caricamento sulla GPU resta 63–78 ms. In `debug` 2,2 s invece di 7,5. Un primo giro di misure, nel pomeriggio, aveva dato 21 s e 6 s: il processore restava a 400 MHz anche sotto carico, per un limite di consumo esterno, e un riavvio lo ha sbloccato. Prima di misurare conviene guardare `grep MHz /proc/cpuinfo` sotto carico. Sulla Ryzen 7 2700 (16 thread) la misura va fatta da una persona.
- **ThreadSanitizer:** come in M7.1, con una build mirata (`core`, `math`, `assets` ed enkiTS compilati con `-fsanitize=thread` e un piccolo programma che carica `scene.gltf`, `scene.glb` e la stanza con 4 e con 8 thread): tre prove senza segnalazioni.

### M7.3 · Tracy e storico dei frame

**Stato:** fatto il 30 dicembre 2026

**Obiettivo.** Nelle build `profile` Tracy mostra le zone della CPU (ciclo principale, pass, caricamento, lavori) e della GPU (i timer dei pass). Il pannello mostra un grafico degli ultimi frame, dove si vedono gli scatti. Si misurano due opzioni di build: LTO e x86-64-v3.

**Leggi prima:**

- `engine/rhi/src/Device.cpp`: i timer della GPU (`readFrameTimings`);
- `engine/render/src/RenderGraph.cpp`: il timer di ogni pass;
- `engine/render/src/TimingAverages.cpp` e `DebugPanel.cpp`;
- `CMakePresets.json`.

**Decisioni da prendere**, con la raccomandazione:

- **Tracy 0.13**, solo con l'opzione `KAY_TRACY=ON`, accesa nel preset `profile` e spenta in `debug` e `release`. *Decisa il 17 dicembre 2026:* Tracy **0.15.0**, l'ultima (la 0.13.1 è del dicembre 2025); la finestra del profiler deve avere la stessa versione.
  - Con `TRACY_ON_DEMAND` raccoglie dati solo mentre il profiler è collegato.
  - Con `TRACY_ONLY_LOCALHOST` non accetta connessioni da altre macchine.
- **Macro** in `kay/core/Profile.h` (`KAY_PROFILE_ZONE`, `KAY_PROFILE_FRAME`, `KAY_PROFILE_THREAD`), vuote senza Tracy.
- **Zone della GPU** in `rhi`, dai timer che il render graph apre già per ogni pass, con il contesto Vulkan di Tracy.
  - Dove c'è, si usano i timestamp calibrati di `VK_EXT_calibrated_timestamps`, che allineano gli orologi di CPU e GPU.
  - La loro presenza in R580 e in RADV è da verificare.
- **Storico dei frame:**
  - gli ultimi 600 frame: CPU, GPU e intervallo tra i frame;
  - le linee del budget, a 16,6 e a 33,3 ms;
  - l'1% dei frame più lenti e il numero dei frame oltre la soglia.
  - Si disegna con i grafici di ImGui, senza ImPlot.
- **LTO e `-march=x86-64-v3`:** si misurano tempo di caricamento, CPU per frame, dimensione del binario e tempo di build.
  - Si adottano nel preset `release` solo se aiutano, con una riga in ARCHITECTURE.md §8.
  - Entrambe le CPU minime hanno AVX2, ma una build x86-64-v3 non parte sulle CPU più vecchie: va deciso se distribuirne due.

- *Decise il 17 dicembre 2026:* sul portatile si compilano solo gli strumenti a riga di comando di Tracy, `tracy-capture` e `tracy-csvexport`, e l'allineamento delle zone della CPU e della GPU si controlla dai dati esportati; la finestra del profiler si compila più avanti, sul desktop o qui. LTO e x86-64-v3 si misurano entrambe sul portatile, una build alla volta.

**Lavoro**

- [x] Tracy in `KayDependencies.cmake` e `Profile.h`.
- [x] Zone nel ciclo della sandbox, nel render graph, nel caricamento e nel job system.
- [x] Contesto GPU di Tracy in `rhi`.
- [x] Storico dei frame nel pannello.
- [x] Misure di LTO e x86-64-v3.

**Test**

- Lo storico: percentili e numero dei frame oltre la soglia su sequenze note.
- Senza Tracy, la build non contiene simboli di Tracy.

**Fatto quando:**

- una cattura di Tracy della stanza mostra zone della CPU e della GPU allineate;
- il pannello mostra lo storico;
- le misure di LTO e x86-64-v3 sono scritte;
- test verdi.

**Documenti:**

- schede `core.md` (profiling), `rhi.md`, `render.md` e `sandbox.md`;
- ARCHITECTURE.md §2 (Tracy), §8 e §9;
- CLAUDE.md (come si usa Tracy).

**Commit:** `M7.3: Tracy e storico dei frame`

**Note di lavoro**

- **Fatta il 30 dicembre 2026**, in sette pacchetti: P1 (opzioni, Tracy, `Profile.h`) sul portatile il 18 dicembre, P2–P7 su una terza macchina, workstation1 (Ryzen 3 5300U, Radeon "Lucienne"), dove sono state fatte anche le misure di P6.
- **Resta da verificare**, quando ci sarà il desktop con la RTX 4060: le zone della GPU e i timestamp calibrati sul driver NVIDIA, con `check_alignment.py`. Non è misurato nemmeno il costo delle zone in `profile` senza un profiler collegato. La finestra del profiler di Tracy non è stata compilata: le catture si controllano dai dati esportati.
- **Il progetto e le critiche sono persi** (30 dicembre 2026): stavano solo sul portatile, che ha smesso di funzionare. I pacchetti da P3 in poi sono stati riprogettati da questo piano. Erano fuori da git, come i documenti di ricerca: `build/m73-ref/m73-design.json` (i sette pacchetti con le istruzioni), `build/m73-ref/m73-critiques.json` (29 critiche, una bloccante e sette maggiori, da applicare pacchetto per pacchetto) e il materiale della ricerca in `build/m73-ref/m73/`.
- **Cartelle di build nuove:** `build/profile` (Tracy acceso), `build/debug-tracy` (debug con Tracy, per i percorsi di Tracy con i validation layer), `build/tmp` (il `TMPDIR` delle build pesanti, perché `/tmp` qui è in RAM).
- **Appunti dei pacchetti:**
  - **P2, 30 dicembre 2026: zone della CPU**, sulla stessa terza macchina, dal piano e da queste note: il progetto e le critiche di `build/m73-ref/` stanno sul portatile, quindi le critiche su P2 non sono state lette.
    - Le zone stanno dentro le funzioni dei moduli e non attorno alle chiamate nella sandbox: ogni programma che usa l'engine le ha. L'elenco è in `core.md`, sezione Profiling. Hanno nomi letterali, tranne quelle dei pass (`KAY_PROFILE_ZONE_DYNAMIC`), che prendono il nome del pass, lo stesso del timer della GPU: P3 può abbinarle.
    - `KAY_PROFILE_FRAME` sta nella sandbox, dopo `Device::endFrame`: un frame saltato non conta. I thread del job system danno il loro nome anche a Tracy.
    - `--wait-for-profiler` aspetta prima di avviare SDL, perché dopo Ctrl+C e SIGTERM diventano eventi che lì nessuno legge. Senza Tracy la sandbox lo dice ed esce con codice 2.
    - Verifica: cattura della stanza con `tracy-capture` 0.15.0, 300 frame su `offscreen`: 8.551 zone, 300 per ogni pass (299 per "ImGui", che nel primo frame non c'è), 31 `Decode image` divise su 8 thread, nessuna zona che si accavalla a un'altra sullo stesso thread. `ctest` 12 voci su 12 in `debug`, `profile` e `debug-tracy`; sandbox con codice 0, senza messaggi della validation.
    - Gli strumenti di Tracy sono compilati anche qui, in `build/tracy-tools/`, con i comandi di `tools/tracy/README.md` e PPQSort con la patch: funzionano. `patch` serve nel `PATH` anche per il configure di `csvexport`. `tracy-csvexport -V` scrive "0.15.0 / unknown" anche con `GIT_REV`.
    - Il costo delle zone senza profiler collegato non è misurato.
  - **P3, 30 dicembre 2026: zone della GPU**, riprogettato da questo piano.
    - `rhi/src/GpuProfiler` (privato, vuoto senza Tracy) apre e chiude una zona in `CommandList::beginTimer` ed `endTimer`, sul contesto Vulkan di Tracy. Si compila solo con `KAY_TRACY`.
    - **Il contesto nasce quando un profiler è collegato**, in `beginFrame`, non con il device: Tracy numera i contesti con un byte e al 257° si ferma con un assert, e i test creano più device di così in un processo. Così, senza profiler, non c'è nemmeno un timestamp in più.
    - I timestamp calibrati ci sono su RADV (Mesa 26.3.2), non su llvmpipe, che ha provato il percorso senza. **Da verificare sul driver NVIDIA** della RTX 4060 e nel ramo R580.
    - Per M7.7: il contesto non è thread-safe. Con i comandi registrati su più thread serve un contesto per thread, o le zone aperte da uno solo.
    - `-Wno-maybe-uninitialized` per il solo `GpuProfiler.cpp`: un falso allarme dentro `TracyVulkan.hpp`, che GCC dà dopo l'inlining e che la cartella di sistema non ferma.
    - `queryList` è passata da `Device.cpp` a `DeviceImpl.h`, perché la usano in due.
    - Verifica: cattura della stanza, 300 frame, 3.299 zone, nessuna sovrapposta. Ogni frame della GPU comincia almeno 0,22 ms dopo l'inizio del suo `Submit`, e l'attesa della CPU finisce almeno 0,08 ms dopo la GPU. Lo stesso con `debug-tracy` e la validation, sulla Radeon e su llvmpipe, senza messaggi. `ctest` 12 voci su 12 in `debug`, `profile` e `debug-tracy`.
    - Limite: in una seconda cattura dello stesso programma le zone della GPU dei primi due frame sono spostate (−8,3 e −0,6 ms). `check_alignment.py` (P5) deve usare la prima cattura, con `--wait-for-profiler`.
    - Costo con il profiler collegato, stanza a 1280×720 in `profile`, 400 frame, tre prove alternate: GPU 9,06–9,24 ms contro 9,03–9,32 senza; CPU 0,60–0,64 contro 0,57–0,61.
  - **P6, 30 dicembre 2026: LTO e x86-64-v3, misurate e non adottate.** La tabella è in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#lto-e-x86-64-v3), la decisione in ARCHITECTURE.md §8.
    - Quattro build da zero, una alla volta, in cartelle temporanee, poi cancellate; prove alternate, un'esecuzione alla volta.
    - Le suite delle varianti, lanciate insieme, hanno rivelato un difetto di un test: `the pipeline cache is saved and one from another GPU is ignored` usava un file a nome fisso in `/tmp/kay-tests`, e due suite insieme si scontravano (12 processi falliti su 18, con tre copie della stessa build). Ora usa `ScratchDirectory`: 24 su 24 a posto.
  - **P5, 30 dicembre 2026: cattura della stanza e controllo dell'allineamento.**
    - `tools/tracy/check_alignment.py` legge una cattura con `tracy-csvexport` e abbina la n-esima zona della GPU di un pass alla n-esima zona della CPU con lo stesso nome. La GPU non può cominciare un frame prima del suo `Submit`, e la CPU non può smettere di aspettarlo prima che la GPU l'abbia finito: i due margini più piccoli limitano l'errore da entrambi i lati.
    - Stanza, `profile`, 300 frame: 3.299 zone della GPU, al massimo 0,054 ms in ritardo o 0,080 in anticipo. Con `debug-tracy` e la validation, 150 frame: 0,384 e 0,252. Su llvmpipe, senza timestamp calibrati, 200 frame del cubo: allineate.
    - Lo script fallisce quando deve: zone della GPU spostate di −0,06, +0,09, ±1 e ±20 ms, una zona mancante, una troppo lunga, i primi 50 frame mancanti, nessuna zona della GPU, un file che non è una cattura, lo strumento che non c'è.
    - Non è una voce di ctest: chiede gli strumenti di Tracy, che la build non compila.
  - **P4, 30 dicembre 2026: storico dei frame**, progettato da questo piano.
    - `FrameTimings::intervalMilliseconds`, da `endFrame` a `endFrame`, con `intervalAvailable` falso per il primo frame e dopo un frame saltato. La sandbox tiene ancora il suo cronometro per le statistiche di `--frames`.
    - `render::FrameHistory`, senza GPU: 600 frame, mediana, 99° percentile e massimo al rango più vicino, come le statistiche di `--frames`, e i frame oltre un limite. "L'1% dei frame più lenti" del piano è il 99° percentile, non la media di quei frame.
    - **La soglia dei frame in ritardo è il budget più il 20%** (20 e 40 ms), non il budget. Misurato in una finestra Wayland a 60 Hz, senza scatti: mediana 16,64–16,66 ms, p99 17,6, massimo 18,7. Contando da 16,67 metà dei frame sarebbe in ritardo.
    - **Una colonna ogni due frame, con il massimo dei due:** `PlotHistogram`, più stretto dei suoi dati, salta dei campioni e perderebbe proprio gli scatti. I frame si raggruppano per numero e non per età, così le colonne non cambiano altezza mentre scorrono.
    - La scala è fissa, 0–50 ms, uguale per i tre grafici.
    - Il pannello ora supera i 720 pixel di altezza già con le impostazioni, e scorre; il test dei controlli usa una finestra finta più alta, perché ImGui ignora i controlli fuori vista.
    - Verifica: `ctest` 12 voci su 12 in `debug`, `profile`, `debug-tracy` e `release`; sandbox con codice 0 e la validation, su Wayland e su llvmpipe. Costo in `render.md`: circa 0,05 ms di CPU e 0,01 di GPU.
  - **Controllo di P1, 30 dicembre 2026**, su una terza macchina (Radeon "Lucienne" integrata, 8 thread, 14 GB, Mesa 26.3.2), con `profile` e `debug-tracy` compilati da zero, senza warning. `ctest` 12 voci su 12 in entrambe. Le macro rifiutano gli stessi nomi con e senza Tracy. `kay-tracy-symbols` fallisce quando deve: su `debug` con `KAY_TRACY=ON` e su `profile` con `KAY_TRACY=OFF`. Con `KAY_LTO` e `KAY_X86_64_V3` le opzioni arrivano a moduli, sandbox e test e non alle librerie di terzi. Il client ascolta solo su 127.0.0.1:8086. Il costruttore di `ScopedZone` scelto da `ProfileZoneDynamic` è quello giusto (`depth`, `is_active`), e non quello, simile, che comincia con il colore. Nessuna modifica al codice.
  - **P1, 18 dicembre 2026: opzioni, Tracy, `Profile.h`, test dei simboli.** Nuove opzioni CMake `KAY_TRACY`, accesa solo nel preset `profile` (che ora lo dice nella descrizione), `KAY_LTO` e `KAY_X86_64_V3`, spente; la riga `Options:` del configure le mostra. `KAY_LTO` accende `CMAKE_INTERPROCEDURAL_OPTIMIZATION` dopo `KayDependencies`, quindi solo per moduli, sandbox e test; `KAY_X86_64_V3` è il nuovo target `kay-architecture` (`-march=x86-64-v3`, `/arch:AVX2` con MSVC), collegato da `kay-engine-options` e dai test, non dalle librerie di terzi. Tracy 0.15.0 arriva con FetchContent (URL e SHA256 decisi) nel target `TracyClient`, che `kay-core` collega PUBLIC; `kay-core` definisce `KAY_TRACY_ENABLED` (0 o 1). Nuovo header `kay/core/Profile.h`: `KAY_PROFILE_ZONE`, `KAY_PROFILE_ZONE_DYNAMIC`, `KAY_PROFILE_FRAME`, `KAY_PROFILE_THREAD`, `KAY_PROFILE_CONNECTED` e `kay::kProfilerEnabled`. Ancora nessuna zona: le mette P2.
  - **Interruttori di Tracy:** oltre a `TRACY_ON_DEMAND` e `TRACY_ONLY_LOCALHOST`, spenti gli stack delle chiamate (`TRACY_NO_CALLSTACK`: niente libbacktrace né thread dei simboli), il tracing di sistema (`TRACY_NO_SYSTEM_TRACING`: chiede root), le immagini dei frame (`TRACY_NO_FRAME_IMAGE`: un thread in meno) e il gestore dei crash (`TRACY_NO_CRASH_HANDLER`: prenderebbe i segnali che vorrà il gestore di M7.6 e tratterebbe SIGPIPE come un crash); disattivata anche la ricerca del ROCm profiler SDK, che Tracy collegherebbe dove ROCm è installato. Il broadcast resta acceso, solo verso 127.255.255.255.
  - **Licenze:** `bin/licenses/Tracy/` ha `LICENSE` e i tre file del client che portano in testa il testo della loro licenza, da riprodurre nelle distribuzioni binarie: LZ4 (BSD-2-Clause), la ConcurrentQueue di moodycamel (BSD semplificata) e SPSCQueue (MIT). Le note dell'indice citano anche rpmalloc (pubblico dominio) e dicono che libbacktrace non c'è, perché gli stack sono spenti.
  - **Test:** voce ctest `kay-tracy-symbols` (`tests/CheckTracySymbols.cmake`, `nm -C` su `kay-tests` e `kay-sandbox`). Senza Tracy nessun simbolo può contenere "tracy", in nessuna combinazione di maiuscole, e la voce fallisce elencando i primi dieci; con Tracy i simboli devono esserci in almeno uno dei due programmi, il che mostra che il controllo li vede; un programma senza simboli `kay::`, cioè strippato, fa fallire. Stampa quante volte "tracy" compare in ciascuno: in `debug` 0 e 0, in `profile` 597 in `kay-tests` e 595 in `kay-sandbox`. Provato anche sui casi che devono fallire (simboli di Tracy senza `KAY_TRACY`, nessun simbolo con `KAY_TRACY`, programma strippato, file mancante). Caso doctest `core::Profile: the macros run without a profiler`. Regola per i pacchetti dopo, scritta anche in `CheckTracySymbols.cmake` e in `Profile.h`: senza Tracy nessun identificatore che diventa un simbolo può contenere "tracy"; il codice solo per Tracy sta sotto `#if KAY_TRACY_ENABLED` o in file compilati solo con `KAY_TRACY`.
  - **Diverso dal progetto, per le critiche:** `target_link_libraries(TracyClient PRIVATE kay-sanitizers)` faceva fallire `cmake --preset profile` alla generazione, perché Tracy esporta e installa sempre `TracyClient` e CMake rifiuta di esportare un target che ne richiede uno fuori dal suo export set: ora `TracyClient` prende solo le opzioni di compilazione dei sanitizer (`$<TARGET_PROPERTY:kay-sanitizers,INTERFACE_COMPILE_OPTIONS>`). Con Tracy il test dei simboli chiede i simboli in almeno un programma, non in tutti. Il caso di test controlla che `KAY_PROFILE_CONNECTED()` sia falso solo senza Tracy: con Tracy dipende dalla macchina, perché una cattura in attesa sulla porta si collega a qualunque programma con Tracy. Licenze: i tre file e le note qui sopra.
  - **Diverso dal progetto, scelte mie in `Profile.h`:** `KAY_PROFILE_ZONE_DYNAMIC` passa per una piccola classe, `kay::detail::ProfileZoneDynamic`, il cui costruttore riceve il nome: così un nome temporaneo (una stringa costruita per la zona) vive finché Tracy non l'ha copiato, mentre con le due dichiarazioni del progetto lo `std::string_view` restava appeso. Senza Tracy `KAY_PROFILE_ZONE_DYNAMIC` e `KAY_PROFILE_THREAD` controllano il tipo del nome dentro `sizeof`, senza calcolarlo, come già `KAY_PROFILE_ZONE`: le build senza Tracy rifiutano gli stessi nomi di quelle con Tracy (provato: `s.c_str()` e un `const char*` in `KAY_PROFILE_ZONE`, una `std::string` in `KAY_PROFILE_THREAD`, un numero in `KAY_PROFILE_ZONE_DYNAMIC` non compilano in nessuna delle due).
  - **`dlclose` e il client sempre presente in `profile`:** il client di Tracy definisce `dlclose()` come una funzione che non fa nulla (`client/TracyOverride.cpp`, per gli stack delle chiamate) e i programmi la esportano (`nm -D`), quindi con Tracy nessuna libreria viene mai scaricata, nemmeno i driver e i layer di Vulkan. Inoltre la chiamata a `dlclose` di volk (`volkFinalize`) basta a far entrare tutto il client, che è un solo file oggetto, in ogni programma che collega volk: la sandbox di `profile` contiene già Tracy, con il suo thread e la calibrazione di circa 0,2 s all'avvio, anche senza zone (la critica che lo escludeva non teneva conto di volk). In `profile` ogni voce di ctest parte circa 0,2 s dopo: le voci d'ambiente passano da 0,01–0,09 s a 0,23–0,31 s. I risultati sulla vita del loader e sullo scaricamento delle librerie valgono solo per `debug` e `release`. Da scrivere in ARCHITECTURE.md §2, `core.md` e CLAUDE.md (P7); intanto è scritto accanto al blocco di Tracy in `KayDependencies.cmake`.
  - **Strumenti di Tracy:** i comandi per compilarli sono in [tools/tracy/README.md](tools/tracy/README.md). `tracy-capture` è in RelWithDebInfo senza `NDEBUG`, che tiene gli assert del server; si compila solo quel target, senza il demone. Non mettere la policy CMP0168 a NEW (`CMAKE_POLICY_DEFAULT_CMP0168`, o un minimo di policy da 3.30 in su): con FetchContent diretto CPM passa la patch a `patch` nel modo sbagliato e non applica nulla.
  - **Controllo di `KAY_LTO` e `KAY_X86_64_V3`:** configure `release` in una cartella temporanea con le due opzioni accese, compilato solo `kay-core`: i file dei moduli e della sandbox hanno `-march=x86-64-v3` e `-flto=auto -fno-fat-lto-objects`, e l'archivio passa per `gcc-ar`; enkiTS, `kay-imgui`, volk e vk-bootstrap non hanno né l'uno né l'altro. Cartella cancellata. Per P6, dalle critiche: al link `-flto=auto` lancia fino a 8 processi, qualunque sia `--parallel`, e scrive in `$TMPDIR`.
  - **Verifiche:** `debug` e `profile` ricompilati da zero con `--parallel 2`, senza warning (a batteria, solo indicativo: 101 s e 165 s); `ctest` 11 voci su 11 in entrambe; sandbox con `--frames 30` su `offscreen`: codice 0 in `profile` e in `debug`, qui con la validation accesa. Poiché `profile` spegne la validation, anche una build `debug` con Tracy (`cmake --preset debug -B build/debug-tracy -DKAY_TRACY=ON`, lasciata per P3): senza warning, `ctest` 11 su 11, sandbox con codice 0 e con la validation accesa, quindi il client di Tracy e il suo `dlclose` non disturbano i layer. I file di riferimento del progetto stanno ora in `build/m73-ref/m73/designer/reference/`, fuori da `/tmp`.

### M7.4 · Memoria per categorie e allocazioni nel frame

**Stato:** fatto il 30 dicembre 2026

**Obiettivo.** Il pannello mostra la memoria di sistema e quella video divise per categoria. Un test conta le allocazioni di un frame a regime: l'obiettivo è zero, come chiede il principio "nessuna allocazione dentro il frame".

**Leggi prima:**

- `engine/rhi/src/DeviceMemory.cpp` (`memoryStats`);
- `engine/render/src/RenderGraph.cpp` e `TexturePool.cpp`;
- `engine/render/src/DebugPanel.cpp`.

**Decisioni da prendere**, con la raccomandazione:

- **Memoria video per categoria**, in `rhi`: texture, target (le temporanee del grafo), buffer, staging. La categoria si ricava dagli usi.
- **Memoria di sistema:**
  - il totale del processo (RSS, da `/proc/self/statm`);
  - i conti dei sistemi grandi (asset, scena, render), dichiarati dai sistemi stessi.
  - L'engine non intercetta `malloc`.
- **Allocazioni nel frame:**
  - un test sostituisce `operator new` nell'eseguibile dei test e conta le allocazioni di 100 frame del `Renderer`, dopo i primi 10;
  - dove non si arriva a zero si usa un allocatore lineare per frame (`core::LinearArena`, uno per thread) o si riserva la capacità prima;
  - le allocazioni che restano si scrivono, con il loro motivo.
- **Zone di memoria di Tracy** nelle build `profile`.
- **Prova di mimalloc (D7):** solo una misura (approvata il 16 dicembre 2026); si adotta solo se il progetto lo decide dopo averla vista.

**Lavoro**

- [x] `rhi`: categorie in `memoryStats`.
- [x] `core`: `LinearArena`, se il test la chiede.
- [x] Pannello: sezione "Memoria".
- [x] Il test delle allocazioni.

**Test**

- I conti per categoria tornano: la loro somma è uguale al totale.
- `LinearArena`: allineamento, esaurimento, azzeramento.
- Le allocazioni nel frame, come sopra.

**Fatto quando:**

- test verdi;
- le allocazioni per frame a regime sono zero, o ognuna di quelle rimaste ha il suo motivo scritto;
- la memoria della stanza è misurata per categoria sulle due macchine.

**Documenti:**

- schede `core.md`, `rhi.md` e `render.md`;
- ARCHITECTURE.md §8 e §9.

**Commit:** `M7.4: memoria per categorie e allocazioni nel frame`

**Note di lavoro**

- **Divisa in parti**, ognuna con il suo commit e il suo push: P1, le categorie della memoria video; P2, le allocazioni nel frame; P3, la memoria di sistema e la sezione "Memoria" del pannello; P4, le zone di memoria di Tracy; P5, la prova di mimalloc; P6, le misure e i documenti.
- **P1, 30 dicembre 2026: memoria video per categoria.** `MemoryStats::videoMemoryByCategory`, con `Textures`, `Targets`, `Buffers` e `Staging`. Contano solo gli heap della memoria video, così la somma è `videoMemoryUsed`; un test lo controlla, sulla Radeon e su llvmpipe.
  - Ogni allocazione di VMA porta la sua categoria nei dati utente, e passa per `countAllocation`, `freeBuffer` e `freeImage`: chi libera non deve sapere a che cosa serviva. P4 può agganciarsi lì.
  - Stanza a 1280×720, Radeon "Lucienne", con la TAA: 259,9 MiB, di cui texture 144,4, target 62,4, buffer 52,6 e staging 0,5. La sandbox lo scrive all'uscita.
- **P2, 30 dicembre 2026: allocazioni nel frame.** Il frame del `Renderer` a regime non alloca più nulla, da `beginFrame` a `endFrame`: prima erano da 18 a 30 allocazioni, secondo le impostazioni (27 con quelle di default).
  - **Il contatore** (`tests/AllocationCounter.h`) sostituisce `operator new` nei test e distingue di chi è ogni allocazione dalla pila delle chiamate: driver e validation layer usano lo stesso `operator new`, e in `debug` ne fanno da 1.200 a 1.340 per frame. Non vede `malloc`, quindi neanche la memoria di ImGui e di VMA.
  - **Il test** (`tests/render/FrameAllocationTests.cpp`) disegna cinque tipi di frame: TAA, occlusione a piena risoluzione con il disegno di debug, MSAA, nessun antialiasing, vista del G-buffer. Se un'allocazione torna, scrive gli indirizzi da dare a `addr2line`.
  - **Le cause erano tre**, tutte in `render`; `rhi` non allocava già nulla:
    - i nomi di texture e pass copiati in `std::string`, e le funzioni dei pass in `std::function`, che oltre 16 byte alloca. Ora stanno in una `core::LinearArena` del grafo;
    - il buffer temporaneo di `std::stable_sort` in "GBuffer", ora `std::sort` con il numero della parte come ultima chiave.
  - **Regola nuova:** la funzione di un pass non può catturare per valore un tipo con un distruttore. Lo controlla il compilatore.
  - **Tutto il ciclo della sandbox**, misurato a parte con la stanza confrontando 200 e 600 frame. Restano queste, solo per lo sviluppo, e si lasciano:
    - la posizione della camera nel pannello, una stringa di 31 byte per frame, solo a pannello aperto;
    - le medie dei tempi e il titolo della finestra, 10 stringhe e un vettore a ogni aggiornamento, non a ogni frame;
    - i tempi raccolti con `--frames`, che finiscono nel log;
    - i buffer e gli elenchi che crescono quando la camera vede più parti di prima, o il pannello mostra più testo: succede una volta per ogni massimo.
  - `JobSystem::parallelFor` prende una `std::function`: con catture oltre 16 byte allocherebbe. Oggi nessuno la chiama nel frame.
- **P3, 30 dicembre 2026: memoria di sistema.** `kay::processMemoryBytes()` in `core` legge il totale del processo; `systemMemoryBytes()` di `SceneAsset`, `Scene`, `Renderer`, `RenderGraph` e `GpuAssets` dice quanto tengono loro. Il pannello mostra il totale, le parti e il resto; la sandbox lo scrive all'uscita e, al caricamento, dice quanto occupavano gli asset.
  - **La sezione si chiama "Memory"**, come c'era già: l'interfaccia è in inglese.
  - **Il programma dà le parti al pannello** (`DebugPanel::setSystemMemory`), perché `render` non conosce la scena.
  - **Stanza in `release`, Radeon "Lucienne":** 179,3 MiB di processo, di cui 0,04 la scena e 0,10 `render`. Il resto è soprattutto memoria del caricamento già liberata, 128 MiB, che l'allocatore di sistema non ha restituito; poi LLVM e i driver, circa 33.
  - **Trovato misurando:** gli asset della stanza riservano 356,3 MiB e ne usano 172,7. Con `malloc_trim` dopo il caricamento la sandbox scenderebbe di 100–125 MiB. Scritto in `Docs/ottimizzazioni.md`, non applicato; conta anche per la prova di mimalloc (P5).
- **P4, 30 dicembre 2026: zone di memoria di Tracy.** Le macro `KAY_PROFILE_ALLOCATION` e `KAY_PROFILE_FREE` di `Profile.h`, usate da `countAllocation` e `uncountAllocation` di `rhi`: un pool di Tracy per ogni categoria della memoria video.
  - **Controllato con una cattura della stanza** e un lettore scritto apposta, fuori dal repository, perché `tracy-csvexport` non esporta la memoria: i massimi dei quattro pool sommano 259,9 MiB, come nel log della sandbox, e tutto ciò che è allocato viene liberato.
  - **Collegandosi a programma avviato** Tracy ignora ciò che era già allocato, senza errori. Per vedere tutto serve `--wait-for-profiler`.
  - **Solo la memoria video.** Quella di sistema vorrebbe un `operator new` globale, e il piano dice che l'engine non intercetta le allocazioni.
- **P5, 30 dicembre 2026: la prova di mimalloc.** Versione 3.7.3, compilata fuori dal repository e caricata con `LD_PRELOAD` nella sandbox `release`, che non cambia. Stanza a 1280×720 con l'immagine al 25%, Ryzen 3 5300U, alimentatore collegato. Mediane di 12 prove alternate; quelle di "restituzione immediata" sono 6, contro un glibc a 558 ms:

  | Allocatore | Caricamento | CPU per frame | RAM, picco | RAM all'uscita |
  | --- | --- | --- | --- | --- |
  | glibc, quello di oggi | 579 ms | 0,419 ms | 574 MiB | 184 MiB |
  | glibc, soglie fisse a 128 KiB | 664 ms (+15%) | 0,423 ms | 431 MiB | 50 MiB |
  | mimalloc | 473 ms (−18%) | 0,413 ms | 573 MiB | 553 MiB |
  | mimalloc, restituzione immediata (`MIMALLOC_PURGE_DELAY=0`) | 547 ms (−2%) | 0,408 ms | 468 MiB | 72 MiB |

  - **Nel frame non cambia nulla** oltre il rumore: il `Renderer` non alloca più.
  - **Al caricamento** mimalloc fa risparmiare circa 0,1 s, ma tiene la memoria: 522 MiB ancora dopo 14 secondi, contro i 156 di glibc. Con `mi_collect(true)` scende a 100 in 3 ms. Se la restituisce subito, il guadagno sparisce.
  - **`malloc_trim(0)`**, senza dipendenze nuove, costa 13–18 ms e porta il processo a 102–142 MiB.
  - **Consiglio: non adottarlo ora.** Il guadagno sta tutto nella decodifica delle immagini, che il cooker toglierà da runtime (M8.2, M8.3). Si può rimisurare con l'ECS e la fisica di M10. **Deciso dal progetto il 30 dicembre 2026: non si adotta.**
- **P6, 30 dicembre 2026: la memoria video della stanza.** `release`, Radeon "Lucienne"; texture 144,4 MiB, buffer 52,6 e staging 0,5 non cambiano, cambiano solo i target:

  | Antialiasing | 1280×720: target | 1280×720: in tutto | 1920×1080: target | 1920×1080: in tutto |
  | --- | --- | --- | --- | --- |
  | Nessuno | 43,6 MiB | 241,1 MiB | 78,1 MiB | 275,6 MiB |
  | TAA | 62,4 MiB | 259,9 MiB | 118,5 MiB | 316,0 MiB |
  | MSAA, 4 campioni | 129,2 MiB | 326,7 MiB | 263,3 MiB | 460,8 MiB |

- **Verifiche:** `ctest` verde nelle build `debug`, `profile`, `release` e `debug-tracy`, senza warning; sandbox senza messaggi in `debug` e `profile`, sulla Radeon e su llvmpipe.
- **Resta da verificare:**
  - la memoria della stanza per categoria sulla seconda macchina: il portatile con la Radeon 610M è guasto, quindi serve il desktop con la RTX 4060. Lì lo staging sta quasi tutto nella memoria di sistema, e deve contare quasi zero;
  - il test delle allocazioni con il driver NVIDIA e con i sanitizer: su questo PC `libasan` non è installata.

### M7.5 · CVar e console

**Stato:** fatto il 30 dicembre 2026

**Obiettivo.** Le impostazioni dell'engine diventano variabili con un nome, come `r.vsync` o `r.resolutionScale`. Una console in ImGui le legge e le cambia, e si possono dare anche dalla riga di comando.

**Leggi prima:**

- `engine/render/include/kay/render/RenderSettings.h` e `DebugPanel.h`;
- `engine/core/include/kay/core/Log.h`: le destinazioni del log;
- `sandbox/src/main.cpp`: le opzioni da riga di comando.

**Decisioni da prendere**, con la raccomandazione:

- **`core::CVarRegistry`:**
  - lo possiede il programma: niente variabili statiche sparse nel codice;
  - tipi: booleano, intero, reale, stringa ed enum con i nomi;
  - per ogni variabile: default, intervallo, descrizione e flag (salvata, sola lettura, solo per lo sviluppo);
  - registra anche comandi con argomenti.
- **Le `RenderSettings` restano dati semplici:** `render::registerCVars(registry, settings)` collega ogni campo al suo nome, così pannello e console cambiano gli stessi valori.
- **Console:**
  - finestra di ImGui, aperta con F2;
  - storia dei comandi, completamento con Tab, `help` e `list`;
  - mostra il log, attraverso una destinazione del log che conserva le ultime righe.
- **Riga di comando:** `--set nome=valore`, ripetibile.
- **Salvataggio su file:** arriva in M8.1 con yyjson; il flag "salvata" è già pronto.

**Lavoro**

- [x] `core`: `CVar.h`.
- [x] `render`: `registerCVars` e la console.
- [x] Sandbox: F2 e `--set`.

**Test**

- Registro:
  - i tipi;
  - gli intervalli, che limitano i valori;
  - i nomi sconosciuti;
  - le enum lette dal nome;
  - i flag.
- Comandi: lettura degli argomenti.
- Collegamento alle `RenderSettings`: cambiare la variabile cambia il campo, e il contrario.

**Fatto quando:** test verdi; dalla console e da `--set` si cambiano vsync, risoluzione, interruttori ed esposizione.

**Documenti:**

- schede `core.md`, `render.md` e `sandbox.md`;
- ARCHITECTURE.md §8 e §9;
- README.md e CLAUDE.md (`--set`, F2).

**Commit:** `M7.5: CVar e console`

**Note di lavoro**

Diviso in parti, ognuna con il suo commit:

- P1: il registro in `core` (`CVar.h`), con i comandi `help`, `list` e `reset` e il completamento.
- P2: `render::registerCVars`.
- P3: la console (`render::Console`) e le ultime righe del log (`core::LogHistory`).
- P4: F2 e `--set` nella sandbox, e il massimo dei thread del job system come variabile.
- P5: documenti e chiusura.

Scelte fatte lavorando:

- **Il registro legge e scrive i valori del programma** (riferimenti o due funzioni), non ne tiene una copia: il pannello non è cambiato. Il default è il valore al momento della registrazione, quindi la sandbox registra prima di applicare le opzioni.
- **Un intervallo limita, un tipo sbagliato rifiuta:** `r.resolutionScale 2` dà 1 e lo dice; `r.vsync forse` non cambia nulla.
- **I flag delle variabili di `render`** sono nella scheda [render](Docs/Moduli/render.md#le-variabili). `r.ambientLuminance` e `r.emissiveScale` non sono `Saved`, perché dipendono dalla scena.
- **`Renderer::declarePasses` è statica:** gli interruttori dei pass devono esistere prima di registrare le variabili, e quindi prima del `Renderer`.
- **La riga scritta e la risposta vanno nel log**, un messaggio per riga, così le colonne di `list` restano allineate.
- **`jobs.maxThreads`** si legge solo all'avvio; `--threads`, se c'è, decide da sola il numero dei thread.

Verifiche:

- `debug`, `profile`, `release` e `debug-tracy` senza warning, `ctest` 12 su 12 in tutte e quattro.
- Tre catture di `release` (cubo, sfere, stanza con `--lights 4`) identiche byte per byte prima e dopo P4.
- `--set`: senza valore o senza `=` esce con 2; nome sconosciuto o valore rifiutato, con 1; sette assegnazioni valide applicate.
- Tasti veri in una sessione virtuale di KWin: F2, Tab, su, Esc, F1 e poi F2.
- Costo della console, `release`, Radeon "Lucienne", cubo a 1280×720 con l'immagine 3D al 25%, limite di 250 fps, tre prove alternate da 1300 frame, con un'altra sandbox aperta sulla macchina. Mediane:

| | Solo il pannello | Pannello e console |
| --- | --- | --- |
| CPU per frame | 0,421–0,427 ms | 0,462–0,479 ms |
| GPU del pass "ImGui" | 0,084–0,096 ms | 0,142–0,148 ms |

Da fare quando ci sarà la macchina: M7.5 non è stata provata sulla RTX 4060.

### M7.6 · Stack trace e marcatori della GPU

**Stato:** fatto il 30 dicembre 2026

**Obiettivo.**

- Un assert, un `panic` o un crash scrivono nel log lo stack del thread.
- Dopo un *device lost* il log dice in quale pass si trovava la GPU.

**Leggi prima:**

- `engine/core/src/Assert.cpp`;
- il log su file di M6.7;
- `engine/render/src/RenderGraph.cpp` (etichette e timer dei pass);
- `engine/rhi/src/Device.cpp`: estensioni facoltative, come `VK_EXT_memory_budget`.

**Decisioni da prendere**, con la raccomandazione:

- **Stack trace scritte da noi** su Linux, con `backtrace`, `dladdr` e `abi::__cxa_demangle`.
  - Gli indirizzi sono relativi al modulo, da passare ad `addr2line` quando mancano i simboli.
  - Windows arriva con il port.
  - cpptrace (MIT) resta l'alternativa, se la nostra versione non basta.
- **Gestore dei segnali** per SIGSEGV, SIGBUS, SIGFPE, SIGILL e SIGABRT: scrive lo stack nel log su file e lo chiude. Dentro il gestore si fa il minimo indispensabile: scritture su un descrittore già aperto.
- **Marcatori della GPU:** prima e dopo ogni pass, il render graph scrive il numero del frame e del pass in un buffer che la CPU può leggere anche dopo un *device lost*.
  - Con `VK_AMD_buffer_marker` dove c'è (RADV) e con `VK_NV_device_diagnostic_checkpoints` sui driver NVIDIA; senza nessuna delle due, niente marcatori.
  - Con `VK_EXT_device_fault` il log aggiunge l'indirizzo e il tipo dell'errore.
  - La disponibilità in R580 e in RADV è da verificare.
- **Nessun test provoca un *device lost*,** perché rischia di bloccare il desktop. I test provano che i marcatori avanzano nei frame normali.

**Lavoro**

- [x] `core`: `StackTrace.h` e il gestore dei segnali.
- [x] `rhi`: le estensioni dei marcatori, il buffer e il resoconto dopo un *device lost*.
- [x] `render`: un marcatore prima e dopo ogni pass.

**Test**

- Una stack trace presa in una funzione di prova contiene il suo nome.
- Il gestore, in un processo figlio che va in crash di proposito, scrive lo stack nel log.
- I marcatori alla fine di un frame indicano l'ultimo pass.

**Fatto quando:**

- test verdi;
- un `KAY_ASSERT` fallito nella sandbox scrive uno stack leggibile.

**Documenti:**

- schede `core.md`, `rhi.md` e `render.md`;
- ARCHITECTURE.md §8 e §9 (come leggere uno stack e i marcatori).

**Commit:** `M7.6: stack trace e marcatori della GPU`

**Note di lavoro**

Diviso in parti, ognuna con il suo commit:

- P1: `core::StackTrace`, e lo stack negli assert e nei `panic`.
- P2: il gestore dei segnali (`core::CrashHandler`), nella sandbox.
- P3: i marcatori della GPU e il resoconto dopo un *device lost*, in `rhi`.
- P4: un marcatore per pass, in `render`.
- P5: documenti e chiusura.

Decisioni prese il 30 dicembre 2026:

- **Stato globale:** il gestore dei segnali ha bisogno di un puntatore globale, perché il sistema lo chiama senza dati del programma. È la seconda eccezione alla regola, dopo la configurazione del log.
- **NVIDIA:** `VK_NV_device_diagnostic_checkpoints` si scrive ora, senza poterla provare; la verifica si fa sulla RTX 4060.
- **Nomi delle funzioni:** si leggono dalla tabella dei simboli dei file ELF, non con `dladdr`, che in un eseguibile vede solo i simboli esportati. Esportarli è rischioso: le variabili `vk*` di volk potrebbero coprire le funzioni omonime del loader e dei driver.

Scelte fatte lavorando:

- **Lo stack** si prende con `_Unwind_Backtrace`, non con `backtrace`: dice se una chiamata è stata interrotta da un segnale, e così l'indirizzo cade sempre dentro l'istruzione giusta.
- **Dentro il gestore dei segnali** i nomi restano come li scrive il compilatore: `abi::__cxa_demangle` alloca memoria. Li rende leggibili `c++filt`.
- **`LogFile`** apre il file in coda (`app`), perché il resoconto di un crash e i thread che scrivono ancora nel log non si coprano.
- **I marcatori** sono una chiamata a sé (`beginMarker`), non un effetto di timer ed etichette: i timer si annidano, e si possono spegnere le due cose separatamente.
- **`rhi.gpuMarkers`** nella sandbox, letta solo all'avvio, li spegne.
- **`rebuildSwapchain`** con il device perso riprovava a ogni frame senza fine: ora si ferma con il resoconto.

Verifiche:

- `debug`, `profile`, `release` e `debug-tracy` senza warning, `ctest` 12 su 12 in tutte e quattro, a ogni parte.
- Sette crash provocati in un processo figlio: puntatore nullo, funzione nulla, stack esaurito, `abort`, `panic`, crash in un altro thread, segnale inviato. Il processo finisce sempre con il segnale di prima.
- Sandbox: un `KAY_ASSERT` fallito (modifica provvisoria) scrive uno stack leggibile; un SIGSEGV inviato a `release` lascia nel log lo stack, anche attraverso il driver.
- Marcatori sulla Radeon "Lucienne": avanzano nei frame normali, e la CPU li vede "in corso" mentre la GPU lavora. Su llvmpipe non ci sono, e non danno fastidio.
- Il testo del resoconto, visto con una chiamata provvisoria su un device sano.
- Costo dei marcatori: non si distingue dal rumore (numeri nella scheda [rhi](Docs/Moduli/rhi.md#marcatori-della-gpu)).

Non verificato:

- `VK_NV_device_diagnostic_checkpoints` sulla RTX 4060: da provare quando la macchina ci sarà, prima con `debug` e la validation, poi con `--set rhi.gpuMarkers=off` per il confronto.
- Un *device lost* vero, su nessuna GPU: per scelta nessuna prova lo provoca.
- La disponibilità delle due estensioni nel driver NVIDIA R580.

### M7.7 · Comandi registrati su più thread (chiude M7 e la v0.1.1)

**Stato:** fatto (31 dicembre 2026)

**Obiettivo.** I pass del render graph registrano i loro comandi in parallelo, nei lavori del job system, e la GPU li riceve nell'ordine del grafo. Su Vulkan, come su D3D12, registrare tutto su un thread diventa il limite quando i disegni crescono; con D3D11 era il contrario. La v0.1.1 si chiude con le misure della tappa.

**Leggi prima:**

- `engine/rhi/include/kay/rhi/CommandList.h` e `engine/rhi/src/Device.cpp` (command pool, invio del frame);
- `engine/render/src/RenderGraph.cpp` (barriere, timer, ordine dei pass);
- `engine/render/src/GBufferPass.cpp` (i disegni);
- M7.1 e M7.3.

**Decisione del 30 dicembre 2026:** si registrano su più thread **solo i disegni** dei pass che ne hanno molti, sopra una soglia, in command buffer secondari (diventati primari il giorno dopo, misurando: parte 4 delle note). Barriere, timer, marcatori e pass piccoli restano sul thread principale. Nella stanza 10 pass su 11 si registrano in 0,004–0,026 ms, meno di quanto costa affidarli a un altro thread: il tempo sta nei disegni di "GBuffer" e "Shadow". Così `rhi` non deve seguire su più thread lo stato delle texture, i timer, i marcatori e il contesto di Tracy. La lista di comandi per ogni pass, prevista qui sotto, si riprende se un giorno i pass senza molti disegni peseranno.

**Decisioni da prendere**, con la raccomandazione di partenza:

- **`rhi`:** un command pool per thread e per frame in volo, azzerato quando il frame torna libero. Le regole diventano esplicite: si registra da ogni thread, ognuno nella sua `CommandList`; creare e distruggere risorse, aggiornare il set bindless e inviare restano sul thread principale.
- **Render graph:** le barriere si calcolano come oggi, sul thread principale; poi ogni pass, o gruppo di pass vicini, registra in una sua `CommandList` dentro un lavoro, e le liste si inviano nell'ordine del grafo. I timer della GPU restano per pass.
- **Pass con molti disegni**, come "GBuffer" e "Shadow": i disegni si dividono in più command buffer secondari, registrati in parallelo dentro lo stesso rendering dinamico (`VK_RENDERING_CONTENT_SECONDARY_COMMAND_BUFFERS_BIT`), solo sopra una soglia di disegni.
- **Interruttore:** con un solo thread, o con l'impostazione spenta, tutto si registra come oggi, per confrontare.
- **Misura:** una scena con migliaia di istanze, generata (per esempio molte copie della griglia di sfere), e la stanza con `--lights 64`; CPU del frame con uno e con più thread, sulle due macchine.

**Lavoro**

- [x] `rhi`: `CommandList` secondarie, un command pool per parte, regole dei thread.
- [x] `render`: divisione dei disegni nei lavori (non dei pass: decisione qui sopra).
- [x] Sandbox: la scena con molte istanze e l'interruttore.
- [x] Chiusura della v0.1.1: versione `0.1.1` in `CMakeLists.txt`, misure della tappa, sulla sola macchina disponibile.

**Test**

- Con uno e con più thread il frame dà la stessa immagine, byte per byte.
- L'ordine di invio segue il grafo anche quando i lavori finiscono in un altro ordine.
- Nessuna segnalazione di ThreadSanitizer, zero messaggi della validation, compresa quella della sincronizzazione.

**Fatto quando:**

- test verdi, anche con ThreadSanitizer;
- la CPU del frame è misurata con uno e con più thread, sulla scena con molte istanze e sulla stanza;
- le misure della v0.1.1 sono in ARCHITECTURE.md §9.

Il branch `m7` è unito a `main`, con il tag `v0.1.1` (31 dicembre 2026).

**Documenti:**

- schede `rhi.md` e `render.md`;
- ARCHITECTURE.md §4 (thread dei comandi), §8 e §9;
- README.md (stato v0.1.1).

**Commit:** `M7.7: comandi registrati su più thread`

**Note di lavoro**

- **Parti:** 1) `rhi`, un rendering diviso in parti; 2) `render`, i disegni divisi fra i thread; 3) sandbox, la scena con molte istanze e l'interruttore; 4) misure, ThreadSanitizer, documenti e versione 0.1.1.
- **Parte 1, `rhi`** (30 dicembre 2026):
  - `RenderingDesc::parts` divide un rendering in parti (al massimo 64). `CommandList::beginPart(n)` dà la lista della parte `n`, da qualsiasi thread; `endPart` la chiude; `endRendering` le fa eseguire alla GPU nell'ordine dei loro numeri. Una parte accetta solo disegni: barriere, dispatch, timer e marcatori sono errori di programmazione (assert).
  - Ogni `CommandList` ha ora il suo stato (`CommandRecording`), che prima era uno solo nel device.
  - Un command pool per parte, non per thread come nella raccomandazione: vale comunque la regola di Vulkan (un pool, un thread alla volta), non serve passare il numero del thread, e la memoria dipende da quante sono le parti, non da quale thread le registra.
  - Test: `tests/rhi/RenderingPartsTests.cpp`, 5 casi: ordine delle parti registrate al contrario, un thread per parte, job system ripetuto 20 volte, MSAA con profondità e resolve, frame con timer e marcatori.
  - ThreadSanitizer su questa macchina: `libtsan` non è installata, la build usa quella del pacchetto di Fedora estratta in una cartella temporanea. I casi nuovi non danno segnalazioni sulla Radeon. Su llvmpipe ce n'è una dentro il driver (`lp_fence_destroy`), che c'è anche con i test di prima: è in `tests/tsan.supp`.
- **Parte 2, `core` e `render`** (30 dicembre 2026):
  - `PassBuilder::executeDraws(quanti, funzione)`: la funzione registra i disegni da `begin` a `end`, e il grafo la chiama una volta per parte, dentro un `parallelFor`. "GBuffer" e "Shadow" la usano. Le parti sono i disegni divisi per la soglia, al massimo una per thread. `RenderGraph::execute` riceve il job system con `GraphRecording`; senza, tutto si registra come prima. `passParts` dice in quante parti è andato un pass.
  - `JobSystem::parallelFor` non alloca più memoria: il lavoro sta sullo stack di chi chiama. Serviva perché il frame del `Renderer` non alloca (M7.4), e il test ora conta le allocazioni di tutti i thread.
  - Il primo frame con l'MSAA è sempre diverso dal secondo, anche con un thread solo (al massimo 3 livelli su 255): i pesi del resolve usano l'esposizione del frame prima. I test che confrontano le immagini ne disegnano uno in più.
- **Parte 3, impostazioni e sandbox** (30 dicembre 2026):
  - `RenderSettings::recording`, con `r.recording.parallel` e `r.recording.minDraws` (512): le variabili di `render` sono 44. Nella sandbox `--copies N`, e le statistiche dicono in quante parti è stato registrato un pass.
  - ThreadSanitizer sull'intera suite: 12 voci di ctest su 12. Ha chiesto tre soppressioni per codice non nostro (RADV, llvmpipe con LLVM, libdbus), spiegate in `tests/tsan.supp`. I test dei crash dicono al sanitizer di non prendere i segnali del processo figlio.
  - Catture della stanza, delle sfere, del cubo e dell'ombra identiche byte per byte a quelle di prima di M7.7; 5000 cubi e 4900 sfere con l'MSAA identici con 1 e con 8 thread.
- **Parte 4, misure e chiusura** (31 dicembre 2026):
  - Con i command buffer secondari "GBuffer" costava di più alla GPU: nella stanza a 1920×1080, dividendo a forza i suoi 56 disegni, 5,4–5,5 ms invece di 4,5, già con due parti, e il sovrapprezzo cresceva con i pixel. Spegnere il binning di RADV non lo spiega (la versione divisa rallenta anche lei). Probabilmente in un secondario il driver non conosce le immagini su cui disegna; non verificato nel suo codice.
  - Le parti sono ora command buffer primari: ognuna riprende il rendering che la precedente ha sospeso, e il frame si invia come un elenco. L'API di `rhi` non è cambiata. Il sovrapprezzo sulla GPU è sparito: 4,42–4,54 ms con 8 parti, 4,46–4,56 con una.
  - Le misure sono nella scheda [render](Docs/Moduli/render.md#disegni-su-più-thread) e in ARCHITECTURE.md §9. Con 10.000 disegni la CPU del frame scende del 13%, non di più: restano sul thread principale il culling (0,88 ms) e la copia della scena nella `RenderView` con il resto (1,08 ms).
  - Con la validation accesa registrare su più thread è più lento (5000 cubi in `debug`: "GBuffer" 24,9 ms con 8 thread, 19,4 con uno): probabilmente i layer si aspettano a vicenda. In `debug` si può spegnere con `r.recording.parallel`.
  - Da provare sulla RTX 4060: tutta M7.7. Il portatile con la Radeon 610M non c'è più, quindi le misure "sulle due macchine" sono su una sola.

---

## M8 · Cooker, pacchetti e caricamento asincrono

Criterio della tappa: un gioco può caricare solo dati cotti.

- La stanza esce dal cooker con le texture compresse in BC e le mesh ottimizzate.
- Sta in un pacchetto e si carica mentre i frame continuano.
- Tempo di caricamento, spazio su disco e memoria video sono misurati prima e dopo la tappa.

È la seconda tappa della v0.2 e chiude la release **v0.1.2**. Branch `m8`.

Le decisioni sono state prese il 16 dicembre 2026: JSON con yyjson (D8), texture BC in KTX2 con il limite a 2048 (D12), `import` separato da `assets`, il glTF a scelta del gioco. Le dipendenze della tappa sono approvate; se una rallenta o va in conflitto si cambia lei, o il cooker, secondo ciò che rende di più.

Struttura:

- **Modulo `io`**, dopo `platform` e prima di `rhi` nella tabella dei moduli; usa solo `core`. Contiene il file system virtuale, il JSON, i pacchetti e il thread di I/O.
- **Libreria `kay::import`:** glTF con cgltf, PNG e JPEG con stb_image, gli encoder. Escono da `assets`. La usano il cooker, la sandbox in ogni build e ogni gioco che vuole leggere il glTF direttamente: è chi fa il gioco a scegliere se collegarla.
- **Strumento `kay-cook`,** in `tools/cook/`. Scrive in `content/.cooked/`, già esclusa da `.gitignore`.
- **`assets`** legge i formati cotti attraverso `io`.

### M8.1 · Modulo io, JSON e impostazioni salvate

**Stato:** fatto (31 dicembre 2026)

**Obiettivo.** Nasce il modulo `io`: un file system virtuale con percorsi logici (`content:/`, `user:/`), e la lettura e la scrittura del JSON con yyjson. Primo uso: le impostazioni, cioè le CVar con il flag "salvata", si ricordano da un avvio all'altro.

**Leggi prima:**

- `engine/core/include/kay/core/File.h`: la lettura dei file oggi;
- `engine/platform/include/kay/platform/Platform.h` (`userDataPath`);
- il registro delle CVar di M7.5;
- ARCHITECTURE.md §3.

**Decisioni da prendere**, con la raccomandazione:

- **`io::FileSystem`:**
  - lo possiede il programma, che monta le sorgenti: `mount("content", cartella)`;
  - i percorsi logici usano `/`, e un `..` non può uscire dal punto di montaggio;
  - funzioni: `readFile`, `readRange`, `fileInfo`, `listDirectory`;
  - `writeFileAtomic` scrive in un file temporaneo, fa `fsync` e rinomina;
  - in M8.4 i pacchetti diventano un'altra sorgente dietro gli stessi percorsi.
- **`io::Json`:**
  - errori di lettura con file, riga e colonna;
  - scrittura indentata, leggibile.
- **Impostazioni:** in `user:/settings.json`, con un numero di versione e solo le CVar salvate.
  - Un file rotto si ignora con un avviso, e se ne tiene una copia `.bad`.
  - Si salvano all'uscita e poco dopo ogni modifica.

**Lavoro**

- [x] yyjson in `KayDependencies.cmake`.
- [x] Il modulo `io`: `FileSystem.h` e `Json.h`.
- [x] Le impostazioni salvate; la sandbox monta `content:/` e `user:/`.

**Test**

- Punti di montaggio e percorsi; i tentativi di uscire dal punto di montaggio vengono rifiutati.
- Scrittura atomica.
- JSON: andata e ritorno; errori con la posizione.
- Impostazioni: salvataggio e lettura, chiavi sconosciute ignorate, passaggio da una versione all'altra, file rotto.

**Fatto quando:** test verdi; la sandbox ricorda vsync, limite agli fps, risoluzione, esposizione e le altre impostazioni salvate.

**Documenti:**

- scheda nuova `Docs/Moduli/io.md`;
- `Docs/Moduli/README.md` e le schede `core.md`, `render.md` e `sandbox.md`;
- ARCHITECTURE.md §2 (yyjson), §3, §8 e §9.

**Commit:** `M8.1: modulo io, JSON e impostazioni salvate`

**Note di lavoro**

- `io::FileSystem::info` prende il posto di `fileInfo`. La scrittura atomica e il codice di sistema stanno in `core::replaceBinaryFile`, che ora fa anche `fsync`: ne approfittano il file delle luci e la cache delle pipeline.
- Le opzioni della sandbox sono diventate facoltative (`std::optional`): prima ogni opzione non data rimetteva il default, e avrebbe coperto le impostazioni salvate.
- La sandbox monta `content:/`, ma ancora non legge nulla da lì: `import` e gli shader usano percorsi veri. Il primo a usarlo sarà chi legge i dati cotti (M8.2).
- `r.msaa.samples` è una scelta fra nomi ("2", "4", "8"): nel file si accetta anche il numero senza virgolette.
- La scrittura sta sul thread principale: 2–3 ms su questo SSD, un secondo dopo l'ultimo cambiamento. `io::AsyncReader` di M8.4 legge soltanto: resta così finché non dà fastidio.
- Provato: 22 casi nuovi, tra cui tutte le variabili salvate di `render` da un avvio all'altro. La sandbox è stata provata senza display, con un file scritto a mano e con uno rovinato; il pannello, con mouse e tastiera, no.

### M8.2 · Cooker, database degli asset e mesh

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** Nasce `kay-cook`, che trasforma i sorgenti di `content/` nei formati di runtime in `content/.cooked/` e ricostruisce solo ciò che è cambiato. Qui cuoce scene e mesh; le texture arrivano in M8.3.

**Leggi prima:**

- `engine/assets/` per intero;
- `cmake/KayDependencies.cmake`;
- `content/scenes/README.md`;
- M8.1.

**Decisioni da prendere**, con la raccomandazione:

- **Divisione di `assets`** come detto sopra: `kay::import` per i formati sorgente, `kay::assets` per i formati cotti.
- **Database degli asset:**
  - accanto a ogni sorgente c'è un file `.meta` in JSON, con un GUID a 128 bit e le impostazioni dell'importazione;
  - il `.meta` si crea alla prima cottura e va nel repository insieme al sorgente;
  - le dipendenze (una scena usa mesh, materiali e immagini) si ricavano dai sorgenti.
- **Cache:**
  - la chiave è l'hash XXH3 a 128 bit di sorgente, impostazioni e versione del cooker;
  - un asset con la stessa chiave non si ricuoce;
  - gli asset si cuociono in parallelo, con il job system.
- **Formato cotto:**
  - un blocco binario per asset, con intestazione (codice di riconoscimento, versione, dimensioni);
  - sezioni con offset al posto dei puntatori, allineate a 16 byte;
  - si legge con una sola lettura;
  - prima dell'uso si controlla che offset e dimensioni restino dentro il file, perché i file vengono dal disco.
- **Mesh:**
  - meshoptimizer riordina gli indici per la cache dei vertici e per l'overdraw, e i vertici per l'ordine di lettura;
  - su disco vertici e indici passano dai codec di meshoptimizer;
  - in memoria il formato dei vertici non cambia (`MeshVertex`, 48 byte); la quantizzazione si valuta con le misure.
- **Livelli di dettaglio** (deciso il 31 dicembre 2026):
  - tre o quattro livelli per parte, calcolati dal cooker con `meshopt_simplifyWithAttributes`, ognuno con il suo errore in metri; tutti usano gli stessi vertici, e cambia solo l'intervallo degli indici;
  - a ogni frame il renderer sceglie, per ogni parte, il più semplice il cui errore sullo schermo resta sotto un pixel;
  - si spegne con un'impostazione, e il costo si misura.
- **Doppia faccia** (deciso il 31 dicembre 2026): il cooker la toglie alle parti opache chiuse, cioè quelle in cui ogni spigolo appartiene a due triangoli che lo percorrono in versi opposti. Si può tenere dal `.meta`.
- **Quando gira il cooker:** a mano (`kay-cook content/ content/.cooked/`) e come target della build (`kay-content`), da cui dipende la sandbox.

**Lavoro**

- [x] xxHash e meshoptimizer in `KayDependencies.cmake`.
- [x] `kay::import` (con il codice che esce da `assets`) e `tools/cook/`.
- [x] Il formato cotto di scene e mesh, con la lettura in `assets`.
- [x] La sandbox apre la scena cotta.
- [x] I livelli di dettaglio, nel cooker e nel renderer.
- [x] La doppia faccia tolta alle parti chiuse.

**Test**

- La scena cotta, riletta, ha gli stessi triangoli e gli stessi materiali del glTF.
- Una seconda cottura non fa nulla; un sorgente cambiato ricuoce solo i suoi asset.
- Il GUID resta stabile.
- Un file cotto troncato o rovinato viene rifiutato senza crash, anche con ASan.
- L'ordine nuovo degli indici riduce i miss nella cache dei vertici, misurati con `meshopt_analyzeVertexCache`.

**Fatto quando:**

- la stanza è cotta, e la sandbox mostra la stessa immagine che dava con il glTF, entro una tolleranza;
- tempi di cottura e di caricamento e dimensioni su disco sono misurati.

**Documenti:**

- schede nuove `Docs/Moduli/import.md` e `cook.md`;
- schede `assets.md`, `io.md` e `sandbox.md`;
- ARCHITECTURE.md §2, §3, §8 e §9;
- README.md (come si cuoce).

**Commit:** `M8.2: cooker, database degli asset e mesh`

**Note di lavoro**

- Fatta in quattro parti: `kay::import` separato da `assets`, il formato cotto, `kay-cook` con la build e la sandbox, i livelli di dettaglio e i solidi chiusi nel renderer.
- `kay-cook` tratta le scene per prime, perché dicono quali immagini sono loro: solo le altre diventano asset a sé, con un `.meta`. Mesh e immagini di una scena hanno un GUID derivato da quello della scena e dal loro nome.
- La chiave di un sorgente sta nell'indice, quella di ogni mesh e immagine nell'intestazione del suo file: così un sorgente cambiato rifà solo i file che cambiano davvero, anche se l'indice manca. Quando il cooker cambia ciò che produce va alzata `kCookerVersion` in `tools/cook/src/Cooker.cpp`; quando cambia un formato, la sua versione in `CookedFile.cpp`.
- Tutte le cartelle di build usano la stessa `content/.cooked/`, e un lucchetto sulla cartella fa aspettare due cotture contemporanee. `bin/content/.cooked` è un collegamento, fino ai pacchetti di M8.4.
- I file `.lights.gltf` non sono scene per il cooker: li scrive la sandbox, e valgono al posto delle luci cotte.
- **Il peso delle normali nell'errore dei livelli** è stato scelto guardando le immagini: con 0,02 le poltrone avevano chiazze di luce, da 0,3 in su la differenza cala, a 1 cambia di più di 8 livelli su 255 al massimo lo 0,064% dei pixel, nelle tre viste provate. A 2 i triangoli crescono e l'immagine non migliora.
- **Quantizzazione dei vertici:** rimandata, la memoria video non manca (voce in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#vertici-e-indici-più-piccoli)).
- **Misure**, Ryzen 3 5300U e Radeon "Lucienne", `release`, mediane di tre prove:

| | Dal `.glb` | Cotta |
| --- | --- | --- |
| Lettura della stanza | 573 ms | 67 ms |
| Memoria di sistema dopo il caricamento | 229 MiB | 98 MiB |
| Memoria video | 259,9 MiB | 267,7 MiB |
| Su disco | 60 MiB | 140 MiB: 120 di immagini non compresse, 20 di mesh |
| Vertici trasformati per triangolo | 1,35 | 0,87 |
| Frame della GPU a 1280×720, spot e centro | 8,54 e 9,06 ms | 7,70 e 7,96 ms |

  La cottura completa dura 2,4 s con 8 thread e 5,5 con uno; senza cambiamenti 0,06 s.
- **Verifiche:** quattro preset senza warning e con tutti i test; ThreadSanitizer sull'intera suite e su `kay-cook`; cubo, sfere e stanza dal sorgente identici byte per byte a M7.7; la stanza cotta in `debug` senza messaggi della validation. ThreadSanitizer ha segnalato una volta un mutex dentro llvmpipe: è in `tests/tsan.supp`.
- **Da verificare:** ASan sui file cotti rovinati (fatto in M9.1), tutto M8 sulla RTX 4060, le caselle nuove del pannello con il mouse.

### M8.3 · Texture compresse BC in KTX2

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** Il cooker comprime le texture in BC7, BC5 e BC4, con mipmap di qualità, e le scrive in file KTX2 con la supercompressione zstd. `rhi` carica i formati BC, e stb_image esce dal runtime. La memoria video della stanza scende.

**Leggi prima:**

- `engine/rhi/include/kay/rhi/Texture.h` (`Format`) e `engine/rhi/src/DeviceTexture.cpp` (caricamento a fasce);
- `engine/assets/src/Image.cpp` (mipmap);
- `shaders/gbuffer.slang` (lettura della normal map);
- M8.2.

**Decisioni prese**, come raccomandato (ARCHITECTURE.md §8):

- **Formati per uso:**

  | Texture | Formato |
  | --- | --- |
  | Colore base ed emissivo | BC7 sRGB |
  | Occlusione, rugosità e metallo | BC7 lineare |
  | Normal map | BC5: x e y; z si ricostruisce nello shader |
  | Maschere di un canale | BC4 |

- **Encoder: bc7enc_rdo**, per BC7 e, con rgbcx, per BC1–BC5. La riduzione RDO si regola nel `.meta`: rende i blocchi più comprimibili da zstd, a un costo di qualità misurato in PSNR.
- **Mipmap con stb_image_resize2:**
  - i canali sRGB si filtrano in spazio lineare;
  - nelle texture con l'alpha mask si conserva la copertura dell'alpha, altrimenti le foglie spariscono nelle mipmap lontane.
- **KTX2 scritto da noi,** solo per ciò che serve: texture 2D, formati BC, livelli di mipmap, supercompressione zstd. I file si controllano con `ktx validate` di KTX-Software dove è installato: è uno strumento esterno, non una dipendenza.
- **Limite di dimensione: 2048 × 2048** per le texture BC. BC7 occupa un quarto di RGBA8, quindi una 2048 compressa pesa come una 1024 di oggi.
  - L'impostazione `r.textureMaxSize` scarta al caricamento i livelli più grandi: serve alla 610M.
- **`rhi`:** i formati BC in `rhi::Format` e le copie per blocchi di 4 × 4, anche per i livelli più piccoli di un blocco.

**Lavoro**

- [x] bc7enc_rdo, zstd e stb_image_resize2 in `KayDependencies.cmake`.
- [x] Cooker: le texture.
- [x] KTX2: scrittura nel cooker, lettura in `assets`.
- [x] `rhi`: i formati BC.
- [x] Shader: la normale da BC5.

**Test**

- KTX2: andata e ritorno.
- Le texture decompresse sulla CPU hanno, rispetto alla sorgente, un PSNR sopra una soglia.
- Campionata dalla GPU, una texture BC coincide con la decompressione della CPU.
- Dimensioni dispari, per esempio 13 × 7.
- La z della normale ricostruita è corretta.
- La copertura dell'alpha si conserva nelle mipmap entro il 5%.

**Fatto quando:**

- la stanza è cotta con le texture BC;
- memoria video, disco, tempo di cottura e tempo di caricamento sono misurati prima e dopo;
- la cattura ha, rispetto a quella senza compressione, un PSNR sopra la soglia scelta.

**Documenti:**

- schede `rhi.md`, `assets.md`, `import.md`, `cook.md` e `shader.md`;
- ARCHITECTURE.md §2, §5 (il limite delle texture), §8 e §9.

**Commit:** `M8.3: texture compresse BC in KTX2`

**Note di lavoro**

- **Le parti.** `57928c1`: zstd in `io` (`io::compress`) e i formati BC in `rhi`. `5ea4094`: KTX2, mipmap e compressione nel cooker, la z della normale nello shader. L'ultima: `r.textureMaxSize` (47 variabili in tutto), misure e documenti.
- **stb_image_resize2 ha un repository suo**, `nothings/stb_image_resize`, dalla versione 2.52.
- **Cosa dice l'uso di un'immagine:** in una scena i materiali (`import::EncodedImage::use`), per un'immagine sola il campo `use` del `.meta`, che ha preso il posto di `colorSpace`. Un `.meta` con `colorSpace` è un errore: i due del repository sono aggiornati.
- **Un errore trovato dai test nuovi:** `rgbcx`, l'encoder di BC4 e BC5, va inizializzato una volta (`rgbcx::init`), altrimenti in `debug` un suo assert ferma il cooker alla prima normal map. I blocchi sono gli stessi anche senza (provato su 1000 blocchi casuali). La stanza non lo mostrava, perché ha solo texture di colore.
- **Le GPU non decodificano BC4 e BC5 tutte uguali:** arrotondano i pesi a modo loro, fino a 1,7/255 dal valore esatto sulla Radeon e 1,4 su llvmpipe. Il test tollera 2/255. BC7 è esatto.
- **`ktx validate`** accetta tutti i 32 file della stanza; con `-e` i due avvisi per le voci nostre diventano errori.
- **Misure** (Ryzen 3 5300U, Radeon "Lucienne", `release`): lettura da 94 a 57 ms, texture da 144 a 88 MiB (38 con `r.textureMaxSize=1024`), disco 67 MiB (erano 140 in M8.2, senza zstd), cottura da 2,4 a 9,3 s, frame della GPU uguale. PSNR della cattura: 49 dB rispetto ai sorgenti. La stanza letta dai sorgenti è identica byte per byte a quella di M7.7.
- **Prove:** quattro preset, 452 casi su GPU e su llvmpipe; ThreadSanitizer sull'intera suite. Non provate: la RTX 4060; ASan sui file rovinati (fatto in M9.1). Il test che li altera a caso, 3000 volte per tipo di file, passa.

### M8.4 · Pacchetti e thread di I/O

**Stato:** fatta (31 dicembre 2026)

**Obiettivo.** I file cotti si raccolgono in pacchetti: un indice e blocchi compressi con zstd, letti da un thread di I/O e decompressi nei lavori del job system. Un gioco può leggere il contenuto solo dai pacchetti; la sandbox in `release` lo fa di default, e un file glTF passato con `--scene` lo legge ancora con `kay::import`.

**Leggi prima:**

- M8.1 (`io::FileSystem`);
- M8.2 (formato cotto);
- `engine/core/include/kay/core/JobSystem.h` (M7.1).

**Decisioni da prendere**, con la raccomandazione:

- **Formato del pacchetto** (`.kpak`):
  - intestazione e indice: dal GUID a offset, dimensioni e compressione;
  - dati allineati a 4 KiB, in blocchi di al massimo 256 KiB compressi con zstd;
  - i blocchi seguono l'ordine di caricamento, e da M9 l'ordine delle celle.
- **Thread di I/O:**
  - uno solo, con letture normali (`pread`);
  - una coda con priorità, e le richieste si possono annullare;
  - la decompressione avviene nei lavori, e il risultato torna al thread principale;
  - io_uring solo se una misura lo chiede.
- **Sorgente del file system virtuale:** il pacchetto si monta sotto `content:/` come una cartella, e il codice che carica non cambia.
- **zstd:** livello di compressione alto nel cooker, perché la decompressione costa uguale; niente dizionari.

**Lavoro**

- [x] Il formato `.kpak`: scrittura nel cooker, lettura in `io`.
- [x] Il thread di I/O e la decompressione nei lavori.
- [x] La sandbox in `release` legge dai pacchetti di default.

**Test**

- Pacchetto: andata e ritorno.
- Un indice o un blocco rovinato viene riconosciuto.
- Richieste contemporanee; annullamento; ordine delle priorità.
- Gli stessi byte dalla cartella e dal pacchetto.

**Fatto quando:** la stanza si carica dal pacchetto; tempi e MB/s sono misurati, a cache calda e, a mano, a cache fredda; un programma di prova collegato senza `kay::import` carica la stanza dal pacchetto.

**Documenti:**

- schede `io.md` e `cook.md`;
- ARCHITECTURE.md §8 e §9.

**Commit:** `M8.4: pacchetti e thread di I/O`

**Note di lavoro**

Parte 1, il pacchetto (31 dicembre 2026):

- **L'indice va per percorso, non per GUID** come diceva il piano: il pacchetto si monta al posto della cartella, e i nomi dei file cotti sono già i GUID. Chi carica non cambia, e il pacchetto vale anche per file che non sono asset.
- **Blocchi:** ognuno ha il suo hash, controllato prima di decomprimerlo. Un blocco che zstd non rimpicciolisce almeno del 2% resta com'è, e la lettura lo mette direttamente al suo posto. Il cooker prova prima il livello 3 e solo se serve il 19.
- **La stanza:** 98 file in 64,0 MiB contro 66,8. Letta dal pacchetto o dalla cartella: 58 e 56 ms a cache calda (mediana di 15), 73 e 73 ms a cache fredda (mediana di 8, con i file tolti dalla memoria con `posix_fadvise`). Le immagini sono identiche.
- **Il pacchetto si fa a ogni build**, in tutti i preset, perché la cartella `.cooked` è una sola: circa 4 secondi quando qualcosa è cambiato.

Parte 2, il thread di I/O (31 dicembre 2026):

- **`io::AsyncReader`:** un `std::thread`, una coda ordinata per priorità e arrivo, `update` sul thread principale. È `update` ad avviare i lavori, non il thread di I/O, che così non va registrato in enkiTS. Con un job system di un thread solo i lavori girano dentro `update`.
- **L'annullamento** garantisce che dopo `cancel` nessuna funzione della richiesta giri più: aspetta solo se `decode` è già partita.
- **Misure** (`release`, 8 thread, tutta la stanza): dal pacchetto 56 ms a cache calda e 72 a cache fredda, dalla cartella 59 e 110. Senza il thread di I/O, 67 e 81 dal pacchetto, 65 e 84 dalla cartella. La tabella è nella [scheda di io](Docs/Moduli/io.md#leggere-senza-aspettare).
- **La sandbox** carica ancora la scena tutta insieme, con i lavori che leggono da soli: passa ad `AsyncReader` in M8.5.
- **Controlli:** 469 casi su GPU e llvmpipe in `debug`, `release`, `profile` e `debug` con Tracy; ThreadSanitizer senza segnalazioni sull'intera suite e su `kay-package-check`. Il test dell'indice rovinato con gli hash giusti cambia ogni byte dell'indice in quattro modi. Non provata: ASan, che su questa macchina manca.

### M8.5 · Caricamento asincrono sulla GPU

**Stato:** fatta il 31 dicembre 2026, tranne la prova sulla RTX 4060

**Obiettivo.** Mesh e texture salgono sulla GPU mentre i frame continuano: con una coda di trasferimento dedicata dove esiste, con la coda grafica dove manca, e con un limite di MB per frame. La stanza si carica senza scatti, e ogni oggetto compare quando i suoi dati sono pronti.

**Leggi prima:**

- `engine/rhi/src/DeviceMemory.cpp` (staging, `flushUploads`);
- `engine/rhi/src/Device.cpp` (scelta delle code, timeline dei frame);
- `engine/render/src/GpuAssets.cpp`;
- ARCHITECTURE.md §5: PCIe 3.0 x8, Resizable BAR spenta.

**Decisioni da prendere**, con la raccomandazione:

- **`rhi`:**
  - una coda di trasferimento, cioè una famiglia di code con solo `TRANSFER`;
  - quando le famiglie sono diverse, il passaggio di proprietà delle risorse tra le code, con una barriera di rilascio e una di acquisizione;
  - un anello di staging e una timeline semaphore per i caricamenti;
  - `Device::uploadBufferAsync` e `uploadTextureAsync` restituiscono un ticket, e `isUploadComplete(ticket)` dice quando ha finito.
  - Supera la decisione del 13 dicembre 2026 sui caricamenti sincroni, che restano per test e strumenti.
- **Limite per frame:** da misurare.
- **`render::GpuAssets`:** una texture non ancora pronta usa una texture di riserva; una mesh non pronta non si disegna.
- **`KAY_TRANSFER_QUEUE=0`** forza la coda grafica, per provare il ripiego anche sulle GPU che hanno la coda dedicata.
- La coda di trasferimento di RADV sulla 610M è da verificare.

**Lavoro**

- [x] `rhi`: la coda di trasferimento e i caricamenti asincroni.
- [x] `render`: `GpuAssets` asincrono.
- [x] Sandbox: il progresso del caricamento nel pannello.

**Test**

- Un caricamento asincrono, riletto, è identico ai dati di partenza.
- Molti caricamenti contemporanei.
- Una risorsa distrutta mentre il suo caricamento è in corso.
- Il ripiego, con una voce di ctest con `KAY_TRANSFER_QUEUE=0`.

**Fatto quando:**

- test verdi;
- durante il caricamento della stanza nessun frame supera il doppio della mediana, sulle due macchine.

**Documenti:**

- schede `rhi.md` e `render.md`;
- ARCHITECTURE.md §4 (code), §8 e §9;
- CLAUDE.md (`KAY_TRANSFER_QUEUE`).

**Commit:** `M8.5: caricamento asincrono sulla GPU`

**Note di lavoro**

**`rhi` (fatto).** I caricamenti che non aspettano sono in `DeviceUpload.cpp`: una coda di richieste, un anello di staging da 32 MiB, al massimo quattro gruppi di copie sulla GPU e una timeline semaphore che dice quali hanno finito. `beginFrame` riprende i gruppi finiti e ne avvia uno nuovo.

- **Quale coda.** La Radeon "Lucienne" con RADV non ha una famiglia solo per i trasferimenti: ha quella grafica e una di calcolo con quattro code. `rhi` sceglie quindi tra tre strade, nell'ordine: trasferimento, calcolo, grafica. La prima resta da provare sulla RTX 4060.
- **Una corsa trovata dalla suite sotto carico.** `finishUploadsNow` leggeva la timeline due volte, e un gruppo poteva finire tra le due letture, quando nessuno aveva aperto il command buffer per l'acquisizione. Ora la legge una volta sola.
- **Con la finestra nascosta** il caricamento continua: anche un `beginFrame` che salta il frame lo porta avanti.

**`assets`, `render` e sandbox (fatto).** Il file della scena si legge da solo (`openCookedScene`) e porta il box di ogni mesh; mesh e immagini arrivano una alla volta (`streamCookedScene`, `GpuAssets::addMesh` e `addImage`), e `sandbox::SceneLoader` mette insieme i pezzi. La versione del file della scena passa a 2: `kay-cook` li rifà da solo.

Misure sulla stanza, 95 file, `release`, 1280×720, senza vsync, Ryzen 3 5300U con la Radeon "Lucienne" (coda di calcolo):

| | Durata | Frame | Mediana | Il più lungo | Rapporto |
| --- | --- | --- | --- | --- | --- |
| 15 prove, coda di calcolo | 191–212 ms | 23–25 | 7,1–8,2 ms | 10,2–13,1 ms | 1,32–1,70 |
| 5 prove, `KAY_TRANSFER_QUEUE=0` | 165–176 ms | — | — | — | 1,43–1,62 |
| Prima delle correzioni qui sotto | — | — | — | 19–22 ms | fino a 2,7 |

- **Che cosa allungava i frame.** Tre cose, trovate una alla volta: i blocchi di memoria video da 64 MiB (11–12 ms per averne uno; ora sono da 8); i file letti, liberati sul thread principale (5,5 ms; ora li libera il lavoro che li ha decodificati); troppi file decodificati insieme, che rallentavano la copia nello staging (ora al massimo 16 MiB in volo e 16 in attesa).
- **Una texture restava col colore di riserva** (il tappeto e un quadro): contava come pronta prima che la tabella dei materiali che la nomina fosse in uso, e il caricamento si dichiarava finito. Il test non lo vedeva perché chiamava `waitForUploads`; ora non lo fa, e prima della correzione falliva.
- **L'immagine** a caricamento finito è uguale byte per byte a quella di `--loading wait`, senza antialiasing, in 5 prove su 5. Con la TAA cambia fino a 38 livelli su 255, perché la sua storia dipende dai frame visti prima: anche due prove `wait` a 8 frame di distanza differiscono, fino a 29.
- **Da provare:** la coda di solo trasferimento e i blocchi da 8 MiB sulla RTX 4060; ASan (fatto in M9.1); la barra del caricamento su una finestra vera.

### M8.6 · Ricarica a caldo dei contenuti (chiude M8 e la v0.1.2)

**Stato:** fatto (31 dicembre 2026)

**Obiettivo.** Nelle build di sviluppo, salvare una texture o un materiale in `content/` lo fa ricuocere e lo mostra nella sandbox in pochi secondi, senza riavviare: quello che F5 fa per gli shader.

**Leggi prima:**

- `engine/platform/include/kay/platform/Process.h`;
- il codice di F5 nella sandbox e `Device::reloadShaders` (M3.6);
- M8.2 e M8.5.

**Decisioni da prendere**, con la raccomandazione:

- **`platform::FileWatcher`:**
  - su Linux con inotify, scritto da noi; su Windows (`ReadDirectoryChangesW`) arriva con il port;
  - osserva le cartelle di `content/` con le sottocartelle;
  - raccoglie per qualche centinaio di millisecondi gli eventi di un salvataggio, che spesso sono più d'uno.
- **Ricarica:** la sandbox lancia `kay-cook` sull'asset cambiato con `platform::Process`, senza fermare i frame, e ricarica il risultato sotto gli stessi handle:
  - le texture conservano lo stesso indice bindless;
  - i materiali restano nella stessa riga della tabella;
  - le mesh arrivano più avanti.
- **Pannello:** una sezione "Content" con le ultime ricariche e gli errori del cooker.

**Lavoro**

- [x] `platform`: `FileWatcher`.
- [x] `rhi` e `render`: sostituire il contenuto di texture e materiali sotto lo stesso handle.
- [x] Sandbox: il collegamento tra watcher, cooker e ricarica.

**Test**

- `FileWatcher` vede creazione, modifica e rinomina, con un tempo limite.
- Più eventi ravvicinati si raccolgono in uno.
- Una texture ricaricata conserva handle e indice bindless, con il contenuto nuovo.

**Fatto quando:**

- una texture della stanza modificata in un editor di immagini compare nella sandbox entro 2–3 secondi;
- test verdi;
- le tabelle prima e dopo M8 (caricamento, disco, memoria video) sono in ARCHITECTURE.md §9;
- la versione in `CMakeLists.txt` è `0.1.2`.

Il branch `m8` è unito a `main`, con il tag `v0.1.2` (31 dicembre 2026).

**Documenti:**

- schede `platform.md`, `rhi.md`, `render.md`, `cook.md` e `sandbox.md`;
- ARCHITECTURE.md §8 e §9.

**Commit:** `M8.6: ricarica a caldo dei contenuti`

**Note di lavoro**

**Come è fatta.** `platform::FileWatcher` dice cosa è cambiato in `content/`; `sandbox::ContentReloader` lancia `kay-cook`, confronta le date dei file cotti con quelle dei file in uso e ricarica ciò che è diverso. Le immagini passano da `assets::streamCookedImage` e `GpuAssets::addImage`, che chiama `Device::replaceTexture`; i materiali da `GpuAssets::setMaterials`. Come si usa è nella scheda [sandbox](Docs/Moduli/sandbox.md#la-ricarica-dei-contenuti).

- **Diverso dal piano:** `kay-cook` gira su tutta la cartella, non sul solo asset cambiato. Sa già cosa rifare: 0,06 s se non è cambiato nulla.
- **In più:** `r.textureMaxSize` ora vale subito, perché ricaricare un'immagine è la stessa strada. Funziona anche con il pacchetto.
- **Mesh, nodi e luci del file** non si ricaricano: log e pannello dicono di riavviare.

Misure sulla stanza, cambiando il pavimento (2048×2048) dentro il `.glb`, 1280×720, limite a 60 fps, Ryzen 3 5300U con la Radeon "Lucienne":

| | `release` | `debug` |
| --- | --- | --- |
| `kay-cook` (94 file su 96 già fatti) | 1,2 s | 1,8 s |
| Dal salvataggio all'immagine | 1,6–1,8 s | 2,2 s |

- Il frame più lungo durante la ricarica dura 22,5 ms, contro i 17,3 di una prova senza; la mediana resta 16,7.
- L'immagine dopo la ricarica è uguale byte per byte a quella di un avvio da capo con lo stesso file (`release`).
- Le tabelle prima e dopo M8 sono in [ARCHITECTURE.md §9](ARCHITECTURE.md#9-stato).
- **Da provare:** un editor di immagini vero (qui i salvataggi li fa uno script, scrivendo o con copia e rinomina); la sezione "Content" su una finestra vera; tutta M8 sulla RTX 4060; ASan (fatto in M9.1).

---

## M9 · Celle, portali, luci clustered e trasparenti

Criterio della tappa:

- in un livello di più stanze si disegnano solo quelle visibili attraverso i portali;
- centinaia di luci restano nel budget grazie alle luci clustered;
- i materiali trasparenti si disegnano in un pass forward;
- i costi sono misurati sulle due macchine.

È la terza tappa della v0.2 e chiude la release **v0.1.3**. Branch `m9`.

**Decisioni** (prese il 16 dicembre 2026, tranne dove è scritta una raccomandazione):

- **Livello di prova.** Uno script del progetto, `content/scenes/make_test_level.py`, genera un glTF di più stanze con porte, aperture tra le stanze, luci e i dati di celle e portali.
  - **Stile sci-fi:** corridoi e stanze con pannelli, porte scorrevoli, luci a strisce ed emissive, metalli e vetri, che serviranno anche ai trasparenti di M9.4. Lo script genera anche le texture, come `content/textures/make_textures.py`.
  - **Riusabile:** stanze, corridoi, porte e luci sono pezzi che lo script combina, utili anche alle prove e alle demo che verranno (fisica in M10, audio in M11, editor in M13).
  - Ha parametri per il numero delle stanze e delle luci, anche centinaia, per le prove di carico.
  - Il contenuto è nostro (MIT): nessuna licenza da controllare. Nel repository va lo script; il file generato solo se resta piccolo, come i dati dei test.
- **Celle e portali nel glTF:**
  - un nodo `cell.<nome>` è una cella: una mesh a forma di box, o di un altro volume convesso, che non si disegna;
  - un nodo `portal.<cellaA>.<cellaB>` è un portale: un quadrilatero, che non si disegna.
  - La convenzione vale anche per i livelli fatti in Blender.
- **Dove sta la visibilità:** in `scene`, che tiene il grafo delle celle. La sandbox copia nella `RenderView` solo le istanze e le luci delle celle visibili. Il frustum culling di M6.1 resta in `render`.
- **Trasparenti nella v0.1.3:** sì (M9.4). Oggi i materiali `BLEND` della stanza (quadri, cornici, lampade) si disegnano come maschere, e con le luci clustered un pass forward costa poco.

### M9.1 · Livello di più stanze, celle e portali

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** Lo script genera il livello di prova sci-fi. `scene` ha il grafo delle celle: celle e portali, la cella di ogni istanza, di ogni luce e della camera. Il disegno di debug mostra celle e portali.

**Leggi prima:**

- `engine/scene/include/kay/scene/Scene.h`;
- `tests/assets/data/make_test_gltf.py`, un esempio di glTF scritto da uno script;
- il cooker di M8.2;
- `render::DebugDraw` (M6.2).

**Decisioni da prendere**, con la raccomandazione:

- **`scene::CellGraph`:**
  - una cella è un volume convesso, un box o un insieme di piani;
  - un portale è un poligono convesso tra due celle;
  - `cellAt(punto)` dice in quale cella si trova un punto.
- **Assegnazione alle celle:**
  - un'istanza appartiene alla cella che contiene il centro del suo box (cambiato: a tutte quelle in cui il box entra, vedi le note);
  - una luce, a tutte le celle che il suo raggio tocca;
  - ciò che non sta in nessuna cella, come le pareti esterne, si disegna sempre.
- **Dati cotti:** il cooker riconosce celle e portali dai nomi e li scrive nella scena cotta di M8.2.
- **Disegno di debug:** i bordi delle celle, i portali, e la cella della camera in evidenza.

**Lavoro**

- [x] `content/scenes/make_test_level.py`.
- [x] Cooker: celle e portali.
- [x] `scene`: `CellGraph`.
- [x] Sandbox: il disegno di debug delle celle.

**Test**

- Lo script dà sempre lo stesso file con lo stesso seme.
- Il cooker legge celle e portali dai nomi. Un portale che nomina una cella inesistente è un errore del cooker.
- `cellAt` in ogni stanza e sui confini.
- L'assegnazione di istanze e luci alle celle.
- Ogni stanza del livello è raggiungibile.

**Fatto quando:** test verdi; il livello si esplora nella sandbox, con celle e portali visibili nel disegno di debug.

**Documenti:**

- schede `scene.md`, `cook.md` e `sandbox.md`;
- `content/scenes/README.md`;
- ARCHITECTURE.md §8 e §9.

**Commit:** `M9.1: livello di più stanze, celle e portali`

**Note di lavoro**

- **ASan e UBSan, prima di cominciare.** `libasan` e `libubsan` ora ci sono su workstation1. La suite intera, 489 casi, gira pulita sul codice di M8 con la Radeon e con llvmpipe. Le segnalazioni venivano dal contatore di allocazioni dei test e da due controlli di UBSan che qui non valgono, non dall'engine: ARCHITECTURE.md §9, "Note tecniche".
- **Il livello.** Stanze da 3 a 5 moduli da 3 m per lato, su una mappa a quadrati, unite da corridoi: prima quelli che servono per arrivare ovunque, poi qualcuno in più, che chiude degli anelli (servono ai test di M9.2). Le pareti, i soffitti e gli oggetti sono 19 pezzi ripetuti. Con i default 25 celle, 26 portali, 891 oggetti, 48 luci, 0,8 MiB, generati in 2,7 s. Le opzioni sono nel [README delle scene](content/scenes/README.md#livello-di-prova).
- **Le istanze stanno in tutte le celle che toccano**, non solo in quella del centro, come raccomandava il piano: una porta sta in due stanze, e una mesh grande quanto l'edificio sparirebbe da quasi tutte. Il margine è di un centimetro (`kCellMargin`): un muro appoggiato al confine resta solo nella sua.
- **I nomi sbagliati fermano il caricamento**, e quindi `kay-cook`: cella che non c'è, cella non convessa o senza volume, portale non piatto, nomi ripetuti o con un punto. Ogni caso ha il suo test, e il log è stato letto caso per caso: ognuno è rifiutato per il motivo giusto.
- **Il formato delle scene cotte è alla versione 3**, con quattro sezioni nuove: celle, piani, portali, angoli. Le scene cotte prima si rifanno da sole.
- **L'emissivo.** Le luci colorate del livello uscivano bianche: la sandbox moltiplica per 100 l'emissivo dei file di `--scene`, scritto di solito senza unità. Ora non lo fa se il file usa `KHR_materials_emissive_strength`.
- **I bordi delle celle** si disegnano 35 cm dentro il volume: sul confine, e anche a 5 cm, li coprivano i pannelli delle pareti.
- **Costi** (Ryzen 3 5300U, `release`): le celle di tutto il livello in 0,1 ms, `cellAt` in 0,03 µs. La prima versione ripassava tutte le istanze a ogni frame anche a scena ferma: 1,2 ms con 30.000 oggetti. Ora solo se qualcosa si è mosso. Il confronto con tutte le celle resta lento nei livelli enormi: [ottimizzazioni](Docs/ottimizzazioni.md#le-celle-degli-oggetti-che-si-muovono).
- **Punto di partenza per M9.2 e M9.3:** dalla prima stanza, a 1280×720 con la TAA, il frame dura 7,0 ms, di cui 2,7 di "Lighting" e 1,9 di "GBuffer" (Radeon "Lucienne", rimisurato in M9.2). La prima misura, 15,2 ms, era presa con la GPU ancora a frequenza bassa: la prima prova dopo una pausa dà il doppio, e va scartata. "Lighting" usa le prime 32 luci su 48, con un avviso.
- **Controlli:** 502 casi su 502 in `debug`, `release` e `profile`, con ASan e UBSan e con ThreadSanitizer, ogni volta sulla Radeon "Lucienne" e su llvmpipe, più le altre 13 voci di ctest. Nessun warning, nemmeno in `debug` con Tracy. La cattura di riferimento della stanza è identica al byte a quella di prima: chi non ha celle non cambia. Il livello si carica dal pacchetto, dai file cotti e dal sorgente, e le prime due catture sono identiche.
- **Da provare:** la RTX 4060; il livello esplorato con mouse e tastiera su una finestra vera, con i nomi delle celle, che nelle catture non ci sono perché li disegna ImGui.

### M9.2 · Culling attraverso i portali

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** La visibilità parte dalla cella della camera e attraversa solo i portali che si vedono, restringendo ogni volta l'area di schermo. Si disegnano solo le istanze e le luci delle celle raggiunte.

**Leggi prima:** M9.1, `sandbox/src/SceneView.cpp`, `engine/math/include/kay/math/Bounds.h` (M6.1).

**Decisioni da prendere**, con la raccomandazione:

- **Algoritmo:** una visita in profondità con un rettangolo di schermo per portale, come in Luebke e Georges (1995).
  - Il rettangolo del portale è la sua proiezione, intersecata con il rettangolo corrente.
  - Una cella raggiunta da più portali unisce i loro rettangoli.
  - Le visite hanno un limite, perché il grafo può avere cicli.
- **Camera fuori da ogni cella:** tutto è visibile.
- **Porte chiuse:** un portale può essere chiuso; lo deciderà il gioco. Per ora tutti i portali sono aperti.
- **Dove:** `scene::CellGraph::findVisibleCells(camera)` restituisce le celle visibili; la copia nella `RenderView` scarta il resto.
- **Impostazioni e debug:**
  - un interruttore, per misurare;
  - statistiche: celle visibili, istanze scartate;
  - il rettangolo di ogni portale nel disegno di debug.

**Lavoro**

- [x] `scene`: `VisibleCells`, al posto di `findVisibleCells`.
- [x] Sandbox: la copia filtrata, l'interruttore e il debug.
- [x] `render`: le istanze che servono solo alla shadow map (fuori dal piano).

**Test**, sul livello generato:

- una camera in una stanza, rivolta verso una porta, vede la stanza dopo la porta, ma non quella dietro un muro;
- rivolta dall'altra parte, vede solo la sua stanza;
- sulla soglia, vede entrambe;
- un portale alle spalle della camera non si attraversa;
- con le stanze disposte ad anello la visita finisce.

**Fatto quando:**

- test verdi;
- pass "GBuffer" e frame intero misurati con e senza portali, nel livello con molte stanze;
- costo della visita misurato sulla CPU.

**Documenti:**

- schede `scene.md` e `sandbox.md`;
- ARCHITECTURE.md §8 e §9.

**Commit:** `M9.2: culling attraverso i portali`

**Note di lavoro**

- **La classe.** `scene::VisibleCells` e non un metodo di `CellGraph`: tiene i suoi elenchi da un frame all'altro, e la seconda volta non alloca.
- **La visita** usa una coda, non la profondità. Il rettangolo di una cella può solo crescere, e una cella torna in coda quando il suo cresce: con gli anelli finisce da sola, senza un limite al numero di visite.
- **Le soglie.** Con l'occhio nel vano di una porta il portale è di taglio, e la stanza dopo sparirebbe: si parte da tutte le celle entro 5 cm.
- **I portali dietro l'occhio.** Un portale tagliato dal piano della camera va ritagliato prima di proiettarlo: togliere solo gli angoli dietro nasconde stanze visibili (provato).
- **Le ombre**, che il piano non diceva: un oggetto in una stanza nascosta può fare ombra in una che si vede. Resta nella vista con `shadowOnly`, e solo la shadow map lo disegna.
- **Le luci** arrivano già filtrate: dalla prima stanza 7 su 48, sotto il limite di 32 di "Lighting".
- **Le misure** sono nella [scheda di scene](Docs/Moduli/scene.md#cosa-si-vede-da-qui). In breve: frame da 6,9 a 5,2 ms nel livello di prova, da 6,6 a 4,0 in quello da 938 celle; la visita costa da 0,3 a 5 µs.
- **Le immagini non cambiano.** 86 viste confrontate con e senza portali in un livello di 15 celle e 30 luci, sotto il limite: 30 ferme, due per cella, 48 con una luce che fa ombra, 8 con la camera in movimento. Tutte identiche al byte.
- **I test provano a sbagliare.** 30.000 linee di vista a caso per livello, su tre livelli, e nessuna finisce in una cella nascosta. Ho rotto l'algoritmo in tre modi: due li scoprivano già, per il terzo (due porte tra le stesse stanze) ho aggiunto un caso.
- **Controlli:** 512 casi su 512 in `debug`, `release` e `profile`, con ASan e UBSan e con ThreadSanitizer, ogni volta sulla Radeon "Lucienne" e su llvmpipe, più le altre 13 voci di ctest. Nessun warning, nemmeno in `debug` con Tracy. La cattura di riferimento della stanza, che non ha celle, è identica al byte.
- **Da provare:** la RTX 4060; la casella e i contatori nel pannello su una finestra vera, perché le catture non hanno l'interfaccia.

### M9.3 · Luci clustered

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** Il pass "Lighting" smette di scorrere tutte le luci in ogni pixel. Un pass compute divide la vista in cluster, cioè riquadri di schermo per fette di profondità, e scrive per ognuno l'elenco delle luci che lo toccano. Il limite di 32 luci sale.

**Leggi prima:**

- M5.2 (`lighting.slang`, `GpuLight`);
- M9.2: le luci arrivano già filtrate dalle celle visibili;
- la scheda [render](Docs/Moduli/render.md).

**Decisioni da prendere**, con la raccomandazione:

- **Griglia:** 16 × 9 riquadri × 24 fette di profondità a distribuzione logaritmica, cioè circa 3500 cluster; da misurare.
  - Si ricostruisce sulla GPU a ogni frame.
  - C'è un massimo di luci per cluster (`r.clusterMaxLights`) e uno per vista (per esempio 1024).
- **Test luce-cluster:** la sfera della luce (il `range`) contro il box del cluster. Per le spot si prova anche il cono, contro la sfera che contiene il cluster.
- **Luci senza `range`:** ricevono il raggio dove l'illuminamento scende sotto una soglia.
- **Luci direzionali:** restano fuori dai cluster, in un elenco a parte.
- **Interruttore:** con i cluster spenti torna il ciclo di M5.2, utile per confrontare e per i test.
- **Vista di debug:** il numero di luci di ogni pixel, come mappa di colore.

**Lavoro**

- [x] Shader: `shaders/light_clusters.slang`; `lighting.slang` legge i cluster.
- [x] `render`: il pass "LightClusters", le impostazioni e la vista di debug.
- [x] Il livello di prova con centinaia di luci.

**Test**

- Con 100 luci casuali, cluster e ciclo semplice danno lo stesso `hdr`, entro 1e-3.
- Una luce fuori dal frustum non entra in nessun cluster.
- Un cluster con più luci del massimo viene contato e scritto nel log.

**Fatto quando:** test verdi; costruzione dei cluster e illuminazione misurate con 8, 64, 256 e 1024 luci sulle due macchine.

**Documenti:**

- schede `render.md` e `shader.md`;
- ARCHITECTURE.md §5 (il ciclo del pass 4 diventa clustered), §8 e §9.

**Commit:** `M9.3: luci clustered`

**Note di lavoro**

- **La griglia** è quella raccomandata, 16 × 9 × 24, da 0,5 a 100 m. Provata anche a 32 × 18: "Lighting" −1–3%, "LightClusters" più del doppio.
- **In due passi.** I thread di un gruppo (4 × 3 × 4 cluster) scelgono insieme le luci che toccano il blocco, poi ognuno prova solo quelle. 1024 luci costano 0,24–0,27 ms.
- **Le spot:** la sfera e il cono contro il blocco, come da piano. La CPU toglie prima le luci fuori dall'inquadratura.
- **Senza `range`:** fino a 0,01 lux. È una soglia prudente: l'immagine non cambia di un byte, ma una lampada da 64 candele arriva a 80 m. Il livello generato ha i `range`; nella stanza di prova li hanno quattro luci su sette, e un cluster ne tiene in media 2,2.
- **Le misure** sono nella [scheda di render](Docs/Moduli/render.md#costo-dei-cluster). In breve, "Lighting" con il pass nuovo compreso: 8 luci da 1,00 a 0,60 ms, 64 da 5,15 a 0,92, 256 da 19,4 a 1,7, 1024 in 40 stanze da 78,9 a 1,75 (con la lettura per gruppi di pixel, qui sotto).
- **Il caso peggiore** è una vista in cui ogni luce arriva ovunque: con 32 luci si perdeva il 40% (da 6,9 a 9,9 ms).
- **La lettura per gruppi di pixel**, un commit a parte, deciso dal progetto dopo la misura: "Lighting" dal 15 al 35% in meno, e il caso peggiore a 7,2 ms.
  - Richiede i subgroup nei fragment shader: RADV e llvmpipe li hanno; sulla RTX 4060 è da provare.
  - llvmpipe non li ha nei vertex shader, e la validation rifiutava `lighting.spv`: da qui `lighting_vertex.slang` e `GraphicsPipelineDesc::vertexShader`.
  - La prima versione sommava le luci in un altro ordine e cambiava l'ultimo bit di qualche pixel. Ora l'immagine è di nuovo identica al byte.
  - Controlli: 519 casi su 519 nelle stesse cinque configurazioni, sulla Radeon e su llvmpipe.
- **`--lights` resta a 64:** le sue luci arrivano ovunque, e oltre 64 non starebbero in un cluster. Per 256 e 1024 luci si usa il livello generato (`make_test_level.py --lights N`).
- **Le immagini non cambiano:** 30 viste su 30 del livello da 15 celle e 30 luci, e la cattura di riferimento della stanza, sono identiche al byte con i cluster accesi e spenti.
- **Controlli:** 518 casi su 518 in `debug`, `release` e `profile`, con ASan e UBSan e con ThreadSanitizer, ogni volta sulla Radeon "Lucienne" e su llvmpipe, più le altre 13 voci di ctest. Nessun warning, nemmeno in `debug` con Tracy.
- **Da provare:** la RTX 4060, sulla quale mancano anche le misure (la 610M non è più disponibile); la riga nuova del pannello su una finestra vera.

### M9.4 · Pass dei trasparenti (chiude M9 e la v0.1.3)

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** I materiali `BLEND` si disegnano in un pass forward dopo l'illuminazione, dal più lontano al più vicino, illuminati dalle stesse luci clustered e dall'ombra della spot.

**Leggi prima:**

- M9.3;
- `engine/render/src/GBufferPass.cpp`: le varianti delle pipeline e l'alpha mask;
- `engine/rhi/include/kay/rhi/Pipeline.h` (`BlendMode`).

**Decisioni da prendere**, con la raccomandazione:

- **Ordinamento:** per istanza, dal centro del box, sulla CPU; le parti di una stessa mesh nell'ordine del file. Niente trasparenza indipendente dall'ordine.
- **Fusione:** con l'alpha premoltiplicata (`rhi::BlendMode::Premultiplied`, nuova) e il test di profondità senza scrittura.
  - Gli oggetti a doppia faccia si disegnano due volte: prima le facce dietro, poi quelle davanti.
- **Luce:** la stessa BRDF del G-buffer, da un modulo comune, così opachi e trasparenti ricevono la stessa luce.
- **Fuori dalla tappa:** `KHR_materials_transmission` e la rifrazione.
- **Con l'antialiasing:**
  - TAA (M6.5): i trasparenti non hanno velocity. Scrivono una maschera di reattività, e lì la TAA dà più peso al frame corrente; la stessa maschera servirà agli upscaler (M17);
  - MSAA (M6.6): si disegnano a un campione, contro la profondità risolta. I loro bordi restano senza antialiasing, poco visibile sui vetri; un target a più campioni solo se le immagini lo chiedono.
- **Interruttore "Transparent":** spento, i trasparenti non si disegnano.

**Lavoro**

- [x] `rhi`: `BlendMode::Premultiplied`.
- [x] Shader: `shaders/forward.slang`.
- [x] `render`: il pass "Transparent"; i materiali `BLEND` escono dal G-buffer.

**Test**

- Un quadrilatero trasparente su uno sfondo noto dà il risultato della formula della fusione, con il colore illuminato del riferimento della CPU.
- Due quadrilatere sovrapposti, in entrambi gli ordini di disegno, danno lo stesso risultato.
- Un trasparente dietro un opaco non si vede.

**Fatto quando:**

- i vetri della stanza e quelli del livello sci-fi si disegnano trasparenti (il piano diceva quadri, cornici e lampade: vedi le Note di lavoro);
- il livello è misurato con molte stanze e molte luci (sulla Radeon "Lucienne": la 610M non è più disponibile, la RTX 4060 manca);
- la versione in `CMakeLists.txt` è `0.1.3`.

Il branch `m9` è unito a `main`, con il tag `v0.1.3` (31 dicembre 2026).

**Documenti:**

- schede `render.md`, `rhi.md` e `shader.md`;
- ARCHITECTURE.md §5 (pass dei trasparenti), §8 e §9.

**Commit:** `M9.4: pass dei trasparenti`

**Note di lavoro**

- **Le decisioni** sono quelle raccomandate, tranne i vetri della stanza (qui sotto).
- **I 9 materiali `BLEND` della stanza non sono vetri:** hanno alpha 1 ovunque, e all'importazione diventano opachi. I vetri veri sono cinque materiali che il file dichiara opachi. Li rende trasparenti il `.meta` della scena, con `transparentMaterials`: deciso dal progetto come prova, solo per quel file. L'alpha è quella scritta nel file, tranne quella dei bicchieri, da 0,02 a 0,15.
- **Le luci in un modulo solo.** La BRDF, i cluster e l'ombra sono usciti da `lighting.slang` verso `common/lights.slang`, e il materiale da `gbuffer.slang` verso `common/surface.slang`. Con il pass spento 11 viste su 11 della stanza e del livello sono identiche al byte a prima, con TAA, MSAA, camera in movimento e ombra.
- **La maschera della TAA** agisce sotto il vetro: l'errore medio passa da 0,022 a 0,005, e il test fallisce se la si toglie. Ricordare anche quella del frame prima, per i pixel appena scoperti, è stato provato e scartato: aggiungeva rumore e non toglieva nulla.
- **Un crash trovato dai test su llvmpipe:** con "Lighting" spento gli indirizzi delle luci erano 0, e llvmpipe legge la prima luce anche quando il ciclo non fa giri. Ora puntano sempre a memoria valida; la regola è nella [scheda degli shader](Docs/Moduli/shader.md#convenzioni).
- **Le misure** sono nella [scheda di render](Docs/Moduli/render.md#costo-dei-trasparenti): da 0,10 a 0,21 ms nelle viste normali, 1,17 nel caso peggiore provato.
- **Controlli:** 531 casi su 531 in `debug`, `release` e `profile`, con ASan e UBSan e con ThreadSanitizer, ogni volta sulla Radeon "Lucienne" e su llvmpipe, più le altre 13 voci di ctest. Nessun warning, nemmeno in `debug` con Tracy.
- **Da provare:** la RTX 4060; la riga nuova del pannello ("Transparent draws") su una finestra vera.

---

## M10 · ECS, passo fisso, input ad azioni e fisica

Criterio della tappa: la scena è un ECS, e nella stanza di prova e nel livello di più stanze si cammina in prima o in terza persona, con tastiera e mouse o con un gamepad.

- Non si attraversano muri e mobili.
- Si salgono i gradini.
- Si spingono alcuni oggetti.
- Logica e fisica avanzano a passo fisso, con i loro millisecondi nel pannello.

È la quarta tappa della v0.2. Branch `m10`. La release v0.2.0 si chiude con M11.

Decisioni prese il 16 dicembre 2026 (tabella delle decisioni in cima al piano):

- **Modello delle entità (D4):** un ECS scritto da noi, da subito (M10.1). La scena diventa l'ECS.
- **Prima o terza persona (D2):** entrambe, con un interruttore. Si costruisce un engine, non un gioco: controller e camera sono riusabili, e anche il contenuto delle prove deve esserlo.
- **Jolt** e le **forme di collisione:** decise il 31 dicembre 2026, all'inizio di M10.4.

Moduli nuovi, come propone il documento sui sottosistemi:

- **`physics`:** Jolt dietro un'API nostra; usa `core` e `math`.
- **`game`:** ciclo a passo fisso, azioni e personaggio, i componenti di gioco e i loro sistemi; copia i dati tra l'ECS, la fisica, l'audio e la `RenderView`; usa tutti i moduli. Prende il posto di ciò che oggi fa la sandbox, come la copia della scena.

### M10.1 · ECS: la scena diventa un mondo di entità

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** `scene` diventa un ECS scritto da noi. Un'entità è un handle; i componenti stanno in array compatti per tipo; le query scorrono le entità che hanno certi componenti, e i sistemi le eseguono nei lavori del job system. Trasformazione, genitore, mesh, luce e camera diventano componenti, e la gerarchia è un sistema che calcola le trasformazioni nel mondo. La sandbox mostra la stanza come prima.

**Leggi prima:**

- `engine/scene/include/kay/scene/Scene.h` e la scheda [scene](Docs/Moduli/scene.md);
- `sandbox/src/SceneView.cpp`: la copia nella `RenderView`;
- `engine/core/include/kay/core/Handle.h` e `JobSystem.h` (M7.1);
- M7.4 (allocazioni nel frame).

**Decisioni da prendere**, con la raccomandazione:

- **Dove:** il nucleo (entità, archivio dei componenti, query, comandi differiti) sta in `scene`, perché la scena diventa l'ECS e `game` sta sopra. `game` registra i suoi componenti (corpo fisico, personaggio, emettitore audio) e i suoi sistemi.
- **Entità:** handle generazionali di 32 + 32 bit, come gli `Handle` di `core`; un handle di un'entità distrutta non vale più.
- **Archivio:** un array compatto per tipo di componente (*sparse set*), con l'indice dall'entità alla posizione e ritorno. Più semplice degli archetipi, aggiungere e togliere componenti costa poco, e le query su un componente scorrono memoria contigua. Gli archetipi si valutano se le misure lo chiedono.
- **Tipi dei componenti:** registrati dal programma all'avvio, con un ID per tipo, senza RTTI e senza stato globale: il registro lo possiede il `World`.
- **Query e sistemi:** `world.each<Transform, MeshInstance>(fn)`, e `parallelEach` che divide la query in lavori. Un sistema dichiara cosa legge e cosa scrive, e il programma lo esegue nell'ordine che gli dà; un pianificatore automatico arriva solo se serve.
- **Modifiche strutturali** (creare, distruggere, aggiungere, togliere) durante una query: in un buffer di comandi, applicato alla fine del sistema.
- **Gerarchia:** componente `Parent` e un sistema che aggiorna le `WorldTransform` dei soli rami cambiati, come fanno oggi i flag di modifica dei nodi.
- **Compatibilità:** `addAsset` crea entità al posto dei nodi; la copia nella `RenderView` diventa una query; i test di `scene` di oggi passano sull'ECS.
- **Niente allocazioni nel frame** a regime (M7.4): gli array crescono solo quando si aggiungono entità.

**Lavoro**

- [x] `scene`: `World`, entità, archivio, query, comandi differiti, gerarchia (parte 1).
- [x] `addAsset` e la copia nella `RenderView` sull'ECS.
- [x] Sandbox e finestra "Scene" sull'ECS; il pannello mostra il numero delle entità, la finestra quante hanno ogni componente.

**Test**

- Creare e distruggere entità; handle vecchi rifiutati.
- Aggiungere e togliere componenti; le query vedono le entità giuste.
- Modifiche durante una query, applicate alla fine.
- `parallelEach` visita ogni entità una volta, anche con ThreadSanitizer.
- La gerarchia: trasformazioni nel mondo come oggi, anche dopo aver spostato un genitore.
- 100.000 entità create e distrutte senza allocazioni nel frame a regime.
- La stanza caricata sull'ECS dà la stessa `RenderView` di prima.

**Fatto quando:** test verdi; la sandbox mostra la stanza e le sfere come prima; costo delle query e della gerarchia misurato sulle due CPU.

**Documenti:**

- scheda `scene.md`;
- ARCHITECTURE.md §3 (`scene`), §8 e §9.

**Commit:** `M10.1: ECS, la scena diventa un mondo di entità`

**Note di lavoro**

- **Parte 1, il nucleo** (31 dicembre 2026): `Entity`, `ComponentStore`, `World`, `CommandBuffer` e `Transform`, con 14 casi di test. La `Scene` di oggi non è ancora cambiata.
- Il tipo di un componente si riconosce dall'indirizzo di una costante, una per tipo: niente RTTI e niente stato globale. Il mondo cerca il tipo tra quelli registrati a ogni `get`; nei cicli che cercano entità per entità si prende prima lo `store`.
- La gerarchia la scrive solo il mondo (`World::setParent`, `World::destroy`): il componente `Hierarchy` tiene il genitore e i legami tra i figli, in lettura per tutti. Così distruggere un'entità, anche da un `CommandBuffer`, distrugge ciò che ne dipende senza cercarlo tra tutte.
- Un sistema dichiara cosa legge e cosa scrive nella query stessa: `each<const A, B>` legge A e scrive B, e lo controlla il compilatore.
- **Parte 2, la scena** (31 dicembre 2026): `Scene` tiene un `World` e registra `Name`, `WorldTransform`, `MeshInstance`, `LightSource` e `Camera`. `NodeHandle`, `MeshInstanceHandle` e `LightHandle` non ci sono più: chi li usava usa `Entity` e i componenti.
- **Diverso dal piano:** il componente della gerarchia si chiama `Hierarchy`, non `Parent`, perché tiene anche i figli; un'entità ha al più una mesh e una luce, quindi una seconda va su un'entità figlia.
- **In più del piano:** il genitore di un'entità si può cambiare.
- `updateTransforms` lavora sui rami cambiati. Una prima versione cercava due volte i legami di ogni figlio e costava il doppio di M9 quando si muove tutto (1,9 ms contro 0,99, con 30.000 entità); ora 1,2. Il resto è in `Docs/ottimizzazioni.md`, "Quando si muove tutto".
- **Misure** (Ryzen 3 5300U, `release`; la seconda CPU del piano non è più disponibile): tabella in [scene](Docs/Moduli/scene.md#entità-componenti-e-query). Nel livello da 33.755 oggetti, tre prove alternate da 300 frame: CPU del frame da 2,82 a 1,09 ms, copia della scena da 0,92 a 0,39.
- **Verifiche:** 11 viste (stanza, livello, tre antialiasing, camera in movimento, ombra) identiche al byte al programma di M9.4. Test in debug, release, profile, ASan con UBSan e ThreadSanitizer, sulla Radeon e su llvmpipe.
- **Resta da provare a mano:** la sezione "Entities and components" della finestra "Scene", con il mouse. Nulla di M10.1 è stato provato sulla RTX 4060.
- `CommandBuffer::create` dà subito l'handle vero, anche da più thread, così i componenti nuovi possono nominare un'entità che nasce con loro.


### M10.2 · Modulo game e passo fisso

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** Nasce `game`. La logica, e da M10.4 la fisica, avanzano a passo fisso. Ciò che si muove viene disegnato con una trasformazione interpolata tra gli ultimi due passi, così il movimento resta fluido a ogni frame rate.

**Leggi prima:**

- `sandbox/src/main.cpp`: il ciclo principale e il movimento della camera;
- `sandbox/src/SceneView.cpp`;
- l'ECS di M10.1;
- ARCHITECTURE.md §3.

**Decisioni da prendere**, con la raccomandazione:

- **`game::FixedStepClock`:** un accumulatore con passo di 1/60 s, al più 4 passi per frame, e un valore `alpha` per l'interpolazione. Oltre i 4 passi il gioco rallenta, invece di cadere in una spirale di frame sempre più lenti.
- **Interpolazione:** `game` tiene, in un componente, lo stato precedente e quello attuale delle entità che si muovono, e scrive la trasformazione interpolata prima della copia nella `RenderView`. La copia conserva anche la trasformazione interpolata del frame prima, per la velocity (M6.4).
- **Il ciclo della sandbox diventa:** eventi → passi fissi → interpolazione → frame. La copia della scena e il movimento della camera passano in `game`.
- **Sezione "Game" del pannello:** pausa, velocità del tempo e avanzamento di un passo alla volta, per il debug; i millisecondi dei passi.

**Lavoro**

- [x] Il modulo `game`: `FixedStepClock` e l'interpolazione.
- [x] Sandbox: il ciclo nuovo.
- [x] La sezione "Game" del pannello.

**Test**

- Una sequenza di durate dei frame dà il numero di passi e l'`alpha` attesi.
- Il limite di 4 passi; la pausa.
- L'interpolazione: posizione lineare e rotazione sferica.
- Gli stessi input danno lo stesso stato dopo 1 s, a 30 come a 144 fps.

**Fatto quando:** test verdi; la sandbox gira come prima con il ciclo nuovo, e la camera si muove uguale a ogni frame rate.

**Documenti:**

- scheda nuova `Docs/Moduli/game.md`;
- schede `Docs/Moduli/README.md` e `sandbox.md`;
- ARCHITECTURE.md §3, §8 e §9.

**Commit:** `M10.2: modulo game e passo fisso`

**Note di lavoro**

- **Parte 1, 31 dicembre 2026: il modulo.**
  - `math/Pose.h`: posizione, rotazione e scala, da e verso una matrice, e `interpolate` tra due pose. Serve anche alla fisica (M10.4), che dà posizione e rotazione. Una posa non può contenere un taglio (*shear*), che viene da una rotazione dentro un genitore con scala non uniforme: si perde.
  - `game::FixedStepClock` conta in nanosecondi interi: con i numeri in virgola mobile, frame lunghi quanto un passo ne farebbero ogni tanto due e ogni tanto nessuno. Il tempo oltre i 4 passi si perde e si conta (`lostNanoseconds`). `TimeControl` (pausa, velocità, passi singoli) è del programma, che lo cambia dal pannello o dalle variabili.
  - `game::Motion` è il componente di ciò che si muove. `beginStep` apre un passo, i sistemi chiamano `move`, `interpolateMotion` scrive il `Transform` del frame. Chi sta fermo non viene toccato, quindi la scena non lo ricalcola. La velocity non ha bisogno di altro: `WorldTransform::previous` è la trasformazione disegnata nel frame prima.
  - `game::FlyCamera` prende il posto di `scene::applyFlyInput`. Ha un orologio suo, che la pausa del gioco non tocca (scelta del 31 dicembre 2026), e fino a 6 passi per frame, cioè il limite di 0,1 s che la sandbox aveva già. Il mouse gira la camera subito, senza aspettare il passo.
  - `game/SceneView.h` è la copia nella `RenderView`, che stava nella sandbox; la luce di riserva e il cerchio di luci sono passati in `sandbox/src/SceneLights.h`.
- **Parte 2, 31 dicembre 2026: la sandbox.**
  - `GameLoop` (`sandbox/src/GameLoop.h`) esegue i passi, interpola ed è la sezione "Game" del pannello: pausa, passo singolo, velocità, passi al secondo, millisecondi per frame e tempo perso. Il ciclo è eventi → passi fissi → interpolazione → camera → frame.
  - `game::registerCVars`: `game.paused`, `game.speed` e il comando `game.step`, che servono anche a `--set`. Non si ricordano da un avvio all'altro.
  - `--spin GRADI` (scelta del 31 dicembre 2026) fa girare ogni oggetto su sé stesso: senza, fino a M10.5 non si muoverebbe nulla. Con `--capture` ogni frame vale un passo, così due catture sono uguali byte per byte.
  - Senza oggetti in movimento il gioco costa 0,001 ms per frame; con 1.000 0,07 e con 20.000 1,3 (Ryzen 3 5300U, `release`). È quasi tutta l'interpolazione delle rotazioni: la voce è in [ottimizzazioni](Docs/ottimizzazioni.md#linterpolazione-di-ciò-che-si-muove).
  - Test: `tests/math/PoseTests.cpp`, `tests/game/` (orologio, movimento, camera, variabili, copia della scena) e `tests/sandbox/GameLoopTests.cpp`. La camera arriva nello stesso punto a 10, 30, 60, 75, 144 e 1000 fps, e lo stato di un gioco con gravità e attrito è uguale all'ultimo bit a 30, 50, 60, 144 e 500.
  - Da provare a mano, in una finestra vera: la camera con mouse e tastiera e i comandi della sezione "Game".

### M10.3 · Gamepad e input ad azioni

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** Il gioco non legge più tasti, legge azioni: "Move", "Look", "Jump", "Interact". Ogni azione è collegata a tastiera, mouse e gamepad, dentro contesti con priorità. `platform` gestisce i gamepad.

**Leggi prima:**

- `engine/platform/include/kay/platform/Input.h` e `engine/platform/src/Input.cpp`;
- M10.2;
- M8.1: JSON e impostazioni salvate.

**Decisioni da prendere**, con la raccomandazione:

- **Gamepad in `platform`,** con SDL3:
  - collegamento e scollegamento;
  - pulsanti e assi;
  - tipo e nome;
  - vibrazione semplice.
  - SDL3 ha già il suo database dei gamepad.
- **`game::ActionMap`:**
  - azioni a pulsante e ad assi (1D e 2D), ognuna con più collegamenti;
  - contesti (gioco, menu, camera libera di debug), con priorità; un contesto può consumare l'input;
  - per gli assi: zona morta radiale, curva di risposta, sensibilità separate per mouse e stick, inversione.
- **Collegamenti:** in JSON (`content:/input/default.json`). Le modifiche dell'utente si salvano con le impostazioni.
  - La schermata per ridefinirli arriva con l'interfaccia di gioco (v0.5); fino ad allora, file e console.

**Lavoro**

- [x] `platform`: i gamepad.
- [x] `game`: le azioni.
- [x] La camera libera passa alle azioni.

**Test**

- Gli stati delle azioni (premuta, tenuta, rilasciata) da eventi di input sintetici.
- Priorità e consumo tra i contesti.
- La matematica di zona morta, curva e inversione.
- Errori nel file dei collegamenti.
- Il gamepad con un joystick virtuale di SDL3 (`SDL_AttachVirtualJoystick`): si prova senza un gamepad vero.

**Fatto quando:** test verdi; la camera libera si guida con tastiera e mouse e con un gamepad vero, se disponibile.

**Documenti:**

- schede `platform.md` (gamepad), `game.md` e `sandbox.md`;
- ARCHITECTURE.md §8 e §9;
- README.md (comandi).

**Commit:** `M10.3: gamepad e input ad azioni`

**Note di lavoro**

- Parte 1, `platform`:
  - `Input` tiene lo stato di ogni gamepad ma lo legge insieme agli altri: il gioco è per un giocatore solo. I pulsanti hanno il nome della posizione (`South`, non A).
  - `SDL_Init` dei gamepad allunga l'avvio di circa 33 ms, una volta sola (da 0,002 a 0,035 s alla riga "Content:" del log, 5 prove). Se fallisce è solo un avviso.
  - I test collegano un joystick virtuale di SDL: per questo `kay-tests`, e solo lui, si collega anche a `SDL3::SDL3`.
- Parte 2, `game`:
  - `ActionMap` (contesti e azioni dichiarati nel codice), `InputBinding` (i testi dei collegamenti), `BindingsFile` (il file del gioco e quello del giocatore), `InputSettings` (sensibilità, inversione, zona morta, curva).
  - Le azioni hanno due stati: quello del frame, per le camere, e quello del passo fisso, dove ogni pressione arriva a un passo solo anche se il frame non ne ha avuti. Serve al personaggio di M10.5.
  - Una combinazione ha un solo modificatore. Mentre è tenuto, il suo tasto non muove le altre azioni.
  - I `.json` di `content/` entrano nel pacchetto com'è: `kay-cook` controlla solo che siano validi.
  - I comandi `input.list`, `input.bind` e `input.reset` tengono il posto della schermata per cambiare i tasti fino alla v0.5.
- Parte 3, sandbox:
  - `sandbox/src/PlayerInput.h` tiene azioni, collegamenti e sensibilità, ed è la sezione "Input" del pannello. F1, F2, F5, Esc e Spazio restano tasti: sono della sandbox, non del giocatore.
  - Il cursore si nasconde mentre un'azione segue il movimento del mouse (`ActionMap::isMouseFollowed`): cambiando il collegamento di `camera.Look` cambia anche quando succede.
  - Con `--frames` i tasti cambiati dall'utente non si leggono, come le impostazioni.
  - Test: `tests/platform/GamepadTests.cpp`, `tests/game/` (azioni, testi dei collegamenti, file, comandi, stick), `tests/sandbox/PlayerInputTests.cpp` (dal joystick virtuale di SDL alla camera, e il pannello), `tests/cook/CookerTests.cpp` (i `.json` nel pacchetto).
  - Da provare a mano: un gamepad vero, con la vibrazione e lo scollegamento; la camera con mouse e tastiera in una finestra vera; la sezione "Input".

### M10.4 · Fisica con Jolt

**Stato:** fatta il 31 dicembre 2026

**Prima di cominciare** si avvisa il progetto e si chiede l'approvazione di Jolt (richiesta del 16 dicembre 2026): approvata il 31 dicembre 2026, con le forme di collisione qui sotto.

**Obiettivo.** Nasce `physics`, sopra Jolt: un mondo con i corpi statici della stanza e del livello, cotti dal cooker, e le query del gameplay (raggio, sweep, sovrapposizione). Il disegno di debug mostra le forme.

**Leggi prima:**

- `engine/core/include/kay/core/JobSystem.h` (M7.1);
- il cooker (M8.2);
- `render::DebugDraw` (M6.2);
- la scheda [fisica](Docs/Moduli/fisica.md).

**Decisioni da prendere**, con la raccomandazione:

- **Jolt dietro un'API nostra** (`kay/physics/PhysicsWorld.h`):
  - usa il `JobSystem` di M7, con un adattatore di `JPH::JobSystem`;
  - lo stato globale di Jolt (`Factory`, tipi registrati, allocatore) è un'eccezione da scrivere in ARCHITECTURE.md §8; il programma lo inizializza una volta.
- **Layer di collisione:** statici, dinamici, personaggio, trigger e solo-query, con filtri tra i layer.
- **Forme cotte:** il cooker le crea e le salva con la serializzazione binaria di Jolt; a runtime si leggono senza ricostruirle.
  - Per gli statici: mesh semplificate con meshoptimizer.
  - Per gli oggetti mobili: box o involucri convessi.
- **Determinismo tra piattaforme** (`JPH_CROSS_PLATFORM_DETERMINISTIC`): spento. Serve solo per rete e replay (D3).
- **Debug:** il renderer di debug di Jolt scritto sopra il nostro `DebugDraw`, solo nelle build di sviluppo.
- **Pannello:** i millisecondi del passo della fisica e la sua memoria.
- **Una scena per provare Jolt** (richiesta del 31 dicembre 2026), generata dal programma come quella delle sfere, `--scene physics`. Decisione del progetto: nasce qui, e M10.5 la amplia per il personaggio. Contiene:
  - pile di scatole che crollano;
  - sfere, capsule e involucri convessi che rotolano su una rampa;
  - una piattaforma che si muove e porta ciò che ha sopra;
  - un tasto che lancia palle dalla camera, e uno che rimette tutto com'era;
  - le forme di collisione nel disegno di debug.

**Lavoro**

- [x] Jolt in `KayDependencies.cmake`.
- [x] Il modulo `physics`.
- [x] Cooker: le forme di collisione.
- [x] `game`: il componente del corpo fisico e il sistema che copia tra Jolt e l'ECS.
- [x] Sandbox: la scena `--scene physics`.

**Test**, in un mondo con un pavimento e un box:

- un raggio colpisce alla distanza attesa;
- uno sweep si ferma prima del muro;
- una sovrapposizione trova i corpi;
- le forme cotte e quelle costruite a runtime danno lo stesso risultato ai raggi;
- i filtri tra i layer funzionano.

**Fatto quando:** test verdi; passo e memoria della fisica misurati sulla Ryzen 5 7520U con la stanza e con il livello.

**Documenti:**

- la scheda `fisica.md` diventa la scheda del modulo `physics`;
- schede `cook.md` e `game.md`;
- ARCHITECTURE.md §2 (Jolt), §3, §8 e §9.

**Commit:** `M10.4: fisica con Jolt`

**Note di lavoro**

- Parte 1, Jolt e il modulo `physics`:
  - Jolt 5.7.0 si compila con le istruzioni dell'engine (SSE2, o quelle di `KAY_X86_64_V3`), perché i suoi header scelgono il codice dalle macro del compilatore. Restano fuori profiler, renderer di debug, `ObjectStream` e i calcoli su GPU.
  - `PhysicsLibrary` tiene lo stato globale di Jolt, manda i suoi messaggi al log e i suoi assert ai nostri, e conta i byte che chiede.
  - `JoltJobs` dà i lavori di Jolt al `JobSystem`. Chi aspetta una barriera esegue i lavori che nessuno ha preso: per questo non serve una coda nostra, e con un thread solo funziona uguale.
  - `physics` non dipende da `assets`, come diceva il piano: una forma si legge da byte (`CollisionShape::load`), e non le importa da dove vengano.
  - Raggi e sweep vedono le due facce di una mesh; i corpi che si muovono ne toccano solo quella esterna, come fa Jolt.
  - Test in `tests/physics/`: quelli del piano, più lo stesso risultato con 1 e 4 thread, e un passo che a regime non chiede memoria.
- Parte 2, le forme cotte:
  - `import::buildCollision` fa di ogni mesh una superficie semplificata e un solido; `kay-cook` li scrive in un file per mesh (`.kcollision`), con un GUID derivato da quello della mesh. Mesh e immagini già cotte si riusano.
  - L'errore si misura in metri della scena, non della mesh: nella stanza alcuni mobili sono in centimetri con una scala 0,01, e senza tenerne conto restavano quasi interi.
  - I triangoli di area zero si tolgono prima di semplificare. Lungo il vano di una porta della stanza chiudevano il bordo del muro per meshoptimizer, che lo spostava di mezzo metro: un buco in cui passare. Il test `import::buildCollision: a wall keeps the sides of its doorways` riproduce quel muro, e senza la correzione fallisce.
  - Stanza: da 1.153.667 a 38.892 triangoli, 626 KiB di superfici e 94 di solidi, in 0,4 s di un thread. Livello: da 2.902 a 2.626, 61 KiB in tutto.
  - `<nome>.collision` si mette sopra l'oggetto, come le forme `UCX_` di Unreal: `import` la porta nello spazio della mesh, qualunque siano i due nodi.
- Parte 3, i corpi in `game` e nella sandbox:
  - `game::Body` è il componente: possiede il corpo, che se ne va con lui. `stepPhysics` è l'ultimo sistema del passo: porta i corpi mossi dal gioco dove dice il loro `Motion`, fa il passo, e scrive nel `Motion` di quelli mossi dalla fisica. Chi dorme non si tocca, e la scena non lo ricalcola.
  - Un corpo mosso dalla fisica non ha genitore: `addBody` lo stacca, lasciandolo dov'è. La fisica lo muove nel mondo, e il genitore lo muoverebbe due volte.
  - Le posizioni dei genitori si leggono dai `Motion` (`worldMatrix`), non dal `WorldTransform`, che è quello disegnato: i passi non dipendono dai frame.
  - Le forme cotte si leggono tutte prima del primo frame, non a pezzi come le mesh: sono 2–3 ms per la stanza, e il pavimento c'è da subito.
  - Nella sandbox ogni mesh è solida, anche nel cubo, nelle sfere e nelle scene lette dal sorgente (lì le forme si calcolano: 140 ms per la stanza). `--debug-draw collision` le mostra; la sezione "Physics" del pannello dice corpi, passo, memoria e che cosa c'è davanti alla camera.
  - Misure in `release` su questo portatile (Ryzen 3 5300U), con tutto fermo: 0,006 ms per frame nella stanza (65 corpi) e 0,004 nel livello (891), 7 MiB, di cui 4 riservati al passo. Con gli 891 oggetti del livello che girano (`--spin 90`), 0,58 ms nei frame in cui cade un passo. Disegnare le forme della stanza costa 6 ms di CPU: 117.000 linee.
  - Le 11 viste di confronto sono identiche al byte a quelle di M10.2.
- Parte 4, la scena `--scene physics`:
  - La crea `makePhysicsScene`, come un file glTF: mesh, materiali, luci e ciò che sta fermo. Ciò che si muove lo mette `PhysicsPlayground`, che così può rifarlo da capo con R.
  - La piattaforma è mossa da un componente della sandbox, `Shuttle`, come `Spin` muove gli oggetti di `--spin`.
  - Le azioni `playground.Throw` e `playground.Reset` stanno in un contesto acceso solo in questa scena.
  - `BodyDesc::fast` accende il controllo continuo degli urti di Jolt. Il test prova che una palla a 180 m/s si ferma contro una superficie senza spessore, e che senza la attraversa.
  - Un prisma a sei lati sta fermo sulla rampa di 24°, perché si ribalta solo sopra i 30°: quello della scena ne ha dieci.
  - La scena ha mostrato un difetto della TAA che c'era già: attorno alle ombre in movimento restano puntini scuri. È tra i problemi noti di ARCHITECTURE.md §9.
- Chiusura:
  - Misure in `release` su questo portatile (Ryzen 3 5300U): nella scena della fisica, 61 corpi di cui 52 liberi, il passo costa 0,16 ms (mediana), 0,33 al più, e la memoria è 6,6 MiB. Senza palle lanciate: non c'è un'opzione che le lanci da sola. La stanza e il livello sono nelle note della parte 3.
  - La 7520U chiesta dal piano è guasta: queste misure la sostituiscono.
  - Le forme di collisione nel disegno di debug, ora entro 20 m, nella stanza costano 8,4 ms di CPU: la voce è in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#le-forme-di-collisione-nel-disegno-di-debug).
  - LTO e x86-64-v3 non sono state rimisurate: la fisica costa ancora troppo poco per cambiare il risultato di M7.3. Si riguarda con M10.5.
  - 654 test su 654 in `debug`, `release`, `profile`, ASan con UBSan e ThreadSanitizer, sulla Radeon e su llvmpipe. Le 11 viste di confronto sono identiche al byte a quelle della parte 3.
  - Per M10.5: le forme cotte non dicono il materiale di ogni triangolo, che servirà ai passi sul pavimento. Aggiungerlo cambia la versione del formato.

### M10.5 · Personaggio in prima e in terza persona, oggetti dinamici (chiude M10)

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** Si cammina nei livelli con il `CharacterVirtual` di Jolt: muri, gradini, pendenze, salto e accovacciamento. La camera è in prima persona, all'altezza degli occhi, o in terza persona, dietro il personaggio, e un'azione passa dall'una all'altra. Alcuni oggetti si spingono e cadono. Un tasto riporta alla camera libera. Personaggio, camere e oggetti sono componenti riusabili da qualunque gioco.

**Leggi prima:** M10.1–M10.4.

**Decisioni da prendere**, con la raccomandazione:

- **Personaggio:** una capsula di 1,8 m, occhi a 1,65 m, gradini fino a 0,3 m, pendenze fino a 45°; da regolare provando. Velocità di camminata e di corsa da regolare allo stesso modo.
- **Camere:** componenti di `game` separati dal personaggio, così un gioco usa l'una, l'altra o entrambe.
  - Prima persona: niente oscillazione della testa.
  - Terza persona: la camera segue il personaggio a una distanza e a un'altezza regolabili, con uno sweep di una sfera contro i muri per non attraversarli, e torna indietro con dolcezza.
  - Per entrambe il campo visivo è un'impostazione, anche per chi soffre la nausea da movimento.
- **Personaggio visibile in terza persona:** una capsula, o un modello semplice generato, finché non arriva l'animazione (v0.6).
- **Oggetti dinamici:** alcune scatole e sedie, con involucri convessi, disegnate con le trasformazioni interpolate di M10.2.
- **Eventi per l'audio di M11:**
  - i passi, a ogni tratto di cammino, con il materiale fisico del pavimento;
  - gli urti, dai contatti sopra una soglia d'impulso.
- **"Interact":** un raggio dalla camera, con l'oggetto colpito evidenziato nel disegno di debug.

Decisioni prese il 31 dicembre 2026:

- **Come si parte:** con la camera libera, come oggi, così catture, misure e comandi non cambiano. Il tasto P entra nel personaggio e ne esce; `--player first|third` parte già camminando.
- **Il mouse mentre si cammina:** gira la visuale sempre, senza tasti, con il puntatore nascosto. Tab lo libera per il pannello e lo riprende. La camera libera tiene il tasto destro.
- **Che cosa si muove:** le sette sedie della stanza, le casse del livello e, nella stanza, anche gli oggetti piccoli: vaso, candela, libri sul tavolo, vaso della pianta, lampade da tavolo. Stanno nel `.meta` della scena con il loro peso, come i bicchieri di M9.

Il lavoro è in quattro parti, ognuna con il suo commit: il personaggio e gli urti in `physics`; il personaggio e le camere in `game` e nella sandbox, con la scena della fisica ampliata; gli oggetti che si muovono e i materiali del pavimento; i passi, gli urti, "Interact", le misure e la chiusura.

**Lavoro**

- [x] `physics`: il personaggio (`physics::Character`) e gli urti di un passo (`PhysicsWorld::impacts`).
- [x] `game`: il personaggio, le camere in prima e in terza persona, il passaggio dall'una all'altra e alla camera libera.
- [x] Oggetti dinamici nella stanza e nel livello, con i pezzi riusabili del livello di M9.1.
- [x] Gli eventi dei passi e degli urti.
- [x] La scena `--scene physics` di M10.4 con ciò che serve al personaggio: gradini di altezze diverse, pendenze da 15° a 60°, un bordo da cui cadere, oggetti da spingere.

**Test**, in un mondo del test:

- contro un muro il personaggio si ferma;
- sale un gradino di 0,25 m, non uno di 0,5 m;
- sale una pendenza di 30° e scivola su una di 60°;
- cadendo da un bordo, atterra;
- spingendo una scatola dinamica, la sposta;
- a 30 e a 144 fps il risultato è lo stesso;
- la camera in terza persona dietro un muro si avvicina al personaggio invece di attraversarlo.

**Fatto quando:**

- si cammina a mano nella stanza e nel livello, in prima e in terza persona, con tastiera e mouse e con un gamepad;
- logica e fisica restano nei budget di partenza (2 + 2 ms sulla Ryzen 7 2700, 2,7 + 2,7 ms sulla 7520U).

Il branch `m10` è unito a `main` dal 31 dicembre 2026, su richiesta del progetto.

**Documenti:**

- schede `game.md`, `fisica.md` e `sandbox.md`;
- ARCHITECTURE.md §8 e §9;
- README.md (comandi).

**Commit:** `M10.5: personaggio in prima e in terza persona, oggetti dinamici`

**Note di lavoro**

- **Parte 1, il personaggio e gli urti in `physics`.**
  - `physics::Character` va dove gli si dice: muri, gradini, pendenze, piattaforme e spinte sono suoi. Gravità, salto e velocità sono del gioco, cioè di `game::Character`, nella parte 2.
  - Gli altri lo vedono come un corpo cinematico nel layer `Character`, un po' più stretto della sua capsula: così ciò che gli cade addosso si ferma, e lui non spinge ciò che sfiora.
  - Sulle giunzioni tra due lastre dello stesso pavimento si alza di 4–5 mm: viene dal modo in cui Jolt tratta gli spigoli, e non cambia né con i suoi margini né con la rimozione degli spigoli interni. La camera lo dovrà smorzare.
  - Scendendo un gradino passa fino a tre passi senza un terreno sotto: il salto dovrà tollerarlo.
  - `impacts()` dà gli urti dell'ultimo passo, uno per coppia di corpi, il più forte, con punto, velocità e impulso. L'impulso è una stima fatta quando nasce il contatto (`EstimateCollisionResponse`).
- **Parte 2, il personaggio e le camere.**
  - `game::Character` è un componente: riceve i comandi del passo, decide velocità, gravità, salto e altezza, e chiama `physics::Character::move`. `stepPhysics` muove i personaggi dopo i corpi cinematici e prima del passo del mondo.
  - `ThirdPersonCamera` spinge una sfera di 20 cm dagli occhi verso il punto della camera e si ferma dove tocca. Si avvicina subito e si allontana piano.
  - Nella sandbox `Player` tiene insieme entità, camere e comandi. Chi cade 20 m sotto la partenza ci torna.
  - Il percorso della scena della fisica sta alle spalle della camera di partenza, così la pila e la rampa si vedono come prima.
- **Tre regole di Jolt che il personaggio corregge**, ognuna con il suo test:
  - un soffitto o un muro toccato in volo contava come appoggio, e chi saltava sotto un soffitto tornava a terra in un passo. Ora regge solo ciò che tocca la metà bassa della capsula, e a terra lo riporta solo un passo che parte da terra;
  - il piede rotondo saliva gradini fino a 41 cm con un limite di 30. L'altezza del passo ora toglie quella che il piede guadagna da solo: 30 cm si sale, 35 no;
  - la spinta si ripeteva a ogni contatto risolto nello stesso passo, e 300 N muovevano una cassa da 200 kg. Ora è una per corpo e per passo: 50 kg si spostano, 75 no.
- **Parte 3, gli oggetti che si muovono e di che cosa sono fatte le cose.**
  - Tre impostazioni nuove nel `.meta` di una scena: `movableObjects`, `attachedObjects` e `surfaces` ([cook](Docs/Moduli/cook.md#il-file-meta)). Diventano `Node::mass`, un cambio di genitore e `Material::surface`; il formato delle scene cotte passa alla versione 4.
  - `game::addMovableBodies` dà a quei nodi un corpo libero, che nasce addormentato: finché nessuno lo tocca l'immagine è la stessa e il passo non costa niente.
  - `physics::SurfaceId` è il nome della superficie ridotto a un numero. Sta in ogni triangolo delle mesh di collisione e in ogni solido, dentro i dati di Jolt.
  - La pianta segue il vaso e i libri i fermalibri: i loro involucri si compenetrerebbero, e la fisica li farebbe schizzare via.
  - Prova di ogni oggetto svegliato e lasciato fermo per 5 s: 13 nella stanza e 50 casse nel livello. Le sedie si inclinavano di 2°, perché il solido nasceva dai triangoli semplificati e le zampe erano corte fino a un centimetro: ora nasce dalla mesh intera. Quattro casse si spostavano di 15 cm: il generatore le metteva dentro le console a parete. Lo script è corretto; un livello generato prima va rifatto. Dopo, tutto resta entro 5 mm, tranne la lampada del ripiano, che si alza di 1,8 cm.
- **Parte 4, i passi, gli urti, "Interact" e le misure.**
  - `game::Character::footstep()` dà il passo appena fatto, con la superficie sotto il piede: 1,8 al secondo da accovacciati, 2,3 camminando, 2,7 di corsa. Dopo una caduta di almeno 11 cm è un atterraggio; scendendo le scale no.
  - Nella sandbox `GameEvents` raccoglie passi e urti a ogni passo del gioco: la sezione "Events" del pannello mostra gli ultimi otto, con i nomi delle superfici. È il punto a cui M11.3 collegherà i suoni.
  - "Interact" (E, o `West`) cerca con un raggio che cosa c'è al centro dell'immagine, fino a 2 m dagli occhi, e ne disegna il box. In terza persona parte dalla camera, ma la portata si conta dagli occhi.
  - Con `--player`, `--camera-move` fa camminare il personaggio da quella parte: così le misure e le catture lo provano senza tasti.
  - Una sedia da 7 kg spinta a 3 m/s contro il tavolo dà un urto di circa 20 N·s, cioè il suo peso per la velocità. La spinta di chi cammina non è un urto: se in M11 dovrà sentirsi, va aggiunta.
  - Misure in `release`, Ryzen 3 5300U, 60 fps, gioco e fisica insieme: 0,11 ms fermi in piedi nella stanza, 0,33 contro le sedie e il tavolo, 0,15 nel livello, 0,25 nella scena della fisica; il frame peggiore 0,9. I budget del piano sono 2 + 2 ms sulla Ryzen 7 2700, che non è disponibile, e 2,7 + 2,7 sulla 7520U, che è guasta: qui anche il frame peggiore ne usa meno di un quarto.
  - x86-64-v3 riprovata: −15% e −25% sul passo mentre si cammina, meno di 0,1 ms per frame. Resta spenta ([ottimizzazioni](Docs/ottimizzazioni.md#lto-e-x86-64-v3)).
- **Restano da provare**, perché da qui non si può: camminare a mano in una finestra vera, con mouse e tastiera e con un gamepad; la RTX 4060.
- **Un difetto di M10.4, corretto qui.** Ogni tanto un passo si fermava su un assert di Jolt. `JobSystem::submit` esegue il lavoro subito, dentro la chiamata, quando la coda del thread non ha posto; succede anche con la coda quasi vuota, se un altro thread sta ancora leggendo quel posto. Per Jolt era un lavoro dentro un altro, che non ammette. Ora `JoltJobs` lo riconosce e lascia quel lavoro a chi aspetta la fine del passo. Il test "a step from a thread whose queue fills up" riempie la coda in ogni punto del passo: con il codice di prima si ferma sempre.

---

## M11 · Audio di base

Criterio della tappa:

- nel livello si sentono suoni 3D: i passi sul pavimento, gli urti degli oggetti, una sorgente in loop in una stanza;
- la musica arriva in streaming;
- il mixer ha i bus effetti, musica, voci, interfaccia e ambiente;
- il thread dell'audio ha il suo costo nel pannello.

Con M11 si chiude la **v0.2**. Branch `m11`.

**Decisioni prese il 31 dicembre 2026**, all'inizio della tappa:

- **Libreria (D9):** miniaudio, con il modulo progettato per aggiungere poi Steam Audio. Quindi il mixer lavora sempre a blocchi della stessa lunghezza, a 48 kHz e in virgola mobile, come vuole Steam Audio, e in M11.3 ogni voce 3D passa da uno stadio di spazializzazione nostro, che si potrà sostituire.
- **Uscita (D10):** miniaudio verso il sistema. SDL resta solo in `platform`.
- **Formati (D11):** effetti in WAV, musica e voci in Vorbis.
- **Suoni di prova:** li genera uno script con la sola libreria standard di Python, come le texture e il livello, e stanno nel repository.
- **Dipendenze approvate:** miniaudio 0.11.26 e stb_vorbis 1.25; la seconda entra in M11.3, con lo streaming.

Il modulo nuovo `audio` usa `core`, `math`, `io` e `assets`. Il riverbero per stanza, l'occlusione e il suono che passa dai portali arrivano nella v0.5, sopra le celle di M9, come propone il documento sui sottosistemi.

### M11.1 · Modulo audio, dispositivo e mixer

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** Nasce `audio`, sopra miniaudio:

- apre il dispositivo di uscita del sistema e segue i suoi cambi, per esempio le cuffie collegate;
- mescola i suoni nei bus;
- legge i file attraverso il file system virtuale.

**Leggi prima:**

- M8.1 (`io::FileSystem`) e M7.1 (`JobSystem`);
- la scheda [audio](Docs/Moduli/audio.md).

**Decisioni da prendere**, con la raccomandazione:

- **`ma_engine` di miniaudio:** i suoi gruppi di suoni fanno da bus.
  - I file si leggono con il nostro file system virtuale. *Deciso il 31 dicembre 2026:* senza `ma_vfs` e senza il resource manager di miniaudio. Con `MA_RESOURCE_MANAGER_FLAG_NO_THREADING`, l'opzione che il piano proponeva, il resource manager spegne anche i suoi lock, e i suoi lavori non possono girare sui nostri thread. Una funzione nostra legge e decodifica un suono, da qualunque thread.
  - L'unico thread in più è quello del dispositivo audio, che crea miniaudio.
- **Thread dell'audio:** non alloca memoria e non prende lock. *Deciso il 31 dicembre 2026:* niente coda di comandi nostra. In `ma_engine` il thread dell'audio scorre il grafo senza lock, e volume, avvio e arresto sono scritture atomiche: una coda in più farebbe lo stesso lavoro due volte.
- **Bus:** principale, effetti, musica, voci, interfaccia e ambiente. I volumi sono CVar salvate.
- **Silenzio quando la finestra perde il fuoco:** un'impostazione.
- **Test senza dispositivo:** `ma_engine` funziona anche senza dispositivo, e i test leggono direttamente il risultato del mixer.

**Lavoro**

- [x] miniaudio in `KayDependencies.cmake`.
- [x] Il modulo `audio`.
- [x] Sandbox: il dispositivo e i volumi nel pannello.

**Test**, con un tono sinusoidale generato:

- il volume di un bus scala l'uscita;
- due suoni si sommano;
- dopo lo stop resta il silenzio;
- un file mancante dà un errore, senza crash.

**Fatto quando:** test verdi; la sandbox suona un suono di prova sul dispositivo vero, sulle due macchine. *Il 31 dicembre 2026:* solo su questa, il Ryzen 3 5300U; il desktop con la RTX 4060 non è disponibile e l'altro portatile è guasto.

**Documenti:**

- la scheda `audio.md` diventa la scheda del modulo;
- `Docs/Moduli/README.md`;
- ARCHITECTURE.md §2 (miniaudio), §3, §8 e §9.

**Commit:** `M11.1: modulo audio, dispositivo e mixer`

**Note di lavoro**

31 dicembre 2026.

- **Il modulo:** `Mixer` (suoni, voci, bus) sopra un `ma_engine` senza dispositivo; `Output` (dispositivo) che chiama `Mixer::render`; `AudioSettings`, i volumi come CVar; `SoundData`, i WAV. Per ora usa solo `core` e `io`: `math` servirà al suono 3D.
- **`Mixer` e `Output` sono separati,** così i test leggono i campioni senza un dispositivo.
- **Il volume di una voce è una dissolvenza,** non `ma_sound_set_volume`: con lo smorzamento acceso, miniaudio parte sempre da 1, quindi un suono basso comincerebbe forte per 10 ms.
- **Con altezza 1** la voce usa `MA_SOUND_FLAG_NO_PITCH`: senza, miniaudio ricampiona lo stesso, e i campioni arrivano in ritardo di uno.
- **Il server audio che muore,** due difetti trovati provando, che i test non possono vedere:
  - miniaudio su PulseAudio non se ne accorge e aspetta per sempre: `Output` considera perso un dispositivo che non chiede dati da 2 secondi;
  - `ma_device_uninit` da solo resta bloccato in quel caso, e con lui il programma, anche all'uscita: prima serve `ma_device_stop`, che sveglia il thread.
- **Come si è provato:** un PipeWire privato (con `XDG_RUNTIME_DIR` in una cartella sua, WirePlumber senza hardware e due uscite finte), da fermare e riavviare senza toccare l'audio dell'utente. La sandbox segue il passaggio a "Headphones", dopo la morte del server va in silenzio con un avviso, e 3 secondi dopo il ritorno del server suona di nuovo.
- **Senza dispositivo:** la voce di ctest `kay-tests-no-audio-device` nasconde PulseAudio e ALSA.
- **`platform::Window::hasFocus`,** per tacere in sottofondo; `core` ha `nameCurrentThread`, che prima era scritto due volte.
- **`kay-cook`** controlla i `.wav` e li mette nel pacchetto, come i `.json`: nessun `.meta`, nessuna conversione.
- **Costi** (Ryzen 3 5300U, `release`), contro un limite del 10% di un core:
  - un blocco di 512 campioni: 1,4 µs senza voci, 27 con 64 voci (0,3% di un core), 214 con 64 voci ad altezza diversa da 1 (2%; il blocco più lento 425);
  - `play` 0,8 µs; `Mixer::update` e `Output::update` 0,2 µs a frame; aprire il dispositivo 21 ms;
  - leggere 1,5 s di WAV: 0,01 ms a 48 kHz, 1 ms da 44,1 kHz.
- **Controlli:** 728 test su 728 in `debug`, `release`, `profile`, con ASan e UBSan e con ThreadSanitizer, sulla Radeon e su llvmpipe; le 11 viste di confronto sono identiche.
- **Da provare a mano:** sentire la campanella (da M11.2 `--sound Test.Bell`, o la sezione "Audio"), muovere i volumi, cambiare finestra, collegare le cuffie mentre suona. Windows (WASAPI) con il port.

### M11.2 · Eventi, bus e voci

**Stato:** fatta il 31 dicembre 2026

**Obiettivo.** Il gioco non suona file, suona eventi, per esempio "Footstep.Concrete". Ogni evento è descritto in JSON e cotto. Ha varianti casuali, un bus, una priorità e un limite di istanze, e le voci che non si sentono vengono virtualizzate.

**Leggi prima:** M11.1 e il cooker (M8.2).

**Decisioni da prendere**, con la raccomandazione:

- **Descrizione di un evento:**
  - un elenco di suoni, scelti a caso senza ripetere subito lo stesso;
  - intervalli casuali di volume e tono;
  - bus e priorità;
  - numero massimo di istanze, e cosa fare oltre: togliere la più vecchia, togliere la più debole o rifiutare;
  - parametri 3D: distanza minima e massima, curva di attenuazione;
  - loop; streaming o caricamento intero.
- **Limite delle voci:** per esempio 64 voci reali. Le voci virtuali si seguono senza mescolarle, e riprendono quando tornano udibili.
- **Rimandati alla v0.5:** gli snapshot di mix e il ducking.
- **Sezione "Audio" del pannello:**
  - voci reali e virtuali;
  - eventi in corso;
  - livelli dei bus;
  - CPU del thread dell'audio.

**Lavoro**

- [x] Cooker: gli eventi.
- [x] `audio`: eventi, voci e virtualizzazione.
- [x] La sezione "Audio" del pannello.

**Test**

- Lettura e cottura degli eventi.
- Le varianti non si ripetono subito.
- Le regole sul numero massimo di istanze.
- La virtualizzazione: una voce lontana non si mescola, e riprende quando torna udibile.
- La priorità: una voce importante prende il posto di una meno importante.

**Fatto quando:** test verdi; il pannello mostra le voci e i bus della sandbox.

**Documenti:**

- schede `audio.md` e `cook.md`;
- ARCHITECTURE.md §8 e §9.

**Commit:** `M11.2: eventi, bus e voci`

**Note di lavoro**

31 dicembre 2026. Le decisioni sono quelle raccomandate dal piano.

- **I pezzi:** `SoundBank` legge gli eventi, `SoundPlayer` li suona sopra `Mixer`, che non li conosce. Il modulo ora usa `math`, per la posizione.
- **"Streaming o caricamento intero"** non è ancora nel file degli eventi: arriva con lo streaming, in M11.3.
- **La virtualizzazione** guarda ciò che arriva all'orecchio: volume dell'istanza, distanza, bus e volume generale. In sottofondo, quindi, non si mescola nulla.
- **L'orologio è quello del mixer** (`Mixer::time`), non quello del gioco. Un evento parte dal primo `update` dopo `play`: contando da `play`, un frame lento gli toglierebbe l'attacco.
- **Le voci del mixer** passano da 64 a 96: 64 per `SoundPlayer`, le altre per quelle che si stanno spegnendo.
- **I livelli dei bus** sono nodi di miniaudio che lasciano passare il suono (`MA_NODE_FLAG_PASSTHROUGH`) e ne tengono il picco.
- **Costi** (Ryzen 3 5300U, `release`): `SoundPlayer::update` 2,3 µs con 64 istanze e 8,5 con 256, 15 se la camera si sposta di un metro a ogni frame; `play` al più 0,6 µs; i livelli dei bus 3 µs a blocco, e con 64 voci il thread dell'audio resta allo 0,3% di un core.
- **Il pannello** si è guardato in un'immagine: una sandbox modificata fuori dal repository ha disegnato l'interfaccia dentro `--capture`.
- **Controlli:** 748 test su 748 in `debug`, `release`, `profile`, con ASan e UBSan e con ThreadSanitizer, sulla Radeon e su llvmpipe; le 11 viste di confronto sono identiche. Sul dispositivo vero la campanella è stata suonata a circa −58 dB.
- **Da provare a mano:** i tre eventi della sezione "Audio" su una finestra vera, allontanandosi da "Test.Hum" fino a farlo diventare virtuale.

### M11.3 · Suono 3D, streaming e collegamento al gioco (chiude M11 e la v0.2)

**Stato:** fatta il 1º gennaio 2027

**Obiettivo.**

- Suoni 3D attaccati alle entità, con un componente emettitore, e l'ascoltatore sulla camera.
- Musica e ambienti in streaming.
- I suoni del gioco: i passi del personaggio e gli urti degli oggetti (M10.5), più una sorgente in loop nella stanza.

**Leggi prima:** M10.5 (eventi dei passi e degli urti), M11.2, `engine/game/` (M10).

**Decisioni da prendere**, con la raccomandazione:

- **Copia per frame:** `game` copia a ogni frame le posizioni dell'ascoltatore e degli emettitori, come fa con la `RenderView`.
- **Suono 3D:** attenuazione con la distanza e panning; l'effetto Doppler è spento di default.
- **Streaming:** Vorbis a blocchi, con un buffer di qualche centinaio di millisecondi.
- **Urti:** dai contatti di Jolt sopra una soglia d'impulso, con il materiale fisico, diventano eventi.
- **Chiusura della v0.2:**
  - misure di tutti i sistemi sulle due macchine: millisecondi di CPU per sistema contro i budget, memoria di sistema, memoria video, tempi di caricamento;
  - la documentazione;
  - la versione `0.2.0` in `CMakeLists.txt`;
  - l'unione a `main` e il tag `v0.2.0`, entrambi da chiedere.

**Lavoro**

- [x] `audio`: ascoltatore, emettitori e streaming.
- [x] `game`: il collegamento con la scena e gli eventi di M10.5.
- [x] Suoni nella stanza e nel livello.

**Test**, leggendo il risultato del mixer:

- un emettitore a sinistra è più forte nel canale sinistro;
- la curva di attenuazione con la distanza;
- un file lungo, generato, suona in streaming senza buchi;
- camminando per N metri in un mondo del test, il numero dei passi è quello atteso.

**Fatto quando:**

- si sentono passi, urti, la sorgente in loop e la musica, sulle due macchine;
- l'audio resta nel suo budget: meno del 10% di un core sulla Ryzen 7 2700, meno del 15% sulla 7520U;
- le misure della v0.2 sono in ARCHITECTURE.md §9.

**Documenti:**

- schede `audio.md`, `game.md` e `sandbox.md`;
- ARCHITECTURE.md §6 e §7 (v0.2 fatta) e §9;
- README.md (stato v0.2).

**Commit:** `M11.3: suono 3D, streaming e collegamento al gioco`

**Note di lavoro**

31 dicembre 2026. Le decisioni sono quelle raccomandate dal piano. La sotto-tappa va in quattro parti, ognuna con il suo commit: la direzione dei suoni, lo streaming, i suoni del gioco, la chiusura della v0.2.

*Parte 1, la direzione dei suoni*

- **Lo stadio 3D** è `Spatializer`, un nodo per ognuno dei 96 posti del mixer, tra la voce e il suo bus. Riduce la voce a un canale e la ridà in due, con i guadagni che cambiano piano lungo un blocco. `Mixer` riceve solo una direzione; chi ascolta lo conosce `SoundPlayer`, che ora prende la matrice della camera.
- **I guadagni** sono a potenza costante, 1 al centro. Tutto a destra il canale sinistro resta a circa un ottavo dell'altro.
- **Costi** (Ryzen 3 5300U, `release`): un blocco con 64 voci con una direzione costa 86 µs, lo 0,8% di un core, contro 30 senza. Il mixer passa da 117 a 326 KiB, quasi tutti per i 96 nodi, creati all'avvio.
- **Controlli:** test verdi in `debug`, `release`, `profile`, con ASan e UBSan e con ThreadSanitizer, sulla Radeon e su llvmpipe; le 11 viste di confronto sono identiche.

*Parte 2, lo streaming*

- **Come funziona:** `StreamedSound` tiene il file compresso. Ogni voce ha un `SoundStream`: un anello di quattro pezzi da 128 ms, che un job riempie e il thread dell'audio svuota, senza lock. Ciò che arriva in ritardo è silenzio, e si conta.
- **stb_vorbis** è nell'archivio di stb che il progetto scarica già: nessun download nuovo. `miniaudio.c` lo usa quando trova le sue dichiarazioni prima delle proprie. È compilato senza i suoi `assert`, perché un file rovinato ne rompeva uno in `stb_vorbis_seek`; così ha retto circa 16.000 file rovinati a caso, sotto ASan e UBSan.
- **Una corsa innocua di stb_vorbis:** ogni apertura riscrive la stessa tabella globale con gli stessi numeri (`crc32_init`). È in `tests/tsan.supp`, con la spiegazione.
- **`shrink_to_fit` non faceva nulla:** nella libreria di GCC, senza eccezioni, è una funzione vuota. I suoni e i dati compressi tenevano in memoria anche lo spazio in più. Ora c'è `kay::shrinkToFit`, in `kay/core/Memory.h`. In `debug` non si vedeva, perché il linker prendeva la versione dei test, che le eccezioni le hanno.
- **`kay-cook`** legge fino in fondo ogni suono, e rifiuta un evento senza `streams` con un suono più lungo di 60 secondi.
- **Costi** (Ryzen 3 5300U, `release`): un pezzo si decodifica in 0,11 ms; aprire il file costa 0,7 ms, su un job; il thread principale paga 3 µs a frame. Una voce occupa 0,4 MiB, metà dei quali del decodificatore, che il pannello non conta.
- **La musica di prova** la compone `make_sounds.py`; con `--vorbis` la codifica `oggenc`, che serve solo a rifarla.
- **Controlli:** 760 test su 760 in `debug`, `release`, `profile`, con ASan e UBSan e con ThreadSanitizer, sulla Radeon e su llvmpipe; le 11 viste di confronto sono identiche. Sul dispositivo vero la musica è stata suonata a circa −53 dB per 15 secondi, senza pezzi in ritardo.

*Parte 3, i suoni del gioco* (1º gennaio 2027)

- **In `game`** ci sono `ContactSounds`, che dopo ogni passo fa suonare passi, atterraggi e urti, e il componente `SoundEmitter`, con il sistema `updateSounds`. Ora `game` collega `audio`.
- **L'evento si sceglie dal nome:** `Footstep.wood`, `Landing.stone`, `Hit.metal`. Senza la superficie il nome vale per tutte le altre. Un urto suona una volta per ognuna delle due superfici.
- **Nelle scene:** la ventola del portatile nella stanza; nel livello 41 tra bocchette e serbatoi. Le sceglie la sandbox dal nome dell'oggetto (`SceneSounds.cpp`): con il formato dei livelli (M12.3) una sorgente potrà stare nel livello.
- **I suoni** li fa `make_sounds.py`: passi su quattro superfici e urti di sette, tre varianti ognuno.
- **Troppo forti insieme:** camminando tra gli oggetti che cadono il segnale arrivava a 1,08 volte il massimo, cioè distorto. Gli urti ora sono più bassi e al massimo quattro per superficie: si arriva a 0,80. Il mixer non ha un limitatore, e la scheda `audio.md` lo dice.
- **Costi** (Ryzen 3 5300U, `release`, per frame): camminare 0,7 µs sul thread principale e 11 µs su quello dell'audio; con 41 entità che suonano 4 e 31; con 200 casse che cadono 5 e 80, lo 0,5% di un core.
- **Controlli:** 773 test su 773 in `debug`, `release`, `profile`, con ASan e UBSan e con ThreadSanitizer, sulla Radeon e su llvmpipe; le 11 viste di confronto sono identiche. Nel livello si è camminato per 600 frame con il dispositivo vero, a volume zero.

*Parte 4, la chiusura della v0.2* (1º gennaio 2027)

- **Le misure** sono in ARCHITECTURE.md §9, "Misure della v0.2", prese solo su questo portatile (Ryzen 3 5300U): tutti i sistemi stanno nei budget, la CPU con un frame intero in 1,0 ms e l'audio sotto l'1% di un core.
- **Manca una macchina:** il criterio dice "sulle due macchine", ma la RTX 4060 non è disponibile e il portatile con la 610M è guasto.
- **Da fare da una persona:** ascoltare passi, urti, la ventola, le macchine e la musica, con gli altoparlanti e con le cuffie; muovere i volumi; cambiare finestra mentre suona. Io ho controllato i suoni sui campioni che escono dal mixer, non con le orecchie.
- La versione è `0.2.0`. L'unione a `main` e il tag `v0.2.0` sono stati approvati il 1º gennaio 2027.

---

## M12 · Reflection e formato dei livelli

Criterio della tappa: un livello si salva in JSON e si cuoce in binario. Ricaricato dall'una o dall'altra forma dà la stessa scena, e la sandbox apre i livelli al posto dei file glTF. È la base dell'editor (M13) e, più avanti, dei salvataggi (M21).

Prima di cominciare servono le decisioni D5 (reflection) e sul formato dei livelli, nella tabella [Decisioni da prendere](#decisioni-da-prendere). Nessuna dipendenza nuova: il JSON arriva con yyjson in M8.1.

### M12.1 · Reflection

**Stato:** fatta il 1º gennaio 2027

**Obiettivo.** Un tipo dichiara una volta i suoi campi, con nome, tipo e metadati: intervallo, unità, descrizione. Da quella descrizione i campi si leggono e si scrivono per nome. La useranno la serializzazione (M12.2), l'ispettore dell'editor (M13.3), le impostazioni e, se arriverà, lo scripting.

**Leggi prima:** il registro delle CVar (M7.5), che ha già nomi, tipi e intervalli; `RenderSettings.h`; `RenderView.h` (`RenderLight`); la scheda [core](Docs/Moduli/core.md).

**Decisioni già prese:** niente RTTI e niente stato globale modificabile. Le descrizioni sono costanti (`constexpr`), e la tabella che le raccoglie per nome appartiene all'applicazione, come il registro delle CVar.

**Decisioni da prendere** (D5), con la raccomandazione:

- **Macro** che descrivono i campi, per esempio `KAY_REFLECT(RenderLight, KAY_FIELD(intensity, .min = 0.0f, .unit = "cd"), ...)`.
  - Nessuna dipendenza, compila con GCC e con MSVC.
  - Il formato della descrizione (`TypeInfo`, `FieldInfo`) va scelto in modo che la riflessione di C++26 possa generarlo quando MSVC la avrà.
  - Scartati per ora: il generatore con libclang, che porta LLVM nella build; la riflessione di C++26, oggi solo sperimentale in GCC 16, che bloccherebbe il port Windows (M18).
- **Tipi dei campi:** interi, float, bool, enum con i nomi dei valori, vettori e quaternioni di `kay::math`, stringhe, GUID degli asset, struct annidate e `std::vector` di questi.
- **Identità del tipo:** un hash a 64 bit del nome, calcolato durante la compilazione.
- **Versione del tipo:** un numero, che la serializzazione usa per aggiornare i file vecchi (M12.2).
- **Valori fuori intervallo:** si rifiutano con un errore nel log; la correzione al limite la fa l'interfaccia, non la reflection.

**Lavoro**

- [x] `kay/core/Reflection.h`: `TypeInfo`, `FieldInfo`, le macro, lettura e scrittura per nome con il controllo del tipo, enum per nome.
- [x] `TypeRegistry`, posseduto dall'applicazione.
- [x] Descrizioni di `RenderLight`, `RenderSettings`, dei parametri della camera e dei tipi della scena.

**Test:** `tests/core/ReflectionTests.cpp`:

- i campi escono nell'ordine dichiarato, con i loro metadati;
- lettura e scrittura per nome; con il tipo sbagliato la scrittura fallisce e lascia il campo com'era;
- un valore fuori intervallo viene rifiutato;
- enum da testo e a testo, struct annidate, vettori;
- i campi di `RenderSettings` descritti sono quelli che il pannello mostra.

**Fatto quando:** test verdi; i tipi che non usano la reflection non pagano nulla; il tempo di compilazione della build `debug`, misurato prima e dopo, non cresce in modo visibile.

**Documenti:** scheda `core.md`; ARCHITECTURE.md §8 (D5).

**Commit:** `M12.1: reflection`

**Note di lavoro** (1º gennaio 2027)

- **Dove sta la descrizione:** fuori dal tipo. L'header del modulo dichiara (`KAY_DESCRIBED`), un `.cpp` descrive (`KAY_REFLECT`, `KAY_FIELD`): chi non chiede una descrizione non include nulla e non paga nulla. Ogni modulo ha il suo `Reflection.h`.
- **Errori che non compilano:** nomi doppi, intervalli al contrario, versione zero, scelte su un campo che non è un intero senza segno. Li controlla una funzione `consteval`.
- **Le variabili `r.*` nascono dalla descrizione** (`addVariables`, scelta presa da solo): prima ogni impostazione del renderer stava in due posti, la struct e `RenderCVars.cpp`. Le 51 variabili sono le stesse di prima, confrontate una per una: nome, tipo, intervallo, default, testo e permessi.
- **Tipi descritti:** vettori, quaternioni e `Pose` di `math`; `Light` di `assets`; `Camera` e `Name` di `scene`; `RenderLight` e tutte le impostazioni di `render`, tranne l'elenco dei pass, che lo fa il `Renderer`.
- **Tempo di compilazione** della build `debug` da zero (Ryzen 3 5300U): da 134 a 138 s, e da 862 a 882 s di CPU, compresi i test nuovi.
- **Controlli:** 785 test su 785 in `debug`, `release`, `profile`, con ASan e UBSan e con ThreadSanitizer, sulla Radeon e su llvmpipe; le 11 viste di confronto sono identiche.

### M12.2 · Serializzazione

**Stato:** fatta il 1º gennaio 2027

**Obiettivo.** Ogni tipo descritto si scrive e si legge in JSON, per l'editor e le impostazioni, e in binario, per i dati cotti, senza codice scritto a mano per ogni tipo.

**Leggi prima:** M12.1; `kay/io/Json.h` e `user:/settings.json` (M8.1); il formato binario dei dati cotti (M8.2: blocchi con versione e offset al posto dei puntatori).

**Decisioni da prendere**, con la raccomandazione:

- **JSON:** un oggetto per valore, con `"$type"` e `"$version"` e i campi per nome.
  - Campo sconosciuto: un avviso, e si ignora.
  - Campo mancante: il valore di default.
  - Campo con il tipo sbagliato: errore, e il caricamento fallisce. Non si inventano valori.
- **Migrazioni:** una funzione per ogni passo di versione (`v1 → v2`), applicata al JSON prima della lettura. Un file più vecchio del programma si apre sempre; uno più nuovo si rifiuta con un messaggio chiaro.
- **Binario:** blocchi allineati, offset al posto dei puntatori, nessun nome di campo. L'intestazione porta la versione del tipo e un hash della sua descrizione: se la descrizione cambia, la cache del cooker (M8.2) ricuoce.
- **Impostazioni:** quelle di M8.1 passano alla serializzazione generica, leggendo anche i file già salvati.

**Lavoro**

- [x] `kay/io/Serialize.h`, in `io`, che usa la reflection di `core`: JSON e binario.
- [x] Migrazioni, con un esempio vero nei test.
- [x] `user:/settings.json` attraverso la serializzazione generica.

**Test:** `tests/io/SerializeTests.cpp`:

- andata e ritorno, in JSON e in binario, di tutti i tipi di campo;
- un file della versione precedente viene aggiornato; uno della versione successiva viene rifiutato;
- campi sconosciuti e campi mancanti;
- file troncati, tipi sbagliati e numeri fuori intervallo si rifiutano senza crash, anche con ASan e UBSan;
- il binario si usa dove è stato letto, senza copie.

**Fatto quando:** test verdi con i sanitizer; le impostazioni salvate con M8.1 si rileggono uguali.

**Documenti:** schede `io.md` e `core.md`.

**Commit:** `M12.2: serializzazione`

**Note di lavoro** (1º gennaio 2027)

- **Scelte prese da solo**, perché la tappa le lasciava aperte:
  - `"$version"` di una struct dentro un'altra si scrive solo dalla seconda versione in poi: i file restano corti.
  - I campi facoltativi: `std::optional` è un tipo di campo in più della reflection, trattato come una lista di zero o un elemento. Serve alla luce di un nodo (M12.3).
  - `FieldFlags::OmitDefault`, campo per campo: un campo al default non si scrive solo se la descrizione lo dice. Saltarli tutti nasconderebbe a chi apre il file che cosa si può cambiare.
  - Le liste di numeri corte (fino a 16) stanno su una riga: un vettore su cinque righe rendeva illeggibile un diff.
  - Il file delle impostazioni è una lista di nomi e valori, scritti come nella console. La v0.2 non lo legge: ne tiene una copia (`.bad`) e riparte dai default.
- **Il blocco binario:** intestazione di 32 byte, offset di 4 byte dall'inizio, liste allineate a 16. Chi apre un blocco controlla ogni offset, dimensione, enum e intervallo; i test tagliano il blocco in centinaia di punti e lo rovinano a caso migliaia di volte.
- **Un esempio vero di migrazione:** il file delle impostazioni, dalla versione 1 (M8.1) alla 2.
- **Controlli:** 801 test su 801 in `debug`, `release`, `profile`, con ASan e UBSan e con ThreadSanitizer, sulla Radeon e su llvmpipe; le 11 viste di confronto sono identiche.

### M12.3 · Formato dei livelli (chiude M12)

**Stato:** fatta il 1º gennaio 2027

**Obiettivo.** Il livello diventa un file nostro: nodi, istanze di mesh indicate per GUID, luci, celle e portali, impostazioni del renderer del livello. Il glTF resta il formato da cui si importano mesh e materiali.

**Leggi prima:** M12.2; `scene::Scene` e `assets::SceneAsset`; il file delle luci di M5.5; i nomi `cell.*` e `portal.*` di M9.1; il database degli asset e i file `.meta` (M8.2).

**Decisioni da prendere**, con la raccomandazione:

- **File:** il sorgente è `content/levels/<nome>.level.json`, scritto dall'editor e leggibile in un diff. Il cooker lo cuoce in `<nome>.klevel`, dentro i pacchetti (M8.4).
- **Import:** il cooker trasforma un glTF in un livello (`kay-cook import-level`). Mesh e materiali diventano asset con GUID; la disposizione diventa il livello.
- **La stanza di prova:** il suo livello e i suoi `.meta` stanno nel repository, la glb no (si scarica come oggi). I GUID restano quindi stabili su ogni macchina.
- **Luci:** il file `.lights.gltf` di M5.5 confluisce nel livello. Lo script del livello di prova di M9.1 genera direttamente un livello.
- **Più mondi aperti insieme** (gioco, editor, anteprime): sono più istanze di `scene::Scene`, già possibili senza stato globale. Un test lo verifica, perché l'editor ne avrà bisogno (M13.4).
- **Sandbox:** `--level NAME` apre un livello. `--scene` resta per i glTF, solo nelle build di sviluppo.

**Lavoro**

- [x] `scene`: lettura e scrittura dei livelli.
- [x] Cooker: import da glTF e cottura dei livelli.
- [x] Contenuti: il livello della stanza e quello generato di M9.1.
- [x] Sandbox: `--level`.

**Test**

- Andata e ritorno: JSON → scena → JSON identico.
- Il livello cotto e quello in JSON danno la stessa scena.
- L'import di `tests/assets/data/scene.gltf` produce un livello con gli stessi nodi, istanze e luci.
- Due scene aperte insieme non si influenzano.

**Fatto quando:**

- la sandbox apre come livelli la stanza e il livello di M9, e la cattura è identica a quella ottenuta dal glTF;
- i livelli cotti stanno nei pacchetti;
- test verdi, nessun messaggio di validation.

**Documenti:**

- schede `scene.md`, `assets.md`, `io.md` e `sandbox.md`;
- `content/scenes/README.md` e il README della nuova cartella `content/levels/`;
- ARCHITECTURE.md §8 (formato dei livelli) e §9.

**Commit:** `M12.3: formato dei livelli`

**Note di lavoro** (1º gennaio 2027)

- **Il documento è `scene::Level`**, una struct descritta: la scena si costruisce da lì, mai il contrario.
- **Scelte prese da solo**, perché la tappa le lasciava aperte:
  - I materiali non hanno un GUID loro: restano del glTF. Ne avranno bisogno quando si modificheranno nell'editor.
  - Le mesh hanno il GUID derivato da quello del glTF e dal loro nome, come nei file cotti di M8.2.
  - Le impostazioni del renderer sono una lista di variabili della console. Cambiano solo ciò che la riga di comando ha lasciato al default, e mai le impostazioni dell'utente.
  - Un livello il cui glTF non c'è resta fuori dalla cottura con un avviso.
  - I nodi che davano la forma a celle, portali e collisioni non entrano nel livello.
  - I due livelli si chiamano `room` e `test`.
- **Diverso dal piano:** `make_test_level.py` fa ancora il glTF, perché le mesh stanno lì, e il suo livello lo fa `import-level`. `--scene` resta in tutte le build: le misure in `release` la usano.
- **Le matrici sono identiche fino all'ultimo bit** a quelle del glTF: `Pose::matrix` fa i conti nello stesso ordine di cgltf. Un test lo controlla su tutti i nodi.
- **Le catture:** tre viste, dalle tre forme dei contenuti (pacchetto, cartella, sorgenti). 5 coppie su 9 sono identiche; le altre 4 hanno da 1 a 23 pixel diversi su 921.600, di 3 livelli su 255 al massimo. La causa è in `--scene`, che passa la direzione delle luci per due angoli: facendo lo stesso giro nel livello, le 9 coppie sono identiche.
- **Controlli:** 823 test su 823 in `debug`, `release`, `profile`, con ASan e UBSan e con ThreadSanitizer, sulla Radeon e su llvmpipe; le 11 viste della sandbox sono identiche a quelle di prima.

---

## M13 · Editor minimo

Criterio della tappa: in `kay-editor` si apre un livello. Si scelgono e si spostano oggetti e luci con i gizmo, si annulla e si ripete, si salva. Il livello si gioca dentro l'editor e si torna a modificarlo.

Prima di cominciare servono la decisione D17 (programma separato o modalità del gioco) e l'approvazione di due dipendenze: Dear ImGui nella variante *docking* della stessa versione e ImGuizmo.

### M13.1 · Programma kay-editor

**Stato:** fatta il 1º gennaio 2027

**Obiettivo.** Un programma separato, in `tools/editor/`, che contiene il gioco. Ha finestre agganciabili, la vista 3D in un pannello, l'albero della scena, il log e le statistiche, e apre e salva i livelli.

**Leggi prima:** la sandbox dopo M5.1 (il `Renderer` costruisce il frame, la sandbox tiene finestra e input); l'integrazione di ImGui in `render` (M3.3); M12.3; la scheda [editor](Docs/Moduli/editor.md).

**Decisioni già prese:** gli strumenti (`cook`, `bake`, `editor`) non entrano mai nell'eseguibile del gioco.

**Decisioni da prendere**, con la raccomandazione:

- **D17:** programma separato, con "gioca nell'editor" (M13.4).
- **ImGui:** dal tag `v1.93.1` al tag `v1.93.1-docking`, cioè lo stesso codice più il docking. I viewport multipli (finestre ImGui fuori dalla finestra principale) restano spenti.
- **Vista 3D:** il `Renderer` disegna in un'immagine grande quanto il pannello, mostrata con `ImGui::Image`. Se il pannello cambia dimensione, le immagini del grafo si ricreano, come per la finestra.
- **Aprire e salvare:** i dialoghi di SDL3 (`SDL_ShowOpenFileDialog`, `SDL_ShowSaveFileDialog`) dietro un'API di `platform`. Sono asincroni: il risultato arriva nel ciclo degli eventi.
- **Preferenze:** la disposizione dei pannelli in `user:/editor.ini` (formato di ImGui), le altre in `user:/editor.json`.

**Lavoro**

- [x] Target `kay-editor` e cartella `tools/editor/`.
- [x] Pannelli: Viewport, Outliner, Inspector (vuoto fino a M13.3), Log, Stats con lo storico dei frame (M7.3).
- [x] Menu File: New, Open, Save, Save As. Camera libera come nella sandbox.
- [x] `platform`: dialoghi dei file.

**Test**

- `kay-editor --level <livello del test> --frames 10`, con le finestre `offscreen`, esce con codice 0 e nessun messaggio di validation.
- Il cambio di dimensione della vista ricrea le immagini senza errori.

**Fatto quando:** si apre la stanza come livello, ci si muove, si salva un file identico all'originale.

**Documenti:** scheda `editor.md` (nasce lo strumento), `platform.md`, `render.md`; ARCHITECTURE.md §3 (lo strumento `editor`), §8 (D17) e §9; README.md.

**Commit:** `M13.1: programma kay-editor`

**Note di lavoro**

- **Approvate dal progetto** il 1º gennaio 2027: programma a parte (D17) e ImGui `v1.93.1-docking` per tutto il progetto. Il resto qui sotto sono dettagli scelti durante il lavoro.
- **Opzione CMake** `KAY_BUILD_EDITOR`, accesa: l'editor si compila dove si compila la sandbox, di cui usa i contenuti.
- **Il log è la console** che c'era (M7.5), e le statistiche sono il pannello "KayEngine": nessuna finestra nuova da mantenere. La console prendeva la tastiera appena aperta; dopo tre frame la prende il Viewport.
- **La vista 3D** è una texture del programma, e non del grafo: ImGui la mostra con il suo indice bindless, quindi deve esistere quando le finestre si disegnano. Il grafo la importa, e il pass "ImGui" dichiara di leggerla (`ImGuiRenderer::addPass`, terzo argomento), altrimenti mancava la barriera.
- **Pass "Backdrop":** le finestre coprono tutta la swapchain solo dopo il primo frame; un `clear` toglie ciò che resta sotto.
- **I modelli** si caricano interi e fermando il programma (`ModelLibrary`), a differenza della sandbox: nell'editor serve ogni mesh, anche quelle che nessun nodo usa ancora. I modelli restano sulla GPU quando si apre un livello che ne usa almeno uno.
- **La scena segue il documento** (`LevelScene`): per pose, nomi e luci aggiorna le entità; se cambiano nodi, genitori, mesh o celle si rifà da capo. Le celle si disegnano tutte, perché la camera dell'editor passa attraverso i muri.
- **Variabili del livello:** le stesse regole della sandbox (M12.3). `r.emissiveScale` era impostata prima di leggere il livello, che quindi non poteva cambiarla: trovato dal test, ora il default è quello dell'editor.
- **`SDL_ShowFileDialogWithProperties`** può rispondere da un altro thread: lo stato è condiviso e con un lucchetto. Si prova con un finto `zenity` (`tests/platform/zenity/`); la finestra vera del sistema non è stata provata.
- **Visto solo in catture** (`--capture`), con il driver `offscreen`: in una finestra vera non è ancora stato usato.

### M13.2 · Selezione e gizmo

**Stato:** fatta il 1º gennaio 2027

**Obiettivo.** Un clic nella vista seleziona l'oggetto sotto il cursore. I gizmo lo spostano, lo ruotano e lo scalano.

**Leggi prima:** M13.1; il pass "GBuffer" e le sue istanze; il disegno di debug (M6.2); i volumi di `kay/math/Bounds.h` (M6.1).

**Decisioni da prendere**, con la raccomandazione:

- **Selezione:** un'immagine `R32_UINT` con l'indice dell'istanza (*ID buffer*), scritta dal pass "GBuffer" solo quando il `Renderer` lo chiede, cioè nell'editor. Il clic legge quel pixel con un frame di ritardo.
  - Scartato: un raggio contro volumi e triangoli sulla CPU, più lento e meno preciso con oggetti sovrapposti.
- **Oggetti senza mesh** (luci, sonde, celle): icone del disegno di debug, selezionate con un raggio contro un piccolo volume.
- **Gizmo:** ImGuizmo, con traslazione, rotazione e scala, nello spazio locale o del mondo, e passi regolabili.
- **Selezione multipla** con Ctrl; il contorno della selezione con i volumi del disegno di debug.

**Lavoro**

- [x] `render`: l'ID buffer facoltativo e la lettura di un pixel.
- [x] Editor: selezione, gizmo, icone degli oggetti senza mesh.

**Test**

- In una scena del test con oggetti noti, il pixel al centro di ogni oggetto restituisce il suo nodo.
- Con l'ID buffer spento, il pass "GBuffer" ha lo stesso costo di prima.

**Fatto quando:** si selezionano e si spostano mobili e luci della stanza; il costo dell'ID buffer è nel pannello.

**Documenti:** schede `editor.md` e `render.md`.

**Commit:** `M13.2: selezione e gizmo`

**Note di lavoro**

- **Approvati dal progetto** il 1º gennaio 2027: l'ID buffer e ImGuizmo 1.10, solo in `kay-editor`. Il resto qui sotto sono dettagli scelti durante il lavoro.
- **Diverso dal piano:** l'ID buffer non lo scrive "GBuffer". Lo scrivono due pass loro, "Picking" e "PickingRead", grandi un pixel e presenti solo nel frame del clic.
  - "GBuffer" ha lo stesso costo di prima, perché non è cambiato: il test chiesto dal piano non serve più.
  - Si scelgono anche i vetri, che nel G-buffer non ci sono; con l'MSAA non cambia niente; in `rhi` non serve un formato nuovo.
- **Costo** sulla Radeon, vista a 955×635: al massimo 0,018 ms i due pass insieme. Il frame del clic dura come gli altri nella stanza, e 0,7 ms in più nel livello di prova: il perché non è stato cercato, capita una volta per clic. La risposta arriva dopo `rhi::kFramesInFlight` frame, non uno.
- **Il gizmo al centro della mesh** quando l'origine del nodo ne è lontana (fuori dal suo box, allargato del 10%): nella stanza 25 nodi su 72 hanno l'origine nel centro del mondo, e il gizmo sarebbe stato lontano da ciò che muove.
- **Luci e nodi vuoti** si scelgono con un raggio contro una piccola sfera. Le celle non si scelgono: non si modificano ancora.
- **ImGuizmo** tiene il suo stato in una variabile globale: la conosce solo `Gizmo.cpp`. La proiezione con il piano lontano all'infinito la confonde, e riceve una copia con un piano finito.
- **Il contorno** è il box del disegno di debug, nascosto dalle superfici davanti. Una sagoma attorno all'oggetto vorrebbe un pass in più.
- **Visto solo in catture e nei test**, con mouse e tasti simulati: in una finestra vera non è ancora stato usato.

### M13.3 · Annulla, ripeti e ispettore

**Stato:** fatta il 1º gennaio 2027, tranne i materiali

**Obiettivo.** Ogni modifica si annulla e si ripete. L'ispettore mostra e modifica i campi dell'oggetto scelto, costruito dalla reflection.

**Leggi prima:** M12.1, M12.2, M13.2.

**Decisioni da prendere**, con la raccomandazione:

- **Comandi:** ogni modifica è un `EditorCommand` con `apply` e `revert`: proprietà, trasformazione, creazione, cancellazione, cambio di genitore.
  - Più trascinamenti consecutivi sullo stesso campo diventano un comando solo.
  - La pila non ha un numero massimo di passi, ma ha un limite di memoria.
- **Widget dell'ispettore**, scelti dai metadati della reflection: numero con intervallo → cursore; colore → selettore del colore; enum → elenco; GUID di un asset → scelta dal database (M8.2).
- **Modifiche non salvate:** un asterisco nel titolo e una domanda alla chiusura.
- **Creare oggetti:** luci, nodi vuoti, istanze di mesh scelte dal database.

**Lavoro**

- [x] Pila dei comandi e comandi di base.
- [x] Ispettore dalla reflection.
- [x] Creazione e cancellazione di oggetti.

**Test**

- Una sequenza di comandi, poi tutti annullati: il JSON del livello è identico all'originale. Ripetuti: identico al livello modificato.
- La fusione dei trascinamenti.
- Ogni tipo di widget scrive il campo giusto.

**Fatto quando:** si modifica la stanza (luci, materiali, posizioni), si annulla, si salva e si riapre uguale.

**Documenti:** scheda `editor.md`.

**Commit:** `M13.3: annulla, ripeti e ispettore`

**Note di lavoro**

- **Manca una parte del criterio:** i materiali non si modificano. Da M12.3 restano nel glTF, che l'editor non scrive. Per cambiarli serve decidere dove stanno: un file loro, con un GUID, o una correzione scritta nel livello. È una scelta sul formato dei file, e la lascio al progetto. *Deciso il 1º gennaio 2027:* un file per materiale, con il suo GUID.
- **Un comando solo** (`EditorCommand`) invece di cinque: confronta nodi e modelli del documento prima e dopo, e tiene solo ciò che è cambiato. Annullando tutto, il JSON è identico all'originale; ripetendo tutto, a quello modificato: provato sui livelli `room` e `test`.
- **Passi fusi:** le modifiche di fila allo stesso campo dell'ispettore sono un passo. Ogni movimento del gizmo ne è uno a sé, altrimenti due spostamenti di fila si annullerebbero insieme. Dopo un salvataggio comincia sempre un passo nuovo.
- **Il testo si applica a ogni lettera:** cliccando altrove non si perde niente, Esc rimette quello di prima.
- **Ispettore:** rotazioni in gradi; con più nodi scelti si modifica solo l'ultimo. Celle, portali e impostazioni del livello non si modificano.
- **Oggetti nuovi** due metri davanti alla camera. Le luci nascono con 64 candele, o 100 lux le direzionali: valori che in una stanza si vedono.
- **Chiudere la finestra** passa dall'editor: `platform::Window::cancelClose()` è nuova, e serve a chi risponde "Cancel".
- **Un modello** resta nell'elenco del livello quando se ne cancella l'ultima mesh.

### M13.4 · Gioca nell'editor (chiude M13)

**Stato:** fatta il 1º gennaio 2027

**Obiettivo.** Play copia il livello in un mondo di gioco, dove gira il modulo `game` di M10. Stop scarta il mondo di gioco e torna all'editor.

**Leggi prima:** M10.1–M10.5 (ECS, `game`, passo fisso, fisica, controller); M12.3 (più mondi aperti insieme).

**Decisioni da prendere**, con la raccomandazione:

- **Mondo di gioco:** una seconda `scene::Scene` e un secondo mondo fisico, costruiti dal livello in memoria. Il mondo dell'editor non cambia mai durante il gioco.
- **Input:** durante il gioco la vista cattura il mouse; Esc lo libera, Stop chiude il gioco.
- **Partenza:** dal punto di partenza del livello oppure dalla posizione della camera dell'editor, a scelta.

**Lavoro**

- [x] Play, Pausa e Stop nella barra dell'editor.
- [x] Copia del livello nel mondo di gioco.

**Test**

- Dopo Play e Stop il livello dell'editor è identico a prima.
- Nel mondo di gioco un corpo dinamico cade; nel mondo dell'editor no.

**Fatto quando:** dall'editor si cammina nella stanza con il controller di M10.5 e si torna a modificarla.

**Documenti:** schede `editor.md` e `game.md`; ARCHITECTURE.md §6, §7 e §9; README.md.

**Commit:** `M13.4: gioca nell'editor`

**Note di lavoro**

- **Scelte come nel piano:** secondo mondo in memoria, mouse catturato fino a Esc, partenza dal livello o dalla camera.
- **Costo.** Sul Ryzen 3 5300U, in `release`, il gioco comincia in circa 2 ms, fino a 7 la prima volta, sia nella stanza sia nel livello di prova, che ha 939 nodi. Poi ogni frame costa di CPU, fisica compresa, 0,13 ms da fermi e 0,31 camminando nella stanza, 0,15 e 0,19 nel livello di prova.
- **Mentre si gioca si può modificare il livello:** il gioco ha la sua copia, e vede le modifiche al prossimo Play. I modelli nuovi si caricano dopo Stop, perché caricandone uno la libreria può liberare quelli che il gioco sta disegnando.
- **Solo prima persona, e senza suoni.** La terza persona ha un corpo che è della sandbox, e i suoni chiedono un dispositivo audio aperto: si possono aggiungere.
- **Un oggetto con una massa lasciato a mezz'aria non cade** finché qualcosa non lo tocca: `addMovableBodies` fa partire tutto addormentato, e il gioco fa lo stesso. Chi mette un vaso a mezz'aria nell'editor si aspetta forse che cada: da decidere, perché cambierebbe anche il gioco.
- **Codice ripetuto:** `PlaySession` rifà una quarantina di righe di `sandbox/src/Player.cpp` (entrare, camminare, tornare su dopo una caduta). Se arriva un terzo programma, vanno in `game`.
- **`--play`** comincia subito a giocare: lo usa la prova `kay-editor-smoke`.
- **Visto solo in catture e nei test:** il driver `offscreen` non sa catturare il mouse, quindi il mouse vero resta da provare.

**M13 chiusa** il 1º gennaio 2027. Il criterio della tappa è soddisfatto; del criterio di M13.3 mancano i materiali.

**Note di lavoro**

—

---

## M14 · Baker delle lightmap

Criterio della tappa: la stanza di prova è illuminata da lightmap calcolate dall'editor sulla RTX 4060, con il tempo del calcolo misurato. (La RTX 4060 non è disponibile prima del 6 gennaio 2027: fino ad allora si lavora e si misura sulla Radeon di workstation1, se ha le ray query.) Un test confronta il baker con un risultato noto: la prova della fornace, una scatola chiusa e uniforme.

Prima di cominciare servono le decisioni su rappresentazione delle lightmap, modi delle luci, denoiser e codificatore BC6H, e l'approvazione di xatlas e Open Image Denoise. Tutte servono solo agli strumenti: il gioco non le contiene.

Il baker è una libreria degli strumenti, `tools/bake/` (`kay::bake`), usata dall'editor e da un programma a riga di comando, `kay-bake`, per i calcoli in serie.

### M14.1 · UV delle lightmap e atlante

**Stato:** fatta il 1º gennaio 2027

**Obiettivo.** Ogni istanza statica riceve una zona di un atlante di lightmap, con le sue UV. Un G-buffer delle lightmap dice, per ogni texel, posizione e normale sulla superficie.

**Leggi prima:** il cooker (M8.2) e i `.meta`; `assets::Mesh` (le UV); M12.3 (il livello elenca le istanze).

**Decisioni**, prese il 1º gennaio 2027. Densità di partenza: 20 texel per metro, che il livello e ogni oggetto possono cambiare. Lightmap a tutti gli oggetti fermi, con esclusioni nel livello. Pagine da 2048 al massimo, o da 1024. Le seconde UV stanno in un buffer a parte, 4 byte per vertice. Le raccomandazioni da cui si è partiti:

- **UV:** quelle di Blender (`TEXCOORD_1`) dove ci sono; xatlas, nel cooker, per le altre.
- **Densità:** un numero di texel per metro, per livello e modificabile per istanza. Il valore di partenza va misurato, per esempio 10 texel per metro nella stanza.
- **Atlante:** pagine da 1024 o 2048 texel di lato, con un margine tra le isole contro le sbavature dei filtri.
- **G-buffer delle lightmap:** un rasterizzatore nello spazio delle UV, con più campioni per texel ai bordi delle isole.
- **Solo istanze statiche:** gli oggetti mobili prendono la luce dalle sonde (M15.1).

**Lavoro**

- [x] `assets` e cooker: seconda serie di UV; xatlas dove manca.
- [x] Impaginazione dell'atlante e G-buffer delle lightmap.
- [x] Vista di debug "Lightmap UV", con una scacchiera alla densità dei texel.

**Test**

- Le isole non si sovrappongono e rispettano il margine.
- La densità dei texel è quella chiesta, entro una tolleranza.
- Ogni istanza statica ha la sua zona.

**Fatto quando:** nella stanza la scacchiera è uniforme e senza sovrapposizioni.

**Documenti:** schede `bake.md` (nasce lo strumento), `assets.md` e `cook.md`.

**Commit:** `M14.1: UV delle lightmap e atlante`

**Note di lavoro**

- **Come è fatta:** il livello dice la densità (`lightmaps`, e `lightmapDensity` per nodo); `kay-cook` legge prima i livelli e stende solo le mesh che qualcuno illumina; `tools/bake` ha atlante e G-buffer; la sandbox ha `--view lightmap-uv`. Le schede sono [bake](Docs/Moduli/bake.md) e [cook](Docs/Moduli/cook.md#le-uv-delle-lightmap).
- **Nei contenuti veri:** 49 mesh della stanza e 18 del livello di prova, 2 milioni di texel, 700.000 coperti. Nessun pezzo è sopra un altro. 21 texel (0,003%) sono letti per due isole vicine, in sette mesh: la causa non è stata cercata oltre.
- **Le `TEXCOORD_1` della stanza** sono degeneri o sovrapposte in tutte le 17 mesh che le hanno: il controllo le rifiuta, e fa xatlas.
- **I triangoli senza area** non entrano in nessuna isola di xatlas. Ognuno va in un punto solo del layout: con gli angoli in isole diverse copriva mezza pagina. Si è visto solo sui contenuti veri, e ora c'è un test.
- **La scala delle posizioni conta**, perché i limiti di xatlas sono numeri assoluti: con le posizioni in texel una mesh da 215.868 triangoli chiedeva 50 s e 7.111 isole, con 20 texel per unità 6 s e 555 isole, lasciando fuori lo 0,2% della superficie. Per le altre 63 mesh non cambia niente. Rifare tutti i contenuti è passato da 73 a 23 s.
- **Costo nel gioco:** nella stanza il frame passa da 7,50 a 7,66 ms di GPU e i buffer crescono di 5,5 MiB; il livello di prova non cambia ([ottimizzazioni](Docs/ottimizzazioni.md#i-tagli-delle-lightmap-nei-livelli-di-dettaglio)).
- **Oggetti piccoli più densi:** xatlas non fa isole più strette di un texel, quindi le cose minute ne hanno di più. In media la stanza ha 503 texel coperti per metro quadro, invece di 400.
- **`lightmaps` del livello** (densità e pagina) si cambia solo nel file: l'editor non ha ancora una finestra per le impostazioni del livello. `lightmapDensity` invece è nell'ispettore.
- **Da provare:** la RTX 4060, non prima del 6 gennaio 2027.

### M14.2 · Strutture di accelerazione e path tracer

**Stato:** fatto il 1º gennaio 2027, tranne la prova sulla RTX 4060, che non è disponibile prima del 6 gennaio

**Obiettivo.** Il baker calcola sulla GPU la luce diretta e indiretta di ogni texel, con un path tracer in un compute shader che usa le *ray query* di Vulkan.

**Leggi prima:** M14.1; `rhi` (device, funzioni facoltative, buffer device address); `shaders/common/brdf.slang` (M5.2).

**Decisioni già prese:** Vulkan solo in `rhi`; il gioco non chiede mai il ray tracing.

**Decisioni da prendere**, con la raccomandazione:

- **Funzioni facoltative di `rhi`:** `VK_KHR_acceleration_structure` e `VK_KHR_ray_query`, chieste solo da chi le vuole (baker ed editor). Senza, il device si crea come oggi, e il baker dice che non può girare.
  - Ci sono sulla RTX 4060 e sulla Radeon 610M con RADV. Sulle GTX 10 e su llvmpipe vanno verificate. Il baker gira sulle macchine di sviluppo.
- **API:** strutture di accelerazione di fondo (una per mesh) e di vertice (una per livello) in `rhi`.
- **Path tracer:**
  - parte dal G-buffer delle lightmap, con direzioni distribuite secondo il coseno;
  - a ogni rimbalzo campiona direttamente le luci, con un raggio d'ombra (*next event estimation*), più le superfici emissive e un cielo uniforme per le finestre;
  - il numero di rimbalzi è regolabile;
  - progressivo: qualche campione per texel a ogni frame, così l'editor resta reattivo;
  - seme fisso, per risultati ripetibili.
- **Texel non validi:** se molti raggi colpiscono il retro delle facce, il texel sta dentro la geometria. Si segna non valido e lo riempiono i vicini (M14.3).

**Lavoro**

- [x] `rhi`: strutture di accelerazione e ray query facoltative.
- [x] `tools/bake/`: path tracer progressivo, con il risultato in float.
- [ ] La prova e le misure sulla RTX 4060.

**Test**, saltati con un messaggio dove le ray query mancano:

- **prova della fornace:** in una scatola chiusa, con albedo ρ ed emissione uniforme Lₑ, al massimo D intersezioni per cammino, l'irradianza attesa è π·Lₑ·(1−ρᴰ)/(1−ρ);
- un quadrato illuminato da una luce puntiforme: l'irradianza diretta è I·cosθ/d²;
- con lo stesso seme, risultati identici;
- l'errore cala come 1/√N con il numero dei campioni.

**Fatto quando:** test verdi sulla RTX 4060; il tempo per campione nella stanza è misurato.

**Documenti:** schede `bake.md` e `rhi.md`; ARCHITECTURE.md §4 (funzioni facoltative) e §8.

**Commit:** `M14.2: strutture di accelerazione e path tracer`

**Note di lavoro**

- `rhi`, 1º gennaio 2027: `DeviceDesc::rayQueries`, `createRayMesh`, `createRayScene` ([scheda](Docs/Moduli/rhi.md#ray-query)).
  - Sulla Radeon di workstation1 le ray query ci sono solo con `RADV_EXPERIMENTAL=emulate_rt` (con `RADV_PERFTEST`, il nome vecchio, no). La voce di ctest `kay-tests-ray-queries` la imposta. Su llvmpipe ci sono sempre.
  - Il verso dei triangoli va riprovato sulla RTX 4060: RADV e llvmpipe concordano, ma sono tutti e due di Mesa. Lo controlla `RayQueryTests.cpp`.
- Path tracer, 1º gennaio 2027: `bake::PathTracer` ([scheda](Docs/Moduli/bake.md#calcolare-la-luce)). Le raccomandazioni qui sopra sono state seguite, con queste aggiunte:
  - la luce diretta si calcola una volta per tutte le lampade, senza rumore; ai rimbalzi si sceglie una lampada a caso, più spesso quella che darebbe più luce;
  - i cammini finiscono a caso dopo tre superfici (*roulette russa*): con 6 rimbalzi fissi manca il 6% della luce indiretta;
  - i materiali della stanza sono tutti a due lati, e il retro delle facce da solo non riconosceva nessun texel dentro un solido. Ora contano anche le parti che `kay-cook` ha trovato chiuse (`MeshPart::closed`): sono 5.853 texel nella stanza e 598.000 nella prima pagina del livello di prova.
- Il programma che ha misurato la stanza non è nel repository: il calcolo in serie avrà il suo, con la scrittura delle lightmap (M14.3).

### M14.3 · Denoiser, cuciture e compressione

**Stato:** fatta il 1º gennaio 2027; da provare sulla RTX 4060, non prima del 6 gennaio

**Obiettivo.** Dal risultato rumoroso alla texture finale: senza rumore, senza cuciture visibili tra le isole, compressa in BC6H, salvata come asset cotto.

**Leggi prima:** M14.2; il formato KTX2 e la cache del cooker (M8.2, M8.3).

**Decisioni** (quelle sul denoiser, sul formato e sul codificatore le ha prese il progetto il 1º gennaio 2027):

- **Denoiser:** Open Image Denoise 2.5.1, solo negli strumenti. Si usa il pacchetto binario ufficiale, scaricato con URL e SHA256, che contiene anche TBB.
  - Ha un filtro fatto per le lightmap, `RTLightmap`, per la luce e per le sue direzioni, che non prende albedo e normale come guide. Il pacchetto è di 67 MB per Linux e 57 per Windows; gira sulla CPU con SSE4.1 e sulle GPU NVIDIA da Turing in poi, quindi sulla RTX 4060; la Radeon di workstation1 no.
  - Scartato: un filtro nostro *à-trous* guidato da normale e posizione, più leggero ma di qualità minore.
- **Formato:** il colore della luce in BC6H e la sua direzione in BC7, circa 2 byte per texel: circa 4 MB per la pagina della stanza.
- **Riempimento:** i texel non validi e il margine delle isole prendono il valore dei vicini validi.
- **Cuciture:** i texel ai due lati di un taglio tra isole si portano allo stesso valore.
- **BC6H:** un codificatore in compute shader scritto da noi. Nessuna dipendenza in più: i test misurano l'errore contro i valori non compressi, decodificati dalla GPU.
- **Uscita:** le lightmap sono asset cotti, con GUID e voce nel database; il livello indica la sua pagina dell'atlante.

**Lavoro**

- [x] Denoiser, riempimento, cuciture.
- [x] Codificatore BC6H e scrittura in KTX2.
- [x] Salvataggio come asset del livello, con il programma `kay-bake`.

**Test**

- Denoiser: contro un riferimento calcolato con molti campioni, l'errore scende sotto una soglia.
- Cuciture: la differenza tra i due lati di un taglio è sotto una soglia.
- BC6H: errore medio e massimo, contro il float, sotto soglie. Le soglie si fissano alla prima misura e poi non devono peggiorare.

**Fatto quando:** nella stanza non si vedono rumore né cuciture.

**Documenti:** scheda `bake.md`; ARCHITECTURE.md §2 (dipendenze degli strumenti).

**Commit:** `M14.3: denoiser, cuciture e compressione`

**Note di lavoro**

*1º gennaio 2027, prima parte: denoiser, riempimento e cuciture.*

- Open Image Denoise 2.5.1 arriva dal pacchetto ufficiale per Linux, con URL e SHA256. Si usa la sua API in C, sulla CPU: la libreria si carica dalla cartella dove CMake la scompatta. Su Windows le sue DLL vanno copiate accanto ai programmi (M18).
- **La luce passava da un pezzo all'altro.** I pezzi stanno a due o tre texel, e la rete mescolava quelli chiari con quelli scuri. Rimedio: dividere ogni pezzo per la sua luce media. Provati e scartati, misurando contro 1.024 campioni:
  - ogni pezzo da solo, con 32 texel di margine: 120 s invece di 3, e un errore più grande;
  - rimettere a ogni pezzo l'energia di partenza: toglie il 5% di luce persa con 16 campioni, ma ogni texel sbaglia di più;
  - le direzioni pesate con la loro luce, o espresse rispetto alla normale: un po' peggio di come sono.
- **Le cuciture:** nella stanza sono 71.883, quasi tutte tra pezzi minuscoli. Anche nel riferimento i due lati differiscono dell'11%, perché un texel copre mezza superficie. Chiuderle del tutto sposta i texel che hanno già la luce giusta; il costo scelto (0,2) lascia l'1% di differenza.
- ThreadSanitizer segnala i passaggi interni di TBB, che non è compilata con lui: un'eccezione in `tests/tsan.supp`.

*1º gennaio 2027, seconda parte: la compressione.*

- **Il codificatore BC6H** prova tutti i 14 modi del formato. Ogni modo è controllato contro il decodificatore della GPU, sulla Radeon e su llvmpipe: i texel letti sono uguali a quelli previsti. Con i soli modi a una sfumatura costerebbe 0,26 s invece di 1,55 per la pagina della stanza, ma il texel peggiore su 20 sbaglierebbe dell'8,2% invece che del 5,9%.
- La conversione tra float e mezzo float è scritta con operazioni sui bit: le funzioni di Slang per i vettori chiedono una capability della GPU che l'engine non accende.
- Una pagina si comprime a 8.192 blocchi per invio, così nessun invio occupa la GPU per secondi.
- BC6H arriva a 65.504 lx: nella stanza lo superano 99 texel, dentro i paralumi.
- Le direzioni usano il codificatore BC7 che c'è già, senza mipmap (`TextureOptions::mipmaps`).

*1º gennaio 2027, terza parte: il salvataggio.*

- **Il risultato è un sorgente accanto al livello**, `room.lightmaps`, non un file di `.cooked`: quella cartella si può cancellare quando si vuole, e la build la rifà su macchine senza ray query, mentre un calcolo può durare ore. `kay-cook` ne fa un elenco e due immagini per pagina, tra i file cotti del livello.
- **I GUID derivano da quello del livello**, come quelli delle forme di collisione da quello della mesh: il file non ha un `.meta` suo, e chi ha il livello trova le sue lightmap.
- **Ogni oggetto porta l'hash del layout che aveva la sua mesh.** Se è cambiato, `kay-cook` lascia fuori quell'oggetto con un avviso e tiene gli altri. L'hash non dipende dall'ordine dei vertici, così una nuova versione di `kay-cook` non butta via un calcolo.
- **Il file contiene solo la luce indiretta.** Quella diretta entra con i modi delle luci (M14.4); il path tracer le tiene già separate.
- **Non va nel repository**: 2,4 MB per la stanza. Una scelta che si può rivedere quando ci sarà un gioco.
- **Un errore di M14.2, trovato guardando la stanza:** ciò che sta a meno di 5 cm da una lampada non la copre, ma ne rifletteva la luce, che così contava due volte. La luce dei rimbalzi era 7,1 lx in media invece di 2,9. Le misure della prima e della seconda parte, qui sopra, sono state prese con quella luce: quelle giuste sono nella [scheda](Docs/Moduli/bake.md#quanto-costa). Un test confronta la stanza con e senza paralume.
- **Il filtro** (`LightmapFilter`): la rete da sola lasciava macchie su porte, stipiti e cornici, fatti di tanti pezzi larghi due o tre texel. Il filtro confronta i texel vicini nel livello, non sulla pagina. Provati e scartati:
  - guidarlo con una versione sfocata dell'immagine: vicino alle lampade cancella i passaggi netti (errore dal 13% al 53% sui pezzi più piccoli);
  - far partire una parte dei cammini dalle lampade: stessa luce in media, ma più rumore a parità di tempo.
- **Le fessure:** una superficie con qualcosa a meno di 2 cm davanti vale come nascosta. Prima il nero delle fessure usciva sui bordi di porte e mobili, come una fila di trattini. Resta qualche punto scuro nelle fessure vere della porta.
- **Quanti campioni:** con 256 resta qualche alone appena visibile su stipiti e porte, con 1.024 ne resta uno, sotto un mobile. Il default resta 256, per le prove; `kay-bake --help` lo dice.
- Nella stanza l'esterno dei muri e il sopra del soffitto prendono un terzo della pagina e dal dentro non si vedono: si possono escludere nel livello ([ottimizzazioni](Docs/ottimizzazioni.md#i-texel-delle-lightmap-che-nessuno-vede)).
- `CMakeLists.txt` diceva versione 0.1.3: l'aveva riportata indietro, per errore, il commit di M13.1. È di nuovo 0.2.0.

### M14.4 · Lightmap a runtime e calcolo dall'editor (chiude M14)

**Stato:** fatta il 1º gennaio 2027, tranne la prova sulla RTX 4060

**Obiettivo.** Il pass "GBuffer" legge le lightmap e ne scrive la luce indiretta, al posto della luce ambiente uniforme di M5.2. L'editor ha un pannello "Bake" con avanzamento, anteprima e annullamento.

**Leggi prima:** M14.1–M14.3; M5.2 (luce ambiente); M5.3 (occlusione ambientale); ARCHITECTURE.md §5 (`hdr`: "qui si scriveranno le lightmap").

**Decisioni da prendere**, con la raccomandazione:

- **Rappresentazione:** *decisa il 1º gennaio 2027* (M14.3): il colore in BC6H più la direzione della luce in BC7.
- **Modi delle luci** (`RenderLight::bakeMode`). *Decisi il 1º gennaio 2027:* questi tre, *Mixed* di default:
  - *Baked:* diretta e indiretta nelle lightmap, nessun costo a runtime, nessun riflesso speculare diretto;
  - *Mixed:* indiretta nelle lightmap, diretta calcolata a runtime con l'ombra;
  - *Realtime:* nessun contributo alle lightmap.

  Le lampade della stanza in *Mixed*, così restano i riflessi.
- **Lampade che sono anche superfici luminose.** *Deciso il 1º gennaio 2027:* un'opzione sull'oggetto, `bakeEmission`. Le plafoniere del livello di prova hanno una luce (170 o 330 cd) e un pannello che emette 400 cd/m². Nel gioco il pannello non illumina niente; nel path tracer sì, e si somma alla lampada che lo rappresenta. Pesa anche molto di più: con 8 campioni, nella prima pagina i corridoi ricevono 3,0 lx dalle lampade e 13,3 dalle superfici luminose, gli armadi a muro 0,75 e 27,5. Qualunque sia la scelta, le emissioni del livello di prova vanno riviste.
  - *Scelto:* un nodo può dire che la sua emissione non entra nelle lightmap, perché la sua luce c'è già.
  - Alternativa: togliere dal calcolo la lampada, e tenere l'emissione: le ombre sono più morbide, ma nel gioco la lampada in *Mixed* non avrebbe la sua luce indiretta.
- **Luce speculare indiretta:** arriva con le sonde di riflessione (M15.2). Fino ad allora resta l'approssimazione di M5.2.
- **Occlusione ambientale (M5.3):** il GTAO si calcola dopo il pass "GBuffer", quindi non può scurire la luce che quel pass scrive in `hdr`.
  - *Deciso il 1º gennaio 2027:* la luce delle lightmap va in un target a parte, `indirect`, che il pass "Lighting" moltiplica per l'occlusione e somma a `hdr`. Formato HDR a 32 bit per pixel dove il device lo permette come target, altrimenti `Rgba16Float`.
  - Alternativa: il pass "Lighting" legge le lightmap, con le loro uv nel G-buffer: stessa memoria, ma le letture delle lightmap si spostano in "Lighting".

**Lavoro**

- [x] `render`: lightmap nel pass "GBuffer", modi delle luci nel pass "Lighting", vista di debug "Lightmap".
- [x] Editor: pannello "Bake" (la finestra "Lightmaps").
- [x] `kay-bake` a riga di comando (fatto in M14.3), con i modi delle luci.
- [x] Misure del calcolo nella stanza e nel livello di prova, sulla Radeon del Ryzen 3 5300U con le ray query emulate.
- [ ] Le stesse misure sulla RTX 4060, non prima del 6 gennaio 2027. La 610M non c'è più.

**Test**

- Una scena di Cornell generata da uno script dei test, calcolata e disegnata, si confronta con un'immagine di riferimento salvata (vedi anche M19.2).
- Cambiare il modo di una luce cambia `hdr` come atteso.
- Con le lightmap spente, l'immagine è quella di M5.

**Fatto quando:** la stanza è illuminata dalle lightmap; tempo del calcolo e costo a runtime sono in ARCHITECTURE.md §9.

**Documenti:** schede `bake.md`, `render.md`, `editor.md`; ARCHITECTURE.md §5, §8 e §9.

**Commit:** `M14.4: lightmap a runtime e calcolo dall'editor`

**Note di lavoro**

*1º gennaio 2027, prima parte: i modi delle luci.*

- `assets::Light::bakeMode` e `scene::LevelNode::bakeEmission`, tutti e due nel livello e nell'ispettore dell'editor. Le luci dei file glTF non hanno un modo, perché le lightmap sono solo dei livelli.
- Nel livello di prova le 31 plafoniere stanno esattamente su una lampada, e i 24 pezzi di corridoio attorno alle loro 17: la loro luce non entra più nel calcolo. Le altre superfici luminose sì.
- Una lampada *Baked* illumina anche nel gioco finché il livello non ha le lightmap, o sono spente: altrimenti la stanza sarebbe buia (seconda parte).

*1º gennaio 2027, seconda parte: le lightmap nel gioco.*

- `render::GpuLightmaps` porta le pagine sulla GPU e dice dove ogni oggetto ha la sua; `game::streamLightmaps` la riempie dai file cotti. Le nuove prendono il posto delle vecchie solo quando sono complete, così la sandbox mostra da sola ciò che `kay-bake` ha appena finito.
- La luce passa dal target `indirect`, di 4 byte per pixel. Provato anche a 8 byte: 0,88 ms invece di 0,50, e nell'immagine non si vede differenza.
- **Il rilievo delle normal map** viene dalla direzione media della luce. La formula è esatta per una lampada sola e per mezzo spazio di luce uguale; in mezzo sfuma, e non salta quando la direzione è incerta.
- **Anche il riflesso** usa la luce della lightmap, al posto di quella uniforme. Fino a M15.2 è il meglio che si può fare senza sonde.
- Ciò che si muove tiene la luce uniforme fino a M15.1. Nella stanza si nota un po' sulla lampada a sospensione.
- **Controllato:** le undici viste di confronto, senza lightmap, sono identiche a prima.

*1º gennaio 2027, terza parte: il calcolo dall'editor.*

- **L'editor lancia `kay-cook` e `kay-bake`** come programmi a parte, e legge a che punto sono (`--progress`). Non si ferma mentre calcolano, e un errore della GPU là non tocca il lavoro non salvato.
- **Un difetto di M14.3, corretto:** `kay-bake` ignorava Ctrl+C e le richieste di chiudersi, perché SDL le trasformava in eventi che nessuno leggeva. Ora finisce subito (`PlatformDesc::endsThroughEvents`).
- **I passi del path tracer hanno una durata**, non più un numero fisso di raggi: 100 ms, o 25 con `--background`, che l'editor usa sempre. Con i passi di prima un frame dell'editor passava da 7 a 47 ms in media, con punte di 140; ora 13, con punte di 31. Il calcolo dura un quinto di più, e il file è identico.
- **I modelli ricotti si ricaricano** quando si riapre un livello: prima restavano quelli vecchi, e con le lightmap nuove i texel non sarebbero al loro posto.
- La densità e la dimensione delle pagine del livello si cambiano ancora solo nel file: servirà una finestra per le impostazioni del livello.
- Da provare: la finestra con un mouse vero, e la RTX 4060.

*1º gennaio 2027, quarta parte: la scatola di Cornell e le misure.*

- **Il test** (`tests/bake/CornellTests.cpp`) importa, cuoce, calcola e disegna una scena che uno script genera, illuminata solo da un pannello. L'immagine salvata ha 4.096 campioni, il test 1.024: differiscono di 1,6 livelli su 255. Sulla Radeon dura un secondo, su llvmpipe sette.
- **Un errore di M14.2, trovato e corretto.** Con pochi campioni l'immagine era troppo chiara: 450 lx di media con 16 campioni, 177 con 64, 116 con 1.024 in su. Un texel senza luce si scartava come buio, anche quando i suoi raggi avevano mancato il pannello per caso, e la media si faceva solo sugli altri. Ora `TexelLight::litPaths` conta i campioni che hanno trovato luce, e `buildLightmapImage` distingue i due casi: 113, 116 e 116 lx.
- **Nella stanza** la luce viene dalle lampade, a cui i raggi puntano dritti, e l'errore era più piccolo: il 17% con 16 campioni. Con 1.024 le sei viste confrontate differiscono in media dello 0,015%. Le lightmap già fatte risultano comunque vecchie (`kBakeVersion` 2).
- **Le superfici luminose del livello di prova** sono a posto: le 55 che stanno attorno a una lampada hanno `bakeEmission` spento dalla prima parte.
- **Misure:** il livello di prova si calcola in 7 minuti con 256 campioni, e costa 0,60 ms nel gioco.
- Le scene generate dagli script hanno un controllo in comune, `tests/CheckGeneratedFile.cmake`.

---

## M15 · Sonde e streaming delle texture

Criterio della tappa:

- gli oggetti mobili prendono la luce indiretta dalle sonde di irradianza;
- le superfici riflettono la stanza attraverso le sonde di riflessione;
- con il budget simulato della Radeon 610M (`KAY_VRAM_BUDGET_MB`), la stanza resta nella memoria video grazie allo streaming delle mipmap.

Chiude la **v0.3**.

### M15.1 · Sonde di irradianza

**Stato:** fatta il 1º gennaio 2027

**Obiettivo.** Una griglia di sonde per cella. Ogni sonda conserva l'irradianza in armoniche sferiche di ordine 2, calcolate dal path tracer di M14. Gli oggetti mobili, e più avanti i personaggi, interpolano le sonde vicine.

**Leggi prima:** M14.2; le celle (M9.1); il pass "Lighting".

**Decisioni**, prese il 1º gennaio 2027:

- **Posizione:** una griglia per cella; un livello senza celle, come la stanza, ne ha una sola su tutto. Una sonda ogni 0,5 m di partenza: il livello può cambiare il passo, e una cella può averne uno suo. Il progetto ha scelto 0,5 m invece di 1 perché le sonde si calcolano prima, non mentre si gioca. Niente sonde messe a mano: non si mescolano con una griglia regolare.
- **Formato:** armoniche sferiche L2, cioè 9 coefficienti per colore, in float16.
- **Validità:** le sonde dentro i muri, riconosciute come i texel di M14.2, si escludono dall'interpolazione.
- **Muri:** ogni sonda conserva la distanza delle superfici attorno a lei in 26 direzioni, e un oggetto ignora quelle da cui lo separa un muro. Funziona anche dove non ci sono celle.
- **Uso:** una luce per oggetto. La CPU mescola le otto sonde attorno al suo centro, e la GPU ne ricava la luce di ogni lato. Le istanze con le lightmap non le usano.
- **Livello di luce sul giocatore:** lo stesso dato, letto dalla CPU, servirà alla percezione dell'IA (M31).

**Lavoro**

- [x] Baker: calcolo delle sonde, filtro del loro rumore, file e cottura.
- [x] `scene`: le griglie di un livello e la luce in un punto (`probeGrids`, `probeLight`).
- [x] `game` e `render`: caricamento delle sonde; le istanze senza lightmap le leggono, anche quelle trasparenti; una variabile per spegnerle (`r.lightProbes`).
- [x] Disegno di debug delle sonde (sfere con la loro irradianza), nella sandbox e nell'editor.

**Test**

- La proiezione in armoniche di funzioni note: una costante dà solo L0; un lobo del coseno dà i valori analitici.
- Con un cielo uniforme di radianza L, l'irradianza ricostruita vale π·L in ogni direzione. Con un cielo che sfuma dall'alto in basso, l'errore contro l'integrazione numerica resta sotto una soglia.
- Una sonda dentro un muro è non valida.

**Fatto quando:** un oggetto mobile cambia colore e intensità passando da una zona chiara a una scura della stanza.

**Documenti:** schede `bake.md`, `render.md`, `scene.md`.

**Commit:** `M15.1: sonde di irradianza`

**Note di lavoro**

**1º gennaio 2027, parte 1: dal baker ai contenuti cotti**

- **Cosa c'è.** `math::SphericalHarmonics`; `assets::LightProbes`, le griglie e le sonde di un livello, 82 byte l'una; `scene::probeGrids` e `scene::probeLight`; `csProbeDirect` e `csProbeIndirect` nel path tracer; `bake::buildLightProbes`. Le sonde stanno nel file `.lightmaps`, con le lightmap, e `kay-cook` ne fa un file `.klightprobes`. `kBakeVersion` è 3: i file di prima si leggono ancora, ma `kay-bake` li rifà.
- **Le sonde stanno in mezzo alla loro parte di cella**, mai su un pavimento o su un muro.
- **I muri.** Una sonda sa quanto è lontana la superficie più vicina in 26 direzioni, in un byte ciascuna. Per le altre direzioni si mescola l'inverso della distanza, che su una faccia del cubo è lineare per una superficie piana: un muro dritto torna esatto. Un oggetto in un posto che nessuna sonda vede prende la luce di quelle vicine, invece di restare al buio.
- **Da una cella all'altra** le due griglie si fondono nello spazio di un passo, a cavallo della porta: la luce non salta.
- **Le lightmap non sono cambiate:** quelle della stanza (8 campioni) e del Cornell box (64) sono identiche al bit a quelle del baker di M14.4, anche se il percorso della luce nello shader è ora una funzione sola per texel e sonde.
- **Il rumore.** La stanza è illuminata da pannelli piccoli e luminosi, che pochi raggi trovano: con 512 campioni per sonda la luce media sbagliava del 16% (mediana). Le prime direzioni seguono una sequenza regolare invece del caso, e `buildLightProbes` mescola ogni sonda con quelle accanto che vede, sempre a coppie opposte, così una luce che cresce in modo uniforme non si sposta. Con il filtro, la mediana scende dal 16,4% al 6,5% con 512 campioni, e al 2,3% con 4.096.
- **I campioni** sono otto volte quelli di un texel. Un percorso di una sonda costa il doppio di quello di un texel: 0,6 milioni al secondo contro 1,15 sulla Radeon, che emula i raggi. Nella stanza sono 7.500 sonde.

**1º gennaio 2027, parte 2: dai contenuti cotti all'immagine**

- **Cosa c'è.** `game::LevelLight` tiene le lightmap e le sonde di un livello, e le porta dai file ai frame: sostituisce `streamLightmaps` e `loadLightmaps`. `RenderView::ambientLights` e `RenderInstance::ambientLight` portano le luci a `render`, che non conosce le sonde. Sandbox ed editor le usano, anche mentre si gioca dall'editor.
- **Solo nei frame con le lightmap.** Le sonde contengono anche le lampade `Baked`: se il frame le calcola già, conterebbero due volte. Così non servono nuove pipeline, e i frame senza lightmap non pagano niente.
- **I trasparenti fermi** la prendono anche loro: "Transparent" non legge le lightmap, e un bicchiere restava con la luce uniforme accanto a un tavolo con quella giusta.
- **La scelta di chi ne ha bisogno** sta in `LevelLight::lightInstances` e non in `fillRenderView`, perché dipende dalle mesh sulla GPU: se hanno un layout, e se una parte è trasparente.
- **Le luci stanno in fondo al buffer delle istanze**, 108 byte l'una. I push constant di "GBuffer" salgono da 72 a 88 byte, quelli di "Transparent" da 104 a 120: il minimo garantito da Vulkan è 128.

**1º gennaio 2027, parte 3: vederle e misurarle**

- **Cosa c'è.** `kay/game/ProbeSpheres.h` aggiunge all'immagine una sfera bianca per sonda, entro dodici passi dalla camera, illuminata dalla sua sonda; una croce rossa se sta dentro un solido. Nella sandbox `--debug-draw probes` e il pannello, nell'editor "Light probes" nel menu Window.
- **Sfere vere, non linee.** Il disegno di debug fa solo linee, che non direbbero di che colore è la luce. Le sfere sono istanze come le altre, e passano per lo stesso codice di ciò che si muove: se la luce fosse sbagliata, si vedrebbe. Per questo `RenderInstance::castsShadow`, nuovo, le toglie dalle ombre.
- **Il criterio di "fatto"** si vede con chi cammina: nella stanza la capsula è marrone scuro nella parte senza lampade e arancione chiaro davanti alla libreria, con il lato verso la lampada più chiaro (`--level room --player third --camera-move 0,0,-0.1`).
- **Il costo.** Sulla GPU niente che si distingua dal rumore: nella stanza "GBuffer" 2,48 ms con e senza, "Transparent" 0,24 (Radeon del Ryzen 3 5300U, 1280×720, `release`). Sulla CPU 1,0 µs per ogni oggetto senza lightmap. Il calcolo della stanza con 1.024 campioni passa a 864 secondi: le sonde ne prendono una settantina.

### M15.2 · Sonde di riflessione

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** Cubemap catturate nella stanza e prefiltrate per la rugosità danno la luce speculare indiretta, al posto dell'approssimazione analitica di M5.2.

**Leggi prima:** M15.1; M5.2 (approssimazione di Karis); le luci clustered (M9.3).

**Decisioni**, prese il 1º gennaio 2027:

- **Dove stanno:** una per cella, al centro, messa da sola; nell'editor se ne aggiungono altre a mano, ognuna con la sua scatola, dove una non basta.
- **Cattura:** il renderer del gioco disegna una cubemap dal punto della sonda, dopo le lightmap: costa poco ed è coerente con l'immagine. Le facce sono da 512 texel di partenza, circa 2 MiB per sonda; il livello e la sonda possono cambiarle.

I dettagli, decisi da chi ha scritto la sotto-tappa:

- **Prefiltro:** GGX sui livelli di mipmap, con lo *split sum* di Karis, in un compute shader; il risultato in BC6H.
- **Tabella DFG** al posto dell'approssimazione analitica, con la compensazione dell'energia per lo scattering multiplo, rimandata in M5.2.
- **Proiezione:** un box di influenza con la correzione della parallasse, e una fusione morbida ai bordi.
- **Scelta per pixel:** un elenco delle sonde visibili, al massimo 16 per frame, dalla scatola più piccola alla più grande. Le liste dei cluster di M9.3 non servono: il giro costa meno di quanto si misura.
- **Occlusione speculare,** ricavata dalle due occlusioni di M5.3 (della mappa e ambientale); la luminosità delle superfici ruvide viene dalla lightmap.

**Lavoro**

- [x] `rhi` e `math`: cubemap.
- [x] `render`: tabella DFG e luce dei rimbalzi tra le microfaccette; le sonde nei pass "Lighting" e "Transparent"; una variabile per spegnerle (`r.reflectionProbes`).
- [x] `scene`: le sonde di un livello, una per cella e a mano (`reflectionPlaces`).
- [x] Cattura, prefiltro e compressione in `kay-bake`, e quindi anche dall'editor; cottura.
- [x] `game`: caricamento. Disegno di debug nella sandbox e nell'editor; una sonda nuova dal menu Add.

**Test**

- Il prefiltro di una cubemap costante è costante.
- La tabella DFG coincide con l'integrazione numerica.
- La proiezione con la parallasse di un punto noto dà la direzione attesa.

**Fatto quando:** pavimento e metalli riflettono la stanza, senza salti visibili tra le sonde. Il costo è nel pannello.

**Documenti:** schede `bake.md` e `render.md`; ARCHITECTURE.md §5 e §8.

**Commit:** `M15.2: sonde di riflessione`

**Note di lavoro**

**2 gennaio 2027**

- **Cosa c'è.** `rhi::TextureDesc::cube` e il binding 5 del set globale; `math/Cubemap.h`; `render::DfgTable`, fatta da `make_dfg_table.py`; `assets::ReflectionProbes`; `scene::LevelReflection` (su un nodo), `LevelReflections` (del livello) e `reflectionPlaces`; `bake::ReflectionCapture`, `ReflectionFilter` e `ReflectionBaker`; `render::GpuReflections` e `common/reflections.slang`. `kBakeVersion` è 4: i file di prima si leggono ancora, senza sonde.
- **`Renderer::addFrame`** prende ora `BakedLight`, lightmap e sonde di riflessione insieme, che dà `LevelLight::bakedLight()`.
- **La tabella DFG** ha 32 colonne e 32 righe, e va con la radice del coseno: agli angoli radenti la luce cambia in fretta. Il primo generatore sbagliava proprio lì, perché l'integrale convergeva piano: un cambio di variabile lo ha risolto, e il test lo confronta con un integrale numerico indipendente.
- **I metalli ruvidi sono più chiari di prima**, di proposito: GGX conta un rimbalzo solo, e un metallo bianco con rugosità 1 perdeva più di metà della luce.
- **Nelle immagini delle sonde non ci sono le lampade `realtime`**, che possono essere spente, né i riflessi delle altre sonde: un rimbalzo solo.
- **Le superfici ruvide lasciano la sonda.** La prima versione correggeva con la lightmap solo la luminosità. Nella stanza le porte, un metallo bianco con rugosità 1 (il default di glTF), diventavano verdi: la sonda sta sopra il tappeto giallo e accanto alla luce verde, loro no. Da una rugosità di 0,5 in su anche il colore passa piano alla luce locale, e a 1 è tutta sua.
- **La sonda di una cella guarda dal punto libero più vicino al centro**, che le sonde di luce conoscono già.
- **Due sonde a mano nella stanza**, una per il soggiorno e una per la sala da pranzo, con i muri letti dal modello. Quella automatica, senza celle, abbraccia tutto il livello e corregge male la parallasse; resta per le finestre e il balcone.
- **Le due viste di prova:** `--debug-draw reflections` mette una sfera a specchio dove sta ogni sonda. Confrontata con ciò che la camera vede da lì, l'immagine è quella giusta, specchiata, senza giunzioni tra le facce.
- **Un difetto di prima, trovato da llvmpipe:** il buffer delle luci non si azzerava alla creazione, e llvmpipe legge il primo elemento di un elenco anche quando è vuoto. Ora nasce a zero.
- **Il costo** nella stanza, con tre sonde: +0,23 ms in "Lighting" (da 1,14 a 1,37) e da 0,06 a 0,12 in "Transparent". Nel livello di prova, dove quasi tutto riflette, +0,33 in "Lighting" (da 0,89 a 1,22) e meno di 0,01 in "Transparent". Radeon del Ryzen 3 5300U, 1280×720, `release`.
- **Il calcolo:** la stanza chiede 839 secondi con 1.024 campioni, e il livello di prova, 25 sonde, 514 con 256. Di questi le sonde di riflessione ne prendono da 2 a 3 ognuna. I file `.lightmaps` crescono di 1,9 MB a sonda: 8,1 MB la stanza, 69,7 il livello di prova.
- **Da decidere con il progetto:** niente. La qualità delle facce (512 texel) e la sonda per cella sono quelle scelte il 1º gennaio.

### M15.3 · Streaming delle texture per mip (chiude M15 e la v0.3)

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** Nella memoria video restano solo i livelli di mipmap che servono, entro un budget. Si caricano in anticipo, quando la camera si avvicina, e si liberano quando si allontana.

**Leggi prima:** le categorie della memoria video (M7.4); il caricamento asincrono sulla GPU (M8.5); `rhi::Texture` e il set bindless.

**Decisioni da prendere**, con la raccomandazione:

- **Mip richiesto:** calcolato sulla CPU da distanza, dimensione sullo schermo e densità delle UV di ogni istanza, che il cooker misura e salva.
- **Residenza:** quando cambia il numero di mip residenti, si crea un'immagine nuova, si copiano sulla GPU i mip già presenti e si scambia il descrittore bindless alla fine del frame.
  - La *sparse residency* è scartata: è più complessa e non è uguale su tutte le GPU previste.
- **Priorità e budget:** coda per priorità (le texture vicine e grandi sullo schermo prima), budget dalla categoria "texture", espulsione delle meno usate di recente.
- **Il primo mip** è sempre residente: un oggetto non resta mai senza texture.

**Lavoro**

- [x] `render`: gestore della residenza, budget, statistiche nel pannello.
- [x] Cooker: densità delle UV, per ogni parte di mesh. La scala dell'istanza la aggiunge il gioco.
- [x] Test con il budget simulato.

**Test**

- Con `KAY_VRAM_BUDGET_MB=1024` la stanza si carica e la memoria video resta sotto il budget.
- Dopo qualche secondo da fermi, le texture vicine alla camera sono al mip atteso.
- Nessun messaggio di validation durante gli scambi.

**Fatto quando:**

- sulla Radeon 610M la stanza gira dentro il budget di D20 (1,5 GiB);
- le misure della v0.3 (calcolo, sonde, streaming) sono in ARCHITECTURE.md §9;
- unione a `main` e tag `v0.3.0` da chiedere.

**Documenti:** schede `render.md` e `rhi.md`; ARCHITECTURE.md §6, §7 e §9; README.md (v0.3).

**Commit:** `M15.3: streaming delle texture per mip`

**Note di lavoro**

Dettagli decisi da chi scrive, come chiesto dal progetto la sera del 1º gennaio 2027. Da rivedere se non convincono.

- **Tre pezzi:** `render::TextureResidency` sceglie i livelli, ed è solo logica; `game::TextureStreamer` guarda la scena, legge i file e dà le texture a `GpuAssets`; il cooker misura `MeshPart::uvDensity`.
- **Il "primo mip" sempre residente** sono i livelli fino a 128 × 128. Stanno nei primi 32 KiB di ogni file, perché il KTX2 mette i piccoli davanti, e una lettura sola li porta tutti.
- **I livelli si rileggono dal disco** e non si copiano sulla GPU, diversamente dalla raccomandazione: una strada sola per crescere e per rimpicciolire, e un quarto di byte letti in più.
- **Niente `replaceTexture`:** aspettava che la GPU finisse tutto. Ora una texture che cambia è nuova, con un altro indice, e la tabella dei materiali cambia con lei. Vale anche per la ricarica a caldo. La funzione resta in `rhi`, provata.
- **Con il budget stretto** cedono prima gli oggetti fuori dall'inquadratura, poi tutti insieme, un livello alla volta.
- **L'hash di un file letto a metà** non si può controllare. Un pacchetto controlla i suoi blocchi; per un file sciolto, che c'è solo durante lo sviluppo, restano i controlli di zstd e delle dimensioni.
- **Dove non c'è:** con `--loading wait`, quindi con `--frames`, e nell'editor le texture si caricano intere. Le lightmap e i riflessi restano interi ovunque.
- **Corretto scrivendo i test:** una scena senza texture leggibili non risultava mai pronta (`isSettled`).
- **Verifiche nella stanza**, 1280×720, `release`, Radeon del Ryzen 3 5300U: la memoria delle texture passa da 98,9 a 23,5 MiB; con `KAY_VRAM_BUDGET_MB=1024` ne usa 143 in tutto, e con 200 ne riserva 155; con 1, 4 e 7 MiB di budget la nitidezza cala ovunque nella stessa misura. Nessun messaggio di validation camminando nella stanza e nel livello di prova, con il budget largo e con 8 MiB, su llvmpipe e con `KAY_TRANSFER_QUEUE=0`.
- **Da provare:** la RTX 4060, non prima del 6 gennaio 2027. La 610M è guasta: il criterio dei suoi 1,5 GiB è verificato solo con la memoria simulata.

---

## M16 · FXAA, SMAA, SSAA e risoluzione dinamica

Criterio della tappa:

- il selettore dell'antialiasing offre tutte le tecniche: TAA e MSAA da M6, poi FXAA, SMAA e SSAA, ognuna con il suo costo misurato sulle due macchine;
- quando la GPU non sta nel budget, la risoluzione dell'immagine 3D scende da sola e la TAA la riporta a quella dello schermo.

Prima di cominciare va approvato SMAA (tabella delle dipendenze).

### M16.1 · FXAA

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** FXAA (*Fast Approximate Anti-Aliasing*, Lottes 2011): un solo pass dopo il tonemapping, che trova i bordi nella luminanza dell'immagine e li ammorbidisce. È l'antialiasing più economico, utile sulle GPU deboli e dove la TAA lascia scie.

**Leggi prima:**

- M5.4: il pass "Tonemap";
- M6.2: il disegno di debug, che "Tonemap" sovrappone all'immagine;
- M6.5: il selettore dell'antialiasing;
- Lottes, *FXAA* (NVIDIA, 2011), versione 3.11.

**Decisioni da prendere**, con la raccomandazione:

- **Codice:** scritto da noi dall'algoritmo pubblicato di FXAA 3.11, in `shaders/fxaa.slang`: nessuna dipendenza.
- **Dove:** dopo il tonemapping, sui colori dello schermo.
  - "Tonemap" scrive un'immagine intermedia `Rgba8Srgb`, grande come lo schermo, con la luminanza percettiva nell'alpha;
  - il pass "FXAA" la legge e scrive la swapchain;
  - la stessa immagine intermedia serve a SMAA (M16.2).
- **Cosa resta nitido:** con FXAA, la sovrapposizione del disegno di debug passa da "Tonemap" a "FXAA", dopo il filtro. L'interfaccia resta l'ultimo pass.
- **Qualità:** i parametri di FXAA 3.11 (soglie del contrasto, passi della ricerca lungo il bordo, peso del sottopixel), in tre livelli nelle impostazioni.

**Lavoro**

- [x] `shaders/fxaa.slang` e il pass "FXAA".
- [x] "Tonemap" scrive l'immagine intermedia quando FXAA o SMAA sono scelti; altrimenti scrive la swapchain, come prima.
- [x] `Fxaa` nel selettore; `--aa fxaa`.

**Test**

- Un bordo netto e inclinato in un'immagine del test: dopo FXAA i pixel del bordo hanno valori intermedi, e quelli lontani dal bordo restano identici.
- Una sfumatura lenta, senza bordi, esce identica.
- Le linee del disegno di debug non cambiano con FXAA acceso.

**Fatto quando:** nella stanza i bordi sono ammorbiditi senza sfocare le texture in modo visibile; il costo di "FXAA" è misurato sulle due macchine.

**Documenti:**

- schede `render.md`, `shader.md` e `sandbox.md`;
- CLAUDE.md e README.md: `--aa`;
- ARCHITECTURE.md §5.

**Commit:** `M16.1: FXAA`

**Note di lavoro**

Dettagli scelti da Claude, da rivedere se non convincono:

- La luminanza nell'alpha è la radice di quella lineare: un'approssimazione economica della percezione, fatta una volta sola da "Tonemap" invece che a ogni lettura.
- Le soglie delle tre qualità sono quelle che il commento di FXAA 3.11 consiglia: 0,25 e 0,0833, 0,166 e 0,0625, 0,125 e 0,0312. Il default è Alta: costa 0,1 ms in più di Media a 1280×720.
- Con FXAA lo sharpening non c'è: serve a compensare la storia della TAA, che qui non esiste.

Cosa hanno detto le prove:

- **I test misurano l'errore al quadrato**, non la media degli scarti. FXAA sposta di poco molti pixel accanto al bordo e di molto i pochi che fanno lo scalino: la media degli scarti li conta allo stesso modo, e a 20° diceva che l'immagine migliorava del 7% appena. Il filtro simulato in Python dà gli stessi numeri della GPU, quindi lo shader fa ciò che l'algoritmo prescrive. Al quadrato l'errore scende del 95% a 6°, dell'80% a 20° e del 25–35% a 45°, dove gli scalini sono lunghi un pixel: lì serve SMAA.
- Nella stanza cambiano i bordi: lampadario, libri, gambe delle sedie, cornici. Il pavimento resta identico. Nei quadri, che hanno bordi netti dentro la texture, cambia 1 pixel su 5: qui era scritto che restavano identici, e la misura fatta per M16.2 dice il contrario.
- Costo sulla Radeon di workstation1, a 1280×720: 0,32, 0,35 e 0,46 ms per le tre qualità; a 1920×1080 0,65, 0,74 e 0,93. Sulla RTX 4060 è da misurare, dal 6 gennaio.
- La seconda pipeline di "Tonemap" nasce all'avvio anche senza FXAA: F5 ne ricostruisce quindi due.

### M16.2 · SMAA

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** SMAA 1x (*Enhanced Subpixel Morphological Antialiasing*, Jimenez e altri, 2012) riconosce la forma dei bordi (scalini, angoli, diagonali) e la ricostruisce. È più nitido di FXAA, a un costo poco più alto.

**Leggi prima:** M16.1; l'articolo di SMAA e la sua implementazione di riferimento (MIT).

**Decisioni da prendere**, con la raccomandazione:

- **Codice:** l'implementazione di riferimento, `SMAA.hlsl` con le texture precalcolate `AreaTex` e `SearchTex`.
  - È una dipendenza, approvata il 1º gennaio 2027. Una versione nostra arriva [dopo le tappe](#dopo-le-tappe).
  - Si compila con Slang come pass del grafo, in `shaders/thirdparty/smaa/`. *Da verificare* che `slangc` la compili senza modifiche.
  - Le due texture precalcolate si caricano come texture normali, solo quando SMAA è scelto.
- **Pass:** tre, come nel riferimento:
  - riconoscimento dei bordi sulla luminanza, in un target `Rg8Unorm`;
  - calcolo dei pesi, in un target `Rgba8Unorm`;
  - fusione con i vicini.
- **Dove:** come FXAA, sull'immagine intermedia dopo il tonemapping, prima del disegno di debug e dell'interfaccia.
- **Qualità:** i livelli del riferimento (Bassa, Media, Alta, Ultra), nelle impostazioni.
- **Fuori dalla sotto-tappa:** SMAA T2x e S2x, che combinano SMAA con la TAA o con l'MSAA. La TAA c'è già: si valutano solo se le misure lo chiedono.

**Lavoro**

- [x] Shader di SMAA, scaricato da CMake, con la licenza nell'elenco delle licenze (M6.7).
- [x] I tre pass e le texture precalcolate; `Smaa` nel selettore; `--aa smaa`.

**Test**

- Il bordo inclinato di M16.1: i pixel del bordo hanno valori intermedi, quelli lontani restano identici.
- Il target dei bordi segna i bordi attesi di un'immagine del test.

**Fatto quando:** nella stanza i bordi sono puliti e le texture restano nitide; il costo dei tre pass è misurato sulle due macchine, accanto a quello di FXAA.

**Documenti:**

- schede `render.md`, `shader.md` e `sandbox.md`;
- ARCHITECTURE.md §2 e §5.

**Commit:** `M16.2: SMAA`

**Note di lavoro**

Dettagli scelti da Claude, da rivedere se non convincono:

- **Il riferimento non è copiato nel repository:** lo scarica CMake, fissato a un commit, come le altre dipendenze. `slangc` lo compila senza modifiche.
- Le due tabelle (180 KB) si caricano sempre con il `Renderer`, non solo quando SMAA è scelto: cambiare antialiasing non deve aspettare un caricamento, e 180 KB non si notano.
- Le qualità sono costanti di una sola pipeline. Con varianti compilate "Bassa" salterebbe il codice delle diagonali, ma tra Bassa e Ultra ci sono 0,2 ms in tutto.
- Il riferimento usa lo stencil per calcolare i pesi solo sui pixel dei bordi. Qui no: gli altri pixel escono dopo una lettura. Vale al massimo una parte dei 0,35 ms di "SmaaWeights", da provare nell'ottimizzazione degli antialiasing dopo le tappe.

Cosa hanno detto le prove:

- **Un lato dritto cambia vicino agli angoli**, fin dove arriva la ricerca (8, 16, 32 o 64 pixel): è l'algoritmo, che arrotonda gli angoli. Con Alta e Ultra lo fa meno.
- **A 45°** il riferimento non sa da che parte degli scalini passi il bordo e prende la via di mezzo, un quarto e tre quarti. Bassa e Media non cercano le diagonali e lasciano la scaletta com'è.
- **Il cubo dei test non aveva bordi per SMAA:** è quasi chiaro come lo sfondo, 0,08 di luminanza contro una soglia di 0,1. Lo stesso vale per i grigi vicini di una stanza buia: il test usa Ultra.
- Nella stanza, a 1280×720, SMAA cambia 11.700 pixel e FXAA 48.400, su 921.600: lampadario, libri, cornici e gambe delle sedie sono lisci con entrambi. Dentro i quadri SMAA cambia 1 pixel su 100 e FXAA 1 su 5.
- Costo sulla Radeon di workstation1 con la qualità Alta: 0,80 ms a 1280×720 contro 0,46 di FXAA, e 1,50 a 1920×1080 contro 0,93. Sulla RTX 4060 è da misurare, dal 6 gennaio.

### M16.3 · SSAA

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** SSAA (*supersampling*, il vecchio FSAA): l'immagine 3D si calcola a una risoluzione più alta di quella dello schermo e si riduce con un filtro di qualità. È il riferimento della qualità per le catture e per confrontare le altre tecniche; sulle GPU forti è anche un'opzione di gioco.

**Leggi prima:** la scala della risoluzione (`RenderSettings`, `--resolution`, M3.4); il pass "Tonemap" (M5.4); M16.1.

**Decisioni da prendere**, con la raccomandazione:

- **Forma:** la scala della risoluzione sale fino al 200% per lato, cioè 4 campioni per pixel.
  - `--resolution` accetta da 25 a 200.
  - Non è un valore del selettore: si combina con TAA, MSAA, FXAA e SMAA.
  - Il pannello offre due scorciatoie: "SSAA 2×" (141%) e "SSAA 4×" (200%).
- **Riduzione:** la fa il pass "Tonemap", che oggi allunga l'immagine con un filtro bilineare.
  - Oltre il 100% usa un filtro con il supporto grande quanto il rapporto tra le risoluzioni: a scatola per il fattore 2 esatto, Mitchell-Netravali per gli altri.
  - I campioni si pesano con l'inverso della luminanza dopo l'esposizione, come nella TAA e nell'MSAA.
- **Bias delle mipmap:** zero, perché la riduzione fa già da filtro.
- **Memoria:**
  - le immagini sono grandi quanto la scala scelta;
  - a 2560 × 1440 con il 200% il solo G-buffer occupa circa 340 MiB;
  - il preset della 610M (M17.3) non offre l'SSAA.

**Lavoro**

- [x] La scala fino al 200% nelle impostazioni e in `--resolution`; le scorciatoie nel pannello.
- [x] Il filtro di riduzione in `tonemap.slang`.

**Test**

- Con la scala al 200% e il filtro a scatola, ogni pixel dello schermo coincide con la media pesata dei suoi 2 × 2 campioni, calcolata sulla CPU.
- Un bordo netto di una scena del test, al 200%, ha nei pixel del bordo i valori intermedi attesi.
- Passare dal 100% al 200% e tornare indietro non produce messaggi di validation, e dopo qualche frame la memoria video torna quella di prima.

**Fatto quando:** le catture della stanza al 200% servono da riferimento visivo per le altre tecniche; costo e memoria sono misurati sulle due macchine al 141% e al 200%.

**Documenti:**

- schede `render.md` e `sandbox.md`;
- CLAUDE.md e README.md: `--resolution`.

**Commit:** `M16.3: SSAA`

**Note di lavoro**

Dettagli scelti da Claude, da rivedere se non convincono:

- La riduzione è una seconda pipeline di "Tonemap" (`psReduce`), non un ramo della prima: chi sta al 100% o sotto non paga niente.
- I pesi negativi di Mitchell-Netravali farebbero aloni attorno alle lampade: il risultato resta tra il più scuro e il più chiaro dei pixel più vicini.
- Il pannello ha tre pulsanti, "100%", "SSAA 2x" e "SSAA 4x", accanto al cursore.

Cosa hanno detto le prove:

- **Un difetto trovato misurando.** Al 200% "Tonemap" costava 8,8 ms a 1280×720, per 4 letture a pixel. Lo shader controllava che il rapporto tra le risoluzioni fosse 2, ma sulla Radeon 1440/720 non fa esattamente 2, e girava il filtro grande. Ora confronta le dimensioni, e costa 0,92 ms. I test avevano lati di 64 pixel, dove la divisione è esatta: ora sono di 90, e con lo shader vecchio falliscono.
- **Provata e scartata:** i pesi delle colonne calcolati una volta per riga, in un array. "Tonemap" al 141% passava da 3,5 a 3,9 ms.
- Con la camera ferma la TAA vale quanto l'SSAA 4x: 1,6 e 1,5 gradini di errore contro i 3,4 dell'immagine grezza. La tabella è in `render.md`.
- Sulla RTX 4060 è da misurare, dal 6 gennaio.

### M16.4 · Risoluzione dinamica (chiude M16)

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** La risoluzione dell'immagine 3D cambia da sola per restare nel budget della GPU. La TAA sale alla risoluzione dello schermo, e l'interfaccia resta nitida.

**Leggi prima:** M6.5 (TAA); M16.3 (la scala oltre il 100%); i tempi della GPU per frame (M3.1).

**Decisioni da prendere**, con la raccomandazione:

- **Immagini:** allocate una volta alla risoluzione massima dell'intervallo. Cambia solo la zona usata, quindi nessuna allocazione durante il gioco.
- **Controllo:** dal tempo della GPU degli ultimi frame, contro l'obiettivo (16,6 ms a 60 fps), con passi piccoli e un'isteresi che evita le oscillazioni. Intervallo di default: dal 50 al 100%.
- **Con gli altri antialiasing:** la salita di risoluzione la fa la TAA. Con MSAA, FXAA o SMAA l'immagine si allunga con il filtro di "Tonemap", come oggi.
- **Di partenza è accesa** (decisione del progetto, 1º gennaio 2027), e si spegne facilmente: un interruttore in vista nel pannello, una variabile e un'opzione della sandbox. Con `--frames` e `--capture` resta spenta, perché misure e catture si possano ripetere.
- **`--resolution`:** diventa il valore fisso quando la risoluzione dinamica è spenta.

**Lavoro**

- [x] `render`: zona usata variabile in tutti i pass, controllo della scala.
- [x] TAA con la salita di risoluzione e il bias delle mipmap.
- [x] Pannello: scala corrente e storico.

**Test**

- Il controllo, simulato sulla CPU con tempi della GPU sintetici, converge senza oscillare.
- Cambiare scala non crea immagini e non produce messaggi di validation.

**Fatto quando:**

- con un carico in più (per esempio 32 luci con l'ombra) la scala scende e il frame resta nei 16,6 ms;
- sulla 610M la stanza a 720p regge i 30 fps;
- il costo del controllo è misurato.

**Documenti:** schede `render.md` e `sandbox.md`; ARCHITECTURE.md §5 e §9.

**Commit:** `M16.4: risoluzione dinamica`

**Note di lavoro**

Dettagli scelti da Claude, da rivedere se non convincono:

- L'obiettivo è 60 fps, da 20 a 360 nel pannello, e la scala non scende sotto il 50%. Scende subito e risale un passo alla volta, dopo tre finestre calme.
- È spenta nell'editor, nelle viste del G-buffer, sopra il 100% e nelle sonde di riflessione di `kay-bake`.
- `--resolution` la spegne, e `--dynamic-resolution on` la riaccende sotto quella misura.
- In movimento il frame nuovo pesa 8 volte di più che da fermo, solo quando si ingrandisce. Senza, l'immagine ingrandita era peggio di quella stirata.

Cosa hanno detto le prove, sulla Radeon di workstation1:

- Con 32 luci in più a 1920×1080 il frame della GPU scende da 28,2 a 14,2 ms, con 64 da 45,1 a 15,8. Accesa e al 100% non costa niente di misurabile. Le tabelle sono in `render.md`.
- **Un difetto della TAA trovato e corretto, lì da M6.5.** Un'ombra che si muove su una superficie ferma lasciava puntini per 16 frame: il blocco dei dettagli sottili prendeva il bordo dell'ombra per un dettaglio. Ora il blocco ricorda quanto era luminoso ciò che protegge. Cambia anche l'immagine al 100%: circa 4 pixel su 10.000 di più di 3 gradini. Un test nuovo fallisce con lo shader vecchio.
- **Da decidere:** la stessa correzione del peso in movimento gioverebbe alla TAA a piena risoluzione, che il progetto ha escluso dalle ottimizzazioni. I numeri sono in [Docs/ottimizzazioni.md](Docs/ottimizzazioni.md#la-taa-in-movimento).
- Chiusura di M16: suite complete in debug, release, `profile`, ASan e ThreadSanitizer, sulla Radeon e su llvmpipe, 1062 casi su 1062. Il test del passo dei frame (`PresentTests.cpp`) è fallito due volte mentre altre quattro parti della suite usavano la stessa GPU; da solo passa 20 volte su 20, in 0,20 s contro un limite di 0,35.

Cosa resta da provare:

- **La 610M a 30 fps:** non si può, il portatile è guasto. Il criterio resta aperto.
- **Con lo schermo acceso:** di notte la finestra vera va a 20 fps, la GPU abbassa la frequenza e la scala scende all'80% senza che serva. Provato poi in M17.4 su uno schermo virtuale a 60 Hz: resta al 100%.
- **RTX 4060:** dal 6 gennaio.

---

## M17 · Upscaler, preset di qualità e latenza

Criterio della tappa:

- l'upscaler si sceglie tra TAA, FSR 3.1 e SGSR 2;
- al primo avvio l'engine riconosce la GPU e sceglie un preset di qualità;
- dove il driver lo permette, la CPU aspetta la presentazione vera del frame, e la latenza è misurata.

Prima di cominciare servono la decisione D23 (upscaler e latenza) e l'approvazione degli shader di FSR 3.1 e di SGSR 2. DLSS, Reflex e Anti-Lag restano moduli facoltativi fuori dal repository (D21), non in questa tappa.

### M17.1 · Interfaccia degli upscaler e FSR 3.1

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** Un'interfaccia unica per salire dalla risoluzione dell'immagine 3D a quella dello schermo, con due implementazioni: la TAA di M6.5 e FSR 3.1.

**Leggi prima:** M6.5 (TAA); M16.4 (risoluzione dinamica); il render graph.

**Decisioni da prendere**, con la raccomandazione:

- **Interfaccia** `render::Upscaler`:
  - in ingresso colore, profondità, velocity, esposizione, jitter, la maschera di reattività dei trasparenti (M9.4) e un segnale di "storia da buttare" (taglio di camera);
  - in uscita l'immagine alla risoluzione dello schermo.
- **FSR 3.1:** i suoi shader HLSL (MIT) si compilano con Slang e girano come pass del nostro grafo. Così nessuna chiamata Vulkan esce da `rhi`, e ogni pass ha il suo costo nel pannello.
  - *Da verificare* che `slangc` compili quegli shader senza modifiche.
  - Il backend Vulkan del FidelityFX SDK è scartato: chiamerebbe Vulkan fuori da `rhi`.
- **Preset dell'upscaler:** Qualità (67%), Bilanciato (59%), Prestazioni (50%), più la scala libera.

**Lavoro**

- [x] `render::Upscaler`; la TAA passa dietro l'interfaccia.
- [x] FSR 3.1: shader in `shaders/thirdparty/fsr3/`, licenza in `bin/licenses/`.

**Test**

- Con gli stessi ingressi, TAA e FSR 3.1 danno un'immagine vicina al riferimento, sotto una soglia.
- Cambiare upscaler durante il gioco non produce messaggi di validation.

**Fatto quando:** FSR 3.1 funziona nella stanza sulle due macchine, con i costi misurati.

**Documenti:** scheda `render.md`; ARCHITECTURE.md §2 e §8.

**Commit:** `M17.1: interfaccia degli upscaler e FSR 3.1`

**Note di lavoro**

Dettagli scelti da Claude, da rivedere se non convincono:

- L'upscaler si sceglie come un antialiasing (`AntiAliasing::Fsr3`, `--aa fsr3`), e la scala è quella di sempre: niente secondo selettore.
- Gli header di AMD stanno nel repository, senza modifiche, e `slangc` li compila così come sono. Un file nostro, `shaders/fsr3/callbacks.slang`, li collega alle texture dell'engine.
- Lo sharpening di AMD non c'è: lo fa già "Tonemap".

Cosa hanno detto le prove, sulla Radeon di workstation1:

- **FSR 3.1 non batte la TAA ingrandita**, né ferma (2,8 gradini di errore contro 2,5 dal 50%) né in movimento (4,0 contro 3,8). È migliore solo al 100% in movimento, 2,8 contro 3,6. Le quattro combinazioni di segno del jitter e il bias delle mipmap di AMD sono stati provati: quella scelta è la migliore, e il bias cambia il 2%.
- **Su questa GPU costa troppo:** da 4,3 a 8,4 ms a 1280×720, contro 1,3–1,4 della TAA. Resta un'opzione per le GPU dedicate; il default non cambia.
- Le tabelle sono in `render.md`, e i numeri a 16 bit, che la renderebbero più veloce, in `Docs/ottimizzazioni.md`.
- Suite complete in debug e release, sulla Radeon e su llvmpipe: 1066 casi su 1066.

Cosa resta da provare: la RTX 4060, dal 6 gennaio.

### M17.2 · SGSR 2 per le GPU deboli

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** Un upscaler temporale più economico, pensato per GPU come la Radeon 610M.

**Leggi prima:** M17.1.

**Decisioni da prendere**, con la raccomandazione:

- **Variante:** SGSR 2 (BSD-3) in 2 pass sulla 610M, in 3 pass dove conviene; si sceglie misurando.
- **Shader:** come FSR 3.1, compilati con Slang come pass del grafo.

**Lavoro**

- [x] SGSR 2 dietro `render::Upscaler`.
- [x] Misure di TAA, FSR 3.1 e SGSR 2 sulle due macchine.

**Test:** gli stessi di M17.1.

**Fatto quando:** sulla 610M la stanza con SGSR 2 sta nei 30 fps a 720p con un costo misurato, e l'immagine regge il confronto con FSR 3.1.

**Documenti:** scheda `render.md`; ARCHITECTURE.md §9.

**Commit:** `M17.2: SGSR 2 per le GPU deboli`

**Note di lavoro**

Dettagli scelti da Claude, da rivedere se non convincono:

- C'è solo la variante a due pass. Quella a tre serve alle GPU dei telefoni, e qui SGSR non è comunque la scelta migliore.
- È riscritto in Slang: il GLSL di Qualcomm è corto, e andava adattato alla Z invertita e alla nostra velocity.

Cosa hanno detto le prove, sulla Radeon di workstation1:

- **Due difetti trovati misurando, tutti e due nostri.** La prima versione cancellava il disegno del parquet: dal 50%, a camera ferma, 5,2 gradini di errore contro i 2,5 della TAA.
  - La curva dei colori si toglieva con il margine dell'originale, che scurisce poco. Ma la nostra storia torna nei colori della scena, e quel poco si sommava a ogni frame. Con l'inversa esatta l'errore è 2,7.
  - I colori impacchettati in 32 bit, al buio, sbagliavano del 4%. In 64 bit sono giusti, e il pass costa anche meno: 2,5 contro 2,8 ms a 1920×1080.
- **Sulla Radeon la TAA resta la scelta:** costa 1,3 ms contro 1,4 a 1280×720 dal 50%, e in movimento sbaglia 3,8 gradini contro 4,5.
- **La TAA si può migliorare:** con le casse che cadono, al 100%, SGSR e FSR sbagliano quasi la metà. È la proposta in `Docs/ottimizzazioni.md`, da decidere.
- Suite complete in debug e release, sulla Radeon e su llvmpipe: 1066 casi su 1066.

Cosa resta da provare: la 610M, che è guasta (il criterio dei 30 fps resta aperto), e la RTX 4060, dal 6 gennaio.

### M17.3 · Preset di qualità e riconoscimento dell'hardware

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** Preset Basso, Medio, Alto e Ultra, che regolano insieme tutte le tecniche. Al primo avvio l'engine riconosce la GPU e sceglie il preset; il giocatore può cambiarlo.

**Leggi prima:** le `RenderSettings`; le impostazioni salvate (M8.1, M12.2); le CVar (M7.5).

**Decisioni da prendere**, con la raccomandazione:

- **Riconoscimento:** una tabella con produttore, modello e memoria video, più una breve misura al primo avvio (qualche secondo della stanza, o di una scena di prova, a scale diverse). Il risultato si salva e si ripete solo se cambia la GPU o il driver.
- **L'elenco cresce** con ogni macchina provata (decisione del progetto, 1º gennaio 2027): la prova scrive la sua misura in un file, e un comando la aggiunge all'elenco del repository. Più macchine ci sono, migliore è la stima per quelle che non ci sono. Niente si manda via internet.
- **Contenuto dei preset:**
  - risoluzione dell'ombra e PCF;
  - numero massimo di luci e di luci con l'ombra;
  - antialiasing (TAA, MSAA con il numero dei campioni, FXAA, SMAA, SSAA) e qualità dell'occlusione ambientale;
  - upscaler e scala, risoluzione dinamica;
  - anisotropia, mip massimo delle texture, sonde;
  - ogni tecnica della fase 2 con la sua versione economica.
- **File:** i preset sono dati (`content/settings/presets.json`), non codice.

**Lavoro**

- [x] Tabella, misura, preset, scelta nel pannello. Il menu delle opzioni del gioco arriva con M22.4: `QualityControl` è fatto per servirlo.

**Test**

- La tabella riconosce le GPU note.
- La misura, con tempi sintetici, sceglie il preset atteso.
- Il preset scelto sopravvive al riavvio.

**Fatto quando:** RTX 4060, Radeon 610M e llvmpipe ricevono il preset atteso al primo avvio.

**Documenti:** schede `render.md` e `sandbox.md`; ARCHITECTURE.md §5 e §8.

**Commit:** `M17.3: preset di qualità e riconoscimento dell'hardware`

**Note di lavoro**

Dettagli scelti da Claude, da rivedere se non convincono:

- **I valori dei preset** sono in `content/settings/presets.json`. Low disegna al 67% della finestra, senza occlusione ambientale; Medium all'85%; High è ciò che l'engine fa da solo; Ultra ha l'occlusione migliore, a piena risoluzione.
- **Nessun preset usa FSR, SGSR o SSAA:** la TAA costa meno, e sulle GPU integrate è la più vicina al riferimento quando la camera si muove. Le luci con l'ombra e le sonde non hanno ancora una versione economica: una sola luce fa ombra, e le sonde costano meno di mezzo millisecondo.
- **Il margine** è il 15% dei 16,7 ms: la stanza non è la scena più pesante di un gioco.
- **Un preset scelto dal giocatore** vale su ogni GPU, finché non torna a "The one for this GPU".

Cosa hanno detto le prove, sulla Radeon di workstation1:

- Low, Medium, High e Ultra costano 9,2, 13,7, 17,2 e 31,2 ms a 1920×1080: il preset è Medium. Con il primo Medium, a piena risoluzione, erano 15,8 ms, appena fuori: per questo ora disegna all'85%.
- A 1280×720 costano 4,8, 6,9, 9,5 e 15,8 ms, e ci starebbe High. L'elenco però ha un preset solo per GPU, quello a 1920×1080: distinguere per risoluzione si può fare, se serve.
- Con l'elenco vuoto il primo avvio prova tre preset in 2,5 secondi e sceglie Medium; il secondo avvio lo ricorda.
- llvmpipe, a 700 ms per frame, avrebbe tenuto fermo il giocatore un minuto. Ora la misura si ferma dopo un secondo e mezzo per parte: 5 secondi in tutto.
- Suite complete in debug e release, sulla Radeon e su llvmpipe: 1080 casi su 1080 ovunque, e 19 voci di ctest su 19.

Cosa resta da provare: la RTX 4060, dal 6 gennaio. Non è nell'elenco, perché nessuno ci ha ancora misurato i preset: al primo avvio si misura da sola, poi `--measure-gpu` ce la mette. La 610M è nell'elenco per nome, come Low, dalle misure di dicembre.

### M17.4 · Attesa della presentazione e latenza (chiude M17)

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** Con `VK_KHR_present_wait` e `VK_KHR_present_id`, la CPU aspetta che il frame precedente sia davvero sullo schermo prima di leggere l'input: con il vsync la latenza scende. La latenza dall'input allo schermo è misurata nel pannello.

**Leggi prima:** swapchain e frame in volo (M1); il limite agli fps (M3.5) e le note sullo streaming dello schermo con KWin.

**Decisioni da prendere**, con la raccomandazione:

- **Estensioni:** facoltative; dove mancano, resta il comportamento di oggi. Il supporto nel driver R580 e in RADV è *da verificare*.
- **Misura:** dal momento in cui si legge l'input alla presentazione segnalata; nel pannello e nelle statistiche di `--frames`.
- **Interazione con il limite agli fps:** l'attesa della presentazione sostituisce il limite quando c'è il vsync.
- **`VK_EXT_present_timing`:** solo se nel frattempo arriva nei driver previsti.

**Lavoro**

- [x] `rhi`: id e attesa della presentazione.
- [x] Ciclo del frame: attesa prima dell'input; misura della latenza.

**Test**

- Gli id della presentazione crescono e l'attesa ritorna.
- Senza le estensioni, il ciclo funziona come prima.

**Fatto quando:** con il vsync la latenza misurata scende rispetto a M16, sulle GPU che hanno le estensioni.

**Documenti:** schede `rhi.md`, `render.md` e `sandbox.md`; ARCHITECTURE.md §4 e §9.

**Commit:** `M17.4: attesa della presentazione e latenza`

**Note di lavoro**

Dettagli scelti da Claude, da rivedere se non convincono:

- **La latenza bassa è accesa di default** (`r.lowLatency`, e la casella "Low latency" nel pannello): non costa fps.
- **Il limite agli fps resta accanto all'attesa dello schermo**, invece di esserne sostituito come diceva il piano: con il vsync a 60 Hz e il limite a 30 servono tutti e due.
- **`waitForFrameRateLimit` ora si chiama `waitForNextFrame`**, perché non aspetta più solo il limite.

Cosa hanno detto le prove, sulla Radeon di workstation1 con uno schermo virtuale a 60 Hz:

- **A 60 fps la latenza passa da 83 a 33 ms**, e a 17 quando il frame è molto leggero. Con la GPU al limite passa da 85 a 70, con Ultra a 1920×1080 da 154 a 125. Gli fps sono gli stessi. La tabella è in `rhi.md`.
- **Tre difetti trovati misurando**, tutti della prima versione:
  - aspettava sempre l'ultimo frame, e a 10 ms di GPU ne perdeva il 2%;
  - con la GPU più lenta dello schermo i frame partivano a coppie, e il movimento sarebbe andato a scatti;
  - con lo schermo spento dimezzava gli fps.
- **Le prove di latenza non hanno bisogno dello schermo acceso:** un KWin virtuale, separato dalla sessione, dà numeri che si ripetono. Il comando è in `sandbox.md`.
- **Con la risoluzione dinamica** i frame stanno al 93% del refresh, e con la prima soglia la coda si formava lo stesso: 82 ms. Ora sono 33.
- **La prova aperta di M16.4 è chiusa:** con uno schermo a 60 Hz la scala resta al 100%, e scende solo quando serve.
- Chiusura di M17: suite complete in debug, release, `profile`, ASan e ThreadSanitizer, sulla Radeon e su llvmpipe, 1082 casi su 1082, e 19 voci di ctest su 19. Le undici viste di confronto sono identiche a prima della tappa.

Cosa resta da provare: la RTX 4060, dal 6 gennaio, per vedere se il suo driver ha le due estensioni e come va con i monitor a 75 e 144 Hz; e una finestra vera con lo schermo acceso, anche a mano, con il mouse.

---

## M18 · Port Windows

Criterio della tappa: su Windows 10 e 11 l'engine si compila con MSVC senza warning, i test passano e la sandbox apre la stanza.

**Sospesa dal 1º gennaio 2027:** nessuna macchina del progetto ha Windows, nemmeno in dual boot o in una macchina virtuale. Non si prepara niente finché il progetto non la riprende, non prima del 6 gennaio 2027. Serve una macchina con Windows: basta il desktop con la RTX 4060 in dual boot.

### M18.1 · Compilazione con MSVC e CI

**Stato:** da fare

**Obiettivo.** Tutto il progetto si compila con MSVC, con i warning trattati come errori, e una voce della CI lo controlla a ogni push.

**Leggi prima:** `cmake/KayCompilerOptions.cmake`; i preset; ARCHITECTURE.md §9, "Problemi noti" (Windows non provato).

**Decisioni da prendere**, con la raccomandazione:

- **Preset:** `windows-debug`, `windows-profile` e `windows-release`, con Ninja e `cl`. Il generatore di Visual Studio resta non supportato.
- **Warning:** `/W4 /WX` più un elenco breve e motivato di eccezioni, come per GCC.
- **CI:** GitHub Actions su Windows, solo compilazione: i runner non hanno una GPU.

**Lavoro**

- [ ] Preset e opzioni di MSVC; correzioni del codice.
- [ ] Voce della CI per Windows.

**Fatto quando:** la CI di Windows è verde.

**Documenti:** CLAUDE.md (comandi), README.md (compilare su Windows), ARCHITECTURE.md §2 e §9.

**Commit:** `M18.1: compilazione con MSVC e CI`

**Note di lavoro**

—

### M18.2 · Piattaforma Windows

**Stato:** da fare

**Obiettivo.** Le parti scritte per Linux hanno la loro versione per Windows.

**Leggi prima:** `platform` (cartella utente, processi); il file watcher (M8.6); le stack trace (M7.6); l'audio (M11).

**Lavoro**

- [ ] File watcher con `ReadDirectoryChangesW`.
- [ ] Stack trace con DbgHelp, e gestore dei crash con le eccezioni strutturate di Windows.
- [ ] Percorsi UTF-8 verso le API wide di Windows.
- [ ] Audio: miniaudio usa WASAPI da sola; si verifica il dispositivo di default e il cambio di dispositivo.
- [ ] `SDL_SetMainReady` se serve (ARCHITECTURE.md §9).

**Test:** i test di `platform` e di `io` passano su Windows, compresi quelli del file watcher.

**Fatto quando:** ogni funzione di `platform` e `io` ha un test che passa su Windows.

**Documenti:** schede `platform.md`, `io.md`, `core.md` e `audio.md`.

**Commit:** `M18.2: piattaforma Windows`

**Note di lavoro**

—

### M18.3 · Test, sandbox e misure su Windows (chiude M18)

**Stato:** da fare

**Obiettivo.** Tutta la suite passa su Windows con i validation layer, e la sandbox apre la stanza. I tempi si confrontano con Linux sulla stessa macchina.

**Lavoro**

- [ ] Suite completa con validation sulla RTX 4060 sotto Windows.
- [ ] Sandbox ed editor con la stanza.
- [ ] Misure di frame, caricamento e memoria, Linux contro Windows.

**Fatto quando:** suite verde; le misure di Windows sono in ARCHITECTURE.md §9; le istruzioni per Windows sono nel README.

**Documenti:** README.md, CLAUDE.md, ARCHITECTURE.md §5 e §9.

**Commit:** `M18.3: test, sandbox e misure su Windows`

**Note di lavoro**

—

---

## M19 · Test di prestazioni e di immagine, chiusura della fase 1

Criterio della tappa, cioè quello della fase 1 della roadmap: la stanza di prova, con la luce precalcolata, gira a 60 fps a 1440p nativi sulla RTX 4060. Un test lo misura su un percorso registrato, e i test a immagini di riferimento proteggono il risultato. Chiude la **v0.4**.

Prima di cominciare va approvato NVIDIA FLIP.

### M19.1 · Percorsi della camera e test di prestazioni

**Stato:** fatta il 2 gennaio 2027. Restano i numeri della RTX 4060, non prima del 6 gennaio

**Obiettivo.** Un percorso della camera registrato si ripete sempre uguale. Le misure finiscono in un file e si confrontano con soglie per macchina.

**Leggi prima:** le statistiche di `--frames` (M3); lo storico dei frame (M7.3); Tracy (M7.3).

**Decisioni da prendere**, con la raccomandazione:

- **Percorso:** registrato nella sandbox o nell'editor, salvato in JSON, ripetuto a passo fisso, indipendente dagli fps.
- **Misure:** tempo del frame (media, 1% e 0,1% dei peggiori), millisecondi di ogni pass, memoria video e di sistema, tempo di caricamento. Il file è un CSV per ogni corsa.
- **Soglie:** un file per macchina, in `tests/perf/`. Un peggioramento oltre la soglia fa fallire il test.
- **Dove girano:** non nella suite normale, ma con una voce ctest a parte (etichetta `perf`), sulle macchine vere. Si lanciano a mano sui PC del progetto: niente CI (1º gennaio 2027).

**Lavoro**

- [x] Registrazione e ripetizione dei percorsi.
- [x] Misure, CSV, soglie, voce ctest `perf`.
- [x] Percorsi della stanza e del livello di M9.

**Test:** la ripetizione di un percorso dà le stesse posizioni della camera, frame per frame.

**Fatto quando:** i test `perf` girano sulla RTX 4060 e sulla 610M e scrivono i loro CSV.

**Documenti:** CLAUDE.md (comando), scheda `sandbox.md`, ARCHITECTURE.md §5.

**Commit:** `M19.1: percorsi della camera e test di prestazioni`

**Note di lavoro**

- **Dove si registra:** nella sandbox, con `--record-path`, non nell'editor: lì c'è già tutto ciò che muove la camera. I percorsi del test sono scritti a mano, con pochi punti, e quelli della stanza e del livello li ho guardati in 12 momenti ciascuno, più 16 attorno alle porte del livello: passano in mezzo alle porte e non toccano i mobili.
- **Un passo per frame, non il tempo vero.** `--camera-path` avanza di 1/60 di secondo a ogni frame. Il caso è lo stesso a 30 e a 300 fps, e i frame sono sempre 721 per la stanza e 841 per il livello.
- **Le statistiche dei frame sono uscite da `main.cpp`** (`sandbox/src/FrameStatistics.h`), così i test le provano. Il CSV ha in più l'1% e lo 0,1% dei frame peggiori, come media di quei frame.
- **Anche il gioco avanza di un passo per frame** con `--camera-path`, come con `--capture`, e così l'esposizione. All'inizio non lo faceva, e due prove con oggetti in movimento sarebbero state diverse. Provato: il frame 120 della stanza con `--spin 40` è identico, bit per bit, a piena velocità e con `--fps-limit 20`.
- **La CPU si misura solo dove è lei il limite.** Nella stanza lo stesso lavoro dura 0,63 ms, oppure 0,87 per qualche minuto, e 0,38 se un altro programma tiene sveglia la CPU: mentre aspetta la GPU la CPU, quasi certamente, si addormenta e cala di frequenza, secondo il firmware. Non l'ho visto nei contatori, ma con la CPU occupata tutto il tempo il salto non c'è più. Con i primi casi il test falliva spesso da solo. Ora i casi sono di due tipi, e quelli della CPU hanno 20.000 cubi in un'immagine piccolissima.
- **Quanto sono stabili i numeri** sulla Radeon "Lucienne", a computer fermo, in cinque prove complete con i casi definitivi: tutte passate, con la mediana della GPU entro il 3,3% dal numero salvato e quella della CPU entro lo 0,6%. La memoria video è identica, quella di sistema cambia fino al 21%.
- **I casi oltre il limite si ripetono alla fine**, e lo script dice quanta CPU usano gli altri programmi: un disturbo passa, un peggioramento vero resta.
- **Provato che fallisce:** con un numero di riferimento più basso del 10% il caso va oltre il limite due volte ed esce con codice 1. Con due processi che occupano la CPU lo script avvisa.
- **Una GPU senza numeri non fa fallire il test:** lo dice, e spiega come crearli. Vale per la RTX 4060. La 610M è guasta dal 30 dicembre 2026 e non avrà i suoi.
- **I limiti** sono una mia scelta, più larghi del rumore visto qui: 5% sulla mediana della GPU, 10% su quella della CPU. Un rallentamento più piccolo passa, ma si vede nella percentuale stampata accanto a ogni numero.

### M19.2 · Test a immagini di riferimento

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** Le immagini di viste note si confrontano con immagini di riferimento, così una modifica del renderer non cambia l'immagine senza che qualcuno se ne accorga.

**Leggi prima:** `--capture` (M4.4); i test della griglia di sfere (M5.5); M14.4 (scena di Cornell).

**Decisioni da prendere**, con la raccomandazione:

- **Confronto:** NVIDIA FLIP (BSD-3), che pesa le differenze come le vede l'occhio.
- **Dove:** su llvmpipe, che dà immagini ripetibili tra macchine. Sulle GPU vere solo con soglie più larghe.
- **Riferimenti:** PNG piccoli (per esempio 480 × 270) in `tests/render/references/`, rigenerati da uno script quando una modifica è voluta. Lo script scrive anche un'immagine delle differenze.
- **Viste:** griglia di sfere, stanza con lightmap e sonde, ogni vista del G-buffer (comprese le due occlusioni), ogni antialiasing (TAA ferma, MSAA, FXAA, SMAA, SSAA), ogni upscaler.

**Lavoro**

- [x] Integrazione di FLIP nei test; script di rigenerazione.
- [x] Riferimenti delle viste.

**Test:** una modifica voluta di uno shader fa fallire il confronto; i riferimenti rigenerati lo fanno ripassare.

**Fatto quando:** i test a immagini girano nella suite su llvmpipe. Niente CI su GitHub (decisione del progetto, 1º gennaio 2027).

**Documenti:** CLAUDE.md (come rigenerare i riferimenti), scheda `render.md`.

**Commit:** `M19.2: test a immagini di riferimento`

**Note di lavoro**

- **Venti immagini da 480 × 270**, 1,1 MB in tutto. La griglia di sfere mostra i materiali, una stanza di `tests/scene/data/level.glb` gli antialiasing e le altre viste: le sue pareti a ogni angolo hanno bordi che le sfere non hanno.
- **Niente stanza con lightmap e sonde:** la stanza di Shapespark non è nel repository, e le sue lightmap nemmeno. La luce precalcolata la controlla già la scena di Cornell (M14.4), con la sua immagine. Manca anche la vista "Map occlusion", perché nessuna scena di prova ha quella mappa: la prova `GBufferViewTests.cpp`.
- **Non c'è uno script per rifarle:** lo fa il test stesso con `KAY_UPDATE_REFERENCES=1`, così immagini salvate e immagini controllate nascono dallo stesso codice.
- **FLIP è un solo file** e si scarica quello: l'archivio del progetto pesa 57 MB, quasi tutti di immagini.
- **Le soglie, misurate.** Su llvmpipe due esecuzioni in release sono uguali al bit, e debug sta nella stessa soglia. Sulla Radeon la differenza media arriva a 0,028 (la velocity, per un arrotondamento). Provate tre modifiche volute: luce speculare +10%, differenza 0,007–0,012; occlusione alla 1,2, 0,0025; nitidezza +30%, 0,001. Con la soglia a 0,0004 su llvmpipe falliscono tutte e tre. Sulla Radeon, con 0,04, la prima si vede solo nelle sfere, e le altre due no.
- **Un'altra versione di Mesa** potrebbe spostare qualche pixel e chiedere di rifare le immagini, o una soglia un po' più larga. Non l'ho potuto provare: qui c'è solo la 26.3.2.
- **Il primo giro ha trovato un difetto vero.** Con llvmpipe il programma crollava al quinto `Renderer` creato di seguito: lo shader delle luci leggeva la voce dopo l'ultima del suo elenco, mai scritta. Riempiendo di scarti tutti i buffer appena creati crollavano 18 test di `render` su 240. Ora i due elenchi finiscono con uno zero, che non costa niente ("LightClusters" 0,018 ms prima e dopo), e con gli scarti passano tutti, anche quelli degli altri moduli e sulla Radeon.

### M19.3 · Chiusura della fase 1 e v0.4 (chiude M19)

**Stato:** da fare

**Obiettivo.** Verificare il criterio di uscita della fase 1 e chiudere la v0.4.

**Lavoro**

- [ ] Test `perf` della stanza a 1440p nativi sulla RTX 4060: 60 fps con il 1% dei frame peggiori sotto i 16,6 ms.
- [ ] Sulla Radeon 610M: 30 fps a 720p con il preset scelto e l'upscaler.
- [ ] Se una misura non regge, una sotto-tappa di ottimizzazione (M19.4, M19.5, …) guidata da Tracy, prima della chiusura.
- [ ] Documentazione: README (fase 1 fatta), ARCHITECTURE.md §6 e §7, schede dei moduli.
- [ ] Unione a `main` e tag `v0.4.0`, da chiedere.

**Fatto quando:** il criterio della fase 1 è verificato e scritto, con le misure, in ARCHITECTURE.md §9.

**Commit:** `M19.3: chiusura della fase 1`

**Note di lavoro**

—

---

## Oltre la fase 1: dalla v0.5 alla v1.0 (proposta)

Le tappe da M20 a M39 seguono il calendario del documento sui sottosistemi (§7) e le fasi 2 e 3 della roadmap del README.

- **Sono una proposta.** Contenuto e ordine dipendono da decisioni da prendere prima della v0.5: D2 (tipo di gioco), D3 (multiplayer), D14 (scripting), D15 (interfaccia), D16 (lingue), D24 (modding).
- **Per questo le sotto-tappe hanno solo obiettivo e criterio.** Prima della v0.5, una sessione di pianificazione le porta al formato di M5–M19 (letture, decisioni, test, documenti) e corregge numeri e ordine. Lo stato di tutte è "proposta".
- **La fase 2 del renderer** è distribuita in quattro tappe alternate al gameplay, una per release: M24, M28, M32 e M33. **La fase 3** è in M36. Upscaler e preset di qualità, che il README mette nella fase 3, sono anticipati alla v0.4 (M17), perché la macchina minima ne ha bisogno.
- **La tappa di rete, MR,** viene prima di M20, perché cambia gameplay, fisica e animazione. È già nel formato completo, con le decisioni del 2 gennaio 2027.

**Release v0.5 · Fondamenta del gioco:** MR e le tappe da M20 a M25.

## MR · Rete e coop

Criterio della tappa: quattro persone giocano la stessa partita. Possono stare su quattro computer, in rete locale o attraverso internet, oppure in due davanti allo stesso schermo. Ognuno muove il suo personaggio senza sentire il ritardo della rete, e tutti vedono gli stessi oggetti muoversi. Chi fa il gioco non scrive codice di rete: dice quali componenti si condividono.

La tappa viene prima di M20, perché entità, eventi e gameplay devono nascere già per la rete (D3). Si chiama MR, e non con un numero, per non rinumerare quelle che seguono.

**Decisioni del progetto, prese il 2 gennaio 2027**

| Domanda | Risposta |
| --- | --- |
| Libreria di trasporto | GameNetworkingSockets, di Valve, con protobuf e OpenSSL. Se più avanti serve qualcosa di fatto apposta, la sostituisce una nostra implementazione su una libreria più piccola ("Dopo le tappe") |
| Come ci si trova | Adesso l'elenco delle partite in rete locale, e l'indirizzo IP di chi ospita per giocare via internet. Un servizio nostro con un codice per entrare sarebbe meglio, ma vuole server che oggi non ci sono: l'interfaccia gli lascia il posto |
| Negozi | L'engine è pronto per i servizi multiplayer di Steam, Epic Online Services e GOG Galaxy |
| Schermo diviso | 2 giocatori al massimo |
| Chi ospita esce | Lo sceglie chi fa il gioco. Di partenza la partita si salva e finisce, e il salvataggio si può passare a un altro, che la riprende. In alternativa la partita continua sul computer di un altro giocatore |

**Come funziona, in breve** (dettagli decisi da chi esegue il piano)

- **Una strada sola.** Chi gioca da solo ospita una partita con un giocatore, senza aprire la rete. Il codice del gioco è lo stesso, e un errore di rete si vede anche giocando da soli.
- **Chi ospita decide.** Gli altri mandano i loro comandi, non il risultato: posizioni, danni e oggetti raccolti li calcola chi ospita.
- **Si contano i giocatori, non i computer.** Un computer ne ha uno o due. Il numero massimo lo dà il gioco, e di partenza è 4.
- **Niente lockstep.** I computer non devono calcolare la stessa fisica bit per bit, quindi il determinismo di Jolt tra piattaforme resta spento (M10.4).
- **Dal primo giorno si prova con una rete cattiva:** ritardo, perdita e pacchetti fuori ordine si simulano nei test e dal pannello.

**Budget di partenza**, da correggere con le misure: 64 KiB al secondo verso ogni giocatore, 0,5 ms di CPU per frame da chi ospita con 4 giocatori e 200 oggetti in movimento, nessuna allocazione nel frame a regime.

Dipendenze: GameNetworkingSockets 1.6.1, protobuf 21.12 e OpenSSL, approvate il 2 gennaio 2027. Gli SDK dei negozi sono altre dipendenze, da approvare una per una.

### MR.1 · Modulo net e trasporto

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** Un modulo nuovo, `net`, collega due programmi e porta messaggi tra loro, affidabili o no. Ne esistono due versioni con la stessa interfaccia: una in memoria, per chi gioca da solo e per i test, e una su GameNetworkingSockets.

**Leggi prima:** `physics::PhysicsLibrary` (lo stato globale di una libreria chiuso in un oggetto); `cmake/KayDependencies.cmake`; le eccezioni allo stato globale in ARCHITECTURE.md §8.

**Decisioni da prendere**, con la raccomandazione:

- **Interfaccia:** `net::Transport` ospita, si collega, chiude, manda e riceve messaggi, e dice ritardo, perdita e byte di ogni collegamento. Non mostra nessun tipo della libreria: così la nostra implementazione futura, o quella di un negozio, ne prende il posto.
- **Indirizzi:** `net::Address` è un indirizzo IP con la porta. L'identità di un giocatore in un servizio diventa un altro suo tipo in MR.7, e il resto dell'engine non li distinguerà.
- **Messaggi:** affidabili e in ordine (eventi, chi entra e chi esce) o non affidabili (stato del mondo, comandi), su corsie con priorità diverse.
- **Rete cattiva:** il trasporto in memoria la simula da un seme, così un test che fallisce si ripete uguale. Quello vero usa la simulazione della libreria.
- **Compilazione:** protobuf dai sorgenti, a versione fissa, come le altre dipendenze. La 21.12 è l'ultima serie che non porta con sé Abseil. OpenSSL viene dal sistema (`openssl-devel`), perché non si compila con CMake; su Windows c'è BCrypt, che è nel sistema (M18).
- **Stato globale:** la libreria ne ha uno suo. Lo chiude `net::NetworkLibrary`, come `PhysicsLibrary`: è la quarta eccezione della lista in CLAUDE.md.

**Lavoro**

- [x] Dipendenze nella build; il modulo nella tabella di ARCHITECTURE.md §3.
- [x] `Transport`, `Address`, messaggi, statistiche; il trasporto in memoria con la rete simulata.
- [x] Il trasporto su GameNetworkingSockets; il suo log e i suoi errori nel nostro.

**Test:** gli stessi casi girano su tutti e due i trasporti: collegamento, rifiuto, chiusura, messaggi lunghi, ordine dei messaggi affidabili con il 20% di perdita, chi sparisce senza salutare. Un programma che non è nostro e manda byte a caso non fa crollare chi ospita.

**Fatto quando:** due processi sullo stesso computer si scambiano messaggi, e il test lo ripete con la rete simulata.

**Documenti:** scheda nuova `net.md`, ARCHITECTURE.md §2, §3 e §8, README.md (pacchetti di sistema), CLAUDE.md.

**Commit:** `MR.1: modulo net e trasporto`

**Note di lavoro (2 gennaio 2027)**

- **Un solo elenco di eventi.** `Transport::next` dà richieste, collegamenti, messaggi e chiusure nell'ordine in cui vanno letti: chi legge non vede mai un messaggio di un collegamento che non conosce ancora, o che è già finito.
- **La build della libreria.** Si compilano i suoi sorgenti con un target nostro, `kay-gns`, senza il suo progetto CMake e senza la parte WebRTC. Protobuf è la 21.12; il suo `protoc` sta in `build/<preset>/protoc`. Serve `openssl-devel`. Il ramo per Windows, con BCrypt, c'è ma nessuno l'ha mai compilato (M18).
- **Le sue prove.** I sette gruppi di test della libreria passano su questo computer, compilata con il suo progetto.
- **Ciò che la libreria non fa come ci si aspetta:** rifiuta la porta 0, quindi `listen` ne cerca una libera da sé; tiene occupata per un momento la porta appena chiusa, quindi `listen` riprova per 100 ms; le condizioni della rete simulata valgono per tutto il processo.
- **Chi sparisce senza salutare** si scopre tardi: la libreria manda un segnale di vita ogni 5–7 secondi, e il tempo di `TransportDesc::timeoutSeconds` comincia da lì. Con 0,5 secondi ne sono passati 8,5. In MR.2 ogni partita manda qualcosa a ogni passo, e il conto lo tiene lei.
- **Velocità:** 256 KiB al secondo per collegamento, il default della libreria. Un messaggio di 512 KiB, il più lungo, ci mette circa 2 secondi. Basta per una partita; se il mondo iniziale di MR.3 è più grande, si alza.
- **ThreadSanitizer** segnala due cose, tutte e due dentro la libreria: l'ordine di due lock, che anche le sue prove escludono, e un contatore letto senza lock prima di un controllo che poi si ripete con il lock. Sono in `tests/tsan.supp`, con il motivo.
- **Non provato:** due computer diversi, e Windows.

### MR.2 · Partite: chi ospita, chi entra, rete locale

**Stato:** fatta il 2 gennaio 2027; resta la prova tra due computer

**Obiettivo.** Una partita ha un elenco di giocatori. Chi ospita la apre, gli altri la trovano nell'elenco della rete locale o con un indirizzo IP, entrano ed escono.

**Leggi prima:** MR.1; `io::Serialize` e `descriptionHash` (M12.2); i GUID e gli hash dei contenuti (M8.2).

**Decisioni da prendere**, con la raccomandazione:

- **Chi può entrare:** la stessa versione del protocollo e gli stessi contenuti, confrontati con un hash. Chi non entra sa il motivo: versione diversa, partita piena, rifiutato da chi ospita.
- **Rete locale:** chi cerca manda una domanda a tutta la rete, chi ospita risponde con nome, giocatori e livello. Usa socket UDP nostri, dentro `net`, perché la libreria non offre questa parte.
- **Entrare a partita cominciata:** sì, in ogni momento. Lo stato completo arriva per intero, poi solo i cambiamenti (MR.3).
- **Via internet:** chi ospita apre la porta sul suo router. La documentazione lo dice, e dice che con i servizi dei negozi non serve (MR.7).

**Lavoro**

- [x] `net::Session`: ospitare, entrare, uscire, allontanare qualcuno; giocatori con nome e numero, due per computer al massimo.
- [x] Ricerca in rete locale.
- [x] Nella sandbox `--host [PORTA]`, `--join INDIRIZZO|lan`, e la sezione "Network" del pannello: partite trovate, giocatori, ritardo, perdita, byte al secondo, rete simulata.

**Test:** entrare, uscire e rientrare; partita piena; versione e contenuti diversi; due ricerche nello stesso momento.

**Fatto quando:** due sandbox sullo stesso computer si trovano da sole e mostrano lo stesso elenco di giocatori. La prova su due computer veri aspetta il desktop con la RTX 4060, non prima del 6 gennaio.

**Documenti:** schede `net.md` e `sandbox.md`, CLAUDE.md (opzioni).

**Commit:** `MR.2: partite e rete locale`

**Note di lavoro (2 gennaio 2027)**

- **Una strada sola.** `net::Session` è la partita, anche per chi gioca da solo: in quel caso ospita su un trasporto in memoria, con la porta chiusa. Aprirla agli altri cambia il trasporto, non il codice del gioco.
- **Computer e giocatori sono due cose:** `PeerId` è un computer, `PlayerId` una persona, `slot` il suo posto, da 0 a 3, che resta suo finché non esce. Un computer porta uno o due giocatori, pronti per lo schermo diviso di MR.6.
- **Chi si blocca.** Ogni computer manda qualcosa almeno 5 volte al secondo, e dopo 10 secondi di silenzio la sessione lo mette fuori. Una pausa più breve, per esempio un caricamento, non fa uscire nessuno.
- **Rete locale.** La domanda va a ogni rete del computer e anche ai programmi dello stesso computer. Risponde solo chi riceve una domanda ben fatta, e mai con più byte di quanti ne ha ricevuti: così nessuno può usare una partita aperta per inondare un altro computer. Su Windows la domanda va solo alla rete preferita, finché M18 non aggiunge `GetAdaptersAddresses`.
- **Chi può entrare nella sandbox.** Stessa versione e stessa scena, con `sandbox::sceneHash`: il nome della scena, e di ogni nodo il posto, il padre, la massa e la mesh. I livelli danno lo stesso valore dai sorgenti, dalla cartella cotta e dal pacchetto. Un glTF dato con `--scene` no: gli oggetti che si possono muovere glieli dà il `.meta` quando si cuoce, quindi sono due scene diverse, ed è giusto che si rifiutino.
- **Un difetto di MR.1, corretto qui.** Quando si chiude un collegamento senza dire perché, GameNetworkingSockets mette una frase sua, in inglese, che arrivava fino al giocatore. Il trasporto segna le frasi nostre e scarta le altre; c'è un test sui due trasporti.
- **Provato** con due sandbox su questo computer: si trovano in circa un decimo di secondo, e quando chi ospita esce l'altra lo sa in meno di 100 ms e continua da sola.
- **Non provato:** due computer diversi (non prima del 6 gennaio) e Windows.

### MR.3 · Il mondo condiviso

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** Le entità e i componenti di chi ospita compaiono, cambiano e spariscono negli altri computer. Un componente si condivide perché il suo tipo lo dichiara, senza codice di rete.

**Leggi prima:** `scene::World` (M10.1); la reflection (M12.1); il formato dei livelli (M12.3).

**Decisioni da prendere**, con la raccomandazione:

- **Che cosa si manda:** i componenti registrati come condivisi, descritti dalla reflection. Un segno sul campo dice ciò che resta su un computer solo, e con quale precisione viaggia un numero.
- **Come:** solo le differenze dall'ultimo stato che l'altro ha confermato, 30 volte al secondo. Un pacchetto perso non si rimanda: il successivo contiene ciò che mancava.
- **Identità:** le entità del livello si riconoscono dal loro posto nel file, quelle nate durante il gioco hanno un numero dato da chi ospita.
- **Eventi e comandi:** un messaggio tipizzato, descritto dalla reflection, da chi ospita verso tutti o da un giocatore verso chi ospita. È la strada che useranno gli eventi di M20.2.
- **Precedenza:** quando i byte non bastano partono prima le cose vicine a quel giocatore e quelle che aspettano da più tempo.

**Lavoro**

- [x] Registro dei componenti condivisi; scrittura delle differenze campo per campo.
- [x] Nascita, morte, gerarchia, stato completo per chi entra.
- [x] Eventi e comandi tipizzati; limite ai byte; misure nel pannello.

**Test:** dopo mille cambiamenti a caso, con perdita e pacchetti fuori ordine, il mondo degli altri è uguale a quello di chi ospita; un blocco di dati rovinato si rifiuta senza crash; nessuna allocazione a regime.

**Fatto quando:** nella scena della fisica le casse che crollano da chi ospita crollano anche nell'altra sandbox, dentro il budget.

**Documenti:** schede `net.md`, `core.md`, `game.md`, `fisica.md`, `sandbox.md`.

**Commit:** `MR.3: il mondo condiviso`

**Note di lavoro (2 gennaio 2027)**

- **Come si trovano i cambiamenti.** Nessun sistema del gioco avvisa che ha cambiato qualcosa: 30 volte al secondo chi ospita confronta ogni campo, scritto come viaggia, con quello di prima, e segna quando è cambiato. Un movimento più piccolo della precisione di un campo non si manda.
- **Un pacchetto perso non si rimanda.** A ogni ospite va tutto ciò che è cambiato dall'ultimo stato che ha confermato. Ogni pacchetto sta in 1100 byte e si legge da solo.
- **Chi gioca da solo non paga niente:** il confronto comincia quando entra il primo ospite.
- **Un componente può costruire ciò che non viaggia.** `PlaygroundObject` della sandbox dice che oggetto è, e la mesh e il corpo li fa ogni computer. È la strada per tutto ciò che nasce durante il gioco.
- **Sull'ospite i corpi dinamici diventano cinematici** (`Body::setLed`, `PhysicsWorld::setMotion`) e vanno dove dice chi ospita. Fermi, dormono: a regime la fisica di un ospite costa quanto quella di chi è solo. All'ingresso si svegliano tutti per mezzo secondo.
- **Una palla che rotola non si fermava mai,** ed era un difetto di M10.4. Jolt riusa i punti di contatto di due corpi che in un passo si spostano meno di 1 mm, e sotto una palla il punto vecchio la spinge avanti: restava a 6 cm/s per sempre, e chi ospita la mandava per sempre. Con 0,2 mm rallenta e si addormenta. Il costo della fisica non cambia (0,18 ms, quattro prove alternate nella scena della fisica).
- **Costo per chi ospita, con 3 ospiti** (Ryzen 3 5300U, `release`, media per frame a 60 fps; si manda un frame sì e uno no, e quel frame costa il doppio):

| Oggetti condivisi | In movimento | CPU di chi ospita | CPU di un ospite | Verso ogni ospite |
| --- | --- | --- | --- | --- |
| 100 | nessuno | 0,013 ms | 0 | 0 |
| 100 | 10 | 0,017 | 0,001 ms | 4 KiB/s |
| 100 | 100 | 0,041 | 0,008 | 38 |
| 2000 | nessuno | 0,27 | 0 | 0 |
| 2000 | 200 | 0,33 | 0,018 | 85 |
| 2000 | 2000 | 0,84 | 0,17 | 852 |

- **Il limite è nei byte, non nella CPU:** con 64 KiB al secondo si muovono insieme circa 160 oggetti. Oltre, ogni oggetto si aggiorna meno spesso, con la precedenza a quelli vicini al giocatore. Nella tabella il limite è tolto, per misurare tutto.
- **Provato** con due sandbox su questo computer, nella stanza, nel livello e nella scena della fisica. Nel test delle casse colpite da palle veloci, su una rete senza ritardo, le posizioni distano meno di 1 m mentre tutto si muove, perché l'ultimo stato ha fino a un ventesimo di secondo, e meno di 3 mm alla fine. Con ritardo, perdita e pacchetti fuori ordine lo provano i test di `net`.

### MR.4 · Movimento senza ritardo

**Stato:** fatta il 2 gennaio 2027

**Obiettivo.** Il proprio personaggio risponde subito ai tasti anche con 150 ms di ritardo, e gli altri si muovono in modo continuo.

**Leggi prima:** `game::Character` e `game::Motion` (M10.3–M10.5); `FixedStepClock`; `ActionMap::beginStep`.

**Decisioni da prendere**, con la raccomandazione:

- **Il proprio personaggio** si muove subito, con gli stessi comandi mandati a chi ospita. Quando arriva la risposta, se non torna, si riparte da lì e si ripetono i comandi non ancora confermati. Una correzione piccola si assorbe in qualche frame.
- **Gli altri e gli oggetti** si mostrano circa 100 ms nel passato, tra due stati già arrivati. Il margine cresce da solo se la rete è irregolare.
- **Gli oggetti spinti** li decide chi ospita. Chi li spinge vede un piccolo ritardo: si misura, e si anticipano solo se dà fastidio.
- **I comandi** viaggiano più volte in pacchetti successivi, così uno perso non ferma il personaggio.

**Lavoro**

- [x] Comandi numerati per passo; stato del personaggio che si salva e si rimette.
- [x] Correzione e ripetizione; interpolazione degli altri.
- [x] Una pillola visibile per ogni giocatore; passi e urti degli altri che si sentono.

**Test:** con 150 ms e il 5% di perdita, chi cammina nella stanza finisce dove dice chi ospita; senza perdita e senza ostacoli mobili non c'è nessuna correzione.

**Fatto quando:** due sandbox con la rete simulata camminano insieme nella stanza. Il costo della ripetizione è misurato e sta nel budget.

**Documenti:** schede `net.md`, `game.md`, `sandbox.md`.

**Commit:** `MR.4: movimento senza ritardo`

**Note di lavoro (2 gennaio 2027)**

- **Dove sta:** `game::SessionCharacters`, con le sue due metà in `CharacterSync.h`. Il gioco dà i comandi e non sa chi ospita. Il momento da mostrare lo sceglie `game::HostClock`.
- **I comandi viaggiano arrotondati, e l'ospite usa per sé quelli arrotondati.** Altrimenti i due calcoli partirebbero da numeri diversi e ogni passo avrebbe un piccolo errore.
- **Sopra una piattaforma** si confronta il posto sulla piattaforma, non quello nel mondo: un ospite la vede com'era poco prima. Con 150 ms il personaggio resta fermo su una che sale e scende, con 31 correzioni su 300 risposte, di 15 mm al più.
- **Costo di una correzione** (Ryzen 3 5300U, `release`): 0,03 ms in rete locale, e 0,07 ms in media con 150 ms e 12 passi da rifare, al più 0,09. Nella stanza non ce n'è nessuna, neanche con il 2% di perdita.
- **Gli oggetti spinti.** Nella scena della fisica, camminando contro le casse per 15 secondi, 22 correzioni: di 3 cm in media in rete locale, di 8 cm con 150 ms. Si assorbono in un decimo di secondo. Non si anticipano: farlo vorrebbe dire calcolare anche le casse due volte. Da riguardare se dà fastidio giocando.
- **Chi cammina prima della partita cammina anche dentro, e dopo.** I primi test non lo provavano: il numero del giocatore cambia con la partita, e il personaggio di chi ospitava non era più il suo. Lo prova "who leaves is seen no more, and goes on walking alone".
- **In prima persona il corpo gira dove si guarda** (`CharacterInput::faceForward`): prima gli altri vedevano fermo chi si guardava attorno.
- **I passi e gli urti** arrivano agli ospiti come un evento, al più 8 per passo, e si sentono quando si vede ciò che li ha fatti. Un ospite i propri passi li sente subito.
- **Il livello di prova non ha cali.** Il progetto ne ha visti, in `debug` e mentre giravano le suite di test. A computer fermo, passando per tutte le 25 celle in `release` con il preset medio, la GPU resta sotto 7,5 ms a 720p e sotto 16 a 1080p. Il percorso del test di prestazioni, `tests/perf/paths/test.json`, ne visita solo 5. Con il processore occupato da altri programmi si aggiunge [l'attesa della fisica](Docs/ottimizzazioni.md#la-fisica-su-un-computer-occupato), 3 ms in media: la soluzione è annotata e aspetta una decisione.
- **Controlli:** sei build senza warning, le 11 viste identiche a prima, 1169 test su 1169 in `debug`, `release`, `profile`, con ASan e UBSan e con ThreadSanitizer, sulla Radeon e su llvmpipe. Due sandbox che camminano insieme nella stanza e nel livello, in `debug`, con e senza rete peggiorata: nessun messaggio della validation.

### MR.5 · Quando chi ospita esce

**Stato:** da fare

**Obiettivo.** Il gioco sceglie che cosa succede: la partita si salva e finisce, oppure continua sul computer di un altro.

**Leggi prima:** MR.2, MR.3; i salvataggi previsti in M21.2.

**Decisioni da prendere**, con la raccomandazione:

- **Di partenza** la partita finisce. Il gioco riceve l'avviso in tempo per salvare, e gli altri vedono perché è finita.
- **Il salvataggio** contiene anche ciò che non si condivide, e si apre su un altro computer: chi lo riceve può ospitare. Qui nasce lo stato completo della partita, M21.2 ne fa un file con versione e slot.
- **Continuare altrove:** chi ospita sceglie in anticipo un successore e gli manda ogni pochi secondi lo stato completo. Se chi ospita sparisce, il successore riapre la partita e gli altri si ricollegano da soli. Si perdono al massimo quei pochi secondi, e il pannello dice quanti.
- **Chi sono i candidati:** solo chi è raggiungibile dagli altri, quindi sempre in rete locale. Via internet dipende dal router o dal servizio del negozio.

**Lavoro**

- [ ] La scelta nella descrizione della partita; avvisi al gioco.
- [ ] Stato completo della partita, scritto e riletto.
- [ ] Successore, ricollegamento, chi cade e rientra ritrova il suo personaggio.

**Test:** chi ospita esce salutando e sparendo di colpo, con tutte e due le scelte; il successore sparisce a sua volta; lo stato completo riletto è uguale.

**Fatto quando:** con tre processi, uccidere chi ospita lascia gli altri due nella stessa partita, oppure la fa finire con il salvataggio scritto, secondo la scelta.

**Documenti:** scheda `net.md`, con la tabella per scegliere.

**Commit:** `MR.5: quando chi ospita esce`

### MR.6 · Schermo diviso

**Stato:** da fare

**Obiettivo.** Due persone giocano sullo stesso computer, ognuna nella sua metà dello schermo, con i suoi comandi. Gli altri giocatori possono essere in rete.

**Leggi prima:** `Renderer::addFrame` e `FrameOutput` (M5.1); le storie di TAA, esposizione e riflessi; `ActionMap` (M10.2); `audio::SoundPlayer::setListener` (M11.1).

**Decisioni da prendere**, con la raccomandazione:

- **Immagine:** lo stesso `Renderer` disegna più viste in un frame, ognuna con la sua storia per TAA ed esposizione. I dati uguali per tutti (mesh, materiali, lightmap, ombre che non dipendono dalla camera) si preparano una volta.
- **Divisione:** lato a lato o una sopra l'altra, la sceglie il gioco. I pixel in tutto sono quelli di uno schermo intero; la CPU invece prepara due viste, e si misura.
- **Comandi:** ogni giocatore ha la sua `ActionMap` e i suoi dispositivi. Il caso normale è una persona con tastiera e mouse e una con il gamepad, o due gamepad.
- **Audio:** ogni suono si sente dal giocatore più vicino, senza suonare due volte.

**Lavoro**

- [ ] Più viste in `render`; culling e portali per vista.
- [ ] Dispositivi assegnati ai giocatori; ascoltatori multipli.
- [ ] `--split side|stacked` nella sandbox; il caso nel test delle prestazioni e in quello delle immagini.

**Test:** ogni metà è uguale, bit per bit o entro il limite dei test a immagini, allo stesso punto di vista disegnato da solo a quella dimensione.

**Fatto quando:** due persone giocano nella stanza sullo stesso schermo, con il costo misurato su questa Radeon.

**Documenti:** schede `render.md`, `game.md`, `audio.md`, `sandbox.md`.

**Commit:** `MR.6: schermo diviso`

### MR.7 · Pronti per i negozi, e chiusura della tappa

**Stato:** da fare

**Obiettivo.** Un'interfaccia nostra per ciò che i negozi danno a una partita: chi è il giocatore, creare una partita e invitare gli amici, collegarsi senza aprire porte. Il gioco scrive una volta sola, e aggiungere un negozio vuol dire scrivere un modulo.

**Leggi prima:** MR.1, MR.2; M37.1, che aggiunge alla stessa interfaccia obiettivi e salvataggi nel cloud; la decisione D21.

**Che cosa si sa dei negozi** (ricerca del 2 gennaio 2027, da ricontrollare con l'SDK in mano):

| Servizio | Che cosa offre | Attenzione |
| --- | --- | --- |
| Steam | Partite con inviti e collegamento attraverso i server di Valve. L'interfaccia di rete è la stessa di GameNetworkingSockets, quindi il nostro trasporto si riusa quasi tutto ([fonte](https://partner.steamgames.com/doc/features/multiplayer/steamdatagramrelay)) | Serve un account da sviluppatore. L'SDK non può stare nel repository |
| Epic Online Services | Partite, collegamento diretto e, quando non riesce, attraverso i loro server. È gratuito e vale per giochi venduti in qualsiasi negozio, quindi può unire chi ha comprato in negozi diversi ([fonte](https://onlineservices.epicgames.com/multiplayer)) | La licenza lo permette solo dentro un videogioco, distribuito insieme a lui ([fonte](https://onlineservices.epicgames.com/services/terms/agreements)) |
| GOG Galaxy | Partite, inviti e messaggi tra giocatori ([fonte](https://docs.gog.com/sdk-multiplayer/)) | Non ho trovato conferma ufficiale di una versione per Linux: va chiesto a GOG |

**Decisioni da prendere**, con la raccomandazione:

- **Dove stanno i moduli dei negozi:** fuori dal repository, spenti di partenza, come dice la raccomandazione di D21. Qui nascono l'interfaccia e un servizio finto, che i test usano al posto di uno vero. I moduli veri arrivano in M37, o prima se il progetto ottiene gli accessi.
- **Un servizio nostro con il codice per entrare** è una versione in più della stessa interfaccia, il giorno in cui ci sono i server.

**Lavoro**

- [ ] `net::OnlineService`: identità, partite, inviti, amici; la versione di partenza, che è la rete locale con l'indirizzo IP; quella finta per i test.
- [ ] Una scena di prova per la coop: quattro pillole, casse da spingere insieme, una porta che chiede due giocatori.
- [ ] Uno script che lancia quattro sandbox con una rete cattiva e controlla che finiscano nello stesso stato.
- [ ] Misure della tappa, schede, "Stato" in ARCHITECTURE.md.

**Test:** il servizio finto fa tutto il giro: invito, ingresso, uscita, servizio che non risponde.

**Fatto quando:** il criterio della tappa vale con quattro processi e la rete simulata su un computer solo, e con due computer veri.

**Documenti:** scheda `net.md` con una guida: come rendere coop un gioco, e come si scrive il modulo di un negozio.

**Commit:** `MR.7: pronti per i negozi, e chiusura della tappa`

## M20 · Entità, eventi e gameplay ricaricabile *(proposta)*

Criterio: un piccolo livello usa entità, eventi e trigger scritti in una libreria di gameplay, che si ricompila e si ricarica senza chiudere il gioco.

Decisioni, prese il 1º gennaio 2027:

- **Multiplayer (D3):** tutto ciò che nasce qui vale anche in rete, per la coop tra 4 persone. Chi ospita decide che cosa è vero; chi gioca da solo passa dalla stessa strada. La rete è quella della tappa MR, che viene prima: gli eventi di M20.2 viaggiano sui suoi, e i componenti si condividono dichiarandolo.
- **Linguaggio (D14):** C++ che si ricarica. Il *visual scripting* arriva in M29.4, e gli eventi e i componenti di M20 nascono descritti dalla reflection, perché i nodi li possano usare.
- **Sistemi di base:** salute e danni, inventario, obiettivi e missioni, torcia e luci portatili, fatti per essere estesi da altri. Da approfondire il modello: attributi, effetti che durano nel tempo (stordimento, veleno, lentezza, fuoco) ed etichette, sull'esempio del Gameplay Ability System di Unreal.
- **Il gioco a cui si punta (D2):** infiltrazione sul modello di MGS5, e scontri in cui l'ambiente è un'arma. Per mostrarlo bastano pillole: niente asset né animazioni da scaricare.

- **Modding (D24, 2 gennaio 2027):** non è una priorità. Basta non chiudergli la strada: contenuti in file, trovati per GUID, e tipi descritti dalla reflection. Niente lavoro apposta.
- **Coop locale (2 gennaio 2027):** schermo diviso e rete locale, tutti e due. Un processo può quindi avere più giocatori, ognuno con la sua camera, i suoi comandi e la sua parte di schermo: entità, input e salvataggi di M20 non danno per scontato che il giocatore sia uno.

D4 è decisa dal 16 dicembre 2026: un ECS nostro, che nasce in M10.1. Dipendenze: nessuna.

### M20.1 · Entità di gioco e prefab

- **Obiettivo:** i componenti di gioco dell'ECS di M10.1 descritti dalla reflection (M12.1), così si salvano, si modificano nell'editor e si copiano; prefab, cioè gruppi di entità riusabili con le loro modifiche.
- **Lavoro:** componenti di base completi (mesh, corpo fisico, emettitore audio, luce, trigger); prefab con override; riferimenti tra entità che sopravvivono a salvataggio e caricamento.
- **Fatto quando:** un livello di prova usa prefab con override; un test crea e distrugge migliaia di entità da prefab senza allocazioni nel frame (M7.4).

### M20.2 · Stati di gioco, eventi e trigger

- **Obiettivo:** il ciclo di una partita (avvio, menu, caricamento, gioco, pausa), eventi tipizzati tra i sistemi, volumi trigger, interazioni.
- **Lavoro:** macchina a stati del gioco; bus di eventi consegnati al passo fisso; trigger con i sensori di Jolt; interazioni (usare, raccogliere, aprire); salute e danni, inventario, obiettivi, torcia.
- **Fatto quando:** in un livello di prova un interruttore apre una porta e un oggetto raccolto finisce nell'inventario; il bus degli eventi ha i suoi test.

### M20.3 · Gameplay in C++ ricaricabile

- **Obiettivo:** il codice di gioco sta in una libreria dinamica caricata con `SDL_LoadObject`, dietro un'API di `platform`. Si ricompila e si ricarica mentre il gioco gira; lo stato resta nella memoria dell'engine.
- **Lavoro:** API tra engine e libreria, con una versione; ricarica guidata dal file watcher (M8.6); buffer degli input e opzioni "tieni premuto" o "premi una volta".
- **Fatto quando:** cambiare una regola e ricompilare la applica in pochi secondi, senza riavviare; una modifica alla disposizione dei dati chiede il riavvio con un messaggio chiaro.

## M21 · Camera di gioco, salvataggi e streaming per celle *(proposta)*

Criterio: si attraversa senza schermate di caricamento un livello più grande della memoria della 610M, e la partita si salva e si riprende.

Decisioni, prese il 1º gennaio 2027:

- **Spazi:** basi al chiuso con cortili e piccole zone aperte. Celle, lightmap e sonde restano; si aggiungono il sole, il cielo e le loro ombre, in una sotto-tappa da pianificare.
- **Salvataggi:** automatici nei punti scelti dal livello e a mano con più slot. L'engine offre tutti e due, chi fa il gioco sceglie. In rete salva chi ospita.
- **Camera (D2):** sopra la spalla, come in MGS5, e in prima persona per mirare; il gioco sceglie.

Dipendenze: nessuna.

### M21.1 · Camera di gioco

- **Obiettivo:** la camera del gioco secondo D2, con collisione con i muri (sweep di Jolt), transizioni, scuotimento che si può spegnere, campo visivo regolabile.
- **Fatto quando:** un test verifica che la camera non attraversa i muri; le opzioni sono nelle impostazioni.

### M21.2 · Salvataggi

- **Obiettivo:** salvataggi con versione e migrazione (M12.2), scrittura atomica (M8.1), checksum xxHash, compressione zstd, più slot e salvataggio automatico.
- **Fatto quando:** un salvataggio della versione precedente si carica; un file corrotto si riconosce senza crash; un processo ucciso durante la scrittura lascia intatto il salvataggio precedente.

### M21.3 · Streaming per celle

- **Obiettivo:** le celle vicine si caricano dai pacchetti ordinati per cella (M8.4), le lontane si scaricano, con un budget di memoria e di MB per frame.
- **Fatto quando:** con il budget simulato della 610M, un livello generato più grande della memoria si attraversa senza pause oltre una soglia, misurate dal test `perf` (M19.1).

## M22 · Interfaccia di gioco, testo e localizzazione *(proposta)*

Criterio: menu principale, pausa e opzioni, usabili con mouse, tastiera e gamepad, in due lingue, leggibili a 1280 × 800.

Decisioni prima della tappa: D15, D16. Dipendenze: Clay o RmlUi (D15); msdf-atlas-gen e msdfgen nel cooker.

### M22.1 · Modulo ui

- **Obiettivo:** modulo `ui`, che disegna attraverso un pass di `render` con la libreria scelta in D15; navigazione con il gamepad.
- **Fatto quando:** una schermata di prova si usa con mouse e gamepad; il costo del pass "UI" è nel pannello.

### M22.2 · Testo MSDF

- **Obiettivo:** font cotti in atlanti MSDF dal cooker; testo nitido a ogni dimensione, con la crenatura; struttura pronta per i font di riserva.
- **Fatto quando:** test a immagini (M19.2) del testo a più dimensioni.

### M22.3 · Localizzazione

- **Obiettivo:** stringhe in tabelle con chiave, mai nel codice; scambio con i traduttori in PO o XLIFF; tabella binaria cotta; plurali secondo CLDR per le lingue di D16; cambio di lingua durante il gioco.
- **Fatto quando:** il gioco gira in italiano e in inglese; una chiave mancante si vede nel log e, nelle build di sviluppo, a schermo.

### M22.4 · Menu, rimappatura e accessibilità di base

- **Obiettivo:** menu principale, pausa e opzioni; rimappatura completa salvata con le impostazioni; icone dei tasti secondo l'ultimo dispositivo usato; sottotitoli con dimensione e sfondo; campo visivo; interruttori per lo scuotimento della camera e per gli effetti che arriveranno; interfaccia scalabile.
- **Fatto quando:** ogni azione si rimappa su tastiera e gamepad; la parte di base della lista di accessibilità del documento sui sottosistemi (§5.11) è verificata.

## M23 · Audio delle stanze *(proposta)*

Criterio: passando da una stanza all'altra cambia il riverbero, i muri attutiscono i suoni e quelli delle stanze vicine arrivano dai portali.

Decisioni: nessuna nuova (D9 è presa in M11). Dipendenze: nessuna.

### M23.1 · Riverbero per cella

- **Obiettivo:** parametri del riverbero calcolati dal cooker per ogni cella (volume, materiali, tempo di decadimento), con un passaggio morbido attraverso i portali.
- **Fatto quando:** il tempo di decadimento misurato sull'uscita del mixer è quello atteso; il costo resta nel budget dell'audio.

### M23.2 · Occlusione e propagazione attraverso i portali

- **Obiettivo:** i muri attutiscono, con raycast di Jolt distribuiti su più frame; il suono di una stanza vicina arriva dalla direzione del portale, attenuato dal percorso nel grafo delle celle; una porta chiusa isola.
- **Fatto quando:** in un livello generato, una sorgente dietro un muro è più bassa e filtrata; con la porta aperta arriva dal portale.

### M23.3 · Snapshot di mix e ducking

- **Obiettivo:** stati del mix (pausa, ferito, menu) con transizioni; musica abbassata sotto i dialoghi.
- **Fatto quando:** i test sui livelli dei bus durante le transizioni passano.

## M24 · Culling sulla GPU e meshlet *(proposta, fase 2 del renderer)*

Criterio: istanze e gruppi di triangoli (meshlet) si scartano sulla GPU, con il frustum, i coni delle normali e l'occlusione. La CPU prepara un livello intero in un tempo che non cresce con il numero degli oggetti.

Decisioni: le mesh shader restano escluse, perché le GTX 10 non le hanno. Dipendenze: nessuna (meshoptimizer arriva in M8).

### M24.1 · Meshlet nel cooker

- **Obiettivo:** meshoptimizer divide le mesh in meshlet (per esempio 64 vertici e 124 triangoli), ciascuno con il suo volume e il cono delle normali.
- **Fatto quando:** ogni triangolo sta in un solo meshlet e ogni cono contiene le normali dei suoi triangoli.

### M24.2 · Culling sulla GPU e disegni indiretti

- **Obiettivo:** un compute shader scarta istanze e meshlet: frustum, cono, occlusione con la piramide della profondità, in due passaggi. Poi scrive i comandi per `vkCmdDrawIndexedIndirectCount`. Anche l'ombra lo usa.
- **Fatto quando:** l'immagine è la stessa del culling sulla CPU (test a immagini); gli oggetti dietro un muro non si disegnano (contatori nel pannello).

### M24.3 · Misure e confronto

- **Obiettivo:** confronto con il culling sulla CPU e con i portali (M6.1, M9.2), nella stanza e nel livello grande, sulle due macchine.
- **Fatto quando:** le misure sono in ARCHITECTURE.md §9, e ogni preset usa la strada più economica per la sua GPU.

## M25 · Robustezza e chiusura della v0.5 *(proposta)*

Criterio: i caricatori resistono ai file malformati, un crash lascia un report utile, e una piccola sezione giocabile mette insieme tutto ciò che c'è.

Decisioni prima della tappa: D18 (crash report) se ci sono tester esterni; D21 (SDK proprietari). Dipendenze: AFL++ (strumento, non entra nel gioco); sentry-native solo con D18.

### M25.1 · Fuzzing dei caricatori

- **Obiettivo:** AFL++ su import glTF, pacchetti, livelli, salvataggi, impostazioni e KTX2; ogni caso che trova un bug diventa un test.
- **Fatto quando:** qualche ora di fuzzing per caricatore senza crash, con i casi trovati nei test.

### M25.2 · Crash report, numero di build e simboli

- **Obiettivo:** numero di build nell'eseguibile; simboli conservati per ogni build distribuita; crash report con sentry-native e consenso esplicito al primo avvio (D18), oppure solo file locali.
- **Fatto quando:** un crash provocato produce un report con la stack trace leggibile.

### M25.3 · Sezione giocabile e v0.5

- **Obiettivo:** un piccolo livello di più stanze, giocabile dall'inizio alla fine secondo D2, con entità, eventi, salvataggi, menu, audio delle stanze e culling sulla GPU.
- **Fatto quando:** si gioca dall'inizio alla fine sulle due macchine dentro i budget di D20; unione a `main` e tag `v0.5.0` da chiedere.

**Release v0.6 · Personaggi:** tappe da M26 a M29.

## M26 · Animazione: scheletri, clip e skinning *(proposta)*

Criterio: un personaggio animato cammina nella stanza. Le pose si calcolano nei job, lo skinning sulla GPU.

Decisioni prima della tappa: D2 (quanto si vede del personaggio). Dipendenze: ozz-animation.

### M26.1 · Modulo anim e import nel cooker

- **Obiettivo:** modulo `anim` con ozz-animation; il cooker importa scheletri, skin e clip dal glTF con i costruttori offline di ozz.
- **Fatto quando:** una clip importata, campionata, coincide con le pose del glTF entro una tolleranza.

### M26.2 · Campionamento e fusione nei job

- **Obiettivo:** campionamento e fusione delle clip nel job system; i personaggi lontani si aggiornano meno spesso, quelli fuori dalle celle visibili per niente.
- **Fatto quando:** 100 personaggi animati restano nel budget di D20 (1,5 ms sulla Ryzen 7 2700, 3 ms sulla 7520U).

### M26.3 · Skinning e morph target in compute

- **Obiettivo:** un pass compute scrive una volta per frame i vertici deformati. Li usano il pass "GBuffer", l'ombra e la velocity, con le posizioni del frame prima. Morph target per volti ed espressioni.
- **Fatto quando:** i vertici deformati sulla GPU coincidono con lo skinning calcolato sulla CPU; il costo è nel pannello.

## M27 · Grafo di animazione, IK e ragdoll *(proposta)*

Criterio: il personaggio passa tra camminata, corsa e salto con fusioni morbide, poggia i piedi sui gradini e cade come un ragdoll.

Dipendenze: imgui-node-editor o imnodes, per l'editor del grafo.

### M27.1 · Grafo di animazione

- **Obiettivo:** macchina a stati, blend space 1D e 2D, livelli additivi, maschere per parti del corpo, root motion; editor a nodi del grafo.
- **Fatto quando:** le transizioni hanno durata e pesi attesi nei test; il grafo si modifica nell'editor e si ricarica.

### M27.2 · IK ed eventi di animazione

- **Obiettivo:** IK a due ossa per i piedi, con i raycast di Jolt, e IK di mira; eventi nelle clip (passi, suoni, finestre di danno) che arrivano a `game` e all'audio.
- **Fatto quando:** sulle scale i piedi poggiano sui gradini; i passi suonano al momento giusto.

### M27.3 · Ragdoll, oggetti da lanciare e vibrazione

- **Obiettivo:** ragdoll di Jolt costruito dallo scheletro, con un passaggio morbido tra animazione e ragdoll; oggetti da raccogliere e lanciare; vibrazione e grilletti adattivi pilotati dagli eventi.
- **Fatto quando:** il ragdoll resta stabile per N secondi in un test; la vibrazione è provata con un gamepad vero.

## M28 · Ombre in cache, ombre di contatto e subsurface scattering *(proposta, fase 2 del renderer)*

Criterio: più luci con l'ombra stanno nel budget grazie alla cache; i dettagli piccoli e i personaggi hanno ombre di contatto; la pelle ha il suo scattering.

### M28.1 · Ombre in cache

- **Obiettivo:** atlante delle ombre. La parte statica si ridisegna solo quando cambia la luce o la geometria statica, gli oggetti mobili si aggiungono a ogni frame. Ombre delle luci puntiformi; budget per preset.
- **Fatto quando:** 8 luci con l'ombra nella stanza costano meno di un'ombra sola ridisegnata a ogni frame.

### M28.2 · Ombre di contatto

- **Obiettivo:** un breve tracciamento nello spazio dello schermo verso la luce, per le ombre piccole che la shadow map perde.
- **Fatto quando:** costo e interruttore nel pannello; test a immagini.

### M28.3 · Subsurface scattering

- **Obiettivo:** scattering separabile nello spazio dello schermo (Jimenez 2015) per i materiali con il flag della pelle, con il profilo nel materiale.
- **Fatto quando:** costo zero quando nessun pixel lo usa; test a immagini.

## M29 · Editor completo *(proposta)*

Criterio: un livello si costruisce tutto nell'editor, con prefab, celle e portali, zone audio, volumi di nebbia e un browser degli asset.

### M29.1 · Prefab

- **Obiettivo:** prefab annidati, costruiti e modificati nell'editor, sopra i prefab di M20.1 e il nostro ECS (D4, decisa il 16 dicembre 2026).
- **Fatto quando:** cambiare un prefab aggiorna le sue istanze, tranne le proprietà sovrascritte.

### M29.2 · Celle, portali, zone audio e volumi

- **Obiettivo:** celle e portali si disegnano nell'editor invece di nominarli in Blender; zone audio e volumi di nebbia (M33.1).
- **Fatto quando:** il livello di M9 si ricostruisce nell'editor con lo stesso grafo delle celle.

### M29.3 · Browser degli asset

- **Obiettivo:** elenco dal database degli asset, anteprime disegnate dal renderer, trascinamento nella scena, reimport.
- **Fatto quando:** le anteprime si generano in background, e l'editor resta sopra i 60 fps sulla RTX 4060.

### M29.4 · Visual scripting

- **Obiettivo:** chi disegna i livelli costruisce le regole collegando nodi, senza scrivere C++, come con i Blueprint di Unreal (D14, 1º gennaio 2027). I nodi sono gli eventi, i componenti e le funzioni di M20 descritti dalla reflection (M12.1); la finestra a nodi è quella di M27.
- **Da decidere:** se i grafi si interpretano o diventano C++ ricaricabile, e come si comportano in rete.
- **Fatto quando:** l'interruttore che apre la porta di M20.2 si rifà con soli nodi, e funziona anche in coop.

**Release v0.7 · Intelligenza artificiale:** tappe da M30 a M32.

## M30 · Navigazione *(proposta)*

Criterio: i personaggi trovano la strada nel livello, anche quando una porta si apre o si chiude.

Dipendenze: Recast e Detour.

### M30.1 · Modulo nav e navmesh cotta

- **Obiettivo:** modulo `nav`; navmesh a tile cotta nel cooker, con i tile costruiti in parallelo nel job system e raggruppati per cella.
- **Fatto quando:** le navmesh della stanza e del livello di M9 si cuociono, con il tempo misurato.

### M30.2 · Percorsi, porte e gruppi

- **Obiettivo:** ricerca dei percorsi e movimento lungo il percorso; porte e ostacoli mobili con DetourTileCache, che ricostruisce solo i tile toccati; DetourCrowd se ci sono gruppi.
- **Fatto quando:** un test trova un percorso attraverso due stanze, e un altro quando la porta si chiude.

### M30.3 · Debug e misure

- **Obiettivo:** disegno di navmesh, percorsi e agenti; costi misurati sulla 7520U.
- **Fatto quando:** i costi stanno nel budget dell'IA di D20 (1 ms sulla Ryzen 7 2700, 2 ms sulla 7520U).

## M31 · Percezione, comportamenti e coperture *(proposta)*

Criterio: un nemico vede il giocatore solo se illuminato e in vista, sente i suoi passi, lo cerca dove l'ha visto l'ultima volta e usa le coperture.

Dipendenze: l'editor a nodi di M27; Steam Audio solo se M31.4 lo giustifica.

### M31.1 · Percezione

- **Obiettivo:** coni visivi con raycast distribuiti su più frame; livello di luce del giocatore letto dalle sonde (M15.1); udito dagli eventi audio, perché ogni suono importante è anche uno stimolo; memoria dell'ultima posizione nota.
- **Fatto quando:** nei test, al buio il giocatore non è visto oltre una distanza; un passo rumoroso si sente attraverso un portale aperto ma non attraverso un muro.

### M31.2 · Decisioni

- **Obiettivo:** un behavior tree piccolo scritto da noi, oppure una utility AI (da decidere); editor a nodi; debug visivo di stato e percezione; aggiornamento meno frequente lontano dal giocatore.
- **Fatto quando:** pattuglia, allarme e ricerca funzionano e si modificano nell'editor.

### M31.3 · Coperture, smart object e query sull'ambiente

- **Obiettivo:** punti di copertura cotti o messi nell'editor; smart object (porte, finestre, interruttori); query come "un punto coperto, vicino, con vista sul giocatore".
- **Fatto quando:** i test delle query passano su un livello generato.

### M31.4 · Steam Audio (facoltativo)

- **Obiettivo:** misurare Steam Audio (HRTF, occlusione, riverbero precalcolato) sulla 7520U, e integrarlo solo se resta nel budget dell'audio (D9, strada B2).
- **Fatto quando:** misura e decisione sono in ARCHITECTURE.md §8.

## M32 · GTAO completo, SSR e luci ad area *(proposta, fase 2 del renderer)*

Criterio: occlusione ambientale completa, riflessi nello spazio dello schermo e luci ad area, ciascuno con un costo per preset e un interruttore.

### M32.1 · GTAO completo

- **Obiettivo:** il GTAO di M5.3 si completa: il rumore cambia a ogni frame e la TAA lo accumula; le *bent normal* orientano verso la parte libera dell'emisfero la luce letta da lightmap e sonde; l'occlusione speculare a coni (Jimenez 2016) prende il posto della formula di Lagarde; una piramide della profondità serve ai raggi più lunghi.
- **Fatto quando:** costo per preset; test a immagini.

### M32.2 · SSR stocastico

- **Obiettivo:** riflessi tracciati sulla piramide della profondità, con raggi distribuiti secondo la rugosità (Stachowiak 2015) e filtrati nel tempo; le sonde di riflessione dove il raggio esce dallo schermo.
- **Fatto quando:** costo per preset; nessun salto visibile tra SSR e sonde.

### M32.3 · Luci ad area

- **Obiettivo:** luci rettangolari e a disco con i *linearly transformed cosines* (Heitz 2016), per lampade e finestre; ombre approssimate.
- **Fatto quando:** il risultato coincide con l'integrazione numerica sulla CPU entro una tolleranza; il costo per luce è misurato.

**Release v0.8 · Narrazione:** tappe da M33 a M35.

## M33 · Nebbia volumetrica e post-processing, chiusura della fase 2 *(proposta)*

Criterio, cioè quello della fase 2: un livello intero a 1440p nativi sta nel budget, con ogni pass misurato.

### M33.1 · Nebbia volumetrica

- **Obiettivo:** nebbia nei froxel della griglia di M9.3 (Hillaire 2015), illuminata dalle luci con le loro ombre, con volumi di nebbia (M29.2) e riproiezione nel tempo.
- **Fatto quando:** costo per preset; spenta nel preset Basso.

### M33.2 · Post-processing

- **Obiettivo:** bloom, profondità di campo con bokeh (serve alle cinematiche), motion blur, aberrazione cromatica, grana, color grading con una LUT, vignettatura. Gli effetti che disturbano si spengono anche dalle opzioni di accessibilità.
- **Fatto quando:** ogni effetto ha costo e interruttore; test a immagini.

### M33.3 · Chiusura della fase 2

- **Obiettivo:** test `perf` di un livello intero a 1440p nativi sulla RTX 4060; ottimizzazioni guidate da Tracy se servono.
- **Fatto quando:** il criterio della fase 2 è scritto con le misure in ARCHITECTURE.md §9.

## M34 · Sequencer e cinematiche *(proposta)*

Criterio: una cinematica di un minuto, con camera, animazioni, audio, sottotitoli e profondità di campo, gira nel renderer del gioco e si modifica nell'editor.

### M34.1 · Timeline

- **Obiettivo:** tracce di camera, animazione, audio, eventi, sottotitoli e parametri del renderer (profondità di campo, esposizione), descritte dalla reflection e riprodotte nel gioco.
- **Fatto quando:** la riproduzione a tempo fisso dà gli stessi valori agli stessi istanti.

### M34.2 · Editor della timeline

- **Obiettivo:** pannello della timeline in `kay-editor`, con anteprima e scorrimento.
- **Fatto quando:** la cinematica di prova si costruisce tutta nell'editor.

## M35 · Dialoghi, musica adattiva, lip-sync e video *(proposta)*

Criterio: un dialogo con scelte, voci, sottotitoli e labiale, con la musica che segue la scena.

Decisioni prima della tappa: formato dei dialoghi (ink con inkcpp, oppure un formato nostro); video sì o no. Dipendenze: inkcpp se scelto; Rhubarb Lip Sync (strumento); dav1d o pl_mpeg solo se servono video.

### M35.1 · Dialoghi

- **Obiettivo:** alberi di dialogo con condizioni, collegati a voci, sottotitoli localizzati e sincronizzati, camera.
- **Fatto quando:** un dialogo con scelte si gioca in due lingue.

### M35.2 · Lip-sync e musica adattiva

- **Obiettivo:** lip-sync calcolato offline con Rhubarb (visemi verso i morph target di M26.3); musica a strati, con transizioni a tempo e stacchi.
- **Fatto quando:** le transizioni cadono a tempo nei test; il labiale segue una voce di prova.

### M35.3 · Video (solo se servono)

- **Obiettivo:** video AV1 con dav1d, oppure MPEG-1 con pl_mpeg se deve costare pochissimo; audio sincronizzato attraverso miniaudio.
- **Fatto quando:** un video di prova resta sincronizzato sulla 610M.

**Release v1.0 · Pubblicazione:** tappe da M36 a M39.

## M36 · Particelle GPU e rifiniture del renderer *(proposta, fase 3 del renderer)*

Criterio: effetti di particelle sulla GPU e rifiniture visive, ognuno con costo e interruttore.

### M36.1 · Particelle GPU

- **Obiettivo:** simulazione in compute, emettitori, ordinamento con i trasparenti (M9.4), luce dalle liste dei cluster, particelle morbide, collisioni con la profondità; editor degli emettitori.
- **Fatto quando:** costo per preset con un numero fissato di particelle; test a immagini.

### M36.2 · Rifiniture

- **Obiettivo:** lens flare e i ritocchi emersi dalle misure. Virtual texturing e ray tracing restano facoltativi e fuori dalla v1.0.
- **Fatto quando:** ogni effetto ha costo e interruttore.

## M37 · Servizi di piattaforma e distribuzione *(proposta)*

Criterio: il gioco si installa e parte su una macchina pulita di ogni piattaforma, dentro e fuori da Steam.

Decisioni prima della tappa: D21 e i canali di distribuzione. Dipendenze: Steamworks come modulo facoltativo fuori dal repository.

### M37.1 · Interfaccia di piattaforma

- **Obiettivo:** l'interfaccia di MR.7 (`net::OnlineService`) si allarga a obiettivi, salvataggi nel cloud e presenza, con un'implementazione vuota di default. Arrivano qui i moduli veri di Steam, Epic e GOG, se il progetto non ne ha avuto bisogno prima. Steamworks e Steam Input sono un modulo facoltativo, che chi compila scarica a parte.
- **Fatto quando:** la build senza SDK funziona; con l'SDK gli obiettivi si sbloccano.

### M37.2 · Distribuzione e risparmio energetico

- **Obiettivo:** pacchetti per Steam (Steam Linux Runtime) e fuori da Steam (AppImage o Flatpak, archivio o installer per Windows); elenco delle licenze controllato a mano; limite agli fps più basso a batteria (`SDL_GetPowerInfo`).
- **Fatto quando:** ogni pacchetto parte su una macchina pulita.

## M38 · Localizzazione dei contenuti e accessibilità completa *(proposta)*

Criterio: tutte le lingue previste sono complete, e la lista dell'accessibilità è verificata.

Dipendenze: FreeType, HarfBuzz e SheenBidi solo se D16 comprende scritture non latine.

### M38.1 · Localizzazione dei contenuti

- **Obiettivo:** flusso di lavoro con i traduttori; font di riserva per gli alfabeti previsti; testo che si adatta allo spazio; voci e sottotitoli separati per lingua.
- **Fatto quando:** ogni schermata è stata riletta in ogni lingua di D16.

### M38.2 · Accessibilità completa

- **Obiettivo:** modalità per daltonici, didascalie dei suoni, sottotitoli completi, difficoltà e assistenze, tutti gli interruttori della lista del documento sui sottosistemi (§5.11).
- **Fatto quando:** la lista è verificata a mano e scritta nel repository.

## M39 · Verifica su tutte le piattaforme e v1.0 *(proposta)*

Criterio, cioè quello della fase 3: prestazioni verificate su tutte le piattaforme.

### M39.1 · Verifica delle prestazioni

- **Obiettivo:** test `perf` e a immagini su Linux, Windows, Steam Deck, Radeon 610M e una GTX 10 con il driver R580.
- **Fatto quando:** ogni piattaforma rispetta il suo obiettivo con il preset scelto in automatico.

### M39.2 · Release candidate e v1.0

- **Obiettivo:** lista di controllo della release (crash report, licenze, simboli, compatibilità di salvataggi e impostazioni) e correzione dei bug bloccanti.
- **Fatto quando:** la lista è completa; unione a `main` e tag `v1.0.0` da chiedere.

---


## Fuori dalle tappe

Lavori che non appartengono a una tappa: si fanno quando servono, o tra una tappa e l'altra. Log su file, Tracy, LTO, la build x86-64-v3 e il caricamento asincrono, che stavano qui, ora hanno una sotto-tappa: M6.7, M7.3 e M8.5. Il port Windows è diventato la tappa M18.

| Lavoro | Perché | Note |
| --- | --- | --- |
| CI su GitHub Actions | Con più persone, "i test passano" deve valere per tutti, non solo in locale | *Scartata il 1º gennaio 2027:* i test girano solo sui PC del progetto. Se si cambia idea: Linux, build e ctest con llvmpipe e validation in un container Fedora; Windows, solo compilazione con MSVC |
| Pull request e CI | Il codice entra in `main` solo con la CI verde | Oggi ogni tappa ha il suo branch (`m2`, `m3`, ...), unito a `main` a tappa chiusa, senza pull request né CI |
| CONTRIBUTING.md | Le regole di lavoro oggi stanno in CLAUDE.md, scritto per Claude | Preparazione della macchina, definizione di "fatto", aggiornamento di §9 e delle schede, stile dei commit |
| Equivalenti AMD e Intel delle GTX 10 | La tabella dei requisiti minimi oggi nomina solo NVIDIA e la 610M | |
| Niente disegno a finestra nascosta | Risparmia GPU e batteria | `SDL_EVENT_WINDOW_OCCLUDED`; vedi ARCHITECTURE.md §9 |
| Fence di presentazione | Ricostruire la swapchain senza fermare la GPU | `VK_KHR_swapchain_maintenance1`; verificare che esista nel driver R580 |
| Scrittura diretta nella memoria video con la Resizable BAR | Più veloce dove c'è | Solo come ottimizzazione misurata, mai come requisito |
| Note delle tappe chiuse in un file a parte | TODO.md supera le 5500 righe: circa 1400 sono piano e note di M2–M4, circa 1550 il piano di M12–M39 | Solo se diventa scomodo: chi riprende legge la sotto-tappa in corso, non il file intero |

## Dopo le tappe

Lavori chiesti dal progetto il 1º gennaio 2027, da fare quando le tappe del piano sono finite. Ognuno si pianifica quando arriva il suo momento.

| Lavoro | Che cosa | Note |
| --- | --- | --- |
| Trasporto di rete nostro | Una versione di `net::Transport` scritta da noi su una libreria più piccola, al posto di GameNetworkingSockets | Solo se serve qualcosa di fatto apposta (2 gennaio 2027) |
| SMAA nostro | Una versione scritta da noi al posto del codice di riferimento di M16.2 | Il confronto è con quello: la stessa qualità, a un costo uguale o minore |
| Ottimizzazione degli antialiasing | Un lavoro a fondo su tutti, **tranne la TAA**: MSAA, FXAA, SMAA, SSAA | Con le misure sulle macchine vere, prima e dopo |
| Documentazione per chi comincia | Una cartella in `Docs/` che spiega come funziona l'engine anche a chi non ne ha mai usato uno, piena di esempi di codice, con stanze d'esempio che mostrano ogni parte | Le schede di `Docs/Moduli/` restano, per chi lo conosce già |
| Infiltrazione e scontri con l'ambiente | Approfondire il gioco a cui si punta: trappole, nemici spinti dove serve, stati come stordito, avvelenato, rallentato, in fiamme | Parte dai sistemi di M20 e dall'IA di M31 |
| Esterni | Vegetazione, e luce calcolata in tempo reale | Un cambio importante per il renderer, che oggi è pensato per gli interni |
