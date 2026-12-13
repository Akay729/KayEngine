# sandbox

> **Stato: funzionante.** È il programma di esempio dell'engine: apre una finestra e disegna un cubo con texture, con il buffer di profondità, attraverso il render graph; il cubo si esplora con una camera libera, con mouse e tastiera. Nel titolo e in una finestra di Dear ImGui mostra gli fps, quelli che la macchina potrebbe raggiungere e i tempi della CPU e della GPU. A ogni tappa mostra ciò che l'engine sa fare.

| | |
| --- | --- |
| Eseguibile | `build/<preset>/bin/kay-sandbox` |
| Sorgente | `sandbox/src/main.cpp` |
| Usa | `core`, `math`, `platform`, `rhi`, `assets`, `scene`, `render`, gli shader compilati e i file di `content/` |

## Cosa fa

1. Legge `shaders/mesh.spv`, `shaders/imgui.spv` e `content/textures/checker.png`, che la build copia accanto all'eseguibile: una build incompleta si ferma qui, prima di aprire la finestra.
2. Apre una finestra 1280×720 e crea il device Vulkan, con la validation nel preset `debug` e la [cache delle pipeline](#file-che-scrive).
3. Carica sulla GPU il cubo (`assets::makeCube`) e la texture con le sue mipmap, crea la pipeline di `mesh.slang` e il renderer di ImGui ([render](render.md#imgui)).
4. A ogni frame legge gli eventi, muove la camera (`scene::Camera`) e disegna il cubo sopra uno sfondo che cambia lentamente colore. La camera parte da un punto da cui si vedono tre facce. Il [titolo della finestra](#il-titolo-della-finestra) e la [finestra di ImGui](#linterfaccia) mostrano fps, tempi e posizione della camera.
5. Il frame passa dal [render graph](render.md#render-graph), ricostruito a ogni frame con due pass. "Cube" importa l'immagine della swapchain, chiede una texture temporanea per la profondità, pulisce entrambe e disegna il cubo; "ImGui" disegna l'interfaccia sopra. Il grafo registra barriere e rendering, mette ogni pass in un timer della GPU e in un'etichetta di debug, visibile in RenderDoc. La profondità viene dal pool di texture del grafo, che la tiene tra un frame e l'altro e la sostituisce quando la finestra cambia dimensione.
6. All'uscita scrive nel log quanti frame ha eseguito e quanti ne ha disegnati, le [statistiche dei frame](#statistiche-dei-frame) se è partita con `--frames`, e quanta memoria video usava l'engine rispetto al budget, con il numero di buffer e texture ancora vivi: 4 buffer (vertici e indici del cubo, i due buffer di ImGui, uno per frame in volo) e 3 texture (la scacchiera, la profondità e l'atlante dei font di ImGui). Con l'interfaccia nascosta dall'avvio (`--no-interface`) restano 2 buffer e 2 texture.

La texture è una scacchiera 256×256 con un riquadro rosso nell'angolo in alto a sinistra e uno verde in quello in alto a destra: su ogni faccia del cubo si vede subito se le coordinate uv sono dritte. La crea lo script `content/textures/make_textures.py`, che usa solo la libreria standard di Python (`python3 -I content/textures/make_textures.py`).

## Comandi

| Comando | Effetto |
| --- | --- |
| Tasto destro del mouse, tenuto premuto | Il mouse gira la camera: a destra e a sinistra, in alto e in basso. Il cursore sparisce finché il tasto resta premuto |
| W, A, S, D | Avanti, a sinistra, indietro, a destra. Avanti segue lo sguardo, anche verso l'alto o il basso |
| E, Q | Sale e scende, in verticale |
| Shift, tenuto premuto | Velocità di 12 m/s invece di 3 |
| Spazio, tenuto premuto | Schiarisce lo sfondo: mostra che la tastiera arriva al ciclo |
| F1 | Nasconde e mostra l'interfaccia di ImGui. Nascosta, il pass "ImGui" non c'è e il suo costo sparisce. Funziona anche mentre ImGui ha la tastiera |
| Esc | Chiude la sandbox |

Mouse e tastiera vanno a ImGui quando li vuole: il mouse mentre il cursore è sopra una sua finestra, la tastiera mentre un suo campo di testo è attivo. In quei momenti la camera li ignora, ed Esc e Spazio non agiscono. Il tasto destro fa guardare intorno solo se premuto fuori dalle finestre di ImGui, e mentre si guarda ImGui non vede il mouse.

I tasti sono posizioni fisiche: su una tastiera francese i tasti di W, A e Q sono Z, Q e A. Lo sguardo non supera ±89° in alto e in basso. Se la sandbox si blocca per un attimo (per esempio trascinando la finestra), al frame dopo la camera si sposta al massimo di 0,1 secondi di movimento, senza saltare via. Le regole del movimento sono in [scene](scene.md#il-movimento-libero).

Ridimensionamento e riduzione a icona sono gestiti. Quando non c'è niente da disegnare la sandbox salta il frame e aspetta 16 ms, per non consumare CPU.

## Opzioni

| Opzione | Effetto |
| --- | --- |
| `--frames N` | Esce da sola dopo N frame e scrive nel log le statistiche dei tempi dei frame, della CPU, della GPU e di ogni pass: utile per una prova automatica e per misurare |
| `--no-vsync` | Presenta il più in fretta possibile invece di seguire il refresh dello schermo |
| `--no-interface` | Parte con l'interfaccia di ImGui nascosta, come dopo F1: confrontando due prove si misura quanto costa |
| `--help` | Elenca le opzioni |

| Variabile d'ambiente | Effetto |
| --- | --- |
| `SDL_VIDEO_DRIVER=offscreen` | Gira senza display, per esempio in uno script o via SSH |
| `SDL_VIDEO_DRIVER=x11` | Usa X11, per esempio se RenderDoc non riesce a catturare su Wayland |
| `KAY_GPU=<testo>` | Usa la GPU il cui nome contiene il testo, per esempio `KAY_GPU=llvmpipe` |
| `KAY_VRAM_BUDGET_MB=<n>` | Simula una GPU con n MiB di memoria video, per esempio `1740` per la classe della Radeon 610M |

Con `SDL_VIDEO_DRIVER=offscreen` la GPU NVIDIA non può presentare: il suo driver non supporta le superfici senza display (`VK_EXT_headless_surface`), quindi la sandbox gira su llvmpipe. Le variabili di `rhi` sono spiegate nella sua [scheda](rhi.md#variabili-dambiente).

Codici di uscita: `0` se tutto è andato bene; `1` per un errore (finestra o device non creati, shader o texture mancanti, messaggi della validation o del loader Vulkan, memoria video oltre il budget simulato); `2` per un'opzione sbagliata.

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

## L'interfaccia

Una finestra di ImGui, "KayEngine", in alto a sinistra: gli stessi numeri del titolo (fps, fps possibili, tempi della CPU e della GPU, posizione della camera), aggiornati una volta al secondo, e la casella "ImGui demo", che apre la finestra dimostrativa di ImGui con tutti i suoi elementi. La finestra si sposta trascinandola; posizione e dimensione delle finestre restano da un avvio all'altro (vedi [File che scrive](#file-che-scrive)). Il pannello di debug di M3.4 prenderà il suo posto.

## Statistiche dei frame

Con `--frames N`, all'uscita il log riporta le serie di millisecondi del frame, della CPU, della GPU e di ogni pass, poi gli fps:

```text
[info ] Frame time over 599 frames: mean 6.926 ms, median 6.932, p95 7.678, p99 8.178, max 9.134 ms (vsync on)
[info ] CPU time over 597 frames: mean 0.647 ms, median 0.625, p95 0.919, p99 1.087, max 1.175 ms
[info ] GPU time over 597 frames: mean 0.014 ms, median 0.013, p95 0.026, p99 0.029, max 0.030 ms
[info ] GPU time of pass "Cube" over 597 frames: mean 0.009 ms, median 0.009, p95 0.018, p99 0.020, max 0.020 ms
[info ] GPU time of pass "ImGui" over 597 frames: mean 0.004 ms, median 0.004, p95 0.008, p99 0.009, max 0.009 ms
[info ] Frame rate: 144 fps on screen, 1547 possible (limited by the CPU)
```

- **Frame time:** i millisecondi tra un frame disegnato e il successivo, quindi il ritmo reale, vsync compreso. Gli intervalli che comprendono frame saltati, per esempio con la finestra ridotta a icona, non contano: sono pause, non frame. **CPU time** e **GPU time:** i tempi di [rhi](rhi.md#tempi-della-cpu-e-della-gpu). Il primo frame non conta, perché crea anche la swapchain, e gli ultimi due non hanno ancora i tempi quando la sandbox esce.
- **GPU time of pass:** il tempo della GPU di ogni pass del grafo, dal suo timer, nell'ordine in cui i pass compaiono. Un pass che manca in alcuni frame, come "ImGui" quando l'interfaccia è nascosta, ha meno frame degli altri.
- Per ogni serie: media, mediana, 95° e 99° percentile, massimo. I percentili dicono quanto sono regolari i frame: un p99 molto più alto della mediana vuol dire scatti.
- **Frame rate:** gli fps a schermo, dalla media dei frame time, e quelli possibili, dalle medie di CPU e GPU, con quale delle due limita.
- Con il vsync acceso il frame time segue lo schermo: a 144 Hz la media è circa 6,9 ms, qualunque sia il lavoro. I tempi della CPU e della GPU invece restano quelli del lavoro, quindi gli fps possibili si leggono anche con il vsync.
- I numeri dipendono dal preset: in `debug` la validation rallenta molto la CPU. Per misurare si usa `profile` o `release`.
- Sulla RTX 4060, finestra 1280×720, senza vsync: 0,15 ms per frame in `release` (6800–6900 fps, con 0,07 ms di CPU e 0,011 di GPU), 0,55 ms in `debug`. Senza interfaccia (`--no-interface`) 0,12 ms in `release` (8000–8300 fps, con 0,05 ms di CPU): l'interfaccia costa circa 0,02 ms di CPU e 0,004 di GPU per frame. I costi del pass "ImGui" sono in [render](render.md#costo).

## File che scrive

La sandbox salva due file nella cartella dei dati utente (`Platform::userDataPath`), su Linux `~/.local/share/KayEngine/KayEngine Sandbox/`:

- `pipeline-cache.bin`, la cache delle pipeline. Al secondo avvio la pipeline del cubo si crea in 0,3 ms invece di 30: il log, a livello debug, riporta entrambe le cose.
- `imgui.ini`, posizione e dimensione delle finestre di ImGui, scritto da ImGui stessa.

I file si possono cancellare in ogni momento; se la cartella non si può creare, la sandbox gira senza cache e le finestre di ImGui ripartono ogni volta dalla loro posizione iniziale.

## Un programma minimo

Lo scheletro della sandbox, ridotto all'essenziale: apre una finestra e la colora. È il punto di partenza per un programma tuo; compila con le regole dell'engine e gira senza messaggi di validation. Per disegnare geometria, il passo successivo è il [render graph](render.md#render-graph), con i comandi di [rhi](rhi.md#disegnare); un esempio completo è il sorgente della sandbox.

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

## Aggiungere un programma tuo

Per ora un programma nuovo vive nel repository, accanto alla sandbox:

1. Crea una cartella, per esempio `demo/`, con il sorgente in `demo/src/main.cpp`.
2. Aggiungi `demo/CMakeLists.txt`:

   ```cmake
   add_executable(demo src/main.cpp)
   target_link_libraries(demo PRIVATE kay::render kay::assets) # kay::render porta con sé rhi, platform, core e ImGui
   add_dependencies(demo kay-shaders kay-content)            # se il programma carica shader e file di content/
   ```

   `kay::render` serve per il render graph; chi disegna solo con `rhi` collega `kay::rhi`. `kay::assets` serve solo per caricare immagini e mesh. `kay-content` copia i file di `content/` in `bin/content/`, e c'è quando si compila anche la sandbox (`KAY_BUILD_SANDBOX`, acceso di default).

3. Aggiungi `add_subdirectory(demo)` al `CMakeLists.txt` principale, dopo `add_subdirectory(shaders)`.
4. Compila con `cmake --build --preset debug`. L'eseguibile finisce in `build/debug/bin/`, accanto agli shader.

Per avere le stesse regole dell'engine (avvisi trattati come errori nei preset, niente eccezioni né RTTI) collega anche `kay-engine-options`, come fa la sandbox.

Usare KayEngine come dipendenza di un altro progetto CMake, con `add_subdirectory` o `FetchContent`, non è ancora provato.

## Cosa manca

| Funzione | Quando |
| --- | --- |
| Tempi di ogni pass in un pannello, con l'interruttore del vsync | M3.4 |
| Stanza caricata da glTF | M4 |
