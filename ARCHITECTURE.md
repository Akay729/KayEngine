# KayEngine — Architettura

Ultimo aggiornamento: 11 dicembre 2026. Le ragioni di lungo periodo (tecniche scelte e scartate, fonti) sono nel documento di ricerca *Engine grafico: tecnologie Frostbite e Fox Engine*, che non fa parte del repository. Qui ci sono solo le decisioni operative.

## 1. Obiettivo

- **Engine:** giochi al chiuso, qualità Battlefront II / MGS V, luce precalcolata, niente ray tracing a runtime.
- **Prestazioni finali:** 60 fps a 1440p nativi (16,6 ms) sulla GPU di riferimento: **RTX 4060** (8 GB).
- **Prima release (v0.1):** una stanza caricata da file glTF, esplorabile con una camera libera, con materiali PBR, luci dinamiche, un'ombra e il costo di ogni pass a schermo.

La v0.1 **non** comprende fisica, audio, animazioni, editor, lightmap, sonde, TAA, luci clustered, multithreading e async compute. La sezione 7 dice quando arrivano.

## 2. Stack della v0.1

| Ambito | Scelta | Versione | Motivo |
| --- | --- | --- | --- |
| Linguaggio | C++20, senza moduli | GCC 16 | Già installato; MSVC si aggiunge con il port Windows |
| Build | CMake con preset, Ninja | ≥ 3.28 | Dipendenze con `FetchContent` a versione fissa, nessun package manager |
| API | Vulkan **1.3** come minimo | header 1.4.363 | Contiene già tutto ciò che serve; la 1.4 non è confermata su tutte le GPU Windows |
| Shader | Slang → SPIR-V | 2026.24 | Sintassi vicina a HLSL, puntatori GPU, moduli; governato da Khronos e incluso nel Vulkan SDK |
| Finestra e input | SDL3 | 3.4.x | Wayland, Windows e gamepad con una sola API; già installato |
| Caricamento Vulkan | volk | sdk-1.4.363.0 | Nessun link al loader |
| Avvio Vulkan | vk-bootstrap | 1.4.363 | Evita centinaia di righe per istanza, device e swapchain |
| Memoria GPU | Vulkan Memory Allocator | 3.5.0 | Standard di fatto |
| Matematica | GLM | 1.0.3 | Sufficiente; si sostituisce solo se il profiler lo chiede |
| Modelli | cgltf | 1.15 | Un solo header, nessuna dipendenza |
| Immagini | stb_image | commit `6b5799b` | Un solo header; sparisce dal runtime con il cooker (v0.2) |
| Interfaccia di debug | Dear ImGui | 1.93.1 | Tempi dei pass e parametri a schermo |
| Test | doctest | 2.5.3 | Leggero da compilare |
| Diagnostica | Validation layer, RenderDoc | pacchetti Fedora | Ogni tappa si chiude con zero messaggi di validation |

**Rimandati di proposito:** Jolt (fisica), miniaudio (audio), meshoptimizer e KTX2 (cooker), Tracy (profiler), EnTT (ECS). Nessuno di questi serve per la v0.1 e tutti si aggiungono senza cambiare l'architettura.

Vietato nel codice dell'engine: eccezioni, RTTI, stato globale modificabile. L'unica eccezione è la configurazione del log (livello e destinazioni), protetta da mutex. Non si aggiungono dipendenze senza discuterne.

### Preparare la macchina (Fedora)

```sh
sudo dnf install cmake clang-tools-extra vulkan-validation-layers spirv-tools renderdoc
```

