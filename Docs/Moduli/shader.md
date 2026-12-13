# Shader

> **Stato: pronto per la compilazione.** Gli shader Slang diventano SPIR-V durante la build e vengono validati. Per disegnare con uno shader servono le pipeline di [rhi](rhi.md), che arrivano in M2.

| | |
| --- | --- |
| Sorgenti | `shaders/*.slang`; moduli condivisi in `shaders/common/` |
| Risultato | `build/<preset>/bin/shaders/<nome>.spv`, accanto agli eseguibili |
| Target CMake | `kay-shaders` |
| Strumenti | `slangc` 2026.24 (obbligatorio), `spirv-val` (facoltativo, consigliato) |

## A cosa serve

Gli shader si scrivono in [Slang](https://shader-slang.org), un linguaggio vicino all'HLSL, con moduli e puntatori GPU. La build li compila in SPIR-V 1.6 per Vulkan 1.3 e li controlla con `spirv-val`: un errore in uno shader blocca la build, non il gioco.

## Cosa fa già

- Compila ogni shader elencato in `shaders/CMakeLists.txt` e lo ricompila quando cambia il file o un modulo che importa.
- Usa il profilo `spirv_1_6+sm_6_6`. L'aggiunta di `sm_6_6` serve solo a evitare un avviso: i tipi texture di Slang dichiarano capacità che il profilo `spirv_1_6` da solo non comprende, e `slangc` avviserebbe per ogni shader che usa una texture. Nello SPIR-V finiscono solo le capacità che lo shader usa davvero.
- Valida il risultato con `spirv-val` (Vulkan 1.3, scalar block layout), se è installato.
- Nei preset tratta gli avvisi del compilatore come errori.
- Ottimizza secondo il preset: `-O0` con i simboli di debug in `debug`, `-O2` con i simboli in `profile`, `-O2` senza simboli in `release`.
- Un test controlla che `fullscreen.spv` sia SPIR-V 1.6 con gli entry point attesi.

| File | Contenuto |
| --- | --- |
| `fullscreen.slang` | Triangolo a schermo intero (`vsMain`, da disegnare con 3 vertici senza vertex buffer) e un `psMain` provvisorio. Diventerà il pass di tonemapping |
| `common/math.slang` | `kPi`, `srgbToLinear` e `linearToSrgb`, con la curva sRGB esatta, la stessa che usa la GPU |
| `common/bindless.slang` | Il descriptor set globale: `gTextures[]`, `gSamplers[]`, `gStorageTexturesRgba16f[]`, gli indici dei sampler fissi (`kSamplerLinearRepeat`, ...) e `sampleTexture`. È lo specchio di `kay/rhi/Bindless.h` |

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
3. Compila. Il risultato è `build/<preset>/bin/shaders/mio.spv`; a runtime il percorso è `platform.basePath() / "shaders" / "mio.spv"`.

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
- Le texture storage dichiarano il formato: oggi c'è solo `gStorageTexturesRgba16f`. Per un altro formato si aggiunge una dichiarazione dello stesso binding in `bindless.slang`.
- Se cambi `bindless.slang`, cambia anche `kay/rhi/Bindless.h`, e viceversa.

### Convenzioni

- Le matrici sono per colonne in memoria: si scrive `mul(M, v)`.
- I nomi degli entry point restano nello SPIR-V: le pipeline li cercano per nome (`vsMain`, `psMain`, ...).
- Buffer e push constant usano lo scalar block layout, e le push constant stanno in 128 byte. La struttura C++ corrispondente deve coincidere byte per byte: scrivi gli offset in un commento, come in `fullscreen.slang`.
- I calcoli della luce si fanno in spazio lineare. Le texture di colore `*_SRGB` vengono convertite dalla GPU in lettura, la swapchain in scrittura; per le conversioni a mano usa `srgbToLinear` e `linearToSrgb`.

### Dove si trova slangc

CMake cerca `slangc` nel `PATH`, in `$SLANG_ROOT/bin`, in `$VULKAN_SDK/bin` e in `~/.local/opt/slang/bin`, oppure lo prende da `-DKAY_SLANGC=/percorso/slangc`. Con una versione diversa dalla 2026.24 la build continua, ma con un avviso. Il pacchetto `slang` di Fedora è un altro progetto (S-Lang): l'installazione giusta è descritta in [ARCHITECTURE.md](../../ARCHITECTURE.md#preparare-la-macchina-fedora).

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Pipeline che usano gli shader | M2 (sotto-tappa M2.3) | In [rhi](rhi.md). Fino ad allora `bindless.slang` è stato provato solo compilando uno shader di prova fuori dalla build |
| Cache delle pipeline su disco | M2 (sotto-tappa M2.3) | ARCHITECTURE.md §4 |
| Ricompilazione a programma avviato (F5) | M3 (sotto-tappa M3.4) | ARCHITECTURE.md §4 |
