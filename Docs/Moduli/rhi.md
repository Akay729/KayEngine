# rhi

> **Stato: parziale.** Crea il device Vulkan con la validation, gestisce la swapchain e i frame in volo, alloca la memoria della GPU, crea buffer che gli shader leggono tramite indirizzo e texture che leggono dal descriptor set globale (bindless). Per disegnare geometria mancano pipeline e comandi di disegno: arrivano in M2.3.

| | |
| --- | --- |
| Target CMake | `kay::rhi` (porta con sé `kay::platform` e `kay::core`) |
| Header | `#include "kay/rhi/Device.h"`, che include anche `kay/rhi/Buffer.h` e `kay/rhi/Texture.h`; `kay/rhi/Bindless.h` per gli indici dei sampler |
| Namespace | `kay::rhi` |
| Dipende da | `core`, `platform` |

## A cosa serve

`rhi` (*render hardware interface*) è lo strato sottile sopra Vulkan: sceglie la GPU, crea le risorse e le manda il lavoro. È l'unico modulo che usa Vulkan, e i suoi header non lo includono: fuori da `rhi` non esistono `VkImage` o `VkBuffer`: buffer e texture si usano tramite handle. Nella v0.1 lo userà soprattutto [render](render.md); oggi lo usa direttamente la sandbox.

## Cosa fa già

