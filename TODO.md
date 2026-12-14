# KayEngine — piano delle tappe M2, M3 e M4

Piano di lavoro dettagliato. [ARCHITECTURE.md](ARCHITECTURE.md) dice *cosa* si costruisce e *perché*; qui c'è *come*, una sotto-tappa alla volta, con abbastanza contesto per riprendere anche dopo un'interruzione.

Ultimo aggiornamento: 14 dicembre 2026.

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

## Regole che valgono per ogni sotto-tappa

- **Requisiti minimi** (ARCHITECTURE.md §1 e §5): GPU dedicate da NVIDIA GTX 10 (Pascal) in su, GPU integrate della classe Radeon 610M (circa 1,7 GiB di memoria video), CPU della classe Ryzen 7 2700. Ogni funzione o estensione Vulkan nuova deve esistere anche nel ramo di driver NVIDIA R580, l'ultimo che supporta le GTX 10.
- Texture fino a 1024×1024 nella v0.1. Nessuna dipendenza dalla Resizable BAR.
- Vulkan solo in `rhi`, SDL solo in `platform`; `assets` non conosce la GPU; `render` non conosce `scene`.
- Dipendenze: solo quelle della tabella di ARCHITECTURE.md §2 (VMA, GLM, stb_image, Dear ImGui e cgltf sono già approvate), scaricate con URL e SHA256 fissi in `cmake/KayDependencies.cmake`. Ogni altra va chiesta.
- Il codice di terze parti si include come `SYSTEM`, così i suoi warning non bloccano la build; i warning del nostro codice si correggono, non si nascondono.
- Ogni test che crea un device controlla `validationMessageCount() == 0` e `loaderMessageCount() == 0`.
- Da M2.1 in poi si prova anche il rasterizzatore software: se llvmpipe è installato, `ctest --preset debug` ripete da solo l'intera suite con `KAY_GPU=llvmpipe` (voce `kay-tests-llvmpipe`).
- Con le finestre `offscreen` dei test il driver NVIDIA non presenta, e i test con finestra girano su llvmpipe: per provare il ciclo dei frame sulla GPU NVIDIA si lancia anche `SDL_VIDEO_DRIVER=wayland ctest --preset debug`.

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

## Fuori dalle tappe

Lavori che non appartengono a una tappa: si fanno quando servono, o tra una tappa e l'altra.

| Lavoro | Perché | Note |
| --- | --- | --- |
| CI su GitHub Actions | Con più persone, "i test passano" deve valere per tutti, non solo in locale | Linux: build e ctest con llvmpipe e validation in un container Fedora. Windows: solo compilazione con MSVC |
| Pull request e CI | Il codice entra in `main` solo con la CI verde | Oggi ogni tappa ha il suo branch (`m2`, `m3`), unito a `main` a tappa chiusa, senza pull request né CI |
| CONTRIBUTING.md | Le regole di lavoro oggi stanno in CLAUDE.md, scritto per Claude | Preparazione della macchina, definizione di "fatto", aggiornamento di §9 e delle schede, stile dei commit |
| Port Windows | Molte macchine vecchie usano Windows | Prima la sola compilazione nella CI |
| Equivalenti AMD e Intel delle GTX 10 | La tabella dei requisiti minimi oggi nomina solo NVIDIA e la 610M | |
| Niente disegno a finestra nascosta | Risparmia GPU e batteria | `SDL_EVENT_WINDOW_OCCLUDED`; vedi ARCHITECTURE.md §9 |
| Fence di presentazione | Ricostruire la swapchain senza fermare la GPU | `VK_KHR_swapchain_maintenance1`; verificare che esista nel driver R580 |
| Caricamento asincrono | Caricare senza bloccare i frame | Con il job system della v0.2 |
| Scrittura diretta nella memoria video con la Resizable BAR | Più veloce dove c'è | Solo come ottimizzazione misurata, mai come requisito |
| Build per x86-64-v3 (AVX2) | Entrambe le CPU minime lo supportano | Da misurare; oggi la build non usa `-march` e gira su ogni CPU x86-64 |
| Tracy, profiler della CPU | Misurare la CPU | Dipendenza nuova: va approvata |
| LTO nella build release | Possibile guadagno senza cambiare codice | Da misurare |
| File di log | Chi prova l'engine su altre macchine può mandarlo | L'API delle destinazioni del log esiste già |
