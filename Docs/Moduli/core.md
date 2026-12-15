# core

> **Stato: pronto.** Tipi, log, assert, handle, file, tempo e variabili d'ambiente funzionano e sono coperti da test. Il job system arriva nella v0.2.

| | |
| --- | --- |
| Target CMake | `kay::core` |
| Header | `#include "kay/core/<Nome>.h"`, in `engine/core/include/kay/core/` |
| Namespace | `kay` |
| Dipende da | nessun modulo |

## A cosa serve

Raccoglie i servizi di base che usano tutti gli altri moduli e il tuo programma. Non usa né SDL né Vulkan.

## Cosa fa già

| Header | Contenuto |
| --- | --- |
| `Types.h` | Tipi a larghezza fissa: `i8`…`i64`, `u8`…`u64`, `f32`, `f64`, `usize` |
| `Log.h` | Messaggi con livello e formato controllato in compilazione; destinazioni personalizzate |
| `Assert.h` | `KAY_ASSERT`, `KAY_ASSERT_MSG`, `KAY_VERIFY`, `KAY_UNREACHABLE`, `kay::panic` |
| `Handle.h` | Handle generazionali a 32 bit e il contenitore `HandlePool` |
| `File.h` | Lettura e scrittura di file interi, senza eccezioni |
| `Time.h` | Orologio monotono e `Stopwatch` |
| `Environment.h` | Lettura delle variabili d'ambiente |
| `Config.h` | Macro di piattaforma (`KAY_PLATFORM_LINUX`, `KAY_PLATFORM_WINDOWS`), di compilatore e degli assert |

Il target definisce anche `KAY_VERSION_STRING`, oggi `"0.0.1"`.

## Come si usa

### Tipi

Usa i tipi di `Types.h` al posto di `int`, `unsigned` e `float`: le strutture condivise con la GPU dipendono dalla loro dimensione esatta.

### Log

```cpp
#include "kay/core/Log.h"

kay::logInfo("Caricati {} oggetti in {:.1f} ms", count, elapsedMs);
kay::logWarn("Texture {} mancante: uso quella di riserva", name);
```

- Le funzioni sono cinque: `logTrace`, `logDebug`, `logInfo`, `logWarn` e `logError`. Il formato è quello di `std::format` e viene controllato in compilazione: un formato sbagliato non compila.
- Gli argomenti vengono formattati solo se il livello è attivo, quindi un `logTrace` spento costa solo un controllo.
- Il livello minimo si cambia con `kay::setLogLevel(kay::LogLevel::Warn)`. Di default è `Debug` quando gli assert sono attivi (preset `debug` e `profile`) e `Info` in `release`.
- Ogni messaggio va su stderr, preceduto dai secondi passati dal primo uso del log: `[    0.067] [info ] GPU: ...`. `kay::setStderrLogging(false)` spegne questa uscita; gli errori fatali ci arrivano comunque.
- Il log si può usare da qualsiasi thread.

Per mandare i messaggi anche altrove, per esempio in un file o in una console di gioco, registra una destinazione (al massimo 8):

```cpp
void writeToFile(const kay::LogRecord& record, void* userData)
{
    const std::string_view level = kay::toString(record.level);
    std::fprintf(static_cast<std::FILE*>(userData), "%10.3f [%.*s] %.*s\n", record.timeSeconds,
                 static_cast<int>(level.size()), level.data(), static_cast<int>(record.message.size()),
                 record.message.data());
}

const kay::LogSinkId sink = kay::addLogSink(&writeToFile, logFile); // 0: rifiutata
// ...
kay::removeLogSink(sink); // da qui in poi la destinazione non viene più chiamata
```

Regole per le destinazioni:

- vengono chiamate una alla volta, sotto un mutex, quindi devono essere veloci;
- `record.message` vale solo durante la chiamata: copialo se ti serve dopo;
- possono scrivere nel log (quel messaggio va solo su stderr) e aggiungere o togliere destinazioni;
- non devono aspettare un altro thread che scrive nel log, né lanciare eccezioni.

### Assert ed errori

| Situazione | Cosa usare |
| --- | --- |
| Errore di programmazione: un invariante violato, un indice fuori dai limiti | `KAY_ASSERT(cond)` o `KAY_ASSERT_MSG(cond, "formato {}", x)` |
| Errore recuperabile: un file mancante, una GPU non adatta | Restituisci `std::optional` o `bool` e scrivi un `logError` |
| Errore irrecuperabile | `kay::panic("formato {}", x)` |

- Un assert fallito o un `panic` scrivono il messaggio con file e riga, si fermano nel debugger se ce n'è uno collegato, poi chiudono il programma con `std::abort()`.
- Gli assert sono attivi nei preset `debug` e `profile`, spenti in `release`. Da spenti, `KAY_ASSERT` **non valuta** la condizione: non metterci chiamate con effetti.
- `KAY_VERIFY(cond)` valuta sempre la condizione e la controlla solo con gli assert attivi: serve per le chiamate di cui vuoi controllare il risultato solo in debug.
- `KAY_UNREACHABLE()` segna codice che non deve mai essere eseguito. In `release` diventa un'indicazione per l'ottimizzatore: raggiungerlo è comportamento indefinito.
- `kay::isDebuggerAttached()` e `kay::debugBreak()` si possono chiamare anche direttamente.

Le funzioni dell'engine non lanciano mai eccezioni: l'engine è compilato senza eccezioni e senza RTTI. Il tuo codice può usarle, ma un'eccezione non deve attraversare l'engine, per esempio uscendo da una destinazione del log.

