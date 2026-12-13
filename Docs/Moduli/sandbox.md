# sandbox

> **Stato: funzionante.** È il programma di esempio dell'engine: apre una finestra e colora lo sfondo con Vulkan. A ogni tappa mostra ciò che l'engine sa fare; in M2 diventerà un cubo con texture da esplorare.

| | |
| --- | --- |
| Eseguibile | `build/<preset>/bin/kay-sandbox` |
| Sorgente | `sandbox/src/main.cpp` |
| Usa | `core`, `platform`, `rhi` e gli shader compilati |

## Cosa fa

1. Controlla che `shaders/fullscreen.spv` sia accanto all'eseguibile e sia SPIR-V valido: una build incompleta si ferma qui, prima di aprire la finestra.
2. Apre una finestra 1280×720 e crea il device Vulkan, con la validation nel preset `debug`.
3. A ogni frame legge gli eventi, colora lo sfondo con un ciclo lento di colori scuri e presenta l'immagine. Il titolo della finestra mostra gli fps.
4. All'uscita scrive nel log quanti frame ha eseguito e quanti ne ha disegnati, e quanta memoria video usava l'engine rispetto al budget, con il numero di buffer e texture ancora vivi. Oggi la sandbox non crea né buffer né texture, quindi la memoria usata è zero; i numeri diventano utili con il cubo di M2.3.

| Tasto | Effetto |
| --- | --- |
| Esc | Chiude la sandbox |
| Spazio, tenuto premuto | Schiarisce lo sfondo: mostra che la tastiera arriva al ciclo |

Ridimensionamento e riduzione a icona sono gestiti. Quando non c'è niente da disegnare la sandbox salta il frame e aspetta 16 ms, per non consumare CPU.

## Opzioni

| Opzione | Effetto |
| --- | --- |
| `--frames N` | Esce da sola dopo N frame: utile per una prova automatica |
| `--no-vsync` | Presenta il più in fretta possibile invece di seguire il refresh dello schermo |
| `--help` | Elenca le opzioni |

| Variabile d'ambiente | Effetto |
| --- | --- |
| `SDL_VIDEO_DRIVER=offscreen` | Gira senza display, per esempio in uno script o via SSH |
| `SDL_VIDEO_DRIVER=x11` | Usa X11, per esempio se RenderDoc non riesce a catturare su Wayland |
| `KAY_GPU=<testo>` | Usa la GPU il cui nome contiene il testo, per esempio `KAY_GPU=llvmpipe` |
| `KAY_VRAM_BUDGET_MB=<n>` | Simula una GPU con n MiB di memoria video, per esempio `1740` per la classe della Radeon 610M |

Con `SDL_VIDEO_DRIVER=offscreen` la GPU NVIDIA non può presentare: il suo driver non supporta le superfici senza display (`VK_EXT_headless_surface`), quindi la sandbox gira su llvmpipe. Le variabili di `rhi` sono spiegate nella sua [scheda](rhi.md#variabili-dambiente).

Codici di uscita: `0` se tutto è andato bene; `1` per un errore (finestra o device non creati, shader mancanti, messaggi della validation o del loader Vulkan, memoria video oltre il budget simulato); `2` per un'opzione sbagliata.

## Un programma minimo

Il cuore della sandbox, ridotto all'essenziale; è anche il punto di partenza per un programma tuo. Compila con le regole dell'engine e gira senza messaggi di validation.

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

        if (!window->isMinimized() && device->beginFrame(window->pixelSize()))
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
   target_link_libraries(demo PRIVATE kay::rhi) # porta con sé kay::platform e kay::core
   add_dependencies(demo kay-shaders)           # solo se il programma carica shader
   ```

3. Aggiungi `add_subdirectory(demo)` al `CMakeLists.txt` principale, dopo `add_subdirectory(shaders)`.
4. Compila con `cmake --build --preset debug`. L'eseguibile finisce in `build/debug/bin/`, accanto agli shader.

Per avere le stesse regole dell'engine (avvisi trattati come errori nei preset, niente eccezioni né RTTI) collega anche `kay-engine-options`, come fa la sandbox.

Usare KayEngine come dipendenza di un altro progetto CMake, con `add_subdirectory` o `FetchContent`, non è ancora provato.

## Cosa manca

| Funzione | Quando |
| --- | --- |
| Cubo con texture e camera libera con mouse e tastiera | M2 |
| Tempi di ogni pass a schermo | M3 |
| Stanza caricata da glTF | M4 |
