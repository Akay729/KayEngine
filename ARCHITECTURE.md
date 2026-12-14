# KayEngine — Architettura

Ultimo aggiornamento: 14 dicembre 2026. Le ragioni di lungo periodo (tecniche scelte e scartate, fonti) sono nel documento di ricerca *Engine grafico: tecnologie Frostbite e Fox Engine*, che non fa parte del repository. Qui ci sono solo le decisioni operative.

## 1. Obiettivo

- **Engine:** giochi al chiuso, qualità Battlefront II / MGS V, luce precalcolata, niente ray tracing a runtime.
- **Prestazioni finali:** 60 fps a 1440p nativi (16,6 ms) sulla GPU di riferimento: **RTX 4060** (8 GB).
- **Leggerezza e scalabilità:** l'engine deve restare molto più leggero degli engine generalisti e girare anche su hardware vecchio o debole. I requisiti minimi sono nella sezione 5: GPU dedicate da NVIDIA GTX 10 in su, GPU integrate della classe Radeon 610M, CPU della classe Ryzen 7 2700. Ogni tecnica ha quindi una versione più economica, o si può spegnere, e il costo di memoria e banda conta quanto quello in millisecondi.
- **Prima release (v0.1):** una stanza caricata da file glTF, esplorabile con una camera libera, con materiali PBR, luci dinamiche, un'ombra, l'occlusione ambientale, l'antialiasing (TAA o MSAA) e il costo di ogni pass a schermo.

La v0.1 **non** comprende fisica, audio, animazioni, editor, lightmap, sonde, luci clustered, multithreading e async compute. La sezione 7 dice quando arrivano.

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
| Immagini | stb_image | 2.34, commit `6b5799b` | Un solo header, compilato solo per PNG e JPEG; sparisce dal runtime con il cooker (v0.2) |
| Interfaccia di debug | Dear ImGui | 1.93.1 | Tempi dei pass e parametri a schermo |
| Test | doctest | 2.5.3 | Leggero da compilare |
| Diagnostica | Validation layer, RenderDoc | pacchetti Fedora | Ogni tappa si chiude con zero messaggi di validation |

**Rimandati di proposito:** nessuna di queste librerie serve per la v0.1, e tutte si aggiungono senza cambiare l'architettura. Il piano in [TODO.md](TODO.md) le assegna alle tappe, ognuna da approvare quando la sua tappa si avvicina:

- enkiTS (job system) e Tracy (profiler): M7;
- yyjson, xxHash, zstd, meshoptimizer, bc7enc_rdo e stb_image_resize2 (cooker): M8;
- Jolt (fisica): M10;
- miniaudio e stb_vorbis (audio): M11;
- la variante *docking* di Dear ImGui e ImGuizmo (editor): M13;
- xatlas e Open Image Denoise (baker, solo negli strumenti): M14;
- gli shader di SMAA (antialiasing): M16;
- gli shader di FSR 3.1 e di SGSR 2 (upscaler): M17;
- NVIDIA FLIP (test a immagini): M19;
- dalla v0.5, quelle della proposta (interfaccia, font, animazione, navigazione e altre), elencate in TODO.md.

Un ECS (EnTT o flecs) resta escluso, come deciso il 10 dicembre 2026; se ne riparla prima della v0.5.

Vietato nel codice dell'engine: eccezioni, RTTI, stato globale modificabile. L'unica eccezione è la configurazione del log (livello e destinazioni), protetta da mutex. Non si aggiungono dipendenze senza discuterne.

### Preparare la macchina (Fedora)