### Handle e HandlePool

Un handle è un riferimento a 32 bit a un oggetto di un `HandlePool`: 20 bit di indice (fino a 1.048.576 posti) e 12 di generazione. Quando un oggetto viene rimosso, la generazione del suo posto cresce: i vecchi handle diventano *scaduti* e `get()` restituisce `nullptr`, invece di puntare all'oggetto che prenderà quel posto.

```cpp
#include "kay/core/Handle.h"

struct Light
{
    kay::f32 intensity = 0.0f;
};
using LightPool = kay::HandlePool<Light>;
using LightHandle = LightPool::HandleType;

LightPool lights;
const LightHandle lamp = lights.emplace(Light{800.0f});
if (Light* light = lights.get(lamp))
{
    light->intensity = 1200.0f;
}
lights.remove(lamp);
// Da qui lights.get(lamp) restituisce nullptr, anche quando il posto verrà riusato.
```

- In `Handle<Tag>` il tipo `Tag` distingue gli handle di oggetti diversi: un handle di luce non si può passare dove serve un handle di mesh.
- L'handle costruito di default non è valido. `isValid()` lo riconosce, ma solo il pool sa se un handle valido è scaduto.
- `HandlePool<T, Tag = T>` offre `emplace`, `get`, `contains`, `remove`, `clear`, `size`, `empty`, `forEach` e `reserve`.
- Il puntatore restituito da `get()` resta valido fino al prossimo `emplace()`.
- Un posto la cui generazione arriva a 4095 viene ritirato per sempre, così un handle molto vecchio non può mai indicare un oggetto nuovo. Quando tutti i posti sono usati o ritirati, `emplace` chiama `panic`.
- Il pool non è thread-safe. Si può spostare, ma non copiare.
- `bits()` e `fromBits()` trasformano un handle in un intero e viceversa, per esempio per salvarlo.

### File

```cpp
#include "kay/core/File.h"

std::optional<std::vector<std::byte>> bytes = kay::readBinaryFile(path);
if (!bytes)
{
    return false; // il motivo è già nel log
}
std::optional<std::string> text = kay::readTextFile(path);
const bool saved = kay::writeBinaryFile(path, *bytes);
```

- In caso di errore le funzioni scrivono un `logError` e restituiscono `std::nullopt` o `false`: non serve un secondo messaggio.
- `readTextFile` restituisce i byte così come sono, senza convertire gli a capo.
- `writeBinaryFile` crea il file, o lo svuota se esiste già.
- `replaceBinaryFile`, con gli stessi argomenti, cambia il file tutto in una volta o per niente: scrive accanto un file temporaneo (il nome più `.tmp`), poi gli fa prendere il posto del vecchio. Se qualcosa fallisce, o il programma muore a metà, il file di prima resta com'era. È da preferire per ciò che non si vuole perdere: la usano la cache delle pipeline di [rhi](rhi.md) e il file delle luci di [assets](assets.md#salvare-le-luci).
- Per scrivere un percorso nel log usa `kay::toUtf8String(path)`, che funziona anche su Windows.
- Un percorso relativo parte dalla cartella di lavoro. Per i file accanto all'eseguibile, come gli shader, usa `Platform::basePath()` (vedi [platform](platform.md)).

### Tempo

```cpp
#include "kay/core/Time.h"

kay::Stopwatch frameTimer;
// ... un frame ...
const kay::f64 deltaSeconds = frameTimer.elapsedSeconds();
frameTimer.reset();
```

- `kay::monotonicNanoseconds()` legge un orologio che non torna mai indietro; ha senso solo la differenza tra due letture.
- `Stopwatch` parte quando viene creato e `reset()` lo fa ripartire. `elapsedNanoseconds()`, `elapsedSeconds()` ed `elapsedMilliseconds()` danno il tempo trascorso.

### Variabili d'ambiente

```cpp
#include "kay/core/Environment.h"

if (const std::optional<std::string> gpu = kay::environmentVariable("KAY_GPU"))
{
    kay::logInfo("GPU richiesta: {}", *gpu);
}
const bool allowed = kay::environmentFlag("KAY_ALLOW_NO_VALIDATION"); // true solo se vale esattamente "1"
```

- `environmentVariable(nome)` restituisce `std::nullopt` se la variabile non esiste; una variabile vuota dà una stringa vuota.
- `environmentFlag(nome)` è `true` solo con il valore `1`: `0`, `true` o una variabile vuota danno `false`.
- Le variabili d'ambiente lette dall'engine sono elencate nelle schede dei moduli che le usano, per esempio [rhi](rhi.md#variabili-dambiente).

## Regole

- Niente stato globale modificabile, tranne la configurazione del log.
- Il log si può usare da qualsiasi thread; `HandlePool` no.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Job system | M7.1 | Per dividere il lavoro tra più thread; oggi tutto gira sul thread principale |
| Profiler della CPU | M7.3, se Tracy viene approvata | Tracy, per vedere dove va il tempo della CPU funzione per funzione. Da M3 ci sono già i tempi della CPU e della GPU di ogni frame, in [rhi](rhi.md#tempi-della-cpu-e-della-gpu), e di ogni pass del render graph, in [render](render.md) |

La matematica non fa parte di `core`: vettori, matrici e quaternioni sono nel modulo [math](math.md), cioè GLM 1.0.3 con le convenzioni del progetto, da M2.4.