- `slangc` si prende dalle [release di Slang](https://github.com/shader-slang/slang/releases). Il pacchetto Fedora `slang` è un altro progetto (S-Lang). Si installa così:
  ```sh
  mkdir -p ~/.local/opt/slang-2026.24
  tar xzf ~/Scaricati/slang-2026.24-linux-x86_64.tar.gz -C ~/.local/opt/slang-2026.24
  ln -sfn ~/.local/opt/slang-2026.24 ~/.local/opt/slang
  echo 'export PATH="$HOME/.local/opt/slang/bin:$PATH"' >> ~/.bashrc
  ```
- Il supporto di RenderDoc a Wayland è sperimentale. Se la cattura non parte, avvia il programma con `SDL_VIDEO_DRIVER=x11`.

## 3. Moduli

| Modulo | Responsabilità | Dipende da |
| --- | --- | --- |
| `core` | log, assert, handle, file, tempo | — |
| `platform` | finestra, input (unico a usare SDL) | `core` |
| `rhi` | device, swapchain, risorse, comandi (unico a usare Vulkan) | `core`, `platform` |
| `assets` | da glTF e immagini a dati CPU | `core` |
| `scene` | trasformazioni, istanze, luci, camera | `core` |
| `render` | render graph, pass, materiali, upload su GPU | `core`, `rhi`, `assets` |
| `sandbox` | eseguibile: ciclo principale, collega `scene` a `render` | tutti |

- **`render` non conosce `scene`.** Ogni frame `sandbox` copia ciò che serve in una struttura semplice, `RenderView` (camera, istanze, luci). Così il renderer si prova da solo e in futuro può girare su un altro thread.
- **`assets` non conosce la GPU.** È una modifica rispetto al documento di ricerca: permette al futuro cooker di girare senza device.
- `bake` ed `editor` arrivano dopo la v0.1.

```text
engine/<modulo>/include/kay/<modulo>/   header pubblici, un target CMake per modulo
engine/<modulo>/src/                    implementazione
shaders/    sorgenti .slang; shaders/common/ per i moduli importati
cmake/      opzioni del compilatore, dipendenze, compilazione shader
sandbox/    eseguibile
tests/      test con doctest
content/    scena di prova
```

## 4. Fondamenta Vulkan

Queste scelte valgono dalla prima riga, perché cambiarle dopo significa riscrivere il renderer.

| Tema | Decisione |
| --- | --- |
| Render pass | Dynamic rendering; nessun `VkRenderPass` o `VkFramebuffer` |
| Sincronizzazione | Solo synchronization2; una timeline semaphore per i frame, semafori binari solo per la swapchain |
| Frame in volo | 2, ognuno con il proprio command pool e la propria memoria temporanea |
| Texture | Bindless: un solo descriptor set globale (texture, sampler, immagini storage), indicizzato dagli shader |
| Buffer | Nessun descriptor: gli shader ricevono indirizzi GPU (buffer device address) |
| Vertici | Letti dallo shader tramite indirizzo, senza vertex input: è la base per i meshlet |
| Push constant | Massimo 128 byte, il limite garantito dalla 1.3; un solo pipeline layout per tutto l'engine |
| Distruzione | Coda differita: una risorsa si libera quando la timeline supera l'ultimo frame che l'ha usata |
| Risorse | Handle a 32 bit con generazione, mai `VkImage` o `VkBuffer` fuori da `rhi` |
| Pipeline | Create al caricamento, cache su disco; in sviluppo F5 ricompila gli shader |
| Code | Solo quella grafica nella v0.1 |

Funzioni da richiedere al device: `dynamicRendering`, `synchronization2`, `maintenance4`, `timelineSemaphore`, `bufferDeviceAddress`, `descriptorIndexing` (con array runtime, partially bound, update-after-bind e indici non uniformi), `scalarBlockLayout`, `shaderDrawParameters`, `shaderInt64`, `multiDrawIndirect`, `drawIndirectCount`, `samplerAnisotropy`, `textureCompressionBC`.

`VK_EXT_descriptor_heap` è il probabile futuro del bindless, ma è del 2026 e la versione KHR non risulta ancora uscita. Il descriptor set globale resta nascosto in `rhi`, quindi si potrà sostituire senza toccare i pass.

**Convenzioni:** sistema destrorso, Y in alto, 1 unità = 1 metro; matrici per colonne; Z invertita a 32 bit con piano lontano infinito; viewport con altezza negativa; colore lineare ovunque, sRGB solo in lettura dell'albedo e in uscita; luci in lumen e candele, esposizione EV100. Tipi in `PascalCase`, funzioni e variabili in `camelCase`.

## 5. Rendering della v0.1

### Render graph

La prima versione fa solo due cose: calcola le barriere e gestisce le risorse temporanee. I pass girano nell'ordine in cui sono dichiarati. Aliasing della memoria, riordino e async compute si aggiungono dopo, dietro la stessa interfaccia.

```cpp
graph.addPass("Lighting")
    .read(gbufferAlbedo).read(gbufferNormal).read(gbufferMaterial)
    .read(depth).read(shadowMap)
    .colorAttachment(hdr, LoadOp::Load)
    .execute([&](CommandList& cmd) { /* ... */ });
```

Il grafo misura da solo il tempo GPU di ogni pass: la regola "ogni tecnica ha un costo in ms" vale così fin dall'inizio.

### Pass

| # | Pass | Scrive |
| --- | --- | --- |
| 1 | Ombra di una luce spot | `D32` 2048×2048 |
| 2 | G-buffer | i target qui sotto |
| 3 | Illuminazione (triangolo a schermo intero, ciclo su massimo 32 luci) | si somma a `hdr` |
| 4 | Esposizione e tonemapping | swapchain |
| 5 | ImGui | swapchain |

| Target | Formato | Contenuto |
| --- | --- | --- |
| `gbufferAlbedo` | `RGBA8_SRGB` | albedo, AO |
| `gbufferNormal` | `RG16_SNORM` | normale ottaedrica |
| `gbufferMaterial` | `RGBA8_UNORM` | rugosità, metallo, ID materiale, libero |
| `hdr` | `RGBA16_SFLOAT` | emissivo e ambiente costante; qui si scriveranno le lightmap |
| `depth` | `D32_SFLOAT` | Z invertita |

Il renderer è deferred da subito, anche se per poche luci basterebbe un forward: passarci dopo obbligherebbe a riscrivere materiali e illuminazione. Le luci clustered sostituiranno soltanto il ciclo del pass 3.

### Macchina di sviluppo e budget

La macchina attuale ha una Radeon 610M integrata, con circa 1,7 GiB di memoria video utilizzabile e 7 GB di RAM in totale. Espone tutte le funzioni richieste, ma è molto più lenta della GPU di riferimento.

- **Sulla 610M** si verificano correttezza e regressioni. Obiettivo: 30 fps a 1280×720, *da rivedere dopo le prime misure*.
- **I 60 fps a 1440p** si possono verificare solo su una RTX 4060, che servirà entro la v0.4.
- **Texture della v0.1:** massimo 1024×1024, perché non sono ancora compresse.

## 6. Tappe della v0.1

Una tappa inizia solo quando la precedente è chiusa. Tutte richiedono zero messaggi di validation.

| Tappa | Contenuto | Fatto quando |
| --- | --- | --- |
| M0 | CMake, `core`, `platform`, compilazione shader, primo test | Si apre una finestra, il test passa, uno shader Slang diventa SPIR-V valido |
| M1 | Device, swapchain, frame in volo | Sfondo colorato; ridimensionare e ridurre a icona non dà errori |
| M2 | Buffer, texture, bindless, pipeline, camera | Un cubo con texture si esplora con mouse e tastiera |
| M3 | Render graph, tempi GPU, ImGui | Il cubo passa dal grafo e i ms di ogni pass sono a schermo |
| M4 | Caricamento glTF, `scene`, G-buffer | La stanza è visibile e ogni target si può ispezionare a schermo |
| M5 | PBR, luci, esposizione, tonemapping | Una griglia di sfere con rugosità e metallo variabili è corretta |
| M6 | Ombra spot, frustum culling, istruzioni di build | Da un clone pulito si compila e si esplora la stanza: **v0.1** |

## 7. Dopo la v0.1

| Release | Contenuto |
| --- | --- |
| v0.2 | Cooker (BC7/KTX2, meshoptimizer), luci clustered, portali e celle, job system, fisica con Jolt, audio |
| v0.3 | Baker delle lightmap su GPU, sonde di irradianza e di riflessione |
| v0.4 | TAA, velocity buffer, risoluzione dinamica: chiude la **fase 1** della roadmap (stanza a 60 fps, 1440p) |

## 8. Decisioni prese

Non rimetterle in discussione senza un motivo nuovo.

| Data | Decisione | Motivo |
| --- | --- | --- |
| 2026-12-11 | Un solo `rhi::Device` per processo alla volta; il loader Vulkan resta caricato fino all'uscita; ogni istanza abilita `VK_KHR_surface` e `VK_EXT_debug_utils` | volk tiene i puntatori alle funzioni Vulkan in variabili globali, e vk-bootstrap conserva per tutto il processo quelli della prima istanza: se questa non abilitasse le due estensioni, un device successivo con finestra o validation chiamerebbe puntatori nulli |
| 2026-12-11 | Ogni messaggio della validation fa fallire test e sandbox | Il criterio "zero messaggi" di ogni tappa diventa un controllo automatico |
| 2026-12-11 | Licenza MIT, repository pubblico | Codice riutilizzabile da chiunque, con l'unico obbligo di citare la licenza |
| 2026-12-11 | RTX 4060 come GPU di riferimento | Fascia media diffusa; budget di 16,6 ms a 1440p e 8 GB di memoria video |
| 2026-12-10 | Vulkan 1.3 minimo, non 1.4 | Copre più hardware e driver senza rinunciare a nulla di necessario |
| 2026-12-10 | Slang invece di HLSL con DXC | Puntatori e moduli; genera anche DXIL, quindi un backend D3D12 resta possibile |
| 2026-12-10 | Bindless e indirizzi GPU da subito | Necessari al rendering guidato dalla GPU della fase 2 |
| 2026-12-10 | Deferred da subito | Evita di riscrivere materiali e luci |
| 2026-12-10 | Nessun ECS | Una scena al chiuso sta in semplici array con handle |
| 2026-12-10 | Nessun backend D3D12 nella v0.1 | `rhi` isola Vulkan, ma non si astrae per un'API che non c'è |

## 9. Stato

- **Fatto:** M0 e M1.
  - M0: build, `core`, `platform`, compilazione degli shader con validazione di `spirv-val`, primi test.
  - M1: modulo `rhi` con device Vulkan e validation (anche della sincronizzazione), swapchain sRGB, due frame in volo sincronizzati da una timeline semaphore, sfondo colorato con il dynamic rendering. Ridimensionare e ridurre a icona non danno errori né messaggi di validation, provato su Wayland (KWin), X11 e senza display.
  - Build Debug e Release senza warning; 42 test superati, anche con ASan e UBSan.
- **Prossima tappa:** M2, con buffer, texture, bindless, pipeline e camera.
- **Da decidere:** scena di prova (una stanza esportata da Blender in glTF).
- **Da verificare:** VMA non è ancora stata compilata; arriva in M2.

**Note tecniche**

- Su Wayland ridurre a icona non genera `SDL_EVENT_WINDOW_MINIMIZED`, perché il protocollo xdg-shell non ha questo stato. La sandbox continua quindi a disegnare, e su KWin la presentazione scende a circa 30 fps finché la finestra resta nascosta. Per questo `beginFrame` non si basa su `isMinimized()`: salta il frame se la superficie ha dimensione zero e aspetta un'immagine della swapchain al massimo 100 ms, così il ciclo non si blocca mai. Per non consumare GPU a finestra nascosta si potrà usare `SDL_EVENT_WINDOW_OCCLUDED`, se KWin lo fa arrivare: da verificare.
- Prima di ricreare la swapchain, e quindi di distruggere i semafori usati dalla presentazione, `rhi` chiama `vkDeviceWaitIdle`. È la soluzione comune e la validation la accetta, ma la specifica non garantisce che basti ad aspettare la fine delle presentazioni. La soluzione corretta sono le fence di presentazione di `VK_KHR_swapchain_maintenance1`, che RADV e llvmpipe offrono già: si adotta quando ricreare la swapchain non dovrà più fermare la GPU.
- I test aprono le finestre con il driver `offscreen` di SDL, che crea le superfici Vulkan con `VK_EXT_headless_surface` e non richiede un display. Il driver `dummy`, usato in M0, non supporta Vulkan. La variabile d'ambiente `SDL_VIDEO_DRIVER` ha la precedenza sul driver scelto dal codice: con `SDL_VIDEO_DRIVER=wayland` i test girano su finestre vere.
- vk-bootstrap conserva per tutto il processo i puntatori della prima istanza (vedi le decisioni). Se il vincolo diventasse scomodo, per esempio con più istanze nell'editor, si può togliere: lo usa solo `Device.cpp`, per creare istanza, device e swapchain.
- Windows (non ancora provato): potrebbe servire `SDL_SetMainReady()` prima di `SDL_Init`. I generatori multi-config, come Visual Studio, non sono gestiti: gli shader non dipendono dalla configurazione. I preset usano Ninja.
- `KAY_SANITIZERS=ON` attiva ASan e UBSan e richiede le librerie runtime dei sanitizer: su Fedora `sudo dnf install libasan libubsan`. Build: `cmake --preset debug -B build/asan -DKAY_SANITIZERS=ON`. Provato in M0 e in M1: test e sandbox puliti. In M0, su Wayland, LeakSanitizer segnalava 128 byte persi dentro il driver Mesa quando la sandbox disegnava con `SDL_GetWindowSurface`, che carica EGL; un programma che usa solo SDL perdeva gli stessi byte, e la segnalazione è sparita in M1 insieme a quel codice. I driver Vulkan di Mesa lasciano memoria allocata una volta sola, che diventa irraggiungibile quando il loader li scarica alla distruzione dell'istanza; un programma C che usa solo il loader dà lo stesso risultato. La variabile `VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1` tiene caricati i driver e fa sparire queste segnalazioni: ctest la imposta da solo nelle build con i sanitizer, per i programmi lanciati a mano va impostata.
