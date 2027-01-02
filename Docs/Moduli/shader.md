# Shader

> **Stato: in uso.** Gli shader Slang diventano SPIR-V durante la build e vengono validati; le pipeline di [rhi](rhi.md) li usano. `gbuffer.slang` disegna le mesh con i loro materiali PBR nel G-buffer, con la camera presa dalle costanti del frame (`common/frame.slang`), e quando serve la velocity di ogni pixel, `lighting.slang` somma all'immagine la luce delle luci e dell'ambiente, con la BRDF di glTF di `common/brdf.slang` e l'ombra della spot, e con l'MSAA calcola uno per uno i campioni dei pixel sui bordi (`common/msaa.slang`), `shadow.slang` disegna nella shadow map la profondità vista dalla spot, `gbuffer_view.slang` mostra un target del G-buffer al posto dell'immagine, `taa.slang` fonde ogni frame con quelli prima (la TAA), `exposure.slang` misura la luminanza dell'immagine, `tonemap.slang` la porta sulla finestra con l'esposizione, la curva di tonemapping e, dopo la TAA, lo sharpening, `debug_draw.slang` disegna le linee del disegno di debug, `imgui.slang` disegna l'interfaccia di Dear ImGui. Con la sandbox aperta, F5 li ricompila e le pipeline passano allo SPIR-V nuovo senza riavviare.

| | |
| --- | --- |
| Sorgenti | `shaders/*.slang`; moduli condivisi in `shaders/common/` |
| Risultato | `build/<preset>/bin/shaders/<nome>.spv`, accanto agli eseguibili |
| Target CMake | `kay-shaders`; `kay-test-shaders` per gli shader dei test (`tests/shaders/`, compilati in `build/<preset>/tests/shaders/`) |
| Strumenti | `slangc` 2026.24 (obbligatorio), `spirv-val` (facoltativo, consigliato) |

## A cosa serve

