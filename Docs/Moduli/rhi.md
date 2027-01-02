# rhi

> **Stato: parziale.** Crea il device Vulkan con la validation, gestisce la swapchain e i frame in volo, alloca la memoria della GPU, crea buffer che gli shader leggono tramite indirizzo e texture che leggono dal descriptor set globale (bindless). Crea pipeline grafiche e compute, con una cache su disco, e registra i comandi di disegno con la `CommandList`, con barriere precise ed etichette di debug per RenderDoc. Misura quanto lavorano la CPU e la GPU in ogni frame, anche per parti con un nome (timer della GPU). Fonde i colori con l'alpha, come chiede ImGui, o li somma, come il pass di illuminazione, e limita i disegni a un rettangolo (scissor). Da M6.3 ha il sampler di confronto delle shadow map e il bias di profondità delle pipeline. Il vsync, l'anisotropia e il limite agli fps si cambiano mentre il programma gira, e le pipeline si ricostruiscono quando il loro file SPIR-V cambia (`reloadShaders`, per F5).

| | |
| --- | --- |
| Target CMake | `kay::rhi` (porta con sé `kay::platform` e `kay::core`) |
| Header | `#include "kay/rhi/Device.h"`, che include anche `kay/rhi/Buffer.h`, `kay/rhi/Texture.h`, `kay/rhi/Pipeline.h` e `kay/rhi/AccelerationStructure.h`; `kay/rhi/CommandList.h` per i comandi; `kay/rhi/Bindless.h` per gli indici dei sampler |
| Namespace | `kay::rhi` |
| Dipende da | `core`, `platform` |

## A cosa serve

`rhi` (*render hardware interface*) è lo strato sottile sopra Vulkan: sceglie la GPU, crea le risorse e le manda il lavoro. È l'unico modulo che usa Vulkan, e i suoi header non lo includono: fuori da `rhi` non esistono `VkImage` o `VkBuffer`: buffer e texture si usano tramite handle. Lo usa soprattutto [render](render.md), il cui render graph registra barriere e rendering al posto di chi disegna; la sandbox lo usa anche direttamente, per creare risorse e pipeline.

## Cosa fa già

