# KayEngine: istruzioni per Claude

Engine C++20/Vulkan per giochi al chiuso. Le decisioni, lo stato e le tappe sono in [ARCHITECTURE.md](ARCHITECTURE.md): leggilo prima di lavorare e aggiorna la sezione "Stato" a fine sessione.

## Comandi

```sh
cmake --workflow --preset debug          # configura, compila e lancia i test (anche: profile, release)
cmake --build --preset debug             # solo compilazione
ctest --preset debug                     # solo test
./build/debug/bin/kay-sandbox            # esegue la sandbox (--frames N per uscire da sola)
clang-format -i <file>                   # formattazione (.clang-format nella radice)
```

- `slangc` (versione fissata in `cmake/KayShaders.cmake`) è cercato anche in `~/.local/opt/slang/bin`.
- La stanza di prova non è nel repository: `cmake -P content/scenes/download.cmake` la scarica in `content/scenes/` (fonte, licenza e contenuto nel README della cartella), poi la build la copia in `bin/content/scenes/`: `./build/release/bin/kay-sandbox --scene shapespark-example-room.glb`.
- Sulle macchine con poca RAM (per esempio la macchina con la Radeon 610M, 7 GB) compila con `--parallel 2`; sul desktop con la RTX 4060 non serve. Le macchine sono descritte in ARCHITECTURE.md §5.
- Se i test di `rhi` falliscono con messaggi `Vulkan loader:` e non `Vulkan validation:`, guarda "Problemi noti" in ARCHITECTURE.md §9: di solito è un problema dell'ambiente. Su una macchina senza GPU o in un container serve `export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json`.
- Gli shader compilati finiscono in `build/<preset>/bin/shaders/`. Ogni modifica a uno shader viene validata con `spirv-val`.
- La sandbox accetta anche `--no-vsync`, `--fps-limit N|display` (limite agli fps: N da 10 a 1000, o la frequenza del monitor), `--no-interface` (pannello di debug nascosto, come con F1: serve a misurarne il costo), `--resolution PERCENT` (immagine 3D a una frazione della finestra, da 25 a 100), `--scene FILE` (una scena glTF, per percorso o per nome in `bin/content/scenes/`; le luci di `<nome>.lights.gltf` accanto prendono il posto delle sue), `--scene spheres` (la griglia di sfere con rugosità e metallo variabili), `--view NAME` (un target del G-buffer, l'occlusione ambientale, la shadow map, la velocity o i bordi dell'MSAA al posto dell'immagine: `albedo`, `map-occlusion`, `ambient-occlusion`, `normal`, `roughness`, `metallic`, `depth`, `shadow-map`, `velocity`, `msaa-edges`), `--ambient-occlusion LEVEL` (la qualità dell'occlusione ambientale: `off`, `low`, `medium`, `high`, `ultra`, con `-half` in fondo per la mezza risoluzione; il default è `high-half`, e senza `-half` si calcola a piena risoluzione: serve a misurarla e a confrontarla), `--exposure auto|camera|EV` (l'esposizione: automatica, il default per un file di `--scene`, quella della camera, il default per il cubo e le sfere, o un valore fisso in EV100, da usare per confrontare due catture), `--tonemapper NAME` (la curva: `pbr-neutral`, `aces` o `none`), `--aa NAME` (l'antialiasing: `taa`, il default, `msaa` con 4 campioni, `msaa2`, `msaa4` o `msaa8`, o `none`, il frame grezzo, per confrontare le catture e misurare gli antialiasing), `--lights N` (N luci puntiformi attorno alla camera, da 1 a 64, al posto di quelle della scena, per misurare il pass "Lighting"), `--camera X,Y,Z[,YAW,PITCH]` (da dove parte la camera, in metri e gradi: il pannello e il log la mostrano in questa forma), `--camera-move X,Y,Z[,YAW]` (di quanto si sposta e gira la camera a ogni frame: con `--frames` ogni prova finisce nello stesso punto, per catture e misure con la camera in movimento), `--no-culling` (disegna anche ciò che la camera non può vedere, per misurare il frustum culling), `--debug-draw LIST` (le forme del disegno di debug sopra l'immagine: `boxes`, `culling`, `lights` o `all`, separate da virgole), `--shadow NAME` (la spot con quel nome fa ombra, ed esce con codice 1 se non c'è: per la stanza `--shadow "Ceiling spot"`), `--shadow-map SIZE` (il lato della shadow map, `512`, `1024` o `2048`, con `-single` in fondo per il filtro a un confronto: serve a misurarla), `--set NOME=VALORE` (una variabile dell'engine, per esempio `--set r.exposure.mode=camera`; si ripete, vale dopo le altre opzioni, ed esce con codice 1 se la variabile non esiste o rifiuta il valore: F2 apre la console, dove `list` le elenca), `--threads N` (i thread del job system, da 1 a 256; con 1 le immagini di una scena si decodificano in serie, per confrontare i tempi di caricamento), `--window LARGHEZZAxALTEZZA` (la dimensione della finestra: `2560x1440` per le misure sulla RTX 4060, che KWin sul desktop riduce a 2560×1366), `--capture FILE` (l'ultimo frame come lo mostra la finestra, senza l'interfaccia, in un PPM, che si guarda convertendolo con `magick FILE out.png`) e `--wait-for-profiler` (aspetta che un profiler Tracy si colleghi prima di partire, solo in `profile`) ed esce con codice 1 se la validation o il loader Vulkan hanno segnalato messaggi. `--version` scrive versione e commit della build. Il log va anche in `~/.local/share/KayEngine/KayEngine Sandbox/kay-sandbox.log`, con quello della volta prima in `kay-sandbox.log.old`. Con `--frames N` stampa anche il tempo della GPU e della CPU di ogni pass. Senza display si lancia con `SDL_VIDEO_DRIVER=offscreen`: il driver `dummy` non supporta Vulkan. F5 ricompila gli shader (`cmake --build <cartella di build> --target kay-shaders`, con la cartella che ha compilato la sandbox) e ricarica le pipeline il cui SPIR-V è cambiato.
- Tracy c'è solo nel preset `profile` (`KAY_TRACY`). Nel codice si usano le macro di `kay/core/Profile.h` (`KAY_PROFILE_ZONE("Nome")`), mai Tracy direttamente. `rhi` apre una zona della GPU per ogni timer, quindi per ogni pass. Come si prende una cattura e si controlla che CPU e GPU siano allineate è in [tools/tracy/README.md](tools/tracy/README.md). Senza Tracy nessun identificatore che diventa un simbolo può contenere "tracy" (voce di ctest `kay-tracy-symbols`). In `profile` il client di Tracy rende `dlclose` una funzione vuota: la vita del loader e delle librerie si prova in `debug` e `release`.
- I test aprono le finestre con il driver SDL `offscreen`; con `SDL_VIDEO_DRIVER=wayland` (o `x11`) girano su finestre vere. Servono un driver Vulkan (basta llvmpipe) e i validation layer: senza, la build Debug non crea il device, a meno di impostare `KAY_ALLOW_NO_VALIDATION=1`.
- Il driver NVIDIA non presenta su finestre `offscreen`: lì i test con finestra girano su llvmpipe. Per provare il ciclo dei frame sulla GPU NVIDIA usa `SDL_VIDEO_DRIVER=wayland ctest --preset debug`. Se llvmpipe è installato, ctest ripete comunque l'intera suite su llvmpipe (voce `kay-tests-llvmpipe`).
- Variabili d'ambiente di `rhi`: `KAY_GPU=<testo>` sceglie la GPU il cui nome contiene il testo (`KAY_GPU=llvmpipe`); `KAY_VRAM_BUDGET_MB=<n>` simula una GPU con n MiB di memoria video (1740 per la Radeon 610M), e superarlo fa fallire test e sandbox.
- I test trovano i loro file di prova con la macro `KAY_TEST_DATA_DIR` (la cartella `tests/`) e i loro shader, compilati da `tests/shaders/`, con `KAY_TEST_SHADER_DIR`. Le immagini di `tests/assets/data/` si rigenerano con lo script `make_test_images.py` che sta accanto, i file glTF (`scene.gltf`, `scene.bin`, `scene.glb`, `requires_draco.gltf`) con `make_test_gltf.py`. Per gli errori che un test provoca di proposito usa `kay::tests::ExpectedErrors` di `tests/ScopedLogLevel.h`, che li toglie dal log; per i file temporanei `kay::tests::ScratchDirectory` di `tests/ScratchDirectory.h`. Per contare le allocazioni di un pezzo di codice `kay::tests::AllocationCounter` di `tests/AllocationCounter.h`: il frame del `Renderer` a regime non ne fa nessuna, e `tests/render/FrameAllocationTests.cpp` lo controlla. I test di `platform::Process` lanciano `cmake -E` (macro `KAY_CMAKE_COMMAND`). Per riempire i desc nei test assegna i campi uno per uno o usa una funzione di aiuto: con GCC 16 anche un inizializzatore designato parziale dà `-Wmissing-field-initializers`.
- Alcuni casi di test cambiano l'ambiente (layer nascosti, manifest duplicati, variabili `KAY_*`): sono marcati `doctest::skip()` e ognuno ha la sua voce in `tests/CMakeLists.txt`, aggiunta con `kay_add_environment_test`. I loro nomi non devono contenere virgole, perché il filtro `--test-case` di doctest le usa come separatore.
- I programmi SDL trasformano SIGTERM in un evento di uscita e non terminano finché non leggono gli eventi: per fermare da script un test o la sandbox bloccati serve `timeout -s KILL` (o `kill -KILL`). Se con `SDL_VIDEO_DRIVER=x11` i test restano fermi in `SDL_CreateWindow` (`X11_ShowWindow`), KWin non sta mostrando le finestre X11: è un problema della sessione, vedi "Problemi noti" in ARCHITECTURE.md §9.
- Sanitizer: `cmake --preset debug -B build/asan -DKAY_SANITIZERS=ON` (ASan e UBSan), oppure `cmake --preset debug -B build/tsan -DKAY_SANITIZERS=thread` (ThreadSanitizer, per il job system; su Fedora chiede `sudo dnf install libtsan`; a mano `TSAN_OPTIONS=suppressions=$PWD/tests/tsan.supp`). Per i programmi lanciati a mano imposta `VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1` e `LSAN_OPTIONS=suppressions=$PWD/tests/lsan.supp`, altrimenti LeakSanitizer segnala perdite dei driver Mesa e NVIDIA (ctest le imposta da solo).

## Struttura e dipendenze

| Cartella | Contenuto |
| --- | --- |
| `engine/<modulo>/include/kay/<modulo>/` | header pubblici (`#include "kay/core/Log.h"`) |
| `engine/<modulo>/src/` | implementazione |
| `shaders/` | sorgenti Slang; `shaders/common/` contiene moduli importati con `import common.x;` |
| `sandbox/` | eseguibile di prova |
| `tests/` | test doctest, una cartella per modulo; i file di prova in `tests/<modulo>/data/`, gli shader dei test in `tests/shaders/` |
| `tools/` | script per chi sviluppa l'engine: `tools/tracy/` per le catture di Tracy |
| `content/` | file del gioco di prova, copiati in `bin/content/` dalla build; `content/textures/make_textures.py` rigenera le texture |
| `cmake/` | opzioni del compilatore, dipendenze, compilazione shader |

- Un modulo dipende solo da quelli precedenti nella tabella dei moduli di ARCHITECTURE.md.
- SDL si usa solo in `platform`, Vulkan solo in `rhi`. Gli header pubblici di `platform` non includono SDL.
- GLM si usa attraverso `kay::math` (`#include "kay/math/Math.h"`): le sue macro di configurazione stanno sul target `kay-glm`, quindi ogni file le vede uguali.
- `render` non conosce `scene`; `assets` non conosce la GPU. `scene` si costruisce da `assets::SceneAsset`; la copia dalla scena alla `render::RenderView` sta nella sandbox (`sandbox/src/SceneView.cpp`). I test compilano i file della sandbox, tranne `main.cpp` (`tests/sandbox/`).
- Un solo `rhi::Device` alla volta per processo, anche nei test: volk tiene i puntatori alle funzioni Vulkan in variabili globali.

## Convenzioni del codice

- C++20 senza eccezioni e senza RTTI nel codice dell'engine (i test le usano, per doctest). Usa solo chiamate della libreria standard che non lanciano eccezioni: per `std::filesystem` sempre gli overload con `std::error_code`.
- Warning trattati come errori nei preset: risolvi la causa, non nascondere il warning.
- Nomi: tipi `PascalCase`, funzioni e variabili `camelCase`, membri `m_camelCase`, costanti `kPascalCase`, macro `KAY_MAIUSCOLO`. File con il nome del tipo principale.
- Namespace: `kay` per core, `kay::<modulo>` per gli altri.
- Tipi a larghezza fissa da `kay/core/Types.h` (`u32`, `f32`, ...).
- Errori: `KAY_ASSERT` per gli errori di programmazione; `std::optional` o `bool` e un log di errore per i fallimenti recuperabili; `kay::panic` per quelli irrecuperabili.
- Niente stato globale modificabile. Due eccezioni: la configurazione del log in `Log.cpp` e il puntatore che legge il gestore dei segnali in `CrashHandler.cpp`.
- Identificatori, commenti e messaggi in inglese; documentazione in italiano.
- Ogni file sorgente inizia con `// SPDX-License-Identifier: MIT` (`#` nei file CMake).
- Shader: matrici per colonne in memoria, si scrive `mul(M, v)`; i nomi degli entry point restano nello SPIR-V.

## Come lavorare

- Il lavoro di una tappa sta sul suo branch (`m3`, `m4`, ...), pubblicato su GitHub, e arriva su `main` solo a tappa chiusa. Il progetto si porta avanti su due macchine: prima di riprendere fai `git fetch` e, se c'è un `origin/mN` più avanti di `main`, riparti da quel branch, non da `main`, il cui TODO.md può essere indietro di un'intera tappa.
- Il piano delle tappe in corso è in [TODO.md](TODO.md): riprendi dalla prima sotto-tappa non chiusa, aggiorna il suo stato e le Note di lavoro mentre procedi, e chiudila con un commit che porta il suo nome (`M2.1: ...`).
- Un compito per sessione, con un criterio di "fatto" verificabile: compila senza warning, i test passano, la sandbox gira, zero messaggi dei validation layer (test e sandbox falliscono da soli se ce ne sono).
- Ogni nuovo pass di rendering ha un costo misurato in ms e si può spegnere.
- Non aggiungere dipendenze senza chiedere.
- Ogni sotto-tappa si chiude con il suo commit e con il push sul branch della tappa, senza aspettare una richiesta, purché la build sia senza warning, i test verdi e la sandbox funzionante (richiesta del 14 dicembre 2026). Altri commit, l'unione di un branch a `main` e ogni riscrittura della storia vanno chiesti. Prima di ogni commit controlla `git status` e i file in stage.
- La cartella `Docs/` è locale e ignorata da git, tranne `Docs/Moduli/` e `Docs/ottimizzazioni.md`. In `Docs/Moduli/` c'è una scheda per modulo, per chi usa l'engine, da aggiornare quando un modulo nasce o cambia. In `Docs/ottimizzazioni.md` si scrive ogni ottimizzazione possibile, con quanto costa oggi e le soluzioni: si applica solo quando il progetto lo decide, misurando prima e dopo. Gli altri file di `Docs/` (documenti di ricerca) non vanno mai nel repository.