Per compilare e lanciare i test bastano i pacchetti elencati nel [README](README.md#compilare). Per lavorare sul progetto servono anche formattazione, RenderDoc e i runtime dei sanitizer; questo comando installa tutto:

```sh
sudo dnf install gcc-c++ cmake ninja-build SDL3-devel spirv-tools vulkan-loader vulkan-validation-layers clang-tools-extra renderdoc libasan libubsan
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
| `math` | vettori, matrici, quaternioni: GLM con le convenzioni della sezione 4 | `core` |
| `platform` | finestra, input (anche di testo), cartella dei dati utente (unico a usare SDL) | `core` |
| `rhi` | device, swapchain, risorse, comandi (unico a usare Vulkan) | `core`, `platform` |
| `assets` | da glTF e immagini a dati CPU | `core` |
| `scene` | trasformazioni, istanze, luci, camera | `core`, `math`, `assets` |
| `render` | render graph, pass, materiali, upload su GPU, interfaccia ImGui | `core`, `math`, `platform`, `rhi`, `assets` |
| `sandbox` | eseguibile: ciclo principale, collega `scene` a `render` | tutti |

- **`render` non conosce `scene`.** Ogni frame `sandbox` copia ciò che serve in una struttura semplice, `RenderView` (camera, istanze, luci). Così il renderer si prova da solo e in futuro può girare su un altro thread.
- **`assets` non conosce la GPU.** È una modifica rispetto al documento di ricerca: permette al futuro cooker di girare senza device.
- I moduli delle tappe successive entrano nella tabella quando nascono: `io` in M8, `physics` e `game` in M10, `audio` in M11, gli strumenti `editor` e `bake` in M13 e M14 (v0.3), `ui` in M22 (v0.5), `anim` in M26 (v0.6), `nav` in M30 (v0.7). Il loro posto previsto è nel piano, in [TODO.md](TODO.md).

```text
engine/<modulo>/include/kay/<modulo>/   header pubblici, un target CMake per modulo
engine/<modulo>/src/                    implementazione
shaders/    sorgenti .slang; shaders/common/ per i moduli importati
cmake/      opzioni del compilatore, dipendenze, compilazione shader
sandbox/    eseguibile
tests/      test con doctest; tests/shaders/ per gli shader dei test
content/    file del gioco di prova, copiati in bin/content/ dalla build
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

Funzioni da richiedere al device: `dynamicRendering`, `synchronization2`, `maintenance4`, `shaderDemoteToHelperInvocation` (il `discard` degli shader in SPIR-V 1.6), `timelineSemaphore`, `bufferDeviceAddress`, `descriptorIndexing` (con array runtime, partially bound, update-after-bind, update-unused-while-pending e indici non uniformi), `scalarBlockLayout`, `shaderDrawParameters`, `shaderInt64`, `multiDrawIndirect`, `drawIndirectCount`, `samplerAnisotropy`, `textureCompressionBC`.

`VK_EXT_descriptor_heap` è il probabile futuro del bindless, ma è del 2026 e la versione KHR non risulta ancora uscita. Il descriptor set globale resta nascosto in `rhi`, quindi si potrà sostituire senza toccare i pass.

**Limite dei driver delle GPU minime.** Il ramo di driver NVIDIA R580 è l'ultimo che supporta le GTX 10 (Pascal): dopo non riceveranno nuove funzioni. Ogni funzione o estensione Vulkan su cui l'engine conta deve quindi esistere in quel driver. Per esempio `VK_EXT_descriptor_heap`, uscita dopo, potrà essere solo un percorso in più: il descriptor set globale resta quello di base.

**Convenzioni:** sistema destrorso, Y in alto, 1 unità = 1 metro; matrici per colonne; Z invertita a 32 bit con piano lontano infinito; viewport con altezza negativa; triangoli davanti in senso antiorario, come in glTF; colore lineare ovunque, sRGB solo in lettura dell'albedo e in uscita; luci in lumen e candele, esposizione EV100. Tipi in `PascalCase`, funzioni e variabili in `camelCase`.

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

Implementato in M3.2: `kay::render::RenderGraph`, con le texture temporanee di `kay::render::TexturePool`. Da M3.4 il grafo misura anche il tempo della CPU di ogni pass, e il pannello di debug di `render` mostra i due tempi di ogni pass e lo spegne. Uso, regole delle barriere e limiti sono nella scheda [render](Docs/Moduli/render.md).

### Pass

| # | Pass | Scrive |
| --- | --- | --- |
| 1 | Ombra di una luce spot | `D32` 2048×2048 |
| 2 | G-buffer, con 2, 4 o 8 campioni per pixel quando l'MSAA è acceso | i target qui sotto |
| 3 | Occlusione ambientale (GTAO) e il suo filtro | `ambientOcclusion` |
| 4 | Illuminazione (triangolo a schermo intero, ciclo su massimo 32 luci) | si somma a `hdr` |
| 5 | TAA, l'antialiasing di default | un'immagine della storia, che prende il posto di `hdr` |
| 6 | Esposizione e tonemapping | swapchain |
| 7 | ImGui | swapchain |

| Target | Formato | Contenuto |
| --- | --- | --- |
| `gbufferAlbedo` | `RGBA8_SRGB` | albedo, occlusione della mappa del materiale |
| `gbufferNormal` | `RG16_SNORM` | normale ottaedrica |
| `gbufferMaterial` | `RGBA8_UNORM` | rugosità, metallo, ID materiale, libero |
| `velocity` | `RG16_SFLOAT` | movimento sullo schermo dall'ultimo frame, solo con la TAA |
| `hdr` | `RGBA16_SFLOAT` | emissivo e ambiente costante; qui si scriveranno le lightmap |
| `depth` | `D32_SFLOAT` | Z invertita |
| `ambientOcclusion` | `R8_UNORM` | occlusione ambientale calcolata dal pass 3; non fa parte del G-buffer |

Il renderer è deferred da subito, anche se per poche luci basterebbe un forward: passarci dopo obbligherebbe a riscrivere materiali e illuminazione. Le luci clustered sostituiranno soltanto il ciclo del pass 4.

Occlusione e antialiasing, decisi il 14 dicembre 2026 (sezione 8):

- **Due occlusioni.** Quella della mappa del materiale sta nell'alpha di `gbufferAlbedo`; quella ambientale la calcola il pass 3. Il pass 4 usa il minimo delle due, solo per la luce indiretta.
- **Antialiasing.** La TAA (pass 5) è il default, l'MSAA l'alternativa. Con l'MSAA:
  - il G-buffer ha più campioni per pixel;
  - il pass 4 calcola la luce per campione solo nei pixel sui bordi;
  - la profondità si risolve con il campione 0 per i pass che la leggono.
- TAA e MSAA si escludono. FXAA, SMAA e SSAA arrivano nella v0.4 (M16).

Da M3.4 il frame ha la sua forma finale: l'immagine 3D si disegna in una texture `hdr` (`RGBA16_SFLOAT`), alla risoluzione scelta nelle impostazioni, e un pass "Output" la copia sulla swapchain con un triangolo a schermo intero, stirandola con un filtro bilineare. In M5.4 il pass "Output" diventa il pass 6.

Da M4.4, per controllare il G-buffer, il pass di debug "GBufferView" disegna uno dei target in un'immagine che prende il posto di `hdr`: albedo, occlusione della mappa, normale, rugosità, metallo o profondità linearizzata, scelti nel pannello di debug.

Il piano di M5 e M6 in [TODO.md](TODO.md) aggiunge altri due pass a quelli della tabella: il pass compute "Exposure", per l'esposizione automatica prima del tonemapping, e il pass "DebugDraw", solo per lo sviluppo.

Da M5.1 il frame standard lo costruisce `render::Renderer`, non più la sandbox. Il `Renderer` possiede i pass dall'1 al 6 e a ogni frame li aggiunge al grafo, a partire da una `RenderView`, dalle `GpuAssets` e dalle `RenderSettings`; il programma tiene finestra, input, scena, interfaccia e cattura, e aggiunge i suoi pass, come ImGui. I pass leggono la camera e la dimensione dell'immagine dalle costanti del frame (`shaders/common/frame.slang`): un buffer `Upload` per frame in volo, scritto una volta per frame, il cui indirizzo arriva nelle push constant. Uso e dettagli nella scheda [render](Docs/Moduli/render.md#il-frame-standard).

### Requisiti minimi

| Componente | Minimo | Note |
| --- | --- | --- |
| GPU dedicata | NVIDIA GTX 10 (Pascal, 2016) o successive: GTX 16, RTX 20 e oltre | Le GTX 600 e 700 (Kepler) non sono supportate: i loro driver si fermano a Vulkan 1.2. Gli equivalenti AMD e Intel sono da definire |
| GPU integrata | Classe Radeon 610M, circa 1,7 GiB di memoria video utilizzabile | È la GPU della macchina minima qui sotto |
| CPU | Classe Ryzen 7 2700 (Zen+, 8 core e 16 thread) o Ryzen 5 7520U (Zen 2, 4 core e 8 thread), la CPU del portatile con la 610M | Entrambe supportano AVX2, ma la build non lo richiede: non usa `-march` |
| RAM | 7 GB utilizzabili | Quella della macchina minima |

### Macchine di sviluppo e budget

Il progetto si prova su due macchine. Entrambe espongono tutte le funzioni richieste dalla sezione 4.

| Ruolo | Macchina | Cosa si verifica |
| --- | --- | --- |
| Riferimento (dal 12 dicembre 2026) | Desktop con RTX 4060 8 GB (driver NVIDIA 620), Ryzen 7 2700, 16 GB di RAM, Fedora 44 con KDE Plasma su Wayland, due monitor 2560×1440 (144 Hz e 75 Hz) | Budget finale: 60 fps a 1440p nativi |
| Minimo | Portatile con Ryzen 5 7520U e Radeon 610M integrata (RADV, Mesa 26.2), circa 1,7 GiB di memoria video utilizzabile, 7 GB di RAM in totale, Fedora 44 con KDE Plasma su Wayland; usato con un monitor esterno 2560×1440 a 120 Hz | Correttezza e regressioni; obiettivo 30 fps a 1280×720, *da rivedere dopo le prime misure* |

- **Texture della v0.1:** massimo 1024×1024, perché non sono ancora compresse. Il limite viene dalla macchina minima e resta anche ora che c'è la 4060.
- **Banda verso la GPU:** sulla macchina di riferimento la scheda lavora in PCIe 3.0 x8, perché scheda madre B450 e Ryzen 2700 non arrivano alla 4.0: circa 8 GB/s teorici, metà di quanto la 4060 supporterebbe. Gli upload vanno dimensionati su questa banda.
- **Resizable BAR spenta:** la CPU vede solo 256 MiB della memoria video. Il percorso di upload di M2 deve funzionare senza ReBAR, cioè con buffer di staging e copie, perché molte macchine vecchie non ce l'hanno; la memoria video scrivibile dalla CPU si potrà usare solo come ottimizzazione, se presente.
- Sulle macchine con poca RAM, come quella minima, si compila con `--parallel 2`.

## 6. Tappe della v0.1

Una tappa inizia solo quando la precedente è chiusa. Tutte richiedono zero messaggi di validation.

| Tappa | Contenuto | Fatto quando |
| --- | --- | --- |
| M0 | CMake, `core`, `platform`, compilazione shader, primo test | Si apre una finestra, il test passa, uno shader Slang diventa SPIR-V valido |
| M1 | Device, swapchain, frame in volo | Sfondo colorato; ridimensionare e ridurre a icona non dà errori |
| M2 | Buffer, texture, bindless, pipeline, camera | Un cubo con texture si esplora con mouse e tastiera |
| M3 | Render graph, tempi GPU, ImGui | Il cubo passa dal grafo e i ms di ogni pass sono a schermo |
| M4 | Caricamento glTF, `scene`, G-buffer | La stanza è visibile e ogni target si può ispezionare a schermo |
| M5 | PBR, luci, occlusione ambientale (GTAO), esposizione, tonemapping | Una griglia di sfere con rugosità e metallo variabili è corretta |
| M6 | Frustum culling, disegno di debug, ombra spot, antialiasing (TAA e MSAA), istruzioni di build | Da un clone pulito si compila e si esplora la stanza: **v0.1** |

Fatte: M0, M1 e M2 (13 dicembre 2026), M3 e M4 (14 dicembre 2026). Lo stato dettagliato è nella sezione 9. Il piano in sotto-tappe di M5 e M6 è in [TODO.md](TODO.md); il disegno di debug è entrato in M6 con quel piano, il 14 dicembre 2026. Lo stesso giorno, su richiesta del progetto, sono entrati l'occlusione ambientale in M5 e l'antialiasing (TAA e MSAA) in M6.

## 7. Dopo la v0.1

Il piano completo è in [TODO.md](TODO.md), con le decisioni da prendere e le dipendenze da approvare per ogni tappa.

- Le release dalla v0.2 alla v0.4 completano la fase 1 della roadmap (README). Le loro tappe, da M7 a M19, sono divise in sotto-tappe.
- Le release dalla v0.5 alla v1.0 seguono il calendario del documento sui sottosistemi dell'engine, che sta fuori dal repository. Le loro tappe, da M20 a M39, sono una proposta con obiettivi e criteri. Si dettagliano prima della v0.5, dopo le decisioni su tipo di gioco, multiplayer ed entità.
- La fase 2 del renderer è distribuita dalla v0.5 alla v0.8, una tappa per release (M24, M28, M32, M33); la fase 3 è nella v1.0 (M36). Upscaler e preset di qualità, che il README mette nella fase 3, entrano già nella v0.4 (M17), perché la macchina minima ne ha bisogno.

| Release | Tappa | Contenuto |
| --- | --- | --- |
| v0.2 | M7 | Job system, Tracy, memoria per categorie, CVar e console, stack trace e marcatori della GPU |
| | M8 | Modulo `io`, cooker (texture BC in KTX2, mesh con meshoptimizer), pacchetti, caricamento asincrono, ricarica a caldo dei contenuti, impostazioni salvate |
| | M9 | Celle e portali, luci clustered, pass dei trasparenti |
| | M10 | Passo fisso, input ad azioni e gamepad, fisica con Jolt, controller del personaggio |
| | M11 | Audio di base con miniaudio |
| v0.3 | M12 | Reflection, serializzazione, formato dei livelli |
| | M13 | Editor minimo: ImGui docking, selezione e gizmo, annulla e ripeti, ispettore, gioca nell'editor |
| | M14 | Baker delle lightmap: UV con xatlas, path tracer con le ray query, denoiser, BC6H |
| | M15 | Sonde di irradianza e di riflessione, streaming delle texture per mip |
| v0.4 | M16 | FXAA, SMAA, SSAA, risoluzione dinamica |
| | M17 | Upscaler (FSR 3.1, SGSR 2), preset di qualità con il riconoscimento dell'hardware, attesa della presentazione |
| | M18 | Port Windows, se la decisione D1 lo comprende |
| | M19 | Test di prestazioni e a immagini di riferimento; chiude la **fase 1** (stanza a 60 fps, 1440p) |
| v0.5 *(proposta)* · fondamenta del gioco | M20–M25 | Entità, eventi, gameplay ricaricabile; camera di gioco, salvataggi, streaming per celle; interfaccia, testo, localizzazione; audio delle stanze; culling sulla GPU (fase 2); fuzzing e crash report |
| v0.6 *(proposta)* · personaggi | M26–M29 | Animazione con ozz-animation, grafo, IK e ragdoll; ombre in cache e di contatto, subsurface scattering (fase 2); editor completo |
| v0.7 *(proposta)* · intelligenza artificiale | M30–M32 | Navigazione con Recast e Detour; percezione, comportamenti, coperture; GTAO completo, SSR e luci ad area (fase 2) |
| v0.8 *(proposta)* · narrazione | M33–M35 | Nebbia volumetrica e post-processing, che chiudono la **fase 2**; sequencer; dialoghi, musica adattiva, lip-sync, video |
| v1.0 *(proposta)* · pubblicazione | M36–M39 | Particelle GPU (fase 3); servizi di piattaforma e distribuzione; localizzazione e accessibilità complete; verifica su tutte le piattaforme, che chiude la **fase 3** |

## 8. Decisioni prese

Non rimetterle in discussione senza un motivo nuovo.

| Data | Decisione | Motivo |
| --- | --- | --- |
| 2026-12-14 | Decisioni prese prima di M5. Il frame standard lo costruisce `render::Renderer` (M5.1), che possiede i pass e riceve una `RenderView`; la sandbox tiene finestra, input, scena, pannello e cattura. Le luci della stanza di prova stanno in un glTF di sole luci scritto da noi, nel repository accanto alla scena (`<nome>.lights.gltf`). Il tonemapper di default è Khronos PBR Neutral, con ACES (Hill) per confronto e "nessuno" per il debug | Con i sette pass nuovi di M5 e M6 la sandbox diventerebbe il renderer, e ogni programma futuro (editor, gioco) dovrebbe ripeterlo. Il file della stanza non è nostro e si scarica dalla fonte, mentre le luci sono nostre e valgono anche per altre scene. PBR Neutral lascia invariati i colori fino a circa 0,8, quindi le sfere di prova mostrano il colore del loro materiale |
| 2026-12-14 | Antialiasing: il renderer offrirà TAA, MSAA, FXAA, SMAA e SSAA in un solo selettore (`RenderSettings::antiAliasing`); l'SSAA è la scala della risoluzione oltre il 100% e si combina con gli altri. Prima TAA (M6.5, il default) e MSAA (M6.6), nella v0.1; poi FXAA, SMAA e SSAA (M16). Occlusione: due voci distinte, l'occlusione della mappa del materiale (glTF) e l'occlusione ambientale calcolata dal GTAO (M5.3, anticipato dalla v0.7). Il pass di illuminazione usa il minimo delle due, solo per la luce indiretta | Richiesta del progetto, con la priorità a TAA e MSAA. Le tecniche hanno costi e difetti diversi: la TAA sfuma e può lasciare scie; l'MSAA costa memoria e banda e non tocca l'aliasing dentro le superfici; FXAA e SMAA costano poco ma non sono stabili nel tempo. Su GPU diverse conviene poter scegliere. L'occlusione della mappa è cotta dall'artista e non vede gli altri oggetti; quella calcolata li vede, ma solo nello spazio dello schermo. Servono entrambe, e il minimo evita di scurire due volte |
| 2026-12-14 | Il piano di TODO.md arriva fino alla v1.0. M12–M19, in sotto-tappe, chiudono la fase 1: v0.3 (reflection e livelli, editor minimo, lightmap, sonde e streaming delle texture) e v0.4 (TAA, upscaler e preset, port Windows, test di prestazioni e a immagini). M20–M39 sono una proposta per le release dalla v0.5 alla v1.0, con la fase 2 del renderer distribuita una tappa per release. Upscaler e preset entrano nella v0.4 invece che nella fase 3 | Undici tappe arrivavano solo alla v0.2, mentre il documento sui sottosistemi e la roadmap del README descrivono il lavoro fino alla v1.0: in tappe si vedono ordine e dipendenze. Dalla v0.5 il contenuto dipende da decisioni non ancora prese (D2, D3, D4, D14, D15, D16, D24), quindi lì le tappe restano una proposta. Secondo il documento sui sottosistemi la Radeon 610M ha bisogno di un upscaler: nella fase 3 arriverebbe solo alla fine |
| 2026-12-14 | Il piano delle tappe da M5 a M11 è in TODO.md, con le decisioni da prendere e le dipendenze da approvare, ognuna con la tappa entro cui serve. La v0.1 si chiude con M6, che comprende anche il disegno di debug. La v0.2 si divide in cinque tappe, nell'ordine proposto dal documento sui sottosistemi: M7 job system e profiling, M8 cooker e caricamento asincrono, M9 celle, portali, luci clustered e trasparenti, M10 passo fisso, input e fisica, M11 audio | La v0.2 conteneva sei sistemi grandi: divisa così, ogni tappa ha un criterio verificabile e chiede poche dipendenze alla volta. Viene prima ciò su cui gli altri si appoggiano: il job system per cooker, fisica e audio; il cooker per celle e forme di collisione. Il disegno di debug serve già al frustum culling e all'ombra di M6 |
| 2026-12-14 | La stanza di prova è la "Shapespark example room" (CC0 1.0, repository `shapespark/shapespark-assets`, commit fissato). Non entra nel repository: `cmake -P content/scenes/download.cmake` la scarica dalla fonte in `content/scenes/`, controlla lo SHA256 e riprende un download interrotto con le richieste a intervalli; la build la copia in `bin/content/scenes/` | Una stanza vera, con una licenza chiara (quella di Sponza non lo è): 1,15 milioni di triangoli, 74 materiali, 31 immagini. Nel repository peserebbe 63 MB, e alcune foto dei quadri vengono da Unsplash, che non è CC0 |
| 2026-12-14 | Per ispezionare il G-buffer, il pass di debug "GBufferView" disegna il target scelto in un'immagine nuova, grande come il G-buffer e nel formato di `hdr`, che prende il posto di `hdr` come sorgente di "Output". Legge un texel per pixel, e i valori escono come lo schermo deve mostrarli: decodificati da sRGB, la normale da -1 a 1 come colore da 0 a 1, la profondità come distanza in grigio fino a un intervallo regolabile | Risoluzione ridotta e cattura funzionano allo stesso modo per ogni vista, e un solo pass scrive la swapchain. La normale ottaedrica non si può interpolare |
| 2026-12-14 | Il G-buffer di M4.3: `render::GpuAssets` carica mesh (un buffer dei vertici e uno degli indici a 32 bit ciascuna), immagini e materiali (una tabella in un buffer, con il materiale 0 di default del glTF) e numera le mesh nell'ordine di arrivo, numeri che la scena usa per le istanze. `render::GBufferPass` scrive i dati delle istanze (matrice nel mondo e delle normali) in un buffer per frame e disegna con sei varianti della stessa pipeline: culling delle facce dietro, delle facce davanti (istanze specchiate) o nessuno (doppia faccia), ognuna opaca o con l'alpha mask. `hdr` riceve la luce emessa più una luce ambiente costante per l'albedo. I materiali `Blend` si disegnano come maschere finché manca il pass dei trasparenti. Il device chiede sempre `shaderDemoteToHelperInvocation` | Con le istanze in un buffer le push constant restano sotto i 128 byte e il passaggio al rendering guidato dalla GPU della fase 2 è breve. Le varianti evitano lo stato dinamico in `rhi` e lasciano il test di profondità anticipato ai materiali opachi, che `discard` toglierebbe. La luce ambiente costante è quella che §5 prevede in `hdr`, al posto delle lightmap future. `discard` in SPIR-V 1.6 è `OpDemoteToHelperInvocation`, obbligatorio in ogni device Vulkan 1.3 |
| 2026-12-14 | La `Scene` di `scene` tiene nodi, istanze di mesh e luci in tre `HandlePool`. Ogni nodo ha una matrice locale e una nel mondo, e il genitore si fissa alla creazione: l'ordine di creazione mette sempre i genitori prima dei figli, e `updateTransforms` lo percorre ricalcolando solo i nodi cambiati e i loro discendenti (flag di modifica). Distruggere un nodo distrugge il suo sottoalbero, con le istanze e le luci. Un'istanza porta solo il numero della mesh dato dal programma. `scene` dipende da `assets`: si costruisce da una `SceneAsset` (`addAsset`) e ne usa la descrizione delle luci | Niente ECS, come deciso il 10 dicembre: per una scena al chiuso bastano array con handle. Fissare il genitore rende l'aggiornamento un solo passaggio, senza ordinamenti; spostare un nodo sotto un altro genitore si aggiungerà quando servirà. Il numero della mesh lascia a `render` il modo in cui tiene le mesh sulla GPU. `assets` viene prima di `scene` nella tabella dei moduli, e non conosce la GPU |
| 2026-12-14 | `render::RenderView` (camera, istanze, luci nel mondo) sono soli dati, con i tipi di `math` e il tipo di luce di `assets`. La copia dalla scena sta nella sandbox (`sandbox/src/SceneView.cpp`), che i test compilano per provarla | `render` non conosce `scene`, e `scene` viene prima di `render` nella tabella: la copia può stare solo in un livello sopra entrambi. Un programma nuovo copia quella della sandbox |
| 2026-12-14 | `assets::MeshVertex` passa da 32 a 48 byte, con la tangente in coda (glTF: direzione di u e orientamento in w); è il formato di tutte le mesh, cubo compreso. Le mesh dei file sono `SceneMesh`: vertici e indici a 32 bit di tutte le primitive insieme, e una `MeshPart` (intervallo di indici e materiale) per primitiva | Il G-buffer di M4.3 ha bisogno delle tangenti per le normal map; un solo formato evita due percorsi nei pass. Con la tangente in coda gli altri campi non si spostano. Una mesh in un solo buffer si carica e si disegna più semplicemente |
| 2026-12-14 | Il caricatore glTF non calcola le tangenti: le legge dal file, e dove mancano restano a zero (`w == 0`), con un avviso se un materiale ha una normal map. Le normali mancanti diventano normali piatte. Si caricano i nodi della scena di default, con i genitori prima dei figli; mesh, materiali e luci restano tutti e nell'ordine del file. Un'immagine si decodifica una volta per spazio colore, e una che manca lascia vuota la texture senza far fallire la scena. Un'estensione richiesta e non letta, come Draco o meshopt, fa fallire il caricamento | La raccomandazione del piano: le tangenti le esporta Blender, e MikkTSpace sarebbe una dipendenza nuova. Le normali piatte le chiede glTF. Con i genitori prima dei figli le trasformazioni si calcolano in un passaggio; con l'ordine del file gli indici del glTF restano validi. Una texture mancante si vede, ma non deve impedire di lavorare sul resto |
| 2026-12-14 | F5 come deciso il 13 dicembre, con questi dettagli: `platform::Process` lancia la build con l'API dei processi di SDL3, senza fermare i frame, e ne raccoglie l'output; le pipeline che lo vogliono ricordano il file del loro SPIR-V (`shaderPath`), e `Device::reloadShaders` ricostruisce sotto lo stesso handle quelle il cui SPIR-V è cambiato, confrontando un hash; una pipeline che non si ricostruisce tiene lo shader che aveva | Chi usa una pipeline non si accorge della ricarica e non deve ricreare nulla; un errore in uno shader non ferma il programma e si corregge con un altro F5; i processi passano da SDL, l'unica dipendenza legata al sistema, che funziona anche su Windows; con l'hash le pipeline dei file che la build non ha toccato restano come sono |
| 2026-12-14 | Il limite agli fps sta in `rhi`: `Device::setFrameRateLimit` e `Device::waitForFrameRateLimit`, che il programma chiama prima di leggere l'input (altrimenti aspetta `beginFrame`); l'attesa non conta nel tempo della CPU, e la scadenza avanza di un periodo alla volta. In `render`, `FrameRateLimit` (`Off`, `Display`, `Custom`), spento di default; `Display` segue la frequenza del monitor su cui sta la finestra (`platform::Window::displayRefreshRate`), chiesta a ogni frame | Con il vsync spento e il limite alla frequenza del monitor i frame seguono il monitor anche dove KWin rallenta la presentazione FIFO (sezione 9, problemi noti), e senza vsync la GPU non disegna frame che nessuno vede. In `rhi` l'attesa si toglie dal tempo della CPU come quelle di `beginFrame`; prima dell'input non lo invecchia. Spento di default, perché senza vsync gli fps dicono quanto può la macchina |
| 2026-12-14 | Le query di Vulkan a due chiamate (prima il numero, poi la lista) di `Device.cpp` si ripetono, al massimo 4 volte, quando la seconda risponde `VK_INCOMPLETE` | La lista può crescere tra le due chiamate: su Wayland i formati della superficie cambiano quando il compositor annuncia la sua gestione del colore, e una volta il device non è partito |
| 2026-12-14 | Vsync e anisotropia cambiano mentre il device gira. `Device::setVsync` fa ricostruire la swapchain al `beginFrame` successivo, con il modo di presentazione nuovo; `Device::setAnisotropy` aspetta che la GPU sia ferma (`vkDeviceWaitIdle`), crea il sampler nuovo, ne scrive il descriptor e distrugge il vecchio, e non si chiama dentro un frame. Solo `kSamplerLinearRepeat`, il sampler delle superfici, è anisotropico; `DeviceDesc::anisotropy` vale 8 di default e si limita al massimo della GPU | Si cambiano di rado, da un pannello o dalle opzioni di un gioco: fermare la GPU una volta costa pochi millisecondi e non chiede di tenere vivi due sampler. La ricostruzione della swapchain esiste già, per il ridimensionamento |
| 2026-12-14 | Le impostazioni del renderer sono una struttura di dati semplice, `render::RenderSettings` (vsync, anisotropia, scala della risoluzione, interruttori dei pass), che il pannello modifica e chi costruisce il frame legge: `applyDeviceSettings` le passa al device all'inizio di ogni frame, `isPassEnabled` e `sceneExtent` decidono il grafo. Non si salvano ancora su disco | Pannello e gioco condividono una struttura sola, senza callback; il device vede i cambi solo tra un frame e l'altro, quando è sicuro applicarli |
| 2026-12-14 | L'immagine 3D si disegna in una temporanea `Rgba16Float` ("Scene") alla risoluzione delle impostazioni, dal 25% al 100% di ogni lato; il pass "Output" la copia sulla swapchain con `fullscreen.slang` e un filtro bilineare, e in M5 diventa il tonemapping | La scala della risoluzione chiede un'immagine separata dalla swapchain, e `Rgba16Float` è il formato `hdr` che l'illuminazione di M4 e M5 scriverà. Il costo del pass si misura: 0,010 ms sulla RTX 4060, circa 2,1 ms su llvmpipe, da misurare sulla Radeon 610M |
| 2026-12-14 | Il render graph misura il tempo della CPU di ogni pass, dall'inizio alla fine della sua registrazione (etichetta, timer, barriere, rendering e funzione del pass); `render::TimingAverages` fa le medie di un secondo per il pannello e tiene i pass nell'ordine del frame | Il tempo della GPU non dice dove va la CPU, e da M4 i pass che registrano molti disegni peseranno sulla CPU. Misurare costa due letture dell'orologio per pass |
| 2026-12-13 | ImGui (M3.3) usa il protocollo delle texture `ImGuiBackendFlags_RendererHasTextures`, con texture `Rgba8Srgb` ricaricate per intero a ogni aggiornamento; vertici e indici stanno in un buffer `Upload` per frame in volo (`rhi::kFramesInFlight` diventa pubblica); i colori di ImGui si convertono in lineare e si fondono in spazio lineare sulla swapchain sRGB. `render` dipende da `platform`, da cui prende l'input per ImGui | Con il protocollo l'atlante dei font cresce con i glifi usati invece di essere preparato tutto all'avvio. Il caricamento intero ferma la CPU solo quando compaiono glifi nuovi. La fusione in lineare è quella che la swapchain sRGB fa da sé: per un'interfaccia di debug la piccola differenza dai backend ufficiali, che fondono i valori sRGB, non conta |
| 2026-12-13 | `CommandList::setScissor` taglia ai target il rettangolo che ne esce, invece di rifiutarlo con un assert; un rettangolo vuoto non lascia passare nulla | I rettangoli di ImGui escono dai target quando una finestra è in parte fuori dallo schermo. Vulkan vuole che i disegni restino nell'area del rendering: tagliarli in `rhi` lo garantisce per ogni chiamante |
| 2026-12-13 | L'input arriva a ImGui nell'ordine testo, cursore, modificatori e tasti, pulsanti, rotellina. Un pulsante del mouse premuto mentre il mouse non è di ImGui (`mouseAvailable` falso) resta del programma finché non viene rilasciato | ImGui rimanda al frame dopo certi eventi che ne seguono altri, per esempio il cursore dopo un tasto, e `platform::Input` non conserva l'ordine tra i dispositivi: questo ordine ne rimanda di meno. Senza la seconda regola, lasciare il tasto destro della camera con il sinistro ancora premuto darebbe a ImGui un clic mai fatto |
| 2026-12-13 | Render graph, prima versione: i pass girano nell'ordine di dichiarazione; le texture importate dichiarano lo stato in cui sono e vi tornano alla fine, e in uno stato scrivibile contano come già scritte; le temporanee vengono da un pool che le riusa per dimensioni, formato e usi, senza aliasing, e distrugge quelle che 3 esecuzioni non hanno usato. Ogni pass ha un timer della GPU e un'etichetta di debug, che comprendono le sue barriere | È il minimo che toglie le barriere scritte a mano e misura ogni pass. Contare come scritte le importate costa al più una barriera in più per frame (sulla swapchain), ma non ne perde mai una; riordino, aliasing e async compute si aggiungono dietro la stessa interfaccia |
| 2026-12-13 | Le barriere di `rhi` ricavano l'origine dallo stato in cui `rhi` sa che si trova la texture: aspettano solo gli stadi di quello stato e rendono visibili solo le sue scritture; `CommandList::barriers` ne registra più d'una con un solo comando, e `transition` diventa una barriera sola | Prima ogni transizione aspettava tutto il lavoro precedente. `rhi` traccia già il layout di ogni texture, quindi chi chiama, compreso il render graph, non può sbagliare l'origine |
| 2026-12-13 | La funzione di `submitImmediate` può distruggere risorse: se ne vanno dopo che i suoi comandi sono stati eseguiti. Cambia la decisione che lo vietava (sotto); caricare e rileggere restano vietati. I timer della GPU in `submitImmediate` non registrano nulla, invece di essere un errore | Il pool del render graph distrugge le texture inutilizzate mentre il grafo esegue, anche nei test senza finestra; prima una pipeline distrutta lì dentro spariva subito, mentre il command buffer la usava ancora. I timer muti permettono di eseguire lo stesso grafo nei frame e in `submitImmediate` |
| 2026-12-13 | Il frame aspetta l'immagine della swapchain prima di ogni suo comando (stadio `ALL_COMMANDS` dell'attesa del semaforo), non solo prima di scrivere il colore | Il primo timestamp del frame viene dopo l'attesa, quindi il tempo della GPU non la comprende mai, su nessun driver. Oggi non costa nulla, perché il primo comando del frame usa già l'immagine; da rivedere se dei pass che non la toccano dovranno lavorare durante l'attesa |
| 2026-12-13 | Il tempo della CPU di un frame va dalla fine dell'`endFrame` precedente all'invio del frame, meno le attese di `beginFrame`; la presentazione resta fuori. Gli fps possibili si stimano come `1000 / max(ms CPU, ms GPU)` | Conta anche il lavoro dell'applicazione tra un frame e l'altro. Con il vsync alcuni driver aspettano il monitor dentro la presentazione (Mesa con Wayland), che quindi non si può contare come lavoro; sulla RTX 4060 la presentazione costa meno di 0,1 ms |
| 2026-12-13 | I timer della GPU usano timestamp allo stadio `ALL_COMMANDS`, si leggono quando lo slot del frame torna libero e funzionano solo nei frame | Timer consecutivi che non si sovrappongono e che stanno sempre dentro il frame; la lettura non ferma mai la GPU |
| 2026-12-13 | ImGui avrà un renderer nostro sopra `rhi` (vertici letti tramite indirizzo, atlante dei font nel set globale) e l'input da `platform::Input`, non i backend ufficiali Vulkan e SDL | Il backend Vulkan porta descriptor set e pipeline layout propri, contro la regola di un solo layout; SDL si usa solo in `platform` |
| 2026-12-13 | F5 lancia `cmake --build <cartella di build> --target kay-shaders`, poi `rhi` ricrea le pipeline dallo SPIR-V nuovo e distrugge le vecchie con la coda differita; solo per lo sviluppo | Usa la stessa compilazione della build, senza portare il compilatore Slang dentro l'engine |
| 2026-12-13 | Ogni tappa si sviluppa su un branch suo (`m2`, `m3`), unito a `main` quando la tappa è chiusa e verificata | `main` resta sempre su una tappa completa; una tappa a metà si può riprendere o scartare senza toccarlo |
| 2026-12-13 | GLM entra con un target di interfaccia nostro (`kay-glm`), non con il suo progetto CMake, e con le macro `GLM_FORCE_DEPTH_ZERO_TO_ONE` e `GLM_FORCE_EXPLICIT_CTOR` fissate sul target; i tipi restano senza allineamento SIMD | Le stesse macro in ogni file evitano differenze silenziose tra i moduli; con le conversioni esplicite non si perdono componenti o precisione senza accorgersene; i tipi compatti coincidono con lo scalar layout degli shader |
| 2026-12-13 | La `Camera` di `scene` non ha roll e il suo pitch si ferma a ±89°; con yaw e pitch a 0 guarda lungo -Z | È la camera libera di un gioco in prima persona: la destra resta orizzontale e la vista non si capovolge mai |
| 2026-12-13 | `submitImmediate` non si chiama dentro un frame, e la funzione che registra non può caricare, rileggere o distruggere risorse | Sono operazioni che inviano lavoro e aspettano la GPU: dentro un frame o dentro un'altra registrazione romperebbero l'ordine dei comandi |
| 2026-12-13 | I target di colore e di profondità hanno un solo livello di mipmap; la profondità usa il layout `DEPTH_STENCIL_ATTACHMENT_OPTIMAL` | Le mipmap di un target servono solo ai pass che le generano, e arriveranno con le viste per livello; il layout combinato non chiede la funzione `separateDepthStencilLayouts` e vale anche per `D32Float` |
| 2026-12-13 | Il formato della swapchain si sceglie alla creazione del device: `B8G8R8A8_SRGB`, altrimenti `R8G8B8A8_SRGB` | Le pipeline che disegnano nel backbuffer si creano prima del primo frame e restano valide quando la swapchain viene ricostruita |
| 2026-12-13 | Le pipeline compute arrivano in M2.3, insieme a quelle grafiche | Costano poco, e un test vero prova le texture storage del set bindless |
| 2026-12-13 | Gli shader si compilano con il profilo `spirv_1_6+sm_6_6` | Con il solo `spirv_1_6` Slang avvisa che alza il profilo da sé in ogni shader che usa le texture, e gli avvisi sono errori. Il codice generato non cambia |
| 2026-12-13 | L'indice bindless di una texture distrutta torna libero solo quando la GPU ha finito i frame che possono usarla | Un nuovo descriptor scritto nello stesso posto sarebbe letto da un frame ancora in volo |
| 2026-12-13 | Per ora le texture `Storage` hanno un solo livello di mipmap e ogni texture una sola vista, su tutti i livelli; l'uso `Sampled` permette anche di caricarle | Bastano fino a M3; le viste per livello servono a pass come la piramide di profondità, e si aggiungono con loro |
| 2026-12-13 | Le mipmap si calcolano con un box filter, mediando i canali sRGB in spazio lineare. Un'immagine con più di 1024 pixel di lato non si rifiuta: si scartano i suoi livelli più grandi, con un avviso | La media fatta direttamente sui valori sRGB scurisce le mipmap; scartando i livelli si usano subito anche immagini più grandi, nel limite della sezione 5 |
| 2026-12-13 | Requisiti minimi: GPU dedicate da NVIDIA GTX 10 (Pascal) in su, GPU integrate della classe Radeon 610M, CPU della classe Ryzen 7 2700 e quella del portatile con la 610M; le GTX 600 e 700 non sono supportate | Sono l'hardware vecchio che il progetto vuole raggiungere; Vulkan 1.3 e le funzioni della sezione 4 ci sono tutte |
| 2026-12-13 | Le funzioni Vulkan usate devono esistere nel ramo di driver NVIDIA R580 | È l'ultimo ramo che supporta le GTX 10 (sezione 4) |
| 2026-12-13 | In M2 nascono in anticipo `assets` (solo immagini, con le mipmap generate sulla CPU), `math` (GLM con le convenzioni del progetto) e `scene` (solo la `Camera`) | Il codice per il cubo di M2 resta valido per M4 e per il cooker, invece di vivere nella sandbox e poi essere riscritto |
| 2026-12-13 | Cache delle pipeline su disco in M2; ricompilazione degli shader con F5 in M3 | La cache accorcia l'avvio proprio sulle macchine lente; F5 serve quando gli shader sono molti |
| 2026-12-13 | Il piano delle tappe M2–M4 è in `TODO.md`, una sotto-tappa per sessione e un commit per sotto-tappa | Chi riprende il lavoro, anche dopo un'interruzione, sa sempre da dove ripartire |
| 2026-12-13 | Nella v0.1 i caricamenti sulla GPU sono sincroni: `flushUploads` aspetta i frame in volo e blocca la CPU; i dati che cambiano a ogni frame vanno in memoria `Upload` | Semplice e sicuro per il caricamento iniziale di una scena; il caricamento asincrono, con una coda di trasferimento, si aggiunge quando servirà |
| 2026-12-13 | Il budget della memoria video si può simulare (`KAY_VRAM_BUDGET_MB`), e superarlo fa fallire test e sandbox come un messaggio della validation | Sulla RTX 4060, con 8 GB, non ci si accorgerebbe di superare la memoria della GPU minima (circa 1,7 GiB) |
| 2026-12-12 | L'hardware vecchio resta un obiettivo: la classe della Radeon 610M è il requisito minimo, la RTX 4060 il riferimento per il budget finale | L'engine deve restare leggero e scalare verso il basso; chi lo usa deve poter far girare test e giochi anche su macchine obsolete |
| 2026-12-12 | Se la validation è richiesta ma il layer manca, la creazione del device fallisce; si prosegue senza solo con `KAY_ALLOW_NO_VALIDATION=1` | Prima i test passavano senza controllare nulla: un falso verde |
| 2026-12-12 | I messaggi del loader Vulkan si contano a parte (`loaderMessageCount`) e fanno fallire test e sandbox come quelli della validation | Indicano quasi sempre un problema della macchina, non dell'engine: tenerli distinti dice subito dove cercare |
| 2026-12-12 | Nessuna dipendenza dalla Resizable BAR | Molte GPU e schede madri non la offrono, inclusa la macchina di riferimento |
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

- **Fatto:** M0, M1, M2, M3 e M4.
  - M0: build, `core`, `platform`, compilazione degli shader con validazione di `spirv-val`, primi test.
  - M1: modulo `rhi` con device Vulkan e validation (anche della sincronizzazione), swapchain sRGB, due frame in volo sincronizzati da una timeline semaphore, sfondo colorato con il dynamic rendering. Ridimensionare e ridurre a icona non danno errori né messaggi di validation, provato su Wayland (KWin), X11 e senza display.
  - Build Debug e Release senza warning; 42 test superati, anche con ASan e UBSan.
  - Il 12 dicembre 2026 M1 è stata riverificata sulla RTX 4060 (driver NVIDIA 620.85.02): build `debug`, `profile`, `release` e con i sanitizer senza warning; test superati con finestre `offscreen`, Wayland e X11, anche con ASan e UBSan; sandbox pulita su Wayland e X11, con e senza vsync. Prima, M1 era stata provata solo con RADV (Radeon 610M) e llvmpipe.
  - Sempre il 12 dicembre: `rhi` distingue i messaggi del loader da quelli della validation e rifiuta di partire senza il validation layer quando la validation è richiesta (vedi le decisioni). Tre nuove voci di ctest provano questi casi cambiando l'ambiente: layer nascosto con `VK_LAYER_PATH`, `KAY_ALLOW_NO_VALIDATION=1`, manifest di layer duplicato.
  - Il 13 dicembre la sandbox è stata provata a mano sulla RTX 4060: funziona, e con il vsync gli fps seguono la frequenza del monitor su cui sta la finestra (74,9 fps su quello a 75 Hz).
  - M2, chiusa il 13 dicembre 2026 in quattro sotto-tappe, ognuna con il suo commit (piano e note di lavoro in [TODO.md](TODO.md)):
    - M2.1: memoria GPU con VMA 3.5.0, buffer letti dagli shader tramite indirizzo, caricamento attraverso un buffer di staging da 32 MiB, rilettura, distruzione differita sulla timeline dei frame, statistiche della memoria video con il budget del driver (`VK_EXT_memory_budget`) o uno simulato (`KAY_VRAM_BUDGET_MB`), scelta della GPU con `KAY_GPU`. 52 casi di test nella suite, più 6 che cambiano l'ambiente e girano in voci di ctest separate; ctest ripete l'intera suite su llvmpipe (`kay-tests-llvmpipe`). Tutto verde nei preset `debug`, `profile` e `release`, con ASan e UBSan, e con finestre Wayland e X11 sulla RTX 4060.
    - M2.2: modulo `assets` con le immagini PNG e JPEG (stb_image 2.34) e le mipmap generate sulla CPU; in `rhi` texture con handle, caricamento a fasce attraverso lo staging, rilettura e distruzione differita; descriptor set bindless globale (16384 texture, 4096 texture storage, 4 sampler fissi) e unico pipeline layout con 128 byte di push constant; modulo Slang `common/bindless.slang`. 65 casi di test nella suite, più 6 che cambiano l'ambiente. Tutto verde nei preset `debug`, `profile` e `release`, con ASan e UBSan, e con finestre Wayland sulla RTX 4060.
    - M2.3: pipeline grafiche e compute create dallo SPIR-V, con il controllo degli entry point e la cache su disco nella cartella dei dati utente (`Platform::userDataPath`); `CommandList` con transizioni esplicite, dynamic rendering, push constant, disegni indicizzati e dispatch; immagini della swapchain registrate come texture; `submitImmediate` per test e strumenti; in `assets` il formato dei vertici e il cubo; shader `mesh.slang`; cartella `content/`. La sandbox disegna il cubo con la texture e il buffer di profondità e, con `--frames`, stampa le statistiche dei tempi per frame. 75 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde nei preset `debug`, `profile` e `release`, con ASan e UBSan, e con finestre Wayland e X11 sulla RTX 4060; sandbox provata su Wayland e X11, con e senza vsync, anche su llvmpipe.
    - M2.4: modulo `math` con GLM 1.0.3 (proiezione con la Z invertita, matrice di vista), modulo `scene` con la `Camera` e il movimento libero, comandi della sandbox: tasto destro del mouse per guardarsi intorno, W A S D per muoversi, Q ed E per scendere e salire, Shift per andare più veloci. 84 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde nei preset `debug`, `profile` e `release`, con ASan e UBSan, e con finestre Wayland sulla RTX 4060; sandbox provata su Wayland e X11, con e senza vsync, su llvmpipe e con il budget simulato della 610M.
  - M3, chiusa il 14 dicembre 2026 in sei sotto-tappe sul branch `m3`, ognuna con il suo commit, e unita a `main` lo stesso giorno (piano e note di lavoro in [TODO.md](TODO.md)):
    - M3.1, fatta il 13 dicembre 2026: tempi della CPU e della GPU di ogni frame (`Device::frameTimings`), timer della GPU con un nome (`CommandList::beginTimer`), letti senza fermare la GPU. La sandbox mostra nel titolo gli fps a schermo, quelli possibili e i millisecondi di CPU e GPU, e con `--frames` ne scrive le statistiche. 86 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde nei preset `debug`, `profile` e `release`, con ASan e UBSan, e con finestre Wayland sulla RTX 4060; sandbox provata su Wayland e X11, con e senza vsync, su llvmpipe e riducendo a icona la finestra su X11. Da M3.1 `beginFrame` salta da sé il frame anche quando la finestra è ridotta a icona.
    - M3.2, fatta il 13 dicembre 2026: nasce il modulo `render` con il render graph (`RenderGraph`), che calcola le barriere dagli usi dichiarati dai pass e prende le texture temporanee da un pool (`TexturePool`) che le riusa tra i frame; ogni pass ha un timer della GPU e un'etichetta di debug per RenderDoc. In `rhi`: barriere a gruppi con l'origine ricavata dallo stato della texture (`CommandList::barriers`), `textureState`, etichette di debug, timer muti e distruzioni rimandate dentro `submitImmediate`. La sandbox disegna il cubo attraverso il grafo, con la profondità come texture temporanea. 96 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde nei preset `debug`, `profile` e `release`, con ASan e UBSan, e con finestre Wayland sulla RTX 4060; sandbox provata su Wayland e X11, con e senza vsync, su llvmpipe, senza display, con il budget simulato della 610M, con i sanitizer e ridimensionando la finestra su X11.
    - M3.3, fatta il 13 dicembre 2026: Dear ImGui 1.93.1 con un renderer nostro (`render::ImGuiRenderer`), che crea e aggiorna le texture che ImGui chiede e disegna in un pass "ImGui" del grafo; l'input arriva da `platform::Input`. In `rhi`: fusione con l'alpha (`BlendMode`), `CommandList::setScissor`, `kFramesInFlight` pubblica. In `platform`: input di testo (`Window::setTextInput`, `Input::text`), `Window::size` e i tasti del tastierino. La sandbox mostra fps e tempi anche in una finestra di ImGui, con la demo di ImGui a richiesta; F1 nasconde l'interfaccia, e con `--frames` stampa anche il tempo della GPU di ogni pass. 105 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde nei preset `debug`, `profile` e `release`, con ASan e UBSan, e con finestre Wayland sulla RTX 4060; sandbox provata su Wayland e X11, con e senza vsync, su llvmpipe, senza display, con il budget simulato della 610M e con i sanitizer.
    - M3.4, fatta il 14 dicembre 2026: impostazioni del renderer (`render::RenderSettings`: vsync, anisotropia, scala della risoluzione, interruttori dei pass) e pannello di debug (`render::DebugPanel`), con fps, tempi del frame, tempi della GPU e della CPU di ogni pass, memoria video e GPU; le medie le calcola `render::TimingAverages`. Il render graph misura il tempo della CPU di ogni pass. In `rhi`: `Device::setVsync` e `Device::setAnisotropy` mentre il device gira, `presentMode`, `DeviceDesc::anisotropy`. Lo shader `fullscreen.slang` copia una texture sul target. La sandbox disegna il cubo nell'immagine "Scene", a risoluzione regolabile (`--resolution`), e la copia sulla swapchain nel pass "Output"; il pannello prende il posto della finestra di M3.3. 117 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde nei preset `debug`, `profile` e `release`, con ASan e UBSan, e con finestre Wayland sulla RTX 4060; sandbox provata su Wayland, con e senza vsync, al 25, 50 e 100% della risoluzione, su llvmpipe, senza display, con il budget simulato della 610M e con i sanitizer. M3.4 nasceva come "pannello, impostazioni e F5": il 13 dicembre è stata divisa in due, e F5 è passato a M3.5.
    - M3.5, fatta il 14 dicembre 2026: limite agli fps. In `rhi`, `Device::setFrameRateLimit` e `Device::waitForFrameRateLimit`, con l'attesa esclusa dal tempo della CPU, e le query a due chiamate ripetute su `VK_INCOMPLETE`. In `platform`, `Window::displayRefreshRate`. In `render`, `FrameRateLimit` nelle impostazioni e la scelta "Frame limit" nel pannello. La sandbox ha `--fps-limit N|display` e aspetta il limite prima di leggere l'input. Durante una condivisione dello schermo, con il vsync spento e il limite "Display", la sandbox va a 144 fps e KWin ne mostra 140 al secondo, invece di 20. 121 casi di test nella suite, più 7 che cambiano l'ambiente. Aggiunta dopo M3.4: F5 è passato a M3.6.
    - M3.6, fatta il 14 dicembre 2026: ricompilazione degli shader con F5. In `platform`, `Process`, che lancia un programma con l'API dei processi di SDL3 e ne raccoglie l'output senza fermare i frame. In `rhi`, `shaderPath` nei desc delle pipeline e `Device::reloadShaders`, che ricostruisce sotto lo stesso handle le pipeline il cui SPIR-V è cambiato e lascia com'è quella che non si ricostruisce. In `render`, `ImGuiRendererDesc::shaderPath`. Nella sandbox F5, o il pulsante della sezione "Shaders" del pannello, lancia `cmake --build <cartella di build> --target kay-shaders`, poi ricarica le pipeline, o mostra gli errori del compilatore nel pannello e nel log. 131 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde sulla Radeon 610M nei preset `debug`, `profile` e `release`, con ASan e UBSan, su llvmpipe e con finestre Wayland e X11 (dettagli nel punto sotto); non ancora provata sulla RTX 4060.
  - Il 14 dicembre 2026 M2 e M3 sono state provate sulla Radeon 610M (RADV, Mesa 26.2.8; Ryzen 5 7520U, 7 GB di RAM), in `debug`: test verdi con le finestre `offscreen`, che su Mesa usano la GPU, con Wayland, con X11 e su llvmpipe; sandbox senza messaggi su Wayland, su X11 e senza display, con e senza vsync, con il limite agli fps e a risoluzione ridotta. Su X11 un test del ridimensionamento falliva una volta su due per una corsa del test, non dell'engine: corretto (note tecniche). Il vsync, anche su Mesa, aspetta nell'acquisizione dell'immagine, e il tempo della CPU lo esclude. In `release`, senza vsync, la sandbox fa circa 2500 fps, limitata dalla GPU (0,32 ms per frame); il pass "Output", il costo minimo di un pass a schermo intero, vale 0,15 ms a 1280×720. Le misure complete sono nelle note di lavoro di M3.6.
  - M4, chiusa il 14 dicembre 2026 in quattro sotto-tappe sul branch `m4`, ognuna con il suo commit, e unita a `main` lo stesso giorno (piano e note di lavoro in [TODO.md](TODO.md)):
    - M4.1, fatta il 14 dicembre 2026: caricamento glTF in `assets` con cgltf 1.15 (`loadGltf`, che restituisce una `SceneAsset`): mesh con normali, tangenti, uv e indici a 32 bit, una parte per primitiva; materiali PBR metallic-roughness con fattori e texture; immagini PNG e JPEG, anche dentro un `.glb`, nello spazio colore che il loro uso chiede; nodi con le trasformazioni locali e del mondo; luci di `KHR_lights_punctual`. `MeshVertex` ha ora la tangente (48 byte). 136 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde sulla Radeon 610M nei preset `debug`, `profile` e `release`, con ASan e UBSan, su llvmpipe e con finestre Wayland; non ancora provata sulla RTX 4060.
    - M4.2, fatta il 14 dicembre 2026: modulo `scene` con la `Scene` (nodi con le trasformazioni in gerarchia e flag di modifica, istanze di mesh, luci, camera; `addAsset` da una `SceneAsset`) e, in `render`, la `RenderView`. La sandbox copia la scena nella `RenderView` a ogni frame (`sandbox/src/SceneView.cpp`) e disegna il cubo dalle sue istanze. 141 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde sulla Radeon 610M nei preset `debug`, `profile` e `release`, con ASan e UBSan, su llvmpipe e con finestre Wayland; non ancora provata sulla RTX 4060.
    - M4.3, fatta il 14 dicembre 2026: `render::GpuAssets` (mesh, materiali e immagini delle scene sulla GPU) e `render::GBufferPass`, il pass "GBuffer" con i cinque target di §5 e i materiali PBR (texture, normal map, alpha mask, doppia faccia, istanze specchiate), shader `gbuffer.slang` e modulo `common/gbuffer.slang`. In `math`, `Mat3` e `normalMatrix`. Il device chiede `shaderDemoteToHelperInvocation`. La sandbox disegna il cubo, caricato come una piccola scena, attraverso il G-buffer: senza luci, fino a M5, si vede piatto. `mesh.slang` è passato agli shader dei test. 147 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde sulla Radeon 610M nei preset `debug`, `profile` e `release`, con ASan e UBSan, su llvmpipe e con finestre Wayland; in `release` il pass del cubo costa 0,18 ms di GPU. Non ancora provata sulla RTX 4060.
    - M4.4, fatta il 14 dicembre 2026: ispezione dei target e stanza di prova. In `render`, il pass di debug "GBufferView" (`GBufferViewPass`, shader `gbuffer_view.slang`), che mostra al posto di `hdr` un target del G-buffer scelto nel pannello ("View"): albedo, occlusione, normale, rugosità, metallo o profondità linearizzata fino a un intervallo regolabile; in `RenderSettings`, `gbufferView` e `depthViewRange`. In `math`, `halfToFloat`. La stanza di prova è la "Shapespark example room" (CC0), scaricata dalla fonte con `cmake -P content/scenes/download.cmake`, che controlla lo SHA256 e riprende un download interrotto; non entra nel repository. La sandbox carica una scena con `--scene`, mette la camera al centro della stanza (o davanti a un oggetto), sceglie la vista con `--view` e scrive l'immagine dell'ultimo frame con `--capture`. 154 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde sulla Radeon 610M nei preset `debug`, `profile` e `release`, con ASan e UBSan, con finestre Wayland e su llvmpipe. Non ancora provata sulla RTX 4060.
  - La stanza di prova sulla Radeon 610M, in `release`, finestra 1280×720 senza vsync (14 dicembre 2026):
    - la lettura del `.glb` (63 MB, 31 immagini da decodificare, con le mipmap) costa 2,1–2,3 s, il caricamento sulla GPU 0,2–0,4 s; 206 MiB di memoria video;
    - il pass "GBuffer" costa 7,3 ms di GPU, 6,4 al 50% della risoluzione e 4,7 al 25%: circa 4,7 ms sono di geometria, perché si disegnano tutti gli 1,15 milioni di triangoli, anche fuori dall'inquadratura, finché il frustum culling di M6 non li toglie;
    - la CPU lavora 0,35 ms per frame senza display e 0,6 su Wayland con il pannello aperto; in entrambi i casi 130 fps, limitati dalla GPU;
    - il G-buffer usa 7,3 dei 33 ms per frame dell'obiettivo della 610M (30 fps a 1280×720): c'è margine, ma mancano ancora luci, ombre e post-processing.
  - La stessa stanza sulla RTX 4060, con la build di M4.4, in `release`, finestra Wayland 1280×720 senza vsync e senza pannello (15 dicembre 2026): lettura del `.glb` 2,5 s, caricamento sulla GPU 63 ms, 201 MiB di memoria video; pass "GBuffer" 0,334 ms di GPU, CPU 0,086 ms per frame, circa 2100 fps. Con M5.1 il pass "GBuffer" sale a 0,339 ms (note di lavoro di M5.1 in [TODO.md](TODO.md)).
- **In corso:** M5 (PBR, luci, occlusione ambientale, esposizione, tonemapping), sul branch `m5`. Il piano, scritto il 14 dicembre 2026, è in [TODO.md](TODO.md): da M5 a M19 in sotto-tappe, fino alla v0.4 che chiude la fase 1; da M20 a M39, fino alla v1.0, come proposta. Per ogni tappa indica le decisioni da prendere prima e le dipendenze da approvare. Lo stesso giorno vi sono entrati l'occlusione ambientale (M5.3) e tutti gli antialiasing: TAA e MSAA in M6, FXAA, SMAA e SSAA in M16. Le tre decisioni da prendere prima di M5 sono state prese il 14 dicembre (sezione 8).
  - M5.1, fatta il 15 dicembre 2026: frame standard in `render` e costanti del frame. `render::Renderer` possiede i pass "GBuffer", "GBufferView" e "Output", che prima stavano nella sandbox, e aggiunge al grafo il frame standard a partire da una `RenderView`. `render::FrameConstantsBuffer` scrive una volta per frame vista, proiezione, le loro inverse, posizione e piano vicino della camera, dimensione dell'immagine 3D e numero del frame, che gli shader leggono da `common/frame.slang`. La `RenderView` porta lo sfondo e il piano vicino della camera. La sandbox costruisce il frame con il `Renderer`, e le catture del cubo e della stanza, in ogni vista, sono identiche byte per byte a quelle di prima, su llvmpipe e sulla RTX 4060. 158 casi di test nella suite, più 7 che cambiano l'ambiente. Tutto verde sulla RTX 4060 nei preset `debug`, `profile` e `release`, con ASan e UBSan, su llvmpipe e con finestre Wayland; non ancora provata sulla Radeon 610M.
  - La prossima è M5.2, il pass di illuminazione e la BRDF.
- **Da decidere:** le decisioni della tabella "Decisioni da prendere" di [TODO.md](TODO.md), ognuna con la tappa entro cui serve.
  - Prima di M7: la divisione della v0.2, le piattaforme, i budget per sistema, il modello dei thread, l'approvazione di enkiTS e di Tracy.
  - Prima della v0.3: la reflection (D5), l'editor come programma separato (D17), le dipendenze dell'editor e del baker.
  - Prima della v0.5: tipo di gioco (D2), multiplayer (D3), entità (D4), scripting (D14), interfaccia (D15), lingue (D16), modding (D24).
  - Tra le decisioni c'è anche l'ECS. Il documento sui sottosistemi propone di restare senza, con l'entità che coincide con il nodo della scena, e di riparlarne prima della v0.5. La `RenderView` tiene `render` indipendente dalla forma della scena, quindi la scelta riguarda `scene` e chi la usa.
- **Da verificare:** M5.1 sulla Radeon 610M, con la misura del pass "GBuffer". M4.2–M4.4 e i test di M3.6 sono stati provati sulla RTX 4060 il 15 dicembre 2026, insieme a M5.1, anche con `SDL_VIDEO_DRIVER=wayland`; le misure della stanza sono qui sopra. A mano, con mouse e tastiera: i comandi della sandbox, la finestra di ImGui, le impostazioni del pannello (vsync, limite agli fps, anisotropia, risoluzione, interruttore del pass "GBuffer", vista del G-buffer) e F5, con il pulsante e il riquadro degli errori; sono coperti dai test, e F5 da una prova con una modifica temporanea, ma vanno ancora provati da una persona, anche sulla 610M.

**Problemi noti**

- **Avvisi del loader Vulkan.** Il conteggio dei messaggi di `rhi` include anche gli avvisi del loader, non solo quelli della validation: un problema dell'ambiente fa quindi fallire i test come un errore dell'engine. Il caso visto il 12 dicembre 2026: un vecchio installer `.run` di NVIDIA aveva lasciato manifest dei layer in `/etc/vulkan/`, doppioni di quelli del pacchetto in `/usr/share/vulkan/`. Il loader li scartava con l'avviso "Removing layer ... because it is a duplicate" e 8 test di `rhi` fallivano con "2 messages". Per capire se la causa è l'ambiente, si rilanciano i test limitando il loader ai manifest dei pacchetti; se così passano, la colpa è dei file rimasti:
  ```sh
  VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.x86_64.json VK_IMPLICIT_LAYER_PATH=/usr/share/vulkan/implicit_layer.d ctest --preset debug
  ```
  La soluzione è rimuovere i resti dell'installer, non cambiare l'engine. Nel log questi messaggi iniziano con `Vulkan loader:`, quelli della validation con `Vulkan validation:`.
- **Validation layer assente.** Se il pacchetto `vulkan-validation-layers` manca, un device che chiede la validation (il default nelle build Debug) non si crea, e il log spiega come installarlo. Per lavorare senza, consapevolmente, si imposta `KAY_ALLOW_NO_VALIDATION=1`: il device parte con un avviso, ma test e sandbox non controllano più nulla.
- **Perdita di memoria nel driver NVIDIA.** Con ASan, LeakSanitizer segnala circa 2 KB persi in `libdbus`, chiamata da `libnvidia-glcore` (driver 620.85.02): il driver apre una connessione D-Bus una volta per processo e non la chiude. Non è codice dell'engine; la soppressione è in `tests/lsan.supp`, che ctest usa da solo nelle build con i sanitizer.
- **Vsync e condivisione dello schermo su KWin.** Mentre un programma cattura un monitor, per esempio Discord che condivide lo schermo, con il vsync la sandbox scende a 20–30 fps se la sua finestra sta su quel monitor; sull'altro monitor resta agli fps del monitor. Misurato il 14 dicembre 2026 sulla RTX 4060 (driver 620.85.02, KWin 6.8.4, Wayland):
  - la CPU e la GPU lavorano meno di 1 ms per frame; il resto del frame la CPU lo passa dentro `vkAcquireNextImageKHR`, dove il driver NVIDIA aspetta (`drmSyncobjTimelineWait`) il suo turno;
  - KWin rallenta la presentazione FIFO, che il driver NVIDIA fa con il protocollo `wp_fifo_v1`, ma non il monitor: senza vsync, con un limite di 144 fps, i frame callback di Wayland arrivano 140 volte al secondo, e con un limite di 72 tutti e 72 regolari;
  - con 4 o 5 immagini nella swapchain non cambia nulla.

  È il compositor, non un errore dell'engine; KDE ha segnalazioni simili per i giochi condivisi con Discord o Chromium ([bug 499776](https://bugs.kde.org/show_bug.cgi?id=499776), [discussione](https://discuss.kde.org/t/screen-sharing-freezes-fullscreen-applications/28065)). Per riconoscere il caso: mentre la cattura è attiva, `pw-dump` mostra un nodo `Stream/Output/Video` di `kwin_wayland`. **Rimedio:** il vsync spento e il limite agli fps alla frequenza del monitor, dal pannello di debug ("Frame limit": Display) o con `--no-vsync --fps-limit display` (da M3.5). Riconoscere il caso da soli e cambiare modo senza l'utente è possibile, ma non è stato fatto: si deciderà se serve. Ne risentono anche i test con finestra su Wayland, dove un'immagine può tardare più dei 100 ms che `beginFrame` aspetta: per questo `PresentFixture` riprova i frame saltati.
- **Finestre X11 che non compaiono (KWin, XWayland).** Il 14 dicembre 2026, sul portatile con la 610M, verso le 07:55 KWin ha smesso di mostrare le finestre X11 nuove: il server X rispondeva (`xprop` funzionava), ma `SDL_CreateWindow` restava ferma in `X11_ShowWindow`, che aspetta un `MapNotify` senza limite di tempo. Succedeva anche a un programma che usa solo SDL, quindi non è l'engine; la suite con `SDL_VIDEO_DRIVER=x11` si bloccava al primo test con una finestra. Più o meno nello stesso momento si era acceso lo schermo del portatile, accanto al monitor esterno: la causa potrebbe essere quel cambio di configurazione, ma non è dimostrato. Su Wayland e senza display tutto funzionava. Per riconoscerlo: un test o la sandbox su X11 fermi, e `gdb -p <pid> -batch -ex bt` che mostra `X11_ShowWindow` → `XIfEvent`. Quella volta è passato da solo dopo una ventina di minuti; se non passa, un nuovo accesso alla sessione. Un programma SDL bloccato non si ferma con SIGTERM, che SDL trasforma in un evento di uscita: serve `kill -KILL` (o `timeout -s KILL`).
- `vulkaninfo` sui driver NVIDIA stampa due avvisi del loader su `vkGetPhysicalDeviceDisplay…PropertiesKHR`: riguardano l'estensione `VK_KHR_display`, che l'engine non usa, e sono innocui.

**Note tecniche**

- Su Wayland ridurre a icona non genera `SDL_EVENT_WINDOW_MINIMIZED`, perché il protocollo xdg-shell non ha questo stato. La sandbox continua quindi a disegnare, e su KWin, con il vsync, la presentazione scende a circa 30 fps finché la finestra resta ridotta a icona (riconfermato il 14 dicembre 2026: mediana di 34 ms per frame). Per questo `beginFrame` non si basa solo su `isMinimized()`, che controlla da M3.1: salta il frame anche se la superficie ha dimensione zero, e aspetta un'immagine della swapchain al massimo 100 ms, così il ciclo non si blocca mai. Per non consumare GPU a finestra nascosta si potrà usare `SDL_EVENT_WINDOW_OCCLUDED`, se KWin lo fa arrivare: da verificare. Una finestra soltanto coperta da altre, invece, non rallenta: coperta del tutto, la sandbox restava a 145 fps sul monitor a 144 Hz.
- Il 13 dicembre 2026, durante M3.3, due prove con il vsync avevano dato 20 fps su Wayland e meno di 5 su X11, e si era pensato a una finestra non visibile. Il 14 dicembre la stessa misura su Wayland, 20 fps con frame regolari di 50 ms, si è riprodotta con una condivisione dello schermo di Discord attiva (vedi i problemi noti), che con ogni probabilità era anche la causa del 13; il dato di X11 non si è più riprodotto. Un frame rate basso con il vsync va confrontato con una build precedente nelle stesse condizioni, dopo aver escluso che lo schermo sia catturato.
- Prima di ricreare la swapchain, e quindi di distruggere i semafori usati dalla presentazione, `rhi` chiama `vkDeviceWaitIdle`. È la soluzione comune e la validation la accetta, ma la specifica non garantisce che basti ad aspettare la fine delle presentazioni. La soluzione corretta sono le fence di presentazione di `VK_KHR_swapchain_maintenance1`, che RADV e llvmpipe offrono già: si adotta quando ricreare la swapchain non dovrà più fermare la GPU.
- I test aprono le finestre con il driver `offscreen` di SDL, che crea le superfici Vulkan con `VK_EXT_headless_surface` e non richiede un display. Il driver `dummy`, usato in M0, non supporta Vulkan. La variabile d'ambiente `SDL_VIDEO_DRIVER` ha la precedenza sul driver scelto dal codice: con `SDL_VIDEO_DRIVER=wayland` i test girano su finestre vere.
- Il driver NVIDIA (620.85.02) non supporta le superfici di `VK_EXT_headless_surface`, che sulla macchina di sviluppo offrono solo i driver Mesa. Con il driver `offscreen`, quindi, i test con finestra e la sandbox girano su llvmpipe anche dove c'è la RTX 4060; i test senza finestra usano invece la GPU NVIDIA. Per provare il ciclo dei frame sulla GPU NVIDIA: `SDL_VIDEO_DRIVER=wayland ctest --preset debug` (o `x11`). Scoperto il 13 dicembre 2026 in M2.1.
- Dove aspetta il vsync: sulla RTX 4060 (driver 620.85.02), su Wayland e su X11, la CPU aspetta il monitor in `vkAcquireNextImageKHR` e nell'attesa dello slot del frame (12,8 ms su 13,3 a 75 Hz), mentre `vkQueuePresentKHR` costa 0,06–0,1 ms e non blocca. Il tempo della CPU di `rhi` esclude le prime due e la presentazione; senza vsync le attese escluse valgono insieme circa 0,15 ms per frame, ed è per questo che gli fps possibili sono un po' ottimisti (misurato il 13 dicembre 2026 in M3.1, con una strumentazione temporanea). Sulla Radeon 610M (RADV, Mesa 26.2.8) l'attesa è nello stesso punto: su Wayland in `vkAcquireNextImageKHR` → `wsi_wl_swapchain_acquire_next_image_explicit` → `drmSyncobjTimelineWait`, cioè nell'attesa che KWin rilasci un'immagine; su X11 in `x11_acquire_next_image` → `drmSyncobjTimelineWait`. La presentazione non blocca (10 campioni dello stack con gdb per sistema, 14 dicembre 2026). Sui driver provati, quindi, il tempo della CPU esclude davvero le attese del vsync.
- Su X11 le due notizie di un ridimensionamento possono arrivare in qualunque ordine: la superficie Vulkan può dare la dimensione nuova, e `beginFrame` ricostruire la swapchain, alcuni frame prima che SDL consegni l'evento a `Window` (succede con RADV sulla 610M). Chi aspetta un ridimensionamento, come il test di `PresentTests.cpp`, controlla sia `Window::pixelSize` sia `Device::backbufferSize`.
- In Slang `SV_VertexID` vale `VertexIndex - BaseVertex`, come in Direct3D: parte da 0 in ogni disegno, e il `vertexOffset` di `drawIndexed` non arriva allo shader. Chi mette più mesh nello stesso buffer di vertici passa la posizione del primo vertice nelle push constant (verificato sullo SPIR-V di `mesh.slang` in M2.3).
- vk-bootstrap conserva per tutto il processo i puntatori della prima istanza (vedi le decisioni). Se il vincolo diventasse scomodo, per esempio con più istanze nell'editor, si può togliere: lo usa solo `Device.cpp`, per creare istanza, device e swapchain.
- Windows (non ancora provato): potrebbe servire `SDL_SetMainReady()` prima di `SDL_Init`. I generatori multi-config, come Visual Studio, non sono gestiti: gli shader non dipendono dalla configurazione. I preset usano Ninja.
- `KAY_SANITIZERS=ON` attiva ASan e UBSan e richiede le librerie runtime dei sanitizer: su Fedora `sudo dnf install libasan libubsan`. Build: `cmake --preset debug -B build/asan -DKAY_SANITIZERS=ON`. Provato in M0 e in M1, anche sulla RTX 4060: test e sandbox puliti. In M0, su Wayland, LeakSanitizer segnalava 128 byte persi dentro il driver Mesa quando la sandbox disegnava con `SDL_GetWindowSurface`, che carica EGL; un programma che usa solo SDL perdeva gli stessi byte, e la segnalazione è sparita in M1 insieme a quel codice. I driver Vulkan di Mesa lasciano memoria allocata una volta sola, che diventa irraggiungibile quando il loader li scarica alla distruzione dell'istanza; un programma C che usa solo il loader dà lo stesso risultato. La variabile `VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1` tiene caricati i driver e fa sparire queste segnalazioni: ctest la imposta da solo nelle build con i sanitizer, per i programmi lanciati a mano va impostata.