- **Scelta della GPU:** tra le GPU con Vulkan 1.3, tutte le funzioni richieste ([ARCHITECTURE.md §4](../../ARCHITECTURE.md#4-fondamenta-vulkan)) e almeno `kMaxColorTargets` (8) target di colore per pipeline, `maxColorAttachments` e `maxFragmentOutputAttachments` (da M6.4: il G-buffer con la velocity ne usa 5), preferisce una GPU dedicata, poi una integrata; un'implementazione software come llvmpipe solo se non c'è altro. A parità di tipo vince quella con più memoria video. La variabile d'ambiente `KAY_GPU` sceglie una GPU per nome.
- **Validation:** nel preset `debug` è attivo il validation layer di Khronos, che controlla anche la sincronizzazione. Ogni avviso o errore finisce nel log e viene contato, separando quelli della validation da quelli del loader Vulkan.
- **Swapchain:** formato sRGB scelto alla creazione del device, tre immagini richieste, ricostruita da sola quando la finestra cambia dimensione. L'immagine del frame è una texture come le altre (`backbuffer()`), e ci si disegna con gli stessi comandi.
- **Frame in volo:** due (`kFramesInFlight`). La CPU prepara un frame mentre la GPU disegna il precedente; una timeline semaphore li tiene in ordine.
- **Memoria e buffer:** la memoria si alloca con Vulkan Memory Allocator 3.5.0. I buffer si usano tramite handle e gli shader li leggono tramite il loro indirizzo GPU, senza descriptor.
- **Caricamento:** i dati passano da un buffer di staging da 32 MiB; quelli più grandi vengono divisi in pezzi da soli.
- **Caricamenti che non aspettano:** `uploadBufferAsync` e `uploadTextureAsync` (M8.5) copiano un po' alla volta mentre i frame continuano, su una coda della GPU che lavora accanto a quella dei frame, dove esiste.
- **Distruzione differita:** un buffer, una texture o una pipeline distrutti restano in memoria finché la GPU non ha finito i frame che possono usarli, e i comandi di `submitImmediate` se la distruzione arriva lì dentro.
- **Memoria video:** `memoryStats()` dice quanta ne usa l'engine e qual è il budget, quello del driver o uno simulato con `KAY_VRAM_BUDGET_MB` per provare i limiti della GPU minima.
- **Texture:** 2D, con mipmap, nei formati della v0.1; si caricano un livello alla volta, sempre attraverso il buffer di staging, e si rileggono. Da M6.6 anche con 2, 4 o 8 campioni per pixel, come target dell'MSAA.
- **Bindless:** un solo descriptor set per tutto l'engine, con tutte le texture, quattro sampler fissi, il sampler di confronto delle ombre (M6.3), le texture storage e, da M6.6, le texture a più campioni. Gli shader trovano una texture con il suo indice. Anche il pipeline layout è uno solo, per tutte le pipeline: il set globale più 128 byte di push constant.
- **Pipeline:** grafiche e compute, create dallo SPIR-V della build dopo aver controllato che contenga gli entry point. I vertici non passano dal vertex input: gli shader li leggono tramite l'indirizzo del buffer. Una pipeline che ricorda il suo file si ricostruisce, sotto lo stesso handle, quando il file cambia.
- **Cache delle pipeline:** su disco, se il device ha un percorso per il file. Sulla RTX 4060 la pipeline del cubo passa da 30 ms a 0,3 ms.
- **Disegno:** una `CommandList` registra barriere delle texture, rendering (con il dynamic rendering), push constant, scissor, disegni indicizzati e dispatch compute, nel frame o in `submitImmediate`. Le barriere si registrano anche a gruppi, e aspettano solo gli stadi della GPU che hanno usato la texture; `bufferBarriers` (M5.4) è quella dei buffer che gli shader scrivono. Le pipeline possono fondere il colore nuovo con quello del target (blending con l'alpha) o sommarlo (blending additivo), o le due cose insieme (alpha premoltiplicata, M9.4). Un rendering a più campioni può risolvere i suoi target in texture a un campione (M6.6).
- **Più thread:** i disegni di un rendering si registrano in più parti, ognuna da un thread; la GPU le esegue in ordine (M7.7).
- **Etichette di debug:** regioni di comandi con un nome, visibili in RenderDoc e nei messaggi della validation.
- **Device senza finestra:** per test e strumenti, senza swapchain; i comandi si inviano con `submitImmediate`.
- **Marcatori della GPU:** la GPU annota a che punto è del frame, e dopo la perdita del device il log dice in quale parte si trovava (M7.6).
- **Tempi:** per ogni frame, i millisecondi della CPU e della GPU, più quelli dei timer della GPU aperti e chiusi con la `CommandList`. Si leggono senza fermare la GPU, con due frame di ritardo.
- **Ray query (facoltative):** uno shader può lanciare raggi contro i triangoli della scena (M14.2). Servono agli strumenti che calcolano la luce prima: il gioco non le chiede mai.
- **Impostazioni mentre gira:** il vsync (`setVsync`), l'anisotropia del sampler delle superfici (`setAnisotropy`) e il limite agli fps (`setFrameRateLimit`) cambiano senza ricreare il device. Il pannello di debug di [render](render.md) le cambia così.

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
| `vsync` | `true` | Acceso: un frame per ogni refresh dello schermo (FIFO). Spento: il modo con meno latenza offerto dal sistema (mailbox, altrimenti immediate). Si cambia poi con `setVsync` |
| `lowLatency` | `false` | Meno tempo tra l'input e l'immagine (vedi [Latenza](#latenza)). Si cambia poi con `setLowLatency` |
| `anisotropy` | `8` | Anisotropia del sampler `kSamplerLinearRepeat`, quello delle superfici: 1 la spegne, il limite della GPU (16 su tutte quelle supportate) la ferma. Si cambia poi con `setAnisotropy` |
| `frameRateLimit` | `0` | Fps al massimo: i frame cominciano al più così spesso. 0 è nessun limite. Si cambia poi con `setFrameRateLimit` (vedi [Limite agli fps](#limite-agli-fps)) |
| `uploadBytesPerFrame` | 8 MiB | Quanto copiano al massimo, a ogni frame, i [caricamenti che non aspettano](#caricamenti-che-non-aspettano). Si cambia poi con `setUploadBytesPerFrame` |
| `enableValidation` | `true` nel preset `debug`, `false` in `profile` e `release` | Validation layer. Se non è installato, `create` fallisce; con la variabile d'ambiente `KAY_ALLOW_NO_VALIDATION=1` il device parte senza, dopo un avviso |
| `pipelineCachePath` | vuoto | File della [cache delle pipeline](#cache-delle-pipeline); vuoto vuol dire nessuna cache |

`gpuInfo()` restituisce nome, driver, tipo, identificatori PCI (`vendorId` e `deviceId`, uguali su ogni sistema), versione di Vulkan e memoria video della GPU scelta, utili per il log e per l'interfaccia di debug.

### Il ciclo dei frame

```cpp
while (!window->shouldClose())
{
    device->waitForNextFrame(); // prima di leggere l'input: vedi Latenza
    platform->pumpEvents(*window, input);

    if (device->beginFrame(window->pixelSize()))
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
- Se `beginFrame` restituisce `false` non c'è niente su cui disegnare: salta il frame e riprova al giro successivo. Succede con la finestra ridotta a icona o a dimensione zero, quando la swapchain va ricostruita, o se un'immagine non arriva entro 100 ms, per esempio con la finestra nascosta su Wayland. Così il ciclo non si blocca mai. Conviene chiamarlo a ogni giro, senza controllare prima la finestra: anche i [tempi della CPU](#tempi-della-cpu-e-della-gpu) ne tengono conto.
- Dopo un `true`, registra il frame e chiama `endFrame()` una volta sola: manda il lavoro alla GPU e presenta l'immagine.
- `clearBackbuffer(r, g, b)` vuole un colore **lineare**: la swapchain è sRGB e la conversione la fa la GPU. Un colore preso da un selettore di colori (sRGB) va convertito prima, altrimenti appare più chiaro. È una scorciatoia: per disegnare qualcosa di più di un colore di fondo si usa la `CommandList` (vedi [Disegnare](#disegnare)).
- `backbufferSize()` è la dimensione delle immagini della swapchain. Può differire da quella della finestra, se il sistema ne impone una diversa.
- `waitIdle()` aspetta che la GPU finisca tutto il lavoro. Per distruggere buffer e texture non serve (vedi sotto); il distruttore del device lo chiama da sé.

### Vsync e anisotropia mentre gira

```cpp
device->setVsync(false);  // dal prossimo beginFrame
device->setAnisotropy(16); // subito, dopo aver aspettato la GPU; fuori da un frame

if (const std::optional<kay::rhi::PresentMode> mode = device->presentMode())
{
    kay::logInfo("Presentazione: {}", kay::rhi::toString(*mode)); // "fifo", "mailbox"...
}
```

- `setVsync(acceso)` non cambia subito la swapchain: il `beginFrame` successivo la ricostruisce con il nuovo modo di presentazione, fermando la GPU per un istante come dopo un ridimensionamento. `isVsyncEnabled()` dice cosa è stato chiesto.
- `presentMode()` dice il modo della swapchain in uso: con il vsync è sempre `Fifo`; senza, decide il sistema delle finestre (`Mailbox` dove c'è, altrimenti `Immediate`, altrimenti `Fifo`). È `nullopt` finché non c'è una swapchain: prima del primo frame e su un device senza finestra. Sulla RTX 4060, con Wayland, senza vsync è `Mailbox`; anche llvmpipe con la finestra `offscreen` dà `Mailbox`.
- `setAnisotropy(n)` porta `n` tra 1 e `maxAnisotropy()`, poi aspetta che la GPU finisca (`vkDeviceWaitIdle`) e sostituisce il sampler: i frame in volo leggono il suo descriptor, che non si può cambiare mentre li usano. Va bene per un'impostazione, non per ogni frame. `anisotropy()` dice il valore in uso.
- Entrambe non fanno nulla se il valore non cambia: si possono chiamare a ogni giro del ciclo, come fa `render::applyDeviceSettings`.

### Limite agli fps

```cpp
device->setFrameRateLimit(window->displayRefreshRate()); // per esempio 143,86; 0 toglie il limite

while (!window->shouldClose())
{
    device->waitForNextFrame(); // aspetta qui, prima di leggere l'input
    platform->pumpEvents(*window, input);
    // ... beginFrame, il frame, endFrame ...
}
```

- `setFrameRateLimit(fps)` fa cominciare i frame al più `fps` volte al secondo; `frameRateLimit()` dice il limite in uso. 0, un valore negativo o non valido tolgono il limite; sotto 1 vale 1. Il nuovo limite vale dall'attesa successiva, e richiamarlo con lo stesso valore non fa nulla.
- Senza vsync evita alla GPU di disegnare migliaia di frame che lo schermo non mostra. Con il vsync spento e il limite alla frequenza del monitor (`platform::Window::displayRefreshRate`) i frame seguono il monitor anche dove il sistema delle finestre rallenta il vsync. Succede su KWin mentre lo schermo è catturato, per esempio da una condivisione dello schermo ([ARCHITECTURE.md §9](../../ARCHITECTURE.md#9-stato)). Senza vsync, però, i frame non sono agganciati al refresh: a 144 su un monitor a 143,86 Hz qualche frame resta sullo schermo per due refresh.
- Con il vsync un limite sopra la frequenza del monitor non cambia nulla; uno sotto dà frame irregolari, per esempio 60 su un monitor a 144 Hz. Un divisore della frequenza, come 72 su 144, resta regolare.
- `waitForNextFrame()` aspetta che il frame successivo possa cominciare: il limite, e con la [latenza bassa](#latenza) anche la GPU e lo schermo. Va chiamata all'inizio del giro, prima di leggere l'input, perché l'attesa non invecchi l'input; se il programma non la chiama, aspetta `beginFrame`. Aspetta una volta per frame: fino al `beginFrame` successivo le altre chiamate tornano subito. Non va chiamata tra `beginFrame` ed `endFrame` (assert).
- La scadenza avanza di un periodo alla volta, così l'imprecisione dell'attesa, circa 0,1 ms su Linux, non sposta il ritmo. Un frame in ritardo di più di un periodo fa ripartire il conto da adesso, invece di recuperare con una raffica di frame veloci.
- L'attesa non conta nel [tempo della CPU](#tempi-della-cpu-e-della-gpu): sulla RTX 4060 la sandbox limitata a 144 fps lavora 0,78 ms per frame, e gli fps possibili restano una misura del lavoro.

### Latenza

```cpp
device->setLowLatency(true);

while (!window->shouldClose())
{
    device->waitForNextFrame(); // tutte le attese stanno qui...
    platform->pumpEvents(*window, input); // ...così l'input è fresco
    // ... beginFrame, il frame, endFrame ...
}
```

Di suo il ciclo legge l'input e poi aspetta. Aspetta che la GPU liberi un frame, e con il vsync prepara immagini più in fretta di quanto lo schermo le mostri: la coda si riempie, e ogni immagine arriva quando è già vecchia. `setLowLatency` sposta quelle attese prima dell'input e tiene corta la coda.

- **La GPU:** `waitForNextFrame` aspetta che si liberi il frame, cosa che altrimenti farebbe `beginFrame`. Vale sempre, anche senza vsync, e non costa fps.
- **Lo schermo**, solo con il vsync: lascia in strada meno frame possibile, secondo quanto durano CPU e GPU insieme rispetto al tempo tra due refresh.

| CPU e GPU insieme | Frame ancora in strada quando comincia il successivo |
| --- | --- |
| Meno di metà del tempo tra due refresh | nessuno |
| Fino a quasi tutto | uno |
| Di più | nessun limite: il ritmo lo dà la GPU, e la coda non si forma |

- **Il passaggio da un livello all'altro** chiede 30 frame regolari, e la coda si accorcia un poco alla volta: nessun frame dura più di 1,2 refresh per colpa dell'attesa. Se con zero frame in strada uno arriva tardi, si torna a uno per 20 secondi.
- **Le estensioni:** `VK_KHR_present_id` e `VK_KHR_present_wait`, facoltative. `presentWaitSupported()` dice se ci sono; senza, come su llvmpipe, resta l'attesa della GPU.
- **La misura:** `FrameTimings::latencyMilliseconds` va da quando il programma ha potuto leggere l'input a quando il frame è sullo schermo, per l'ultimo che ci è arrivato. `latencyAvailable` è falso quando nessuno è arrivato, o il driver non lo dice. Ciò che passa tra la mano e il programma, e tra l'immagine e la luce del monitor, resta fuori.

Misurato il 2 gennaio 2027 sulla Radeon di workstation1, livello `room`, schermo virtuale a 60 Hz ([come si rifà](sandbox.md#misurare-la-latenza)), mediane in ms:

| | GPU | Prima | Con la latenza bassa |
| --- | --- | --- | --- |
| 1280×720, preset Low | 5 | 83 | 17–33 |
| 1280×720, preset High | 9,3 | 83 | 33 |
| 1920×1080, preset Medium | 12,8 | 83 | 33 |
| 1920×1080, preset High, con la risoluzione dinamica | 15,1 | 83 | 33 |
| 1920×1080, preset High | 16,7 | 85 | 70 |
| 1920×1080, preset Ultra | 30,4 | 154 | 125 |
| 1920×1080, preset High, senza vsync | 16,9 | 69 | 69, con il 95° percentile da 87–101 a 86–88 |

Gli fps non cambiano. Nei primi due casi 33 ms sono due refresh: uno per preparare il frame, uno per mostrarlo.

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
- `mappedMemory(buffer)` dà accesso diretto alla memoria dei buffer `Upload` e `Readback`; per quelli `GpuOnly` è vuoto. La memoria è coerente: dopo una scrittura non serve nessun flush. La CPU però non deve toccare dati che un frame in volo sta ancora usando: per i dati che cambiano a ogni frame servono `kFramesInFlight` copie (2, in `Device.h`), una per ciascun frame in volo, usate a turno. Il renderer di ImGui fa così con i suoi vertici ([render](render.md#imgui)).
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

Le immagini PNG e JPEG con le loro mipmap si caricano con [import](import.md#caricare-unimmagine), o già pronte con [assets](assets.md#leggere-i-file-cotti).

| `Format` | Uso | Byte per pixel |
| --- | --- | --- |
| `Rgba8Srgb` | Colori (albedo): gli shader li leggono già convertiti in lineare | 4 |
| `Rgba8Unorm` | Dati (normal map, rugosità, maschere) | 4 |
| `Bgra8Srgb` | Il formato della swapchain, se la GPU lo offre (altrimenti `Rgba8Srgb`): `backbufferFormat()` dice quale | 4 |
| `Rgba16Float` | Colori HDR, render target | 8 |
| `Rg11b10Float` | Colori HDR senza segno né alpha, render target (M14.4): la luce delle lightmap. Il blu ha un bit in meno: 3% al massimo di errore | 4 |
| `Rg16Snorm` | Normali del G-buffer | 4 |
| `Rg16Float` | Due valori con la virgola, render target: l'occlusione ambientale prima del filtro, con la profondità (M5.3); in M6.4 la velocità per la TAA | 4 |
| `R8Unorm` | Un valore da 0 a 1, render target: l'occlusione ambientale (M5.3) | 1 |
| `Rg8Unorm` | Due valori da 0 a 1, render target: i bordi trovati da SMAA (M16.2) | 2 |
| `R16Float` | Un valore con la virgola, render target: l'occlusione ambientale filtrata a mezza risoluzione (M7.0) | 2 |
| `R32Float` | Un valore con la virgola a piena precisione, render target: la copia della profondità a mezza risoluzione per l'occlusione ambientale (M7.0) | 4 |
| `D32Float` | Profondità, con la Z invertita | 4 |
| `Bc7Srgb`, `Bc7Unorm` | Colori, o fino a quattro numeri, compressi (M8.3): solo da leggere negli shader | 1 |
| `Bc5Unorm` | Due numeri compressi, in rosso e verde: x e y di una normal map (M8.3) | 1 |
| `Bc4Unorm` | Un numero compresso, nel rosso: una maschera (M8.3) | 0,5 |
| `Bc6hUfloat` | Luce compressa: tre numeri con la virgola, da 0 a 65.504 (M14.3). Serve alle lightmap | 1 |

| `TextureUsage` | Permette di |
| --- | --- |
| `Sampled` | Leggerla dagli shader tramite l'array bindless e caricarla con `uploadTexture` |
| `ColorAttachment` | Disegnarci dentro come target di colore; solo con un livello di mipmap |
| `DepthAttachment` | Usarla come buffer di profondità (solo `D32Float`); solo con un livello di mipmap |
| `Storage` | Leggerla e scriverla dagli shader compute; solo con un livello di mipmap |
| `CopySource` | Rileggerla con `readTexture` |

Gli usi si combinano con `|`. Chiedi solo quelli che servono: su alcune GPU un uso in più costa velocità, per esempio perché spegne la compressione.

**Più campioni per pixel** (MSAA, M6.6): `TextureDesc::samples` vale 1 (il default), 2, 4 o 8. Una texture a più campioni ha un livello di mipmap, è un target (`ColorAttachment` o `DepthAttachment`, più `Sampled` per leggerla negli shader) e non può essere `Storage` né `CopySource`: non si carica e non si rilegge. I suoi pixel arrivano in una texture a un campione con il resolve di `beginRendering` ([Disegnare](#disegnare)). `supportedSampleCounts(formato)` dà i conteggi che la GPU supporta per quel formato, come target e come texture letta dagli shader, in una maschera con un bit per conteggio (il bit 4 per 4 campioni): Vulkan garantisce 1 e 4. Un conteggio non supportato fa fallire `createTexture` con un messaggio.

**Cubemap** (M15.2): con `TextureDesc::cube` la texture ha sei facce quadrate, e gli shader la leggono con una direzione. Può essere solo `Sampled`. Ogni livello si carica come un'immagine sola, sei volte più alta: +X, −X, +Y, −Y, +Z e −Z, una sotto l'altra. [`math::cubeDirection`](math.md#cubemap) dice che direzione mostra ogni texel.

- `createTexture` controlla la descrizione e il supporto del formato sulla GPU; se qualcosa non va, scrive il motivo nel log e restituisce un handle non valido. Una texture `Sampled` o `Storage` riceve subito il suo posto negli array bindless.
- `uploadTexture(texture, livello, pixel)` vuole esattamente i byte di quel livello, `formatImageBytes(formato, larghezza, altezza)`: larghezza × altezza × byte per pixel, righe dall'alto, senza spazi. Nei formati BC sono blocchi interi di 4 × 4 pixel, anche per un livello di 1 × 1 (`formatBlock` ne dà lato e byte). Come `uploadBuffer`, la copia arriva alla GPU al successivo `flushUploads`, `beginFrame` o `endFrame`; dopo, gli shader possono leggere la texture. Un livello più grande del buffer di staging viene copiato a fasce di righe.
- `readTexture(texture, livello)` restituisce i byte di un livello, nello stesso formato di `uploadTexture`. Aspetta la GPU: serve a test e strumenti. Vuole l'uso `CopySource`.
- `textureIndex(texture)` è l'indice della texture negli array bindless degli shader (`gTextures`, `gStorageTexturesRgba16f`, `gTexturesMultisampled` per quelle a più campioni e `gCubeTextures` per le cubemap, in [shader](shader.md#texture-bindless)).
- `canDrawInto(formato)` dice se la GPU può disegnare in una texture di quel formato e poi leggerla. Serve per `Rg11b10Float`, che Vulkan non garantisce; per i formati del G-buffer è sempre sì.
- `destroyTexture(texture)` funziona come `destroyBuffer`. In più, l'indice bindless torna libero solo quando la GPU ha finito con la texture: un frame in volo non legge mai un descriptor riscritto.
- `replaceTexture(texture, nuova)` mette l'immagine di `nuova` al posto di quella di `texture`, che tiene handle e indice bindless: chi la usa non si accorge di nulla, anche se dimensione e formato sono altri. `nuova` si distrugge, insieme all'immagine vecchia. Serve durante lo sviluppo, quando un file cambia su disco: **aspetta che la GPU finisca tutto**, quindi non va chiamata a ogni frame. Chi cambia texture di continuo ne crea una nuova e cambia l'indice dove si legge, come [`render::GpuAssets`](render.md#un-pezzo-alla-volta). Le due texture sono `Sampled` e nessun pass ci disegna dentro; si può chiamare anche dentro un frame, e allora i disegni già registrati mostrano l'immagine nuova.
- Una texture appena creata ha un contenuto indefinito finché qualcosa non la scrive.

### Caricamenti che non aspettano

```cpp
#include "kay/rhi/Device.h"

// `mesh` è uno shared_ptr<const Mesh>: il device lo tiene finché non ha copiato i byte.
const kay::rhi::UploadTicket ticket =
    device->uploadBufferAsync(vertices, 0, std::as_bytes(std::span(mesh->vertices)), mesh);
if (!ticket.isValid())
{
    return false; // il motivo è nel log
}

// A ogni frame, dopo beginFrame:
if (device->isUploadComplete(ticket))
{
    // da qui in poi i comandi possono leggere il buffer
}
```

`uploadBuffer` e `uploadTexture` fermano la CPU finché la GPU non ha finito: vanno bene per test, strumenti e schermate ferme. Per caricare mentre si gioca ci sono `uploadBufferAsync` e `uploadTextureAsync`, che mettono la richiesta in coda e tornano subito.

- **Chi tiene i dati:** il device non li copia al momento della chiamata, li legge nei frame successivi. `owner`, uno `shared_ptr` qualsiasi, li tiene in vita, e il device lo lascia appena ha copiato l'ultimo byte.
- **Quando si può usare:** `isUploadComplete(ticket)` diventa vero in `beginFrame`. Fino ad allora nessun comando può usare il buffer (nei byte caricati) o la texture. I caricamenti si completano nell'ordine in cui sono stati chiesti.
- **`uploadTextureAsync`** vuole tutti i livelli insieme, dal più grande, e una texture mai scritta. `uploadBufferAsync` vuole un pezzo di buffer che nessun frame sta usando.
- **Quanto per frame:** `beginFrame` copia al massimo `uploadBytesPerFrame` byte, dividendo i dati grandi in pezzi. Un valore più alto accorcia il caricamento e allunga i frame, perché è la CPU a copiare i dati nella memoria di staging.
- **Distruggere durante un caricamento** si può sempre: ciò che è ancora in coda si dimentica, ciò che la GPU sta copiando si libera quando ha finito. Il biglietto risulta completo anche in quel caso.
- **Con la finestra nascosta** il caricamento continua, perché anche un `beginFrame` che salta il frame lo porta avanti. Un device senza finestra chiama `updateUploads()`.
- `waitForUploads()` aspetta che siano finiti tutti; `uploadStats()` dice quanti ne mancano e quanti byte restano da copiare.

`uploadQueue()` dice quale coda della GPU fa le copie:

| `UploadQueue` | Quando | Effetto |
| --- | --- | --- |
| `Transfer` | La GPU ha una famiglia di code che sa solo copiare, come le GPU NVIDIA | Le copie corrono accanto ai frame |
| `Compute` | Non c'è, ma c'è una famiglia per il calcolo, come sulle Radeon integrate provate | Anche queste corrono accanto ai frame |
| `Graphics` | La GPU ha una sola famiglia, come llvmpipe, oppure `KAY_TRANSFER_QUEUE=0` | Le copie vengono prima del frame, e ne allungano il tempo della GPU |

Con le prime due ogni risorsa cambia proprietario: la coda delle copie la rilascia, e il primo frame che comincia dopo la acquisisce. Lo fa `rhi` da solo.

### Il descriptor set globale

Il device crea un solo descriptor set, con sei binding (`kay/rhi/Bindless.h`, specchiato in `shaders/common/bindless.slang`):

| Binding | Contenuto | Capienza |
| --- | --- | --- |
| 0 | Texture campionate, all'indice `textureIndex` | 16384 |
| 1 | Sampler fissi | 4 |
| 2 | Texture storage, all'indice `textureIndex` | 4096 |
| 3 | Sampler di confronto (M6.3) | 1 |
| 4 | Texture campionate a più campioni (M6.6), all'indice `textureIndex` | 16384 |
| 5 | Cubemap (M15.2), all'indice `textureIndex` | 16384 |

| Sampler | Filtro | Bordi | Uso |
| --- | --- | --- | --- |
| `kSamplerLinearRepeat` (0) | Trilineare e anisotropico (`DeviceDesc::anisotropy`, `setAnisotropy`) | Ripetuti | Superfici |
| `kSamplerLinearClamp` (1) | Trilineare | Bloccati | Pass a schermo intero |
| `kSamplerNearestRepeat` (2) | Nearest | Ripetuti | Pixel art, tabelle |
| `kSamplerNearestClamp` (3) | Nearest | Bloccati | Un texel di un render target |

#### Sampler di confronto

Al binding 3 c'è `kComparisonSamplerShadow` (0), il sampler delle shadow map (M6.3). Non restituisce il valore dei texel ma il risultato di un confronto: per ognuno dei 4 texel attorno al punto, 1 se la profondità data è maggiore o uguale a quella memorizzata (`GREATER_OR_EQUAL`, perché con la Z invertita più grande vuol dire più vicino), 0 altrimenti, e interpola i quattro risultati come un filtro bilineare. Fuori dalla texture il bordo vale profondità 0, cioè l'infinito: il punto risulta illuminato. Niente mipmap. Negli shader lo usa `compareDepth(textureIndex, uv, profondità)` di `bindless.slang`.

Sta in un binding suo, e non tra i sampler fissi, perché Slang rifiuta due dichiarazioni di tipo diverso sullo stesso binding.

Per la stessa ragione le texture a più campioni stanno al binding 4 e non allo 0: slangc dà un warning, che la build tratta come errore, per un array `Texture2DMS` sullo stesso binding di `gTextures`. Il binding 4 usa gli stessi indici dello 0, quelli degli handle, e una texture sta nell'uno o nell'altro secondo i suoi campioni. Lo stesso vale per le cubemap, al binding 5. Per restare nei limiti della GPU sulle immagini campionate i tre binding si dividono `maxPerStageDescriptorUpdateAfterBindSampledImages`: su tutte le GPU supportate il limite è molto più alto, e la capienza resta 16384.

Le capienze si riducono ai limiti della GPU, se sono più bassi (non succede su nessuna GPU supportata); l'anisotropia anche, fino al limite della GPU (`maxAnisotropy()`). Gli indici degli handle sono gli indici bindless, quindi le texture vive insieme non possono superare la capienza: oltre, `createTexture` fallisce con un messaggio.

### Pipeline

```cpp
#include "kay/core/File.h"
#include "kay/rhi/Device.h"

const std::optional<std::vector<std::byte>> spirv = kay::readBinaryFile(basePath / "shaders" / "mesh.spv");
if (!spirv)
{
    return false; // il motivo è già nel log
}
kay::rhi::GraphicsPipelineDesc desc;
desc.shader = *spirv; // viene copiato: si può liberare dopo
desc.colorFormats = {device->backbufferFormat()};
desc.depthFormat = kay::rhi::Format::D32Float;
desc.depthTest = true;
desc.depthWrite = true;
desc.debugName = "Mesh";
const kay::rhi::PipelineHandle pipeline = device->createGraphicsPipeline(desc);
if (!pipeline)
{
    return false; // il motivo è già nel log, per esempio un entry point che manca
}
```

| Campo di `GraphicsPipelineDesc` | Default | Significato |
| --- | --- | --- |
| `shader` | vuoto | Il modulo SPIR-V scritto dalla build (`bin/shaders/<nome>.spv`) |
| `shaderPath` | vuoto | Il file da cui viene `shader`: `reloadShaders` lo rilegge (vedi sotto). Vuoto: la pipeline non si ricarica mai |
| `vertexShader`, `vertexShaderPath` | vuoti | Il modulo SPIR-V con il vertex shader, e il suo file, quando `shader` ha solo i fragment shader. Serve ai fragment shader che usano i subgroup (`WaveActiveAllEqual` e simili): alcune GPU, come llvmpipe, li hanno lì e non nei vertex shader, e rifiutano un modulo con entrambi. Con `shaderPath` va dato anche `vertexShaderPath`: `reloadShaders` rilegge i due file |
| `vertexEntryPoint` | `"vsMain"` | Entry point del vertex shader |
| `fragmentEntryPoint` | `"psMain"` | Entry point del fragment shader; vuoto per una pipeline che scrive solo la profondità |
| `colorFormats` | vuoto | Formati dei target di colore, in ordine, al massimo `kMaxColorTargets` (8; 4 fino a M6.3) |
| `depthFormat` | `Undefined` | Formato della profondità; `Undefined` vuol dire nessuna |
| `samples` | `1` | Campioni per pixel, 1, 2, 4 o 8: gli stessi dei target in cui disegna (M6.6) |
| `topology` | `TriangleList` | Anche `TriangleStrip`, `LineList`, `PointList` |
| `cullMode` | `Back` | Triangoli scartati: `None`, `Back`, `Front`. Sono davanti quelli in senso antiorario sullo schermo, come in glTF |
| `depthTest`, `depthWrite` | `false` | Test e scrittura della profondità; vogliono un `depthFormat` |
| `depthCompare` | `GreaterOrEqual` | Con la Z invertita la superficie più vicina ha la profondità maggiore |
| `depthBias` | `false` | La pipeline sposta la profondità che scrive del bias che `CommandList::setDepthBias` dà, contro l'acne delle shadow map ([vedi sotto](#bias-di-profondità)) |
| `blend` | `Opaque` | `Opaque`: il colore nuovo sostituisce quello del target. `Alpha`: lo fonde con l'alpha "dritta" (non premoltiplicata), come la vuole ImGui. `Additive`: lo somma, come il pass "Lighting" di [render](render.md#lilluminazione) fa con la luce di ogni superficie. `Premultiplied` (M9.4): lo fonde con l'alpha già moltiplicata nel colore, come il pass "Transparent". Vale per tutti i target di colore |
| `keptColorTargets` | `0` | Un bit per target di colore: la pipeline lascia com'è il target `i` se il bit `i` è acceso (maschera di scrittura vuota), per un fragment shader che lì non scrive nulla. Il target resta nel rendering, perché le altre pipeline dello stesso rendering lo usano: in [render](render.md#il-jitter-e-la-velocity) le parti ferme non scrivono la velocity (M7.0). Chiede la funzione `independentBlend` |
| `debugName` | vuoto | Nome per RenderDoc e per i messaggi |

- Non c'è vertex input: gli shader leggono i vertici da un buffer, tramite l'indirizzo passato nelle push constant (vedi [shader](shader.md)). Gli indici invece passano dall'index buffer, per il disegno indicizzato.
- Tutte le pipeline usano lo stesso layout: il set globale e 128 byte di push constant.
- Con `BlendMode::Alpha` il colore diventa `nuovo × alpha + vecchio × (1 − alpha)` e l'alpha `alpha + alphaVecchio × (1 − alpha)`. La fusione avviene sui valori lineari: su un target sRGB, come la swapchain, la GPU converte il colore del target in lineare, fonde e riconverte. Per questo le trasparenze vengono un po' diverse da quelle dei programmi che fondono direttamente i valori sRGB.
- Con `BlendMode::Additive` colore e alpha diventano `nuovo + vecchio`. Su un target `Rgba16Float` la somma supera 1, e un test lo controlla (`tests/rhi/DrawTests.cpp`); su un target `Unorm` si ferma a 1. Chi non vuole cambiare l'alpha del target scrive alpha 0.
- Con `BlendMode::Premultiplied` colore e alpha diventano `nuovo + vecchio × (1 − alpha)`: lo shader moltiplica già il colore per l'alpha. Un colore con alpha 0 si somma e basta, quindi una sola pipeline può coprire e illuminare.
- `createComputePipeline` riceve una `ComputePipelineDesc`: `shader`, `shaderPath`, `entryPoint` (di default `"csMain"`) e `debugName`.
- Prima di passare lo SPIR-V al driver, `rhi` controlla che sia un modulo SPIR-V e che contenga gli entry point, dello stadio giusto. Se qualcosa non va, o se la descrizione è incoerente (per esempio un formato di profondità tra quelli di colore), scrive il motivo nel log e restituisce un handle non valido.
- `destroyPipeline(pipeline)` funziona come `destroyBuffer`: l'handle scade subito, la pipeline se ne va quando la GPU ha finito i frame che possono usarla.
- Il log, a livello debug, dice quanto è durata ogni creazione.

#### Bias di profondità

M6.3. Una pipeline con `depthBias` vuole, dopo `bindPipeline` e prima di disegnare, `commands.setDepthBias(costante, pendenza)`. La profondità di ogni triangolo si sposta di `costante` volte la più piccola differenza che il formato distingue a quella profondità, più `pendenza` volte quanto la profondità cambia lungo il triangolo in un pixel; non c'è limite al bias. Con la Z invertita, per allontanare la profondità dalla luce i due fattori vanno negativi. Legare una pipeline senza `depthBias` dimentica il bias, come in Vulkan: va ridato dopo il prossimo `bindPipeline`. Un assert controlla che ci sia.

### Ricaricare gli shader

Durante lo sviluppo si cambia uno shader, lo si ricompila e si vuole vedere il risultato senza riavviare. Basta dare a ogni pipeline il file da cui viene il suo SPIR-V:

```cpp
const std::filesystem::path path = basePath / "shaders" / "mesh.spv";
const std::optional<std::vector<std::byte>> spirv = kay::readBinaryFile(path);
kay::rhi::GraphicsPipelineDesc desc;
desc.shader = *spirv;
desc.shaderPath = path;
// ... il resto come sopra ...

// più tardi, dopo aver ricompilato gli shader, fuori da un frame:
const kay::rhi::ShaderReloadResult result = device->reloadShaders();
```

- `reloadShaders()` rilegge il file di ogni pipeline che ne ha uno; un file usato da più pipeline si legge una volta sola. Se lo SPIR-V è cambiato, ricostruisce la pipeline con lo stesso stato e la lascia sotto lo **stesso handle**: chi la usa non deve fare nulla, e dal prossimo `bindPipeline` disegna con lo shader nuovo. La pipeline vecchia se ne va quando la GPU ha finito i frame che possono usarla, come con `destroyPipeline`.
- Se il file nuovo non si legge, non è SPIR-V, non ha gli entry point della pipeline o il driver lo rifiuta, la pipeline tiene lo shader che aveva e il log dice perché.
- Il risultato conta le pipeline con un file (`checked`), quelle ricostruite (`reloaded`) e quelle rimaste con lo shader vecchio per un errore (`failed`). Un file non cambiato non costa nulla oltre alla lettura: il confronto usa un hash dello SPIR-V.
- Non si chiama mentre si registrano comandi (dentro un frame o dentro `submitImmediate`). Rilegge file e può compilare pipeline: va chiamata su richiesta, non a ogni frame. Nella sandbox la chiama F5, dopo aver ricompilato gli shader con CMake ([sandbox](sandbox.md)).

### Disegnare

```cpp
#include "kay/rhi/CommandList.h"

if (device->beginFrame(window->pixelSize()))
{
    kay::rhi::CommandList commands = device->commandList();
    commands.transition(depth, kay::rhi::TextureState::DepthAttachment);

    kay::rhi::RenderingDesc rendering;
    rendering.colorTargets[0] = {device->backbuffer(), kay::rhi::LoadOp::Clear, {0.02f, 0.02f, 0.04f, 1.0f}};
    rendering.depthTarget = {depth, kay::rhi::LoadOp::Clear, 0.0f};
    commands.beginRendering(rendering);
    commands.bindPipeline(pipeline);
    commands.pushConstants(constants); // la stessa struct dello shader, al massimo 128 byte
    commands.bindIndexBuffer(indices); // indici a 16 bit
    commands.drawIndexed(36);
    commands.endRendering();
    device->endFrame();
}
```

Con il render graph di [render](render.md) barriere, `beginRendering` ed `endRendering` li registra il grafo: chi scrive un pass dichiara solo cosa legge e cosa scrive.

- `device->commandList()` dà i comandi del frame, tra `beginFrame` ed `endFrame`. È un piccolo riferimento al device: si copia e si passa alle funzioni, ma vale solo fino a `endFrame`.
- `device->backbuffer()` è l'immagine della swapchain del frame, una texture già nello stato `ColorAttachment`; `endFrame` la presenta. Va chiesta a ogni frame. Le pipeline che disegnano lì usano `backbufferFormat()`, noto fin dalla creazione del device.
- `beginRendering` riceve fino a `kMaxColorTargets` (8) target di colore e uno di profondità. Per ognuno dice se il contenuto si conserva (`Load`), si pulisce (`Clear`) o non interessa (`DontCare`, quando ogni pixel verrà ridisegnato). I target hanno tutti la stessa dimensione, gli stessi campioni e un solo livello di mipmap, e la pipeline ha i loro campioni. Con `RenderingDesc::width` e `height` si disegna solo nell'angolo in alto a sinistra dei target, di quella misura: viewport, scissor, pulizie e resolve restano lì dentro. Serve alla [risoluzione dinamica](render.md#la-risoluzione-dinamica).
- **Resolve:** un target a più campioni può nominare una texture a un campione, dello stesso formato e della stessa dimensione (`ColorTarget::resolve`, `DepthTarget::resolve`), che a fine rendering riceve la media dei campioni di ogni pixel per il colore e il campione 0 per la profondità. La texture di destinazione è nello stato del target (`ColorAttachment` o `DepthAttachment`) e il suo contenuto di prima si perde. Viewport e scissor coprono tutto il target, con Y verso l'alto.
- `setScissor(x, y, larghezza, altezza)` limita i disegni seguenti a un rettangolo, in pixel dall'angolo in alto a sinistra dei target. Si chiama dentro un rendering e vale fino al prossimo `setScissor` o a `endRendering`. La parte del rettangolo che esce dai target viene tagliata, e un rettangolo vuoto, o del tutto fuori, non lascia passare nulla.
- Il colore di pulizia è lineare, come tutto ciò che scrivono gli shader. La profondità si pulisce a 0, cioè all'infinito con la Z invertita.
- `pushConstants(valore, offset)` copia una struct che tutti gli stadi leggono: al massimo 128 byte, offset e dimensione multipli di 4. La struct C++ deve avere lo stesso layout di quella dello shader: conviene controllarlo con `static_assert` su `sizeof` e `offsetof`.
- `bindIndexBuffer(buffer, tipo, offset)` vuole un buffer creato con `indexData`; il tipo è `IndexType::U16` (default) o `U32`.
- `draw`, `drawIndexed` e `dispatch` hanno i parametri soliti di Vulkan: numero di istanze, primo indice o vertice, gruppi di lavoro. `dispatch` lancia una pipeline compute e si chiama fuori da un rendering.

#### Disegni registrati da più thread

Un rendering con migliaia di disegni si può registrare in più **parti**, ognuna su un thread diverso (M7.7):

```cpp
rendering.parts = 4; // al massimo kMaxRenderingParts, 64; 0, il default: tutto nella lista di sempre
commands.beginRendering(rendering);
jobs->parallelFor(4, 1, [&](kay::u32 begin, kay::u32 end, kay::u32)
{
    for (kay::u32 i = begin; i < end; ++i)
    {
        kay::rhi::CommandList part = commands.beginPart(i); // la lista di questa parte, da qualsiasi thread
        part.bindPipeline(pipeline);                        // ogni parte parte da zero
        part.bindIndexBuffer(indices);
        // ... i disegni della parte i
        part.endPart();
    }
});
commands.endRendering(); // dal thread che ha aperto il rendering, quando tutte le parti sono chiuse
```

- Ogni parte è un command buffer che riprende il rendering della precedente. Pulizia dei target e resolve avvengono una volta sola, nella prima e nell'ultima.
- La GPU esegue le parti **nell'ordine dei loro numeri**, qualunque sia l'ordine in cui i thread le registrano o le finiscono. Il risultato è quello di un rendering registrato da un thread solo.
- Ogni parte si apre una volta sola, e una `CommandList` si usa da un thread alla volta. Parti diverse si registrano insieme.
- Una parte non eredita nulla: pipeline, index buffer, push constant e scissor vanno dati di nuovo. Dopo `endRendering` anche la lista principale ha dimenticato la sua pipeline.
- In una parte vanno solo disegni e ciò che serve loro, più le etichette di debug, che si chiudono prima di `endPart`. Barriere, `dispatch`, timer e marcatori restano nella lista principale: in una parte sono un assert.
- Con `parts` diverso da 0, tra `beginRendering` ed `endRendering` la lista principale non registra nulla.
- Conviene solo con molti disegni: sotto il migliaio svegliare gli altri thread costa quanto si risparmia ([le misure](render.md#disegni-su-più-thread)). Con il render graph non serve farlo a mano: c'è `PassBuilder::executeDraws`.

### Stati delle texture e barriere

Le barriere sono esplicite: prima di usare una texture in un modo nuovo, e dopo averla scritta, la si porta nello stato giusto con una barriera, fuori da un rendering. Il render graph le calcola da solo ([render](render.md)); chi usa `rhi` direttamente le registra con `transition` o con `barriers`.

```cpp
// Una texture alla volta, conservando il contenuto:
commands.transition(depth, kay::rhi::TextureState::DepthAttachment);

// Più texture con un solo comando. discard: il contenuto non serve, la GPU può non conservarlo.
const std::array<kay::rhi::TextureBarrier, 2> barriers = {
    kay::rhi::TextureBarrier{hdr, kay::rhi::TextureState::ColorAttachment, true},
    kay::rhi::TextureBarrier{shadowMap, kay::rhi::TextureState::ShaderRead}};
commands.barriers(barriers);
```

| `TextureState` | Per | Uso richiesto |
| --- | --- | --- |
| `ShaderRead` | Campionarla dagli shader | `Sampled` |
| `ColorAttachment` | Disegnarci come target di colore | `ColorAttachment` |
| `DepthAttachment` | Usarla come profondità | `DepthAttachment` |
| `Storage` | Leggerla e scriverla da un compute shader | `Storage` |

- Una barriera aspetta che il lavoro registrato prima abbia finito con la texture, anche quando lo stato non cambia, e rende visibili le sue scritture. `rhi` sa in che stato è ogni texture, quindi aspetta solo gli stadi di quello stato: da `ColorAttachment` l'uscita del colore, da `DepthAttachment` i test di profondità e l'uscita del colore, perché Vulkan fa lì anche il resolve della profondità, da `ShaderRead` e `Storage` gli shader. Da `ShaderRead` non c'è nulla da rendere visibile: basta l'attesa.
- Per esempio un buffer di profondità condiviso dai due frame in volo si porta in `DepthAttachment` a ogni frame, così le scritture di un frame non si sovrappongono a quelle del precedente.
- `discard` (in `TextureBarrier`) dice che il contenuto non serve più: la barriera parte dallo stato indefinito, e su alcune GPU risparmia il lavoro di conservarlo. Serve per i target che stanno per essere puliti o coperti del tutto. La barriera aspetta comunque il lavoro precedente.
- In una chiamata a `barriers` ogni texture compare una volta sola; più di 16 barriere vengono registrate in più comandi.
- `textureState(texture)` dice lo stato in cui la lasciano i comandi registrati finora; `nullopt` finché il contenuto è indefinito, cioè prima della prima barriera. Il render graph lo usa per controllare lo stato dichiarato delle texture importate.
- Un target appena creato va portato in `ColorAttachment` o `DepthAttachment` prima del primo `beginRendering`.
- Dopo `uploadTexture` una texture è già in `ShaderRead`; `readTexture` la rimette nello stato in cui l'ha trovata.

**I buffer** non hanno uno stato, e quelli che gli shader leggono soltanto non hanno bisogno di barriere. Ne serve una quando uno shader ne scrive uno e qualcuno dopo lo legge o lo riscrive:

```cpp
commands.bindPipeline(histogram); // un compute shader che scrive in `state`
commands.pushConstants(constants);
commands.dispatch(groupsX, groupsY);
commands.bufferBarriers(std::array{state}); // il dispatch seguente vede ciò che il primo ha scritto
commands.bindPipeline(adapt);
commands.dispatch(1);
```

- Dopo `bufferBarriers` il lavoro registrato prima, anche nei frame precedenti, ha finito con quei buffer, e ciò che gli shader vi hanno scritto è visibile agli shader che seguono, a `bindIndexBuffer` per i buffer con `indexData`, e alla CPU per quelli `Readback` quando la GPU ha finito i comandi.
- Si registra fuori da un rendering. Il render graph non la registra da solo, perché conosce solo le texture: lo fa il pass che scrive il buffer.
- La sync validation non segue gli accessi che passano dall'indirizzo di un buffer: una barriera dimenticata non dà messaggi.

### Comandi senza finestra

```cpp
const bool ok = device->submitImmediate(
    [&](kay::rhi::CommandList& commands)
    {
        commands.transition(target, kay::rhi::TextureState::ColorAttachment);
        // beginRendering, draw, endRendering...
    });
const std::optional<std::vector<std::byte>> pixels = device->readTexture(target, 0);
```

- `submitImmediate(funzione)` manda prima i caricamenti in sospeso, poi registra i comandi con la funzione, li invia alla GPU e aspetta che finiscano. Serve a test, strumenti e lavori una tantum durante il caricamento; funziona anche su un device senza finestra.
- Non si chiama dentro un frame, e la funzione non può caricare né rileggere risorse: sono assert. Può invece distruggerle: ciò che distrugge se ne va dopo che i comandi sono stati eseguiti.
- I timer della GPU qui non registrano nulla, perché non c'è un frame a cui riportare i tempi; le etichette di debug funzionano.

### Ray query

Un raggio chiede alla GPU qual è il primo triangolo sulla sua strada. Per rispondere in fretta la GPU ha bisogno di una *struttura di accelerazione*, che si costruisce una volta: una per ogni mesh, e una per la scena che mette le mesh al loro posto.

```cpp
kay::rhi::DeviceDesc desc;
desc.rayQueries = true;
std::optional<kay::rhi::Device> device = kay::rhi::Device::create(desc);
if (!device->rayQueriesSupported())
{
    // La GPU non le ha: il device c'è lo stesso, e funziona per tutto il resto.
}

kay::rhi::RayGeometry part;       // i triangoli di un materiale; i buffer hanno BufferDesc::rayGeometry
part.vertices = vertices;
part.vertexStride = 48;
part.vertexCount = vertexCount;
part.indices = indices;
part.indexCount = indexCount;
const auto mesh = device->createRayMesh({&part, 1}, "sedia");

kay::rhi::RayInstance instance;   // la mesh nel mondo, con un numero per riconoscerla nello shader
instance.mesh = mesh;
instance.number = 7;
const auto scene = device->createRayScene({&instance, 1}, "stanza");
constants.scene = device->accelerationStructureAddress(scene); // una push constant da 8 byte
```

Nello shader, in Slang:

```hlsl
RayQuery<RAY_FLAG_NONE> query;
query.TraceRayInline(RaytracingAccelerationStructure(gPush.scene), RAY_FLAG_NONE, 0xff, ray);
while (query.Proceed()) { /* solo per le geometrie non opache: qui lo shader decide se il raggio passa */ }
if (query.CommittedStatus() != COMMITTED_NOTHING) { /* CommittedInstanceID() è il numero dell'istanza */ }
```

- `createRayMesh` e `createRayScene` aspettano la GPU: si usano mentre si carica, non in ogni frame. I buffer dei vertici servono solo durante la costruzione.
- Il davanti di un triangolo è quello di tutto l'engine: i vertici in senso antiorario. Conta la mesh com'è: un'istanza specchiata non lo cambia.
- Una scena si distrugge prima delle sue mesh. Ciò che resta se ne va con il device.
- L'esempio completo è [RayQueryTests.cpp](../../tests/rhi/RayQueryTests.cpp).

Chi le ha:

| GPU | Ray query |
| --- | --- |
| RTX 4060 | Sì; da provare con l'engine |
| Radeon 610M (RADV) | Sì, secondo il driver; da provare |
| Radeon del Ryzen 3 5300U (RADV) | Solo con `RADV_EXPERIMENTAL=emulate_rt`: il driver fa i conti con gli shader, più lentamente |
| llvmpipe | Sì, sulla CPU |

### Cache delle pipeline

Creare una pipeline vuol dire compilare gli shader per la GPU, decine di millisecondi l'una. La cache conserva il risultato su disco:

```cpp
kay::rhi::DeviceDesc desc;
// ...
if (const std::optional<std::filesystem::path> userData = platform->userDataPath())
{
    desc.pipelineCachePath = *userData / "pipeline-cache.bin";
}
```

- Il device carica il file quando nasce e lo salva quando viene distrutto. Il salvataggio sostituisce il file tutto in una volta (`replaceBinaryFile` di [core](core.md#file)), così un crash non lascia un file a metà.
- Un file scritto da un'altra GPU o da un altro driver, o rovinato, viene ignorato con un messaggio di livello info, e alla fine sovrascritto. Chi alterna due GPU sullo stesso file, per esempio con `KAY_GPU=llvmpipe`, riparte ogni volta senza cache.
- Se il file non si può scrivere, il log riporta un avviso e il programma continua.
- Ogni driver decide cosa conservare: llvmpipe non salva nulla oltre all'intestazione di 32 byte.
- Se il driver restituisce una cache più corta dell'intestazione che annuncia, come llvmpipe di Mesa 26.2.5 (20 byte), il device non la salva, cancella il file vecchio e lo scrive nel log con un messaggio di livello info: le pipeline si ricompilano a ogni avvio, ma senza errori.

### Tempi della CPU e della GPU

```cpp
kay::rhi::CommandList commands = device->commandList();
commands.beginTimer("Cube");
// ... i comandi del cubo ...
commands.endTimer();
device->endFrame();

// In qualunque momento, per esempio per il pannello di debug:
const kay::rhi::FrameTimings& timings = device->frameTimings();
kay::logInfo("frame {}: CPU {:.2f} ms, GPU {:.2f} ms", timings.frameNumber, timings.cpuMilliseconds,
             timings.gpuMilliseconds);
for (const kay::rhi::GpuTimerResult& timer : timings.timers)
{
    kay::logInfo("{:{}}{}: {:.3f} ms", "", timer.depth * 2, timer.name, timer.milliseconds);
}
```

- `beginTimer(nome)` ed `endTimer()` misurano il lavoro della GPU registrato tra le due chiamate. I timer si annidano e si possono aprire e chiudere dentro o fuori da un rendering, ma vanno chiusi tutti prima di `endFrame`. Al massimo `kMaxGpuTimers` (64) per frame. In `submitImmediate` non registrano nulla.
- I risultati arrivano dopo, perché la GPU lavora un paio di frame dietro la CPU. `beginFrame` li legge quando lo slot del frame torna libero, quindi senza aspettare la GPU. `frameTimings()` restituisce i tempi dell'ultimo frame finito, di solito di due frame prima; `frameNumber` dice di quale frame sono, contando da 1, ed è 0 finché nessun frame è finito. I tempi di ogni frame arrivano una volta sola e in ordine: per raccoglierli tutti basta guardare quando `frameNumber` cambia.
- Il tempo della GPU del frame (`gpuMilliseconds`) va dal suo primo comando all'ultimo. L'attesa dell'immagine della swapchain non conta, perché il frame aspetta l'immagine prima di cominciare.
- Ogni timestamp aspetta la fine di tutto il lavoro registrato prima: due timer consecutivi non si sovrappongono, e un timer non supera mai quello che lo contiene né il frame. Il lavoro che la GPU esegue in parallelo a cavallo tra due timer conta nel primo.
- Il tempo della CPU (`cpuMilliseconds`) va dalla fine dell'`endFrame` precedente all'invio del frame, meno le attese: quelle di `waitForNextFrame` e quelle di `beginFrame`, che uno slot si liberi e che arrivi l'immagine della swapchain. Conta quindi anche il lavoro dell'applicazione tra un frame e l'altro, come eventi e aggiornamento della scena, ma non i tempi morti del vsync. La presentazione resta fuori: con il vsync alcuni driver aspettano il monitor proprio lì (Mesa con Wayland), e su NVIDIA costa meno di 0,1 ms. Dopo un frame saltato il conteggio riparte da `beginFrame`, così la pausa del ciclo non conta. Una pausa in cui il programma non chiama affatto `beginFrame`, invece, finisce nel tempo del frame successivo: per questo `beginFrame` va chiamato a ogni giro, anche con la finestra ridotta a icona.
- L'intervallo tra i frame (`intervalMilliseconds`) va dalla fine dell'`endFrame` precedente alla fine di quello del frame, con tutto il lavoro e tutte le attese: è il ritmo del ciclo, dove si vedono gli scatti. Manca, e `intervalAvailable` è `false`, per il primo frame e per quello dopo un frame saltato, perché la pausa in mezzo non è un frame lento.
- Gli **fps possibili**, cioè quanti frame la macchina saprebbe preparare senza il vsync, si stimano come `1000 / max(ms CPU, ms GPU)`. La stima è un po' ottimista, perché lascia fuori la presentazione e le attese di `beginFrame`, che anche senza vsync non sono zero: sulla RTX 4060 valgono insieme circa 0,15 ms per frame in `debug` e 0,06 ms in `release`. Con il cubo, che costa 0,26 ms di CPU in `debug`, la stima dice circa 3800 fps contro i 2300 reali senza vsync; con frame più pesanti la differenza pesa sempre meno.
- Con il vsync la GPU resta quasi sempre ferma e lavora a frequenze più basse, quindi i suoi tempi crescono: con il cubo, sulla RTX 4060, da 0,01 ms fino a circa 0,2 ms.
- Se la coda grafica non scrive timestamp, `gpuTimersSupported()` è `false` e il log lo dice alla creazione del device. Allora i timer non registrano nulla, `gpuTimesAvailable` è `false`, il tempo della GPU è zero e la lista dei timer è vuota; il tempo della CPU c'è sempre.
- Il render graph mette da solo un timer intorno a ogni pass, con il nome del pass.
- Nel preset `profile`, mentre un profiler Tracy è collegato, ogni timer è anche una zona della GPU con lo stesso nome, accanto alle [zone della CPU](core.md#profiling).
  - Le zone usano timestamp propri di Tracy, in un contesto creato solo quando un profiler si collega: senza profiler non costano nulla. Con il profiler, sulla Radeon "Lucienne", nella stanza a 1280×720, il tempo della GPU non cambia oltre il rumore delle misure e quello della CPU sale di 0,03–0,05 ms per frame (30 dicembre 2026).
  - Con `VK_EXT_calibrated_timestamps` restano allineate a quelle della CPU; senza, come su llvmpipe, si allineano una volta sola, possono scostarsi nel tempo e il log lo dice.
  - Per ogni programma conta la prima cattura: in una seconda cattura dello stesso programma le zone della GPU dei primi due frame risultano spostate di qualche millisecondo, poi tornano giuste. Dipende da come Tracy riprende la calibrazione.

### Etichette di debug

```cpp
commands.beginDebugLabel("Shadow");
// ... i comandi dell'ombra ...
commands.endDebugLabel();
```

- In RenderDoc i comandi compaiono raggruppati sotto il nome, e i messaggi della validation lo citano. Le etichette si annidano; ognuna va chiusa nel frame o nel `submitImmediate` dove è stata aperta.
- Senza `VK_EXT_debug_utils` non registrano nulla. L'estensione c'è quando c'è la validation, e di solito anche senza, perché la fornisce il loader Vulkan.
- I nomi più lunghi di 127 byte vengono tagliati.
- Il render graph apre un'etichetta per ogni pass.

### Marcatori della GPU

Quando la GPU si blocca o legge memoria sbagliata, il driver dà solo `VK_ERROR_DEVICE_LOST`, spesso un frame dopo. I marcatori dicono dove si trovava.

```cpp
commands.beginMarker("Lighting");
// ... comandi ...
commands.endMarker();
```

Il render graph ne mette già uno intorno a ogni pass. Quando il device va perso, `rhi` scrive nel log, prima del `panic`:

```text
GPU progress, frame 4: running GBuffer; not begun Shadow, Lighting, TAA, Tonemap, ImGui
GPU progress, frame 5: not begun GBuffer, Shadow, Lighting, TAA, Tonemap, ImGui
The driver says: ...
```

- **Come si legge:** il colpevole è di solito tra i pass "running" del frame più vecchio. Possono essere più di uno, perché la GPU sovrappone il lavoro. Se i frame sono tutti finiti, la GPU stava eseguendo un caricamento o un `submitImmediate`.
- **Cosa ne dice il driver:** con `VK_EXT_device_fault`, una descrizione e gli indirizzi degli accessi sbagliati. Può non dire nulla.
- **Dove ci sono:** su AMD con `VK_AMD_buffer_marker` (RADV), su NVIDIA con `VK_NV_device_diagnostic_checkpoints`. Altrove, come su llvmpipe, `gpuMarkersSupported()` è `false` e i marcatori non registrano nulla. **La strada di NVIDIA non è mai stata provata:** manca la macchina.
- **`Device::gpuProgress()`** dà lo stato degli ultimi frame inviati in ogni momento, senza aspettare: `Waiting`, `Running` o `Finished` per ogni marcatore. Su NVIDIA è vuota finché il device funziona.
- Uno dopo l'altro, mai uno dentro l'altro; al massimo `kMaxGpuMarkers` (64) per frame, chiusi prima di `endFrame`. In `submitImmediate` non registrano nulla.
- `DeviceDesc::gpuMarkers = false` li spegne; nella sandbox, `--set rhi.gpuMarkers=off`.
- **Costo:** non si distingue dal rumore. Misurato il 30 dicembre 2026 sulla Radeon "Lucienne": stanza di prova a 1920×1080, `release`, quattro prove alternate da 300 frame. Mediane della GPU da 15,77 a 16,00 ms con i marcatori e da 15,67 a 15,96 senza; CPU 0,62–0,63 ms contro 0,63–0,65.
- Nessun test fa perdere il device, perché può bloccare il desktop: i test provano che i marcatori avanzano nei frame normali e che si leggono mentre la GPU lavora.

### Memoria video

```cpp
const kay::rhi::MemoryStats memory = device->memoryStats();
kay::logInfo("Memoria video: {} MiB usati, budget {} MiB", memory.videoMemoryUsed >> 20,
             memory.videoMemoryBudget >> 20);
```

| Campo di `MemoryStats` | Significato |
| --- | --- |
| `videoMemoryReserved` | Byte di memoria video chiesti al driver. La memoria si chiede a blocchi, fino a 8 MiB, che contengono più buffer e texture: un blocco nuovo costa da 0,2 a 0,35 ms per MiB, e più grande si vedrebbe come uno scatto. Ciò che è più grande ha un blocco suo |
| `videoMemoryUsed` | Byte occupati da buffer e texture dentro quei blocchi |
| `videoMemoryByCategory` | `videoMemoryUsed` divisa per categoria, nell'ordine di `kMemoryCategories`; la somma è la stessa |
| `videoMemoryBudget` | Quanta memoria video l'engine può usare: la stima del driver (`VK_EXT_memory_budget`), oppure il budget simulato |
| `budgetSimulated` | `true` se il budget viene da `KAY_VRAM_BUDGET_MB` |
| `liveBuffers`, `liveTextures` | Buffer e texture vivi; le immagini della swapchain non contano |
| `pendingDestructions` | Oggetti distrutti che aspettano la fine dei frame in volo |

Come memoria video si conta quella degli heap che Vulkan segna `DEVICE_LOCAL`. Su llvmpipe è tutta memoria di sistema.

La categoria (`MemoryCategory`, con `toString`) si ricava da come la risorsa è stata creata, senza dichiararla:

| Categoria | Che cosa contiene |
| --- | --- |
| `Textures` | Texture che gli shader leggono soltanto, come quelle dei materiali |
| `Targets` | Texture che la GPU scrive (`ColorAttachment`, `DepthAttachment` o `Storage`): le temporanee del grafo, la storia della TAA |
| `Buffers` | Buffer `GpuOnly`, come vertici e indici |
| `Staging` | La memoria che la CPU raggiunge: buffer `Upload` e `Readback`, e il buffer di staging del device. Su una GPU dedicata sta quasi tutta nella memoria di sistema, e allora qui non conta |

Una risorsa distrutta resta nel conto finché la GPU non ha finito con lei.

In Tracy ogni categoria è un pool di memoria a sé ([core](core.md#profiling)).

Con `KAY_VRAM_BUDGET_MB=<n>` si simula una GPU con n MiB di memoria video, per esempio `KAY_VRAM_BUDGET_MB=1740` per la classe della Radeon 610M (circa 1,7 GiB). Le allocazioni riescono comunque, ma ogni volta che la memoria riservata supera il budget il log riporta un errore e `memoryBudgetOverruns()` cresce: come per la validation, test e sandbox falliscono. Se la memoria supera il budget vero del driver, il log mostra un avviso.

### Variabili d'ambiente

`Device::create` legge quattro variabili d'ambiente:

| Variabile | Effetto |
| --- | --- |
| `KAY_GPU=<testo>` | Usa la prima GPU adatta il cui nome contiene il testo, senza distinguere maiuscole e minuscole: `KAY_GPU=llvmpipe`, `KAY_GPU=4060`. Se nessuna corrisponde, `create` fallisce ed elenca le GPU adatte |
| `KAY_VRAM_BUDGET_MB=<n>` | Simula un budget di n MiB di memoria video (vedi sopra). Un valore che non è un numero intero positivo fa fallire `create` |
| `KAY_TRANSFER_QUEUE=0` | Fa i [caricamenti che non aspettano](#caricamenti-che-non-aspettano) sulla coda dei frame, come su una GPU che non ne ha altre |
| `KAY_ALLOW_NO_VALIDATION=1` | Parte senza validation se il layer non è installato (vedi sotto) |

Una quinta è del driver RADV, e non dell'engine: `RADV_EXPERIMENTAL=emulate_rt` dà le [ray query](#ray-query) alle GPU AMD che non hanno l'hardware per i raggi.

### Validation

`validationMessageCount()` dice quanti avvisi ed errori ha segnalato la validation, `loaderMessageCount()` quanti ne ha segnalati il loader Vulkan. Una tappa è chiusa solo se restano entrambi a zero: se non lo sono, i test falliscono e la sandbox esce con codice 1. Il messaggio completo è nel log, con il prefisso `Vulkan validation:` (e il nome della regola violata) o `Vulkan loader:`.

Requisiti: un driver Vulkan 1.3 con le funzioni di [ARCHITECTURE.md §4](../../ARCHITECTURE.md), compresi i subgroup con vote e ballot nei fragment shader, e, per la validation, il pacchetto `vulkan-validation-layers`. Il Vulkan SDK non serve. Provato con NVIDIA (RTX 4060, driver 620), RADV (Radeon 610M) e llvmpipe di Mesa; buffer, texture, pipeline, timer e barriere, arrivati da M2.1 in poi, finora solo con NVIDIA e llvmpipe.

Gli avvisi del loader di solito indicano un problema dell'ambiente e non del codice: per esempio manifest di layer duplicati lasciati da un vecchio installer del driver. Uno solo non viene contato: quello per un driver il cui `vkCreateInstance` restituisce `VK_ERROR_INCOMPATIBLE_DRIVER` (-9), cioè un driver per un altro hardware o un altro sistema, che il loader salta. Lo fa per esempio Dozen, il driver di Mesa per Direct3D 12 sotto WSL, che il pacchetto `mesa-vulkan-drivers` di Fedora installa anche su Linux. Finisce nel log come informazione, con il prefisso `Vulkan loader:`. Come riconoscerli è spiegato in [ARCHITECTURE.md §9, Problemi noti](../../ARCHITECTURE.md#9-stato). Il loader si ascolta solo mentre la validation è attiva.

Se la validation è richiesta ma il pacchetto dei validation layer manca, `Device::create` restituisce `nullopt` e il log dice come installarlo: altrimenti i controlli passerebbero senza controllare nulla. Per lavorare senza validation, consapevolmente, imposta `KAY_ALLOW_NO_VALIDATION=1`, oppure crea il device con `enableValidation = false`.

## Regole

- Le funzioni delle [ray query](#ray-query) e i buffer con `rayGeometry` vogliono un device in cui `rayQueriesSupported()` è vero: altrimenti scatta un assert.
- **Un solo `Device` per processo alla volta**, perché i puntatori alle funzioni Vulkan sono globali. Distruggi il vecchio prima di crearne un altro.
- Si usa dal thread principale. L'eccezione sono le parti di un rendering ([sopra](#disegni-registrati-da-più-thread)): `beginPart`, i disegni ed `endPart` si chiamano da qualsiasi thread. Creare e distruggere risorse, caricare dati e inviare il frame restano sul thread principale, e non mentre altri thread registrano.
- La finestra deve vivere più a lungo del device: dichiara il device dopo la finestra.
- Le funzioni dei buffer, delle texture e delle pipeline vogliono un handle vivo: un handle non valido o scaduto fa scattare un assert, tranne in `destroyBuffer`, `destroyTexture`, `destroyPipeline` e `isAlive`, che lo accettano. Anche usare una texture per ciò che i suoi usi non permettono è un assert: `uploadTexture` senza `Sampled`, `readTexture` senza `CopySource`, `textureIndex` senza `Sampled` né `Storage`, una barriera verso uno stato senza l'uso corrispondente.
- Un buffer o una texture non si usa, non si rilegge e non si carica con le funzioni che aspettano finché il suo caricamento asincrono non è completo: lo controllano `uploadBuffer`, `uploadTexture`, `readBuffer` e `readTexture`, e i validation layer per i comandi.
- La CPU non scrive nella memoria `Upload` che un frame in volo sta leggendo.
- Le chiamate fuori ordine fanno scattare un assert: `beginFrame` due volte di seguito, `clearBackbuffer` o `commandList` fuori da un frame, `submitImmediate`, `updateUploads` o `waitForUploads` dentro un frame, il ciclo dei frame su un device senza finestra, `endFrame` con un rendering, un timer, un marcatore o un'etichetta di debug ancora aperti, la fine di `submitImmediate` con un rendering o un'etichetta aperti, `setAnisotropy` o `reloadShaders` mentre si registrano comandi (in un frame o dentro `submitImmediate`), `waitForNextFrame` dentro un frame.
- Anche i timer della GPU hanno i loro assert: più di 64 timer in un frame, `endTimer` senza un timer aperto. Lo stesso per i marcatori, che inoltre non si annidano, e per `endDebugLabel` senza un'etichetta aperta.
- Anche gli errori nei comandi sono assert: disegnare o chiamare `setScissor` fuori da un rendering, disegnare senza pipeline, con una pipeline creata per formati diversi da quelli dei target, `drawIndexed` senza index buffer, barriere o `dispatch` dentro un rendering, la stessa texture due volte in una chiamata a `barriers`, push constant oltre i 128 byte.
- L'immagine della swapchain appartiene al device: `destroyTexture` la rifiuta.
- Un errore grave di Vulkan, come la perdita del device, chiude il programma con `panic`. Prima il log dice [a che punto era la GPU](#marcatori-della-gpu).
- Ricostruire la swapchain ferma la GPU per un istante: durante un ridimensionamento o un cambio di vsync è normale. Lo stesso vale per `setAnisotropy`.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Tempi della GPU in `submitImmediate` | Se servono | Oggi lì i timer non registrano nulla |
| Un modo di fusione diverso per ogni target | Quando un pass lo chiede | Oggi `Opaque`, `Alpha`, `Additive` (M5.2) e `Premultiplied` (M9.4) valgono per tutti i target della pipeline |
| Alpha to coverage nella pipeline | Se un pass lo chiede | Con l'MSAA (M6.6) la copertura la scrive lo shader (`SV_Coverage`), perché l'alpha del G-buffer porta l'occlusione; per un pass forward con l'alpha nel colore basterebbe lo stato della pipeline |
| Stencil | Se un pass lo chiede | Oggi la profondità è solo `D32Float`; la maschera dei bordi dell'MSAA usa la profondità al posto dello stencil |
| Stati più fini | Quando un pass li chiede | Oggi `ShaderRead` e `Storage` valgono per tutti gli stadi degli shader, e la profondità si può solo testare e scrivere; mancano per esempio la lettura solo nel fragment shader e la profondità in sola lettura |
| Una barriera in meno per la swapchain | Se le misure la chiedono | `beginFrame` porta l'immagine in `ColorAttachment`, e il primo pass che la pulisce ne registra un'altra: si potrebbe rimandare la prima al primo uso |
| Strutture di accelerazione più piccole | Se la memoria video dei livelli grandi lo chiede | `VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR`: di solito dimezza quelle delle mesh. Servono solo agli strumenti |
| Disegni indiretti | Quando un pass li chiede | I buffer hanno già l'uso `indirectArgs` |
| Viste di singoli livelli, texture storage con mipmap, cube map, array | Quando un pass li chiede | Oggi ogni texture ha una sola vista, su tutti i livelli |
| Fence di presentazione | Da decidere | `VK_KHR_swapchain_maintenance1`, per ricostruire la swapchain senza fermare la GPU |
| Async compute, più code | Dopo la v0.1 | Nella v0.1 c'è solo la coda grafica |
| Un pass intero registrato su un altro thread | Se i pass senza molti disegni peseranno | Da M7.7 si dividono solo i disegni di un rendering; barriere, timer e marcatori restano sul thread principale |
| Ricarica senza scatti | Se le pipeline diventano molte | `reloadShaders` ricostruisce le pipeline cambiate sul thread principale: con pochi shader dura pochi millisecondi (9 ms per una pipeline sulla Radeon 610M, in Debug), con decine servirà un thread a parte |
