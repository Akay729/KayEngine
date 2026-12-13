# rhi

> **Stato: parziale.** Crea il device Vulkan con la validation, gestisce la swapchain e i frame in volo e sa colorare lo sfondo. Per disegnare geometria mancano buffer, texture, pipeline e comandi di disegno: arrivano in M2.

| | |
| --- | --- |
| Target CMake | `kay::rhi` (porta con sé `kay::platform` e `kay::core`) |
| Header | `#include "kay/rhi/Device.h"` |
| Namespace | `kay::rhi` |
| Dipende da | `core`, `platform` |

## A cosa serve

`rhi` (*render hardware interface*) è lo strato sottile sopra Vulkan: sceglie la GPU, crea le risorse e le manda il lavoro. È l'unico modulo che usa Vulkan, e i suoi header non lo includono: fuori da `rhi` non esistono `VkImage` o `VkBuffer`, e le risorse si useranno tramite handle. Nella v0.1 lo userà soprattutto [render](render.md); oggi lo usa direttamente la sandbox.

## Cosa fa già

- **Scelta della GPU:** tra le GPU con Vulkan 1.3 e tutte le funzioni richieste ([ARCHITECTURE.md §4](../../ARCHITECTURE.md#4-fondamenta-vulkan)) preferisce una GPU dedicata, poi una integrata; un'implementazione software come llvmpipe solo se non c'è altro. A parità di tipo vince quella con più memoria video.
- **Validation:** nel preset `debug` è attivo il validation layer di Khronos, che controlla anche la sincronizzazione. Ogni avviso o errore finisce nel log e viene contato, separando quelli della validation da quelli del loader Vulkan.
- **Swapchain:** formato sRGB, tre immagini richieste, ricostruita da sola quando la finestra cambia dimensione.
- **Frame in volo:** due. La CPU prepara un frame mentre la GPU disegna il precedente; una timeline semaphore li tiene in ordine.
- **Disegno:** per ora solo `clearBackbuffer`, che colora l'immagine della swapchain con il dynamic rendering.
- **Device senza finestra:** per test e strumenti, senza swapchain.

## Come si usa

### Creare il device

```cpp
#include "kay/rhi/Device.h"

kay::rhi::DeviceDesc desc;
desc.applicationName = "Il mio gioco";
desc.window = &*window; // nullptr: device senza finestra
desc.vsync = true;
std::optional<kay::rhi::Device> device = kay::rhi::Device::create(desc);
if (!device)
{
    return 1; // il motivo è già nel log: nessuna GPU adatta, loader Vulkan assente...
}
kay::logInfo("GPU: {}", device->gpuInfo().name);
```

| Campo di `DeviceDesc` | Default | Significato |
| --- | --- | --- |
| `applicationName` | `"KayEngine"` | Nome comunicato al driver |
| `window` | `nullptr` | Finestra su cui presentare; deve vivere più a lungo del device |
| `vsync` | `true` | Acceso: un frame per ogni refresh dello schermo (FIFO). Spento: il modo con meno latenza offerto dal sistema (mailbox, altrimenti immediate) |
| `enableValidation` | `true` nel preset `debug`, `false` in `profile` e `release` | Validation layer. Se non è installato, `create` fallisce; con la variabile d'ambiente `KAY_ALLOW_NO_VALIDATION=1` il device parte senza, dopo un avviso |

`gpuInfo()` restituisce nome, driver, tipo, versione di Vulkan e memoria video della GPU scelta, utili per il log e per l'interfaccia di debug.

### Il ciclo dei frame

```cpp
while (!window->shouldClose())
{
    platform->pumpEvents(*window, input);

    if (!window->isMinimized() && device->beginFrame(window->pixelSize()))
    {
        device->clearBackbuffer(0.02f, 0.03f, 0.05f); // colore lineare
        device->endFrame();
    }
    else
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(16)); // niente da disegnare
    }
}
device->waitIdle();
```

- `beginFrame(dimensione)` aspetta che uno dei due frame sia libero e prende un'immagine della swapchain. Se la dimensione è cambiata, o se il sistema delle finestre lo chiede, prima ricostruisce la swapchain.
- Se `beginFrame` restituisce `false` non c'è niente su cui disegnare: salta il frame e riprova al giro successivo. Succede con la finestra a dimensione zero, quando la swapchain va ricostruita, o se un'immagine non arriva entro 100 ms, per esempio con la finestra nascosta su Wayland. Così il ciclo non si blocca mai.
- Dopo un `true`, registra il frame e chiama `endFrame()` una volta sola: manda il lavoro alla GPU e presenta l'immagine.
- `clearBackbuffer(r, g, b)` vuole un colore **lineare**: la swapchain è sRGB e la conversione la fa la GPU. Un colore preso da un selettore di colori (sRGB) va convertito prima, altrimenti appare più chiaro.
- `backbufferSize()` è la dimensione delle immagini della swapchain. Può differire da quella della finestra, se il sistema ne impone una diversa.
- `waitIdle()` aspetta che la GPU finisca tutto il lavoro: chiamalo prima di distruggere risorse che la GPU potrebbe ancora usare. Il distruttore del device lo fa da sé.

### Validation

`validationMessageCount()` dice quanti avvisi ed errori ha segnalato la validation, `loaderMessageCount()` quanti ne ha segnalati il loader Vulkan. Una tappa è chiusa solo se restano entrambi a zero: se non lo sono, i test falliscono e la sandbox esce con codice 1. Il messaggio completo è nel log, con il prefisso `Vulkan validation:` (e il nome della regola violata) o `Vulkan loader:`.

Requisiti: un driver Vulkan 1.3 e, per la validation, il pacchetto `vulkan-validation-layers`. Il Vulkan SDK non serve. Provato con NVIDIA (RTX 4060, driver 620), RADV (Radeon 610M) e llvmpipe di Mesa.

Gli avvisi del loader di solito indicano un problema dell'ambiente e non del codice: per esempio manifest di layer duplicati lasciati da un vecchio installer del driver. Come riconoscerli è spiegato in [ARCHITECTURE.md §9, Problemi noti](../../ARCHITECTURE.md#9-stato). Il loader si ascolta solo mentre la validation è attiva.

Se la validation è richiesta ma il pacchetto dei validation layer manca, `Device::create` restituisce `nullopt` e il log dice come installarlo: altrimenti i controlli passerebbero senza controllare nulla. Per lavorare senza validation, consapevolmente, imposta `KAY_ALLOW_NO_VALIDATION=1`, oppure crea il device con `enableValidation = false`.

## Regole

- **Un solo `Device` per processo alla volta**, perché i puntatori alle funzioni Vulkan sono globali. Distruggi il vecchio prima di crearne un altro.
- Per ora si usa solo dal thread principale.
- La finestra deve vivere più a lungo del device: dichiara il device dopo la finestra.
- Le chiamate fuori ordine fanno scattare un assert: `beginFrame` due volte di seguito, `clearBackbuffer` fuori da un frame, il ciclo dei frame su un device senza finestra.
- Un errore grave di Vulkan, come la perdita del device, chiude il programma con `panic`.
- Ricostruire la swapchain ferma la GPU per un istante: durante un ridimensionamento è normale.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Buffer con indirizzo GPU | M2 | Nessun descriptor per i buffer: gli shader ricevono indirizzi |
| Texture, sampler e descriptor set bindless | M2 | Un solo descriptor set globale, indicizzato dagli shader |
| Allocazione della memoria GPU | M2 | Vulkan Memory Allocator 3.5.0 |
| Pipeline grafiche e compute | M2 | Un solo pipeline layout per tutto l'engine; push constant fino a 128 byte |
| Comandi di disegno e caricamento dei dati sulla GPU | M2 | `clearBackbuffer` resta un segnaposto fino al render graph |
| Handle delle risorse e distruzione differita | M2 | Una risorsa si libera quando la GPU ha finito l'ultimo frame che la usa |
| Tempi GPU per pass | M3 | Usati dal render graph |
| Fence di presentazione | Da decidere | `VK_KHR_swapchain_maintenance1`, per ricostruire la swapchain senza fermare la GPU |
| Async compute, più code | Dopo la v0.1 | Nella v0.1 c'è solo la coda grafica |
| Registrazione dei comandi da più thread | Dopo la v0.1 | Richiede il job system della v0.2 |