Gli shader si scrivono in [Slang](https://shader-slang.org), un linguaggio vicino all'HLSL, con moduli e puntatori GPU. La build li compila in SPIR-V 1.6 per Vulkan 1.3 e li controlla con `spirv-val`: un errore in uno shader blocca la build, non il gioco.

## Cosa fa già

- Compila ogni shader elencato in `shaders/CMakeLists.txt` e lo ricompila quando cambia il file o un modulo che importa.
- Usa il profilo `spirv_1_6+sm_6_6`. L'aggiunta di `sm_6_6` serve solo a evitare un avviso: i tipi texture di Slang dichiarano capacità che il profilo `spirv_1_6` da solo non comprende, e `slangc` avviserebbe per ogni shader che usa una texture. Nello SPIR-V finiscono solo le capacità che lo shader usa davvero.
- Valida il risultato con `spirv-val` (Vulkan 1.3, scalar block layout), se è installato.
- Nei preset tratta gli avvisi del compilatore come errori.
- Ottimizza secondo il preset: `-O0` con i simboli di debug in `debug`, `-O2` con i simboli in `profile`, `-O2` senza simboli in `release`.
- Un test controlla che `tonemap.spv` sia SPIR-V 1.6 con gli entry point attesi. I test del tonemapping fanno calcolare alla GPU le curve e le formule dell'esposizione su 2197 colori (`tests/shaders/tonemap_test.slang`) e le confrontano con un riferimento in C++ a doppia precisione (`tests/render/TonemapReference.h`); quelli dell'esposizione automatica misurano immagini di luminanza nota. I test della vista del G-buffer riempiono i target con valori noti e controllano ogni vista di `gbuffer_view.spv` contro quei valori. I test della BRDF fanno calcolare alla GPU ogni funzione di `common/brdf.slang` su 1536 casi (`tests/shaders/brdf_test.slang`) e la confrontano con un riferimento in C++ a doppia precisione (`tests/render/BrdfReference.h`); quelli dell'illuminazione riempiono il G-buffer con valori noti (`tests/shaders/gbuffer_fill_test.slang`) e confrontano `hdr` con lo stesso riferimento. Quelli dell'occlusione ambientale disegnano con il pass "GBuffer" un pavimento, un muro e un oggetto lontano, e confrontano l'immagine con i valori che la geometria dà. I test di disegno usano shader propri, in `tests/shaders/`: li compila il target `kay-test-shaders`, con le stesse regole, e i test li trovano con la macro `KAY_TEST_SHADER_DIR`.

| File | Contenuto |
| --- | --- |
| `tonemap.slang` | Il pass "Tonemap" ([render](render.md#lesposizione-e-il-tonemapping)): un triangolo a schermo intero (`vsMain`, da disegnare con 3 vertici senza vertex buffer) e due fragment shader: `psMain`, che campiona l'immagine, e `psReduce`, per un'immagine più grande del target ([SSAA](render.md#ssaa)), che fa la media dei pixel sotto ognuno, 2 × 2 o con il filtro di Mitchell-Netravali. Poi tutti e due la moltiplicano per l'esposizione, applicano la curva e aggiungono il dithering. Il campionamento di `psMain` è bilineare con `kSamplerLinearClamp`, quindi un'immagine più piccola del target viene stirata. Le uv sono capovolte in verticale per il viewport con l'altezza negativa: la riga 0 della texture finisce in alto. Le push constant (72 byte) portano l'indirizzo dell'esposizione automatica, l'indice della texture, l'esposizione fissa, la curva, il dithering, l'immagine del disegno di debug, lo sharpening, se scrivere la luminanza nell'alpha e le due dimensioni. Il vertex shader moltiplica le due esposizioni una volta sola, e il fragment shader le riceve già fatte. Con `sharpness` maggiore di 0, dopo la TAA, `sharpen` legge anche i 4 pixel vicini, a un pixel di distanza, e allontana il colore dalla loro media, entro il più scuro e il più chiaro dei cinque. Sopra il risultato mette l'immagine del disegno di debug, se c'è (`overlayTexture`, `kNoTexture` per nessuna) |
| `taa.slang` | Il pass "TAA" ([render](render.md#lantialiasing-temporale)): un compute shader, `csMain`, a gruppi di 8×8 pixel. Ogni gruppo legge i colori di `hdr` e la profondità del suo riquadro di 10×10 pixel nella memoria condivisa (`groupshared`), già compressi con `compress` (1/(1 + luminanza × esposizione)) e portati in YCoCg; ogni pixel ne prende i 3×3 vicini, la velocity del più vicino alla camera e la storia dove la superficie stava nel frame prima, con `sampleCatmullRom` (5 letture bilineari, il risultato mai negativo) o con un `Load` dove la velocity è 0. Riporta la storia entro media ± 1,5 deviazioni dei nove colori con `clipToBox`, tranne dove un dettaglio sottile l'ha bloccata (`isRidge`, il blocco nell'alfa), e la fonde con il frame nuovo ricostruito al centro del pixel con i pesi del filtro. `expand` riporta i colori indietro all'uscita, scritta in una storage texture (`gStorageTexturesRgba16f`). Senza storia (`currentWeight` 1), fuori dall'immagine o con la velocity di chi era dietro la camera, esce il colore del pixel. Un secondo entry point, `csUpscale` (M16.4), scrive un'immagine più grande di quella che legge, per la [risoluzione dinamica](render.md#la-risoluzione-dinamica): ogni pixel dello schermo pesa i campioni vicini con la loro distanza da lui, e il blocco dei dettagli (`Lock`) è in comune. Le push constant (128 byte, specchio di `TaaPushConstants`) portano le costanti del frame, gli indici di `hdr`, della storia, della velocity, della profondità e dell'immagine scritta, l'esposizione, il peso del frame nuovo e i 9 pesi del filtro |
| `fxaa.slang` | Il pass "FXAA" ([render](render.md#fxaa)): un triangolo a schermo intero; `psMain` cerca i bordi nella luminanza che "Tonemap" ha messo nell'alpha, con due `GatherAlpha` e due letture, ne segue le estremità con il filtro bilineare e legge il colore spostato verso l'altra parte del bordo; poi sovrappone il disegno di debug. Push constant: 32 byte, specchio di `FxaaPushConstants` |
| `smaa.slang` | I pass "SmaaEdges", "SmaaWeights" e "SMAA" ([render](render.md#smaa)): i nomi delle nostre texture e sei entry point, `vsEdges`/`psEdges`, `vsWeights`/`psWeights` e `vsBlend`/`psBlend`, attorno a `SMAA.hlsl`, l'implementazione di riferimento, che include così com'è dalla cartella in cui la scarica CMake (`INCLUDE_DIRS` di `kay_add_shaders`). Push constant: 52 byte, specchio di `SmaaPushConstants` |
| `fsr3/*.slang` | I pass di FSR 3.1 ([render](render.md#gli-upscaler)), otto file che includono ciascuno un header di AMD. `fsr3/callbacks.slang` è il loro unico punto di contatto con l'engine: le costanti (`Fsr3Constants`, 212 byte), gli indici delle texture (`Fsr3PushConstants`, 124 byte) e le funzioni con cui AMD legge e scrive |
| `sgsr2.slang` | SGSR 2 ([render](render.md#sgsr-2)), riscritto dal GLSL di Qualcomm: `csConvert` e `csUpscale`, con push constant di 112 byte (`Sgsr2PushConstants`). Licenza BSD-3, in `thirdparty/sgsr2/` |
| `thirdparty/fsr3/` | Gli header di AMD, senza modifiche, con la licenza e da dove vengono. Né clang-format né correzioni |
| `exposure.slang` | L'esposizione automatica ([render](render.md#lesposizione-automatica)): due compute shader. `csHistogram` conta la luminanza di un pixel ogni quattro in 256 classi: ogni gruppo di 16 × 16 thread le somma prima nella sua memoria, poi aggiunge al buffer solo quelle non vuote. `csAdapt` fa la media senza i pixel più scuri e più chiari, muove l'esposizione in uso, svuota l'istogramma per il frame dopo e ne scrive una copia per la CPU. Le push constant (56 byte) sono le stesse per i due |
| `gbuffer.slang` | Il pass del G-buffer ([render](render.md#il-g-buffer)): legge le costanti del frame, vertici, istanze e materiali tramite i loro indirizzi, campiona le texture del materiale dal set globale e scrive i quattro target di colore del G-buffer. Applica la normal map con lo spazio tangente dei vertici (`tangent.w` è l'orientamento, 0 se la mesh non ha tangenti), ne calcola la z da x e y, perché le normal map cotte (BC5) hanno solo quelle, poi moltiplica x e y per `normalScale`, gira la normale delle facce dietro dei materiali a doppia faccia e inverte l'orientamento per le istanze specchiate. Ha due fragment shader: `psMain` per i materiali opachi e `psMainMasked`, che scarta i frammenti sotto la soglia dell'alpha. Con la velocity (M6.4) le pipeline usano `vsMainVelocity`, `psMainVelocity` e `psMainMaskedVelocity`, che scrivono anche il quinto target, `SV_Target4` ([Velocity](#velocity)). Con l'MSAA (M6.6) i materiali con l'alpha mask usano `psMainMaskedCoverage` e `psMainMaskedCoverageVelocity`, che invece di scartare scrivono quali campioni coprono (`SV_Coverage` in uscita, *alpha to coverage*), con l'alpha resa netta sulla larghezza di un pixel. Ogni fragment shader riceve la copertura del frammento (`SV_Coverage` in ingresso) e segna nell'alpha di `material` i frammenti che lasciano dei campioni ad altri: è il primo indizio dei bordi ([render](render.md#lantialiasing-a-campioni-multipli)). Le push constant sono 72 byte, con il numero dei campioni e, per le lightmap, tre campi che questo file da solo non usa. Vertici e istanze (`Vertex`, `Instance`) vengono da `common/mesh.slang`, condivisi con `shadow.slang` |
| `shadow.slang` | Il pass "Shadow" ([render](render.md#lombra-della-spot)): `vsMain` legge vertici, istanze e materiali tramite i loro indirizzi, come `gbuffer.slang`, e porta il vertice nello spazio della luce con `shadowFromWorld`; `psMasked` scarta i frammenti sotto la soglia dell'alpha. I materiali opachi si disegnano senza fragment shader, e la pipeline scrive solo la profondità. Le push constant (96 byte, specchio di `ShadowPushConstants` in `engine/render/src/GpuTypes.h`) portano la matrice della luce, gli indirizzi di istanze, vertici e materiali, l'istanza e il materiale. Vedi [Ombra](#ombra) |
| `ambient_occlusion.slang` | L'occlusione ambientale ([render](render.md#locclusione-ambientale)): due triangoli a schermo intero. `psMain` è il GTAO: legge con `Load` la profondità e la normale del G-buffer, cerca gli orizzonti lungo alcune fette attorno al pixel ed esce con due valori, la parte di luce ambiente che arriva e la profondità. `psFilter` li legge con `Gather`, quattro texel alla volta, fa la media di 3 × 3 pixel lasciando fuori le superfici a un'altra profondità, e a mezza risoluzione riporta l'immagine a quella piena. Le push constant (48 byte) sono le stesse per i due: costanti del frame, indici delle texture, rapporto tra le due risoluzioni, numero di fette e di passi, raggio, intensità e i campioni della normale: con l'MSAA legge il campione 0 con `loadSample`, e la profondità già risolta |
| `gbuffer_view.slang` | La vista del G-buffer ([render](render.md#la-vista-del-g-buffer)): un triangolo a schermo intero, come `tonemap.slang`, e `psMain`, che legge con `Load` il texel dei target sotto il pixel, senza campionare, e mostra albedo, occlusione della mappa, occlusione ambientale, normale (da [−1, 1] a [0, 1]), roughness, metallic, distanza, velocity, il numero di luci del pixel (`kViewLightCount`) o, con l'MSAA, i bordi (`kViewMsaaEdges`: rosso dove `isEdgePixel` di `common/msaa.slang` è vero). Con l'MSAA legge il campione 0 di ogni target. Le push constant (72 byte, con i campioni, l'indice della profondità a più campioni e gli elenchi dei cluster) portano l'indirizzo delle costanti del frame, da cui prende il piano vicino della camera, gli indici dei quattro target e dell'occlusione ambientale (`kNoTexture` se non è calcolata), la vista, la distanza che diventa bianca, l'indice della shadow map (`kNoTexture` se non c'è), il piano vicino della sua proiezione e l'indice della velocity (`kNoTexture` se non è calcolata). La velocity diventa pixel con `sceneSize` e si vede in rosso e verde attorno al grigio medio, piena a `kVelocityViewPixels` (8) pixel; senza il target la vista è grigia. La vista della shadow map la campiona con `kSamplerNearestClamp`, stirata su tutta l'immagine, e ne mostra la distanza dalla luce come quella della camera. I valori passano da `srgbToLinear` prima di uscire, perché l'uscita sRGB li ricodifica: una roughness di 0,5 arriva sullo schermo come grigio medio (128). Dove il G-buffer non ha disegnato niente (profondità 0) le viste sono nere, tranne la distanza, che è bianca |
| `light_clusters.slang` | Il pass "LightClusters" ([render](render.md#le-luci-per-cluster)): un compute shader, `csMain`, con un thread per cluster, che scrive l'elenco delle luci di ognuno. Vedi [Le luci per cluster](#le-luci-per-cluster) |
| `lighting_vertex.slang` | I vertex shader di `lighting.slang`, `vsMain` e `vsMainEdges`, in un modulo a parte: chi usa i subgroup nei fragment shader non può avere vertex shader accanto su tutte le GPU ([rhi](rhi.md#pipeline)) |
| `gbuffer_lightmaps.slang` | `gbuffer.slang` compilato con `KAY_LIGHTMAPS`: gli stessi entry point scrivono anche la luce della [lightmap](render.md#le-lightmap) in un target in più, `SV_Target4`, e la velocity passa a `SV_Target5`. A parte, così i frame senza lightmap non pagano niente. La uv della lightmap è `centroid`: con l'MSAA il centro del pixel può stare fuori dal triangolo, dove la pagina ha un altro oggetto |
| `lighting.slang` | Il pass di illuminazione ([render](render.md#lilluminazione)): `psMain`, su un triangolo a schermo intero, legge con `Load` i texel del G-buffer sotto il pixel, ricostruisce la posizione dalla profondità con `worldFromClip` e restituisce la luce riflessa verso la camera, che la fusione additiva somma a `hdr`. La luce di un punto la calcola `reflectedRadiance` di `common/lights.slang`. Con l'MSAA (M6.6) le pipeline sono due: `psMainMultisampled` scrive tutto `hdr` dal campione 0, con la luce emessa letta da `multisampledHdr`, e in `SV_Depth` la maschera dei bordi (1 sui bordi, 0 altrove); `vsMainEdges`, il triangolo alla profondità 0,5 (in `lighting_vertex.slang`), e `psMainEdges`, con `[earlydepthstencil]`, girano solo dove la maschera dice bordo e scrivono la media pesata di tutti i campioni, ognuno nel suo punto (`samplePosition`). Le luci (`Light`, 52 byte, specchio di `GpuLight` in `engine/render/src/GpuTypes.h`) arrivano tramite il loro indirizzo; le push constant (104 byte) portano anche gli elenchi dei cluster e quello delle luci direzionali, le costanti del frame, il numero delle luci, gli indici dei quattro target, della luce delle lightmap e dell'occlusione ambientale, la luminanza della luce ambiente, se contare i rimbalzi multipli, con l'MSAA l'indice della luce emessa, i campioni, l'esposizione del frame prima e `kFlagEverySample`, l'indirizzo dell'ombra (`Shadow`, 80 byte, specchio di `GpuShadow`: la matrice della luce, l'indice della shadow map, il filtro, l'offset lungo la normale e la dimensione di un texel) e quale luce fa ombra (`kNoShadow` se nessuna). Vedi [Ombra](#ombra). Tra l'occlusione della mappa e quella ambientale vale la più scura. Dove la profondità è 0 scarta il pixel. Esce con alpha 0, così l'alpha di `hdr` non cambia |
| `forward.slang` | Il pass "Transparent" ([render](render.md#i-trasparenti)): `psMain` calcola la luce di una superficie trasparente e la restituisce moltiplicata per l'alpha; `psMainReactive` scrive anche la maschera per la TAA. Il vertex shader è `vsMain` di `gbuffer.slang` |
| `debug_draw.slang` | Il disegno di debug ([render](render.md#il-disegno-di-debug)): `vsMain` legge due vertici per linea dal buffer delle linee, tramite il suo indirizzo, senza vertex buffer, e avvicina il punto alla camera dello 0,2% della distanza; usa `unjitteredClipFromWorld`, così le linee non tremano con il jitter della TAA; `psMain` scrive il colore, da sRGB a lineare, con alpha 1. Si disegna come lista di linee, con il test di profondità e senza scriverla |
| `imgui.slang` | Le liste di Dear ImGui, per il renderer di [render](render.md#imgui). Legge i vertici di ImGui (`ImDrawVert`: posizione, uv e colore in 20 byte) tramite il loro indirizzo, porta la posizione da coordinate della finestra a quelle di clip con una scala e una traslazione, converte il colore da sRGB a lineare e lo moltiplica per la texture, campionata con `kSamplerLinearClamp` |
| `common/frame.slang` | Le costanti del frame ([render](render.md#le-costanti-del-frame)): la struttura `FrameConstants` (560 byte, specchio di `FrameConstants` in `engine/render/src/GpuTypes.h`) con vista, proiezione, le loro inverse, posizione e piano vicino della camera, dimensione dell'immagine 3D e delle texture che la contengono, bias delle mipmap, numero del frame e, da M6.4, `unjitteredClipFromWorld`, `previousClipFromWorld` e `jitter`. Vedi [Costanti del frame](#costanti-del-frame) |
| `common/math.slang` | `kPi`, `srgbToLinear` e `linearToSrgb`, con la curva sRGB esatta, la stessa che usa la GPU |
| `common/gbuffer.slang` | Il G-buffer visto dagli shader: la struttura `Material` della tabella dei materiali (72 byte, specchio di `GpuMaterial` in `engine/render/src/GpuTypes.h`), i bit dei materiali, `kMaxHdr`, il valore più alto che un pass scrive in `hdr`, e `octahedralEncode` e `octahedralDecode` per le normali. Lo importano anche i pass che leggono il G-buffer, `ambient_occlusion.slang`, `gbuffer_view.slang` e `lighting.slang` |
| `common/mesh.slang` | I vertici (`Vertex`, 48 byte, specchio di `assets::Vertex`) e le istanze (`Instance`, 164 byte, specchio di `GpuInstance` in `engine/render/src/GpuTypes.h`, con il bit `kInstanceMirrored` e, da M6.4, `previousWorldFromObject`, la trasformazione del frame prima) delle mesh: li leggono `gbuffer.slang` e `shadow.slang` |
| `common/surface.slang` | La superficie di una mesh dove un frammento la vede, con le texture del materiale lette (`baseColorAt`, `surfaceAt`), e `DrawConstants` (48 byte), le push constant comuni a chi disegna le mesh con i loro materiali: `gbuffer.slang` e `forward.slang` |
| `common/lights.slang` | Le luci del frame (`SceneLights`, 56 byte, specchio di `GpuSceneLights`, e `LightData`, 96 byte, con l'ombra, la tabella DFG e le sonde di riflessione) e `reflectedRadiance`, la luce che un punto riflette verso la camera, con i cluster e l'ombra: `lighting.slang` e `forward.slang`. Usa i subgroup: i vertex shader vanno in un altro modulo |
| `common/lightmap.slang` | La tabella con il posto di ogni oggetto nelle pagine (`LightmapPlace`, 24 byte, specchio di `GpuLightmapPlace`) e `lightmapLuminance`, la luce di una lightmap in un punto, con il rilievo della normal map (`lightmapDetail`) |
| `common/reflections.slang` | Le sonde di riflessione ([render](render.md#i-riflessi-della-stanza)): `ReflectionProbe` (88 byte, specchio di `GpuReflectionProbe`) e `reflectedLight`, ciò che una superficie riflette della sua stanza |
| `common/clusters.slang` | La griglia dei cluster (16 × 9 × 24) e dove sta l'elenco di un pixel: la usano `light_clusters.slang`, `lighting.slang`, `forward.slang` e `gbuffer_view.slang`. Vedi [Le luci per cluster](#le-luci-per-cluster) |
| `common/brdf.slang` | La BRDF di glTF 2.0 (appendice B), le attenuazioni delle luci di `KHR_lights_punctual` e la luce ambiente, uguale da ogni parte, con la sua occlusione. Vedi [Illuminazione](#illuminazione) |
| `common/exposure.slang` | `luminanceOf`, la luminanza di un colore lineare; `exposureFromEv100` ed `ev100FromLuminance`, le stesse formule che `render` ha in C++; `ExposureState` (16 byte, specchio di `GpuExposureState` in `engine/render/src/GpuTypes.h`), l'esposizione automatica che resta sulla GPU da un frame all'altro |
| `common/msaa.slang` | Il G-buffer a più campioni (M6.6): `MultisampledGBuffer`, gli indici dei suoi target e i campioni; `samplePosition`, le posizioni standard di Vulkan dei campioni per 2, 4 e 8; `isEdgePixel`, vero quando i campioni di un pixel vedono superfici diverse: un frammento che non copre tutto il pixel (il segno nell'alpha di `material`) e campioni che differiscono nell'albedo, nel materiale o nella distanza, o campioni con normali o materiali diversi. Lo importano `lighting.slang` e `gbuffer_view.slang` |
| `common/tonemap.slang` | Le curve: `tonemapPbrNeutral` (Khronos PBR Neutral), `tonemapAces` (ACES, approssimazione di Stephen Hill) e `applyTonemapper`, che sceglie tra loro; il dithering, `ditherNoise` e `ditherSrgb8` |
| `common/bindless.slang` | Il descriptor set globale: `gTextures[]`, `gSamplers[]`, `gStorageTexturesRgba16f[]`, `gTexturesMultisampled[]` (M6.6) con `loadSample`, `gCubeTextures[]` (M15.2), gli indici dei sampler fissi (`kSamplerLinearRepeat`, ...), `gComparisonSamplers[]` con `kComparisonSamplerShadow`, `kNoTexture`, l'indice che non nomina nessuna texture, `sampleTexture`, anche con un bias delle mipmap, `samplePart`, che legge una texture di cui il frame usa solo un angolo (M16.4), e `compareDepth`. È lo specchio di `kay/rhi/Bindless.h` |

## Come si usa

### Aggiungere uno shader

1. Crea `shaders/mio.slang` e marca gli entry point:

   ```slang
   import common.math;

   [shader("vertex")]
   float4 vsMain(uint vertexId : SV_VertexID) : SV_Position
   {
       // ...
   }

   [shader("fragment")]
   float4 psMain(float4 position : SV_Position) : SV_Target0
   {
       // ...
   }
   ```

2. Aggiungilo alla lista `SOURCES` in `shaders/CMakeLists.txt`. Vanno elencati solo i file con entry point, non i moduli importati.
3. Compila. Il risultato è `build/<preset>/bin/shaders/mio.spv`; a runtime il percorso è `platform.basePath() / "shaders" / "mio.spv"`. Passa lo stesso percorso alla pipeline (`shaderPath`, in [rhi](rhi.md#ricaricare-gli-shader)) se vuoi che F5 la ricarichi.

### Modificare uno shader con il programma aperto

Nella sandbox: salva lo shader e premi F5. La sandbox ricompila con CMake il target `kay-shaders`, con le stesse regole della build (validazione e avvisi come errori), e ricarica le pipeline il cui SPIR-V è cambiato; se il compilatore dà errori, li mostra nel pannello di debug e nel log, e le pipeline restano quelle di prima. I dettagli sono nella scheda della [sandbox](sandbox.md#ricompilare-gli-shader-f5). Un programma tuo fa lo stesso con `platform::Process`, che lancia la build senza fermare i frame, e `rhi::Device::reloadShaders`.

Due sorgenti con lo stesso nome, anche in cartelle diverse, produrrebbero lo stesso `.spv`: CMake lo segnala come errore.

### Moduli condivisi

Un file in `shaders/common/` dichiara `module nome;` e marca `public` ciò che esporta; gli shader lo importano con `import common.nome;`. Quando un modulo cambia, la build ricompila tutti gli shader che lo importano.

### Texture (bindless)

Gli shader non ricevono texture una per una: le leggono dagli array del descriptor set globale, con l'indice che `Device::textureIndex` restituisce sulla CPU. L'indice arriva nelle push constant o in un buffer.

```slang
import common.bindless;

struct PushConstants
{
    uint albedoTexture; // Device::textureIndex
};
[[vk::push_constant]] PushConstants pushConstants;

[shader("fragment")]
float4 psMain(float2 uv : TEXCOORD0) : SV_Target0
{
    return sampleTexture(pushConstants.albedoTexture, kSamplerLinearRepeat, uv);
}
```

- `sampleTexture(indice, sampler, uv)` avvolge l'indice in `NonUniformResourceIndex()`, necessario quando l'indice può cambiare tra le invocazioni di uno stesso disegno.
- I sampler sono quattro, fissi: lineare ripetuto e anisotropo (le superfici), lineare bloccato al bordo (i pass a schermo intero), nearest ripetuto e nearest bloccato.
- Al binding 3 c'è il sampler di confronto delle shadow map (`gComparisonSamplers[kComparisonSamplerShadow]`). `compareDepth(indice, uv, profondità)` dà la parte dei 4 texel attorno a `uv` in cui nulla sta più vicino alla luce della profondità data, cioè quanto il punto è illuminato, interpolata come un filtro bilineare; fuori dalla texture vale 1.
- Le texture storage dichiarano il formato: oggi c'è solo `gStorageTexturesRgba16f`. Per un altro formato si aggiunge una dichiarazione dello stesso binding in `bindless.slang`.
- Le texture a più campioni (MSAA, M6.6) stanno in `gTexturesMultisampled`, al binding 4, con lo stesso indice: `gTexturesMultisampled[indice].Load(texel, campione)`. `loadSample(indice, texel, campione, multisampled)` legge da uno dei due array secondo l'ultimo argomento, così un pass funziona con e senza MSAA. Stanno in un binding a parte perché slangc segnala, come errore nella build, un array `Texture2DMS` sullo stesso binding di `gTextures`.
- Le cubemap (M15.2) stanno in `gCubeTextures`, al binding 5, con lo stesso indice, e si leggono con una direzione: `gCubeTextures[indice].SampleLevel(sampler, direzione, livello)`.
- Se cambi `bindless.slang`, cambia anche `kay/rhi/Bindless.h`, e viceversa.

### Vertici letti tramite puntatore

Le pipeline non hanno vertex input: lo shader riceve l'indirizzo del buffer dei vertici nelle push constant e prende il vertice con il suo indice. Così ogni formato di vertice funziona senza descriverlo alla pipeline.

```slang
struct Vertex // kay::assets::MeshVertex: 48 byte
{
    float3 position;
    float3 normal;
    float2 uv;
    float4 tangent; // in w l'orientamento dello spazio tangente; tutta a zero se la mesh non ha tangenti
};

struct PushConstants // lo specchio C++ deve coincidere byte per byte
{
    FrameConstants* frame; // offset 0: le costanti del frame (vedi sotto)
    Instance* instances;   // offset 8: Device::bufferAddress
    Vertex* vertices;      // offset 16
    Material* materials;   // offset 24
    uint instance;         // offset 32
    // ...
};
[[vk::push_constant]] PushConstants pushConstants;

[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    let vertex = pushConstants.vertices[vertexId];
    // ...
}
```

- Con `drawIndexed`, `vertexId` è l'indice letto dall'index buffer.
- `SV_VertexID` parte da 0 in ogni disegno: Slang gli sottrae il `vertexOffset` di `drawIndexed` (e il `firstVertex` di `draw`), come in Direct3D. Per mettere più mesh nello stesso buffer, passa la posizione del primo vertice nelle push constant, oppure un indirizzo già spostato.
- Lo shader usa la capacità SPIR-V `DrawParameters`, coperta dalla funzione `shaderDrawParameters` che il device chiede sempre.
- L'esempio viene da `gbuffer.slang`. Lo shader del cubo usato fino a M4.2, `mesh.slang`, è diventato uno shader dei test, `tests/shaders/mesh_test.slang`.
- `discard` diventa in SPIR-V 1.6 `OpDemoteToHelperInvocation`, che chiede la funzione `shaderDemoteToHelperInvocation` di Vulkan 1.3: il device la chiede sempre.

### Buffer scritti dagli shader

Uno shader può anche scrivere tramite un puntatore, come fa `exposure.slang`. Il render graph conosce solo le texture, quindi la barriera tra chi scrive e chi legge dopo la registra il pass, con [`CommandList::bufferBarriers`](rhi.md#stati-delle-texture-e-barriere). La sync validation non segue gli accessi tramite indirizzo: una barriera dimenticata qui non dà nessun messaggio.

Un puntatore che arriva a uno shader deve essere sempre valido. Non basta un `if (puntatore != nullptr)` attorno alla lettura: llvmpipe legge comunque, e il programma si chiude con un errore di memoria. Quando un dato manca, si passa l'indirizzo di un buffer con un valore neutro: il pass "Tonemap" fa così con un'esposizione di 1.

### Costanti del frame

Ciò che vale per tutto il frame, cioè la camera e l'immagine, sta in un buffer che `render::FrameConstantsBuffer` scrive una volta per frame. Lo shader ne riceve l'indirizzo nelle push constant e legge i campi tramite il puntatore:

```slang
import common.frame;

struct PushConstants
{
    FrameConstants* frame; // offset 0: l'indirizzo restituito da FrameConstantsBuffer::write
    // ... i campi del pass
};
[[vk::push_constant]] PushConstants pushConstants;

[shader("vertex")]
VertexOutput vsMain(uint vertexId : SV_VertexID)
{
    // ...
    output.position = mul(pushConstants.frame->clipFromWorld, world);
}
```

- Il puntatore occupa 8 byte delle push constant: per convenzione è il primo campo, a offset 0.
- Le matrici si chiamano con lo spazio di arrivo prima di quello di partenza: `clipFromWorld` porta un punto dal mondo allo spazio di clip, `worldFromClip` fa il contrario.
- Il piano vicino (`nearPlane`) riporta la profondità a distanza: con la Z invertita e il piano lontano all'infinito, una profondità `d` è a `nearPlane / d` dalla camera.
- Con il jitter della TAA `clipFromView`, `clipFromWorld` e le loro inverse sono spostati di una frazione di pixel: un pass che deve sapere dove un punto sta davvero sullo schermo, come la velocity e il disegno di debug, usa `unjitteredClipFromWorld`.
- Un test (`tests/render/RendererTests.cpp`, con lo shader `tests/shaders/frame_test.slang`) legge ogni campo sulla GPU e lo confronta con ciò che la CPU ha scritto, con e senza jitter: se il layout C++ e quello di Slang divergono, fallisce.

### Illuminazione

`common/brdf.slang` raccoglie la fisica della luce, separata dai pass che la usano: superfici opache e trasparenti hanno la stessa. Chi scrive un pass che illumina parte da `reflectedRadiance` di `common/lights.slang`, che la chiama per ogni luce. Le unità sono quelle di ARCHITECTURE.md §4: candele e lux per le luci, cd/m² per la luminanza.

```slang
import common.brdf;

// Il materiale dai valori del G-buffer: colore di base lineare, metallo, rugosità percettiva.
let material = brdfMaterial(baseColor, metallic, roughness);
// Ciò che non dipende dalla luce, una volta per pixel: n e v lunghi 1.
let view = brdfView(material, n, v);
// Per ogni luce, con l il versore verso la luce e la luce in candele (o lux per una direzionale):
let nDotL = dot(n, l);
if (nDotL > 0.0)
{
    let attenuation = distanceAttenuation(distanceSquared, invRangeSquared) *
                      spotAttenuation(cosAngle, spotScale, spotOffset);
    radiance += evaluateBrdf(material, view, l) * intensity * (attenuation * nDotL);
}
// La luce ambiente uniforme, con la parte che arriva (1: tutta) e i rimbalzi multipli, se accesi:
radiance += ambientRadiance(material, n, v, ambientLuminance, occlusion, multipleBounces);
```

- `brdfMaterial` fa il lavoro della specifica glTF: colore diffuso = colore di base × (1 − metallo), f0 = mix(0,04, colore di base, metallo), α = rugosità², con la rugosità percettiva non sotto `kMinPerceptualRoughness` (0,045).
- `evaluateBrdf(material, view, l)` dà la BRDF in 1/sr: `(1 − F) × colore diffuso / π + F × D × V`, con D di GGX, V di Smith ad altezze correlate e F di Schlick. Per una sola direzione esiste anche `evaluateBrdf(material, n, l, v)`.
- `distributionGgx` riceve 1 − (n·h)² già calcolato come |n × h|²: ricavato da n·h perderebbe precisione proprio vicino al picco dei materiali lisci.
- Le funzioni dei singoli termini (`fresnelSchlick`, `distributionGgx`, `smithGgxTerm`, `visibilitySmithGgxCorrelated`) sono pubbliche: i test le controllano una per una. `evaluateBrdf` ripete la visibilità in linea, con il termine della vista già calcolato da `brdfView`; il test le confronta entrambe con il riferimento.
- `spotAttenuation` vuole i due fattori della rampa calcolati sulla CPU dai coni: `spotScale = 1 / max(cos interno − cos esterno, 0,001)`, `spotOffset = −cos esterno × spotScale`. Con 0 e 1 vale sempre 1: una luce puntiforme.
- `brdfView` e `ambientRadiance` vogliono `dfg`, la voce della tabella di `render::DfgTable` per il coseno della vista e la rugosità: dice quanta luce di un ambiente uniforme va nel riflesso (`singleBounceAlbedo`) e quanta se ne perde con un rimbalzo solo (`multipleBounceScale`, che la restituisce). Con la compensazione un metallo bianco rimanda tutta la luce, a qualsiasi rugosità.
- `ambientRadiance` riceve la luce attorno per la diffusione e, a parte, quella che il riflesso vede (`reflected`, da `reflectedLight` di `common/reflections.slang`), e pesa la diffusione per la luce che il riflesso non prende: un materiale bianco non metallico, con occlusione 1, rimanda esattamente la luminanza dell'ambiente.
- L'occlusione agisce in modo diverso sulle due parti. `multiBounceOcclusion(occlusione, colore diffuso)` è la cubica di Jimenez e altri (2016) per la diffusione con i rimbalzi multipli: non scende mai sotto l'occlusione di partenza, e cresce con il colore. `specularOcclusion(occlusione, n·v, α)` è la formula di Lagarde e de Rousiers (2014) per il riflesso. Con occlusione 1 valgono entrambe 1.
- La somma dei due lobi di glTF non conserva del tutto l'energia: ogni lobo da solo non rimanda più luce di quella che riceve, ma insieme, su un dielettrico bianco a incidenza radente, arrivano a circa 1,14. È una proprietà del modello della specifica, non un errore: `tests/render/BrdfTests.cpp` controlla i due lobi separatamente.

### Le luci per cluster

`common/clusters.slang` dice in quale blocco della vista cade un pixel e dove sta il suo elenco di luci ([render](render.md#le-luci-per-cluster)):

```slang
import common.clusters;

// `list`: la posizione dell'elenco nel buffer. Il primo numero è quante luci ha, poi i loro indici.
let list = clusterList(position.xy, frame->sceneSize, frame->nearPlane / depth, maxLights);
for (uint i = 1; i <= clusters[list]; ++i)
{
    let light = lights[clusters[list + i]];
}
```

- Le luci direzionali non stanno negli elenchi: vanno calcolate a parte.
- `common/lights.slang` chiede prima se tutto il gruppo di pixel sta nello stesso cluster (`WaveActiveAllEqual(list)`): se sì usa `WaveReadLaneFirst(list)`, e il compilatore legge ogni luce una volta per gruppo invece che per pixel. La somma parte dalla luce già accumulata, non da zero, perché l'ordine cambia gli arrotondamenti: così l'immagine è identica al byte a quella senza cluster.
- `light_clusters.slang` lavora a gruppi di 4 × 3 × 4 cluster. I thread del gruppo trovano prima insieme le luci che toccano il blocco intero, in una maschera di bit nella memoria condivisa; poi ognuno confronta il suo cluster solo con quelle. Con mille luci quasi tutte si fermano al primo passo.
- Una luce tocca un cluster se la sua sfera tocca il box che lo contiene, e per una spot se anche il cono tocca la sfera attorno al box. I box sono un pixel più larghi per lato: i campioni dell'MSAA non stanno al centro del pixel.
- Le dimensioni della griglia sono ripetute in `LightClustersPass.h`: vanno cambiate insieme.

### Velocity

La velocity (M6.4) la scrive `gbuffer.slang`, con le varianti dei suoi entry point che hanno un'uscita in più. Il vertex shader porta al fragment shader le due posizioni di clip, senza jitter, di adesso e del frame prima; il fragment shader le divide per w nel pixel, così l'interpolazione resta corretta in prospettiva:

```slang
// vsMainVelocity, per ogni vertice:
output.currentClip = mul(pushConstants.frame->unjitteredClipFromWorld, world);
output.previousClip = mul(pushConstants.frame->previousClipFromWorld, mul(instance.previousWorldFromObject, position));

// shadeWithVelocity, per ogni pixel di psMainVelocity e psMainMaskedVelocity: in uv, adesso meno prima.
if (input.previousClip.w <= 1e-6)
{
    output.velocity = float2(kNoHistoryVelocity); // dietro la camera nel frame prima: 2, nessuna storia
}
else
{
    let current = input.currentClip.xy / input.currentClip.w;
    let previous = input.previousClip.xy / input.previousClip.w;
    output.velocity = (current - previous) * float2(0.5, -0.5); // da NDC a uv, con y verso il basso
}
```

- La velocity è in unità di uv, x a destra e y in basso: il punto del pixel stava, nel frame prima, a uv meno velocity. In pixel si moltiplica per `sceneSize`.
- Senza jitter nelle due matrici, una scena ferma ha velocity 0 esatta anche mentre la proiezione trema.

### Ombra

L'ombra della spot (M6.3) la disegna `shadow.slang` e la legge `common/lights.slang`, con `shadowFactor`, per le superfici opache e per quelle trasparenti. Il fattore moltiplica l'attenuazione della luce che fa ombra, e si calcola solo dove la luce arriva:

```slang
// Il punto si sposta lungo la normale di circa un texel della shadow map alla sua distanza dalla luce.
let distance = max(dot(surface.position - light.position, light.direction), 0.0);
let position = surface.position + surface.normal * (shadow->normalOffset * distance);
let clip = mul(shadow->shadowFromWorld, float4(position, 1.0));
if (clip.w <= 0.0)
{
    return 1.0; // dietro la luce
}
let ndc = clip.xyz / clip.w;
let uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5); // il viewport è capovolto
// PCF 3 x 3: 9 confronti, un texel l'uno dall'altro; ognuno guarda già i 2 x 2 texel attorno.
var lit = 0.0;
for (int y = -1; y <= 1; ++y)
{
    for (int x = -1; x <= 1; ++x)
    {
        lit += compareDepth(shadow->shadowMap, uv + float2(float(x), float(y)) * shadow->texelSize, ndc.z);
    }
}
return lit / 9.0;
```

- `normalOffset` arriva già in metri per metro di distanza dalla luce: lo calcola la CPU, `ShadowSettings::normalOffset × 2 tan(mezzo angolo) / lato`, cioè quei texel misurati a un metro dalla luce.
- Con `kShadowFilterSingle` il confronto è uno solo, in `uv`.
- `compareDepth` usa il sampler di confronto: con la Z invertita un punto è illuminato se la sua profondità è maggiore o uguale a quella memorizzata ([Texture (bindless)](#texture-bindless)).
- Il bias della profondità non sta negli shader: lo applica la pipeline di "Shadow" ([rhi](rhi.md#bias-di-profondità)).

### Convenzioni

- Le matrici sono per colonne in memoria: si scrive `mul(M, v)`.
- I nomi degli entry point restano nello SPIR-V: le pipeline li cercano per nome (`vsMain`, `psMain`, ...).
- Un puntatore nelle push constant non è mai 0, nemmeno se lo shader non dovrebbe leggerlo: llvmpipe lo legge anche dietro un test che dice di no, o in un ciclo che non fa giri, e si blocca con un crash.
- Buffer e push constant usano lo scalar block layout, e le push constant stanno in 128 byte. La struttura C++ corrispondente deve coincidere byte per byte: scrivi gli offset in un commento, come in `gbuffer.slang`, e controllali in C++ con `static_assert` su `sizeof` e `offsetof`.
- I calcoli della luce si fanno in spazio lineare. Le texture di colore `*_SRGB` vengono convertite dalla GPU in lettura, la swapchain in scrittura; per le conversioni a mano usa `srgbToLinear` e `linearToSrgb`.

### Dove si trova slangc

CMake cerca `slangc` nel `PATH`, in `$SLANG_ROOT/bin`, in `$VULKAN_SDK/bin` e in `~/.local/opt/slang/bin`, oppure lo prende da `-DKAY_SLANGC=/percorso/slangc`. Con una versione diversa dalla 2026.24 la build continua, ma con un avviso. Il pacchetto `slang` di Fedora è un altro progetto (S-Lang): l'installazione giusta è descritta in [ARCHITECTURE.md](../../ARCHITECTURE.md#preparare-la-macchina-fedora).

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Ricompilazione senza CMake | Se serve fuori dallo sviluppo | Oggi F5 passa dalla build e funziona solo dove c'è la cartella di build. Un editor potrebbe compilare con la libreria di Slang, che però sarebbe una dipendenza in più |