- **Scelta della GPU:** tra le GPU con Vulkan 1.3 e tutte le funzioni richieste ([ARCHITECTURE.md §4](../../ARCHITECTURE.md#4-fondamenta-vulkan)) preferisce una GPU dedicata, poi una integrata; un'implementazione software come llvmpipe solo se non c'è altro. A parità di tipo vince quella con più memoria video. La variabile d'ambiente `KAY_GPU` sceglie una GPU per nome.
- **Validation:** nel preset `debug` è attivo il validation layer di Khronos, che controlla anche la sincronizzazione. Ogni avviso o errore finisce nel log e viene contato, separando quelli della validation da quelli del loader Vulkan.
- **Swapchain:** formato sRGB, tre immagini richieste, ricostruita da sola quando la finestra cambia dimensione.
- **Frame in volo:** due. La CPU prepara un frame mentre la GPU disegna il precedente; una timeline semaphore li tiene in ordine.
- **Memoria e buffer:** la memoria si alloca con Vulkan Memory Allocator 3.5.0. I buffer si usano tramite handle e gli shader li leggono tramite il loro indirizzo GPU, senza descriptor.
- **Caricamento:** i dati passano da un buffer di staging da 32 MiB; quelli più grandi vengono divisi in pezzi da soli.
- **Distruzione differita:** un buffer o una texture distrutti restano in memoria finché la GPU non ha finito i frame che possono usarli.
- **Memoria video:** `memoryStats()` dice quanta ne usa l'engine e qual è il budget, quello del driver o uno simulato con `KAY_VRAM_BUDGET_MB` per provare i limiti della GPU minima.
- **Texture:** 2D, con mipmap, nei formati della v0.1; si caricano un livello alla volta, sempre attraverso il buffer di staging, e si rileggono.
- **Bindless:** un solo descriptor set per tutto l'engine, con tutte le texture, quattro sampler fissi e le texture storage. Gli shader trovano una texture con il suo indice. C'è anche l'unico pipeline layout dell'engine (il set globale più 128 byte di push constant), pronto per le pipeline di M2.3.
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
- `waitIdle()` aspetta che la GPU finisca tutto il lavoro. Per distruggere buffer e texture non serve (vedi sotto); il distruttore del device lo chiama da sé.

### Buffer

```cpp
#include "kay/rhi/Device.h"

const std::array<kay::f32, 9> positions = {0.0f, 0.5f, 0.0f, -0.5f, -0.5f, 0.0f, 0.5f, -0.5f, 0.0f};

kay::rhi::BufferDesc desc;
desc.size = sizeof(positions);
desc.debugName = "Triangolo"; // compare in RenderDoc e nei messaggi della validation
const kay::rhi::BufferHandle buffer = device->createBuffer(desc); // memoria GpuOnly
if (!buffer)
{
    return false; // il motivo è già nel log
}
if (!device->uploadBuffer(buffer, 0, std::as_bytes(std::span(positions))))
{
    return false;
}
const kay::u64 address = device->bufferAddress(buffer); // da passare agli shader
// ...
device->destroyBuffer(buffer);
```

| Campo di `BufferDesc` | Default | Significato |
| --- | --- | --- |
| `size` | `0` | Dimensione in byte; deve essere maggiore di zero |
| `memory` | `GpuOnly` | Dove sta il buffer: vedi la tabella sotto |
| `indexData` | `false` | Il buffer contiene indici, per i disegni indicizzati |
| `indirectArgs` | `false` | Il buffer contiene gli argomenti dei disegni indiretti |
| `debugName` | vuoto | Nome per RenderDoc e per i messaggi della validation |

| `MemoryType` | Chi scrive e chi legge | Uso tipico |
| --- | --- | --- |
| `GpuOnly` | La GPU; la CPU ci arriva solo con `uploadBuffer` e `readBuffer` | Mesh e dati caricati una volta |
| `Upload` | La CPU scrive, la GPU legge | Dati che cambiano a ogni frame, come le costanti della camera |
| `Readback` | La GPU scrive, la CPU legge | Risultati da rileggere, come i tempi della GPU |

- Ogni buffer si legge dagli shader tramite il suo indirizzo (`bufferAddress`) e può essere sorgente o destinazione di una copia.
- `mappedMemory(buffer)` dà accesso diretto alla memoria dei buffer `Upload` e `Readback`; per quelli `GpuOnly` è vuoto. La memoria è coerente: dopo una scrittura non serve nessun flush. La CPU però non deve toccare dati che un frame in volo sta ancora usando: per i dati che cambiano a ogni frame servono due copie, una per ciascuno dei due frame in volo.
- `uploadBuffer(buffer, offset, dati)` copia i dati nel buffer di staging e registra la copia; i dati si possono liberare appena la funzione torna. La copia arriva alla GPU al successivo `flushUploads()`, `beginFrame()` o `endFrame()`: un frame vede sempre i dati caricati prima del suo `endFrame`. Restituisce `false`, con un messaggio nel log, se l'intervallo esce dal buffer.
- `flushUploads()` manda le copie registrate e aspetta che finiscano. Prima di partire, le copie aspettano che la GPU finisca i frame in volo. Blocca quindi la CPU: va bene durante il caricamento, non a ogni frame.
- `readBuffer(buffer, offset, destinazione)` aspetta che la GPU finisca tutto il lavoro, poi copia i dati nella destinazione. È lento: serve a test e strumenti.
- `destroyBuffer(buffer)` fa scadere subito l'handle; la memoria si libera da sola quando la GPU ha finito i frame che possono usare il buffer. Il distruttore del device libera i buffer rimasti.
- `isAlive(buffer)` dice se l'handle si riferisce ancora a un buffer; `bufferSize(buffer)` ne dà la dimensione.

### Texture

```cpp
#include "kay/rhi/Device.h"

kay::rhi::TextureDesc desc;
desc.width = 256;
desc.height = 256;
desc.mipLevels = 9; // 256x256 fino a 1x1
desc.format = kay::rhi::Format::Rgba8Srgb;
desc.usage = kay::rhi::TextureUsage::Sampled;
desc.debugName = "Mattoni";
const kay::rhi::TextureHandle texture = device->createTexture(desc);
if (!texture)
{
    return false; // il motivo è già nel log
}
for (kay::u32 level = 0; level < desc.mipLevels; ++level)
{
    if (!device->uploadTexture(texture, level, pixelsOfLevel(level))) // RGBA8, righe dall'alto
    {
        return false;
    }
}
const kay::u32 index = device->textureIndex(texture); // da passare agli shader
```

Le immagini PNG e JPEG con le loro mipmap si caricano con [assets](assets.md#caricare-unimmagine).

| `Format` | Uso | Byte per pixel |
| --- | --- | --- |
| `Rgba8Srgb` | Colori (albedo): gli shader li leggono già convertiti in lineare | 4 |
| `Rgba8Unorm` | Dati (normal map, rugosità, maschere) | 4 |
| `Bgra8Srgb` | Il formato della swapchain | 4 |
| `Rgba16Float` | Colori HDR, render target | 8 |
| `Rg16Snorm` | Normali del G-buffer | 4 |
| `D32Float` | Profondità, con la Z invertita | 4 |

| `TextureUsage` | Permette di |
| --- | --- |
| `Sampled` | Leggerla dagli shader tramite l'array bindless e caricarla con `uploadTexture` |
| `ColorAttachment` | Disegnarci dentro come target di colore (M2.3) |
| `DepthAttachment` | Usarla come buffer di profondità (solo `D32Float`) |
| `Storage` | Leggerla e scriverla dagli shader compute; solo con un livello di mipmap |
| `CopySource` | Rileggerla con `readTexture` |

Gli usi si combinano con `|`. Chiedi solo quelli che servono: su alcune GPU un uso in più costa velocità, per esempio perché spegne la compressione.

- `createTexture` controlla la descrizione e il supporto del formato sulla GPU; se qualcosa non va, scrive il motivo nel log e restituisce un handle non valido. Una texture `Sampled` o `Storage` riceve subito il suo posto negli array bindless.
- `uploadTexture(texture, livello, pixel)` vuole esattamente i byte di quel livello: larghezza × altezza × byte per pixel, righe dall'alto, senza spazi. Come `uploadBuffer`, la copia arriva alla GPU al successivo `flushUploads`, `beginFrame` o `endFrame`; dopo, gli shader possono leggere la texture. Un livello più grande del buffer di staging viene copiato a fasce di righe.
- `readTexture(texture, livello)` restituisce i byte di un livello, nello stesso formato di `uploadTexture`. Aspetta la GPU: serve a test e strumenti. Vuole l'uso `CopySource`.
- `textureIndex(texture)` è l'indice della texture negli array bindless degli shader (`gTextures` e `gStorageTexturesRgba16f`, in [shader](shader.md#texture-bindless)).
- `destroyTexture(texture)` funziona come `destroyBuffer`. In più, l'indice bindless torna libero solo quando la GPU ha finito con la texture: un frame in volo non legge mai un descriptor riscritto.
- Una texture appena creata ha un contenuto indefinito finché qualcosa non la scrive.

### Il descriptor set globale

Il device crea un solo descriptor set, con tre binding (`kay/rhi/Bindless.h`, specchiato in `shaders/common/bindless.slang`):

| Binding | Contenuto | Capienza |
| --- | --- | --- |
| 0 | Texture campionate, all'indice `textureIndex` | 16384 |
| 1 | Sampler fissi | 4 |
| 2 | Texture storage, all'indice `textureIndex` | 4096 |

| Sampler | Filtro | Bordi | Uso |
| --- | --- | --- | --- |
| `kSamplerLinearRepeat` (0) | Trilineare, anisotropia 8 | Ripetuti | Superfici |
| `kSamplerLinearClamp` (1) | Trilineare | Bloccati | Pass a schermo intero |
| `kSamplerNearestRepeat` (2) | Nearest | Ripetuti | Pixel art, tabelle |
| `kSamplerNearestClamp` (3) | Nearest | Bloccati | Un texel di un render target |

Le capienze si riducono ai limiti della GPU, se sono più bassi (non succede su nessuna GPU supportata); l'anisotropia anche. Gli indici degli handle sono gli indici bindless, quindi le texture vive insieme non possono superare la capienza: oltre, `createTexture` fallisce con un messaggio.

### Memoria video

```cpp
const kay::rhi::MemoryStats memory = device->memoryStats();
kay::logInfo("Memoria video: {} MiB usati, budget {} MiB", memory.videoMemoryUsed >> 20,
             memory.videoMemoryBudget >> 20);
```

| Campo di `MemoryStats` | Significato |
| --- | --- |
| `videoMemoryReserved` | Byte di memoria video chiesti al driver. La memoria si chiede a blocchi, fino a 64 MiB, che contengono più buffer e texture |
| `videoMemoryUsed` | Byte occupati da buffer e texture dentro quei blocchi |
| `videoMemoryBudget` | Quanta memoria video l'engine può usare: la stima del driver (`VK_EXT_memory_budget`), oppure il budget simulato |
| `budgetSimulated` | `true` se il budget viene da `KAY_VRAM_BUDGET_MB` |
| `liveBuffers`, `liveTextures` | Buffer e texture vivi |
| `pendingDestructions` | Oggetti distrutti che aspettano la fine dei frame in volo |

Come memoria video si conta quella degli heap che Vulkan segna `DEVICE_LOCAL`. Su llvmpipe è tutta memoria di sistema.

Con `KAY_VRAM_BUDGET_MB=<n>` si simula una GPU con n MiB di memoria video, per esempio `KAY_VRAM_BUDGET_MB=1740` per la classe della Radeon 610M (circa 1,7 GiB). Le allocazioni riescono comunque, ma ogni volta che la memoria riservata supera il budget il log riporta un errore e `memoryBudgetOverruns()` cresce: come per la validation, test e sandbox falliscono. Se la memoria supera il budget vero del driver, il log mostra un avviso.

### Variabili d'ambiente

`Device::create` legge tre variabili d'ambiente:

| Variabile | Effetto |
| --- | --- |
| `KAY_GPU=<testo>` | Usa la prima GPU adatta il cui nome contiene il testo, senza distinguere maiuscole e minuscole: `KAY_GPU=llvmpipe`, `KAY_GPU=4060`. Se nessuna corrisponde, `create` fallisce ed elenca le GPU adatte |
| `KAY_VRAM_BUDGET_MB=<n>` | Simula un budget di n MiB di memoria video (vedi sopra). Un valore che non è un numero intero positivo fa fallire `create` |
| `KAY_ALLOW_NO_VALIDATION=1` | Parte senza validation se il layer non è installato (vedi sotto) |

### Validation

`validationMessageCount()` dice quanti avvisi ed errori ha segnalato la validation, `loaderMessageCount()` quanti ne ha segnalati il loader Vulkan. Una tappa è chiusa solo se restano entrambi a zero: se non lo sono, i test falliscono e la sandbox esce con codice 1. Il messaggio completo è nel log, con il prefisso `Vulkan validation:` (e il nome della regola violata) o `Vulkan loader:`.

Requisiti: un driver Vulkan 1.3 e, per la validation, il pacchetto `vulkan-validation-layers`. Il Vulkan SDK non serve. Provato con NVIDIA (RTX 4060, driver 620), RADV (Radeon 610M) e llvmpipe di Mesa; buffer e texture, arrivati in M2.1 e M2.2, finora solo con NVIDIA e llvmpipe.

Gli avvisi del loader di solito indicano un problema dell'ambiente e non del codice: per esempio manifest di layer duplicati lasciati da un vecchio installer del driver. Come riconoscerli è spiegato in [ARCHITECTURE.md §9, Problemi noti](../../ARCHITECTURE.md#9-stato). Il loader si ascolta solo mentre la validation è attiva.

Se la validation è richiesta ma il pacchetto dei validation layer manca, `Device::create` restituisce `nullopt` e il log dice come installarlo: altrimenti i controlli passerebbero senza controllare nulla. Per lavorare senza validation, consapevolmente, imposta `KAY_ALLOW_NO_VALIDATION=1`, oppure crea il device con `enableValidation = false`.

## Regole

- **Un solo `Device` per processo alla volta**, perché i puntatori alle funzioni Vulkan sono globali. Distruggi il vecchio prima di crearne un altro.
- Per ora si usa solo dal thread principale.
- La finestra deve vivere più a lungo del device: dichiara il device dopo la finestra.
- Le funzioni dei buffer e delle texture vogliono un handle vivo: un handle non valido o scaduto fa scattare un assert, tranne in `destroyBuffer`, `destroyTexture` e `isAlive`, che lo accettano. Anche usare una texture per ciò che i suoi usi non permettono è un assert: `uploadTexture` senza `Sampled`, `readTexture` senza `CopySource`, `textureIndex` senza `Sampled` né `Storage`.
- La CPU non scrive nella memoria `Upload` che un frame in volo sta leggendo.
- Le chiamate fuori ordine fanno scattare un assert: `beginFrame` due volte di seguito, `clearBackbuffer` fuori da un frame, il ciclo dei frame su un device senza finestra.
- Un errore grave di Vulkan, come la perdita del device, chiude il programma con `panic`.
- Ricostruire la swapchain ferma la GPU per un istante: durante un ridimensionamento è normale.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Pipeline grafiche e compute | M2.3 | Il pipeline layout unico c'è già |
| Comandi di disegno | M2.3 | `clearBackbuffer` resta un segnaposto fino al render graph |
| Tempi GPU per pass | M3 | Usati dal render graph |
| Caricamento asincrono | Con il job system (v0.2) | Oggi `flushUploads` blocca la CPU e aspetta i frame in volo; servirà una coda di trasferimento |
| Transizioni di layout delle texture | M2.3, poi M3 | Oggi le fanno solo `uploadTexture` e `readTexture`; in M2.3 arriva `transition` nella `CommandList`, da M3 le calcola il render graph |
| Viste di singoli livelli, texture storage con mipmap, cube map, array | Quando un pass li chiede | Oggi ogni texture ha una sola vista, su tutti i livelli |
| Fence di presentazione | Da decidere | `VK_KHR_swapchain_maintenance1`, per ricostruire la swapchain senza fermare la GPU |
| Async compute, più code | Dopo la v0.1 | Nella v0.1 c'è solo la coda grafica |
| Registrazione dei comandi da più thread | Dopo la v0.1 | Richiede il job system della v0.2 |
