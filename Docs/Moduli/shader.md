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
- Valida il risultato con `spirv-val` (Vulkan 1.3, scalar block layout), se è installato.
- Nei preset tratta gli avvisi del compilatore come errori.
- Ottimizza secondo il preset: `-O0` con i simboli di debug in `debug`, `-O2` con i simboli in `profile`, `-O2` senza simboli in `release`.
- Un test controlla che `fullscreen.spv` sia SPIR-V 1.6 con gli entry point attesi.

| File | Contenuto |
| --- | --- |
| `fullscreen.slang` | Triangolo a schermo intero (`vsMain`, da disegnare con 3 vertici senza vertex buffer) e un `psMain` provvisorio. Diventerà il pass di tonemapping |
| `common/math.slang` | `kPi`, `srgbToLinear` e `linearToSrgb`, con la curva sRGB esatta, la stessa che usa la GPU |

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
| Pipeline che usano gli shader | M2 | In [rhi](rhi.md) |
| Cache delle pipeline su disco | Prevista, tappa da fissare | ARCHITECTURE.md §4 |
| Ricompilazione a programma avviato (F5) | Prevista, tappa da fissare | ARCHITECTURE.md §4 |
