# core

> **Stato: pronto.** Tipi, log (anche su file), assert, handle, file, tempo, variabili d'ambiente, versione, da M7.1 il job system, da M7.4 l'arena lineare, da M7.5 il registro delle variabili, da M7.6 lo stack di assert e crash e da M12.1 la descrizione dei tipi (reflection) funzionano e sono coperti da test.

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
| `Hash.h`, `Guid.h` | Hash XXH3 a 64 e 128 bit; identificatori a 128 bit, a caso o derivati da un altro |
| `Types.h` | Tipi a larghezza fissa: `i8`…`i64`, `u8`…`u64`, `f32`, `f64`, `usize` |
| `Log.h` | Messaggi con livello e formato controllato in compilazione; destinazioni personalizzate |
| `LogFile.h` | Copia del log in un file, che tiene quello precedente come `.old` |
| `LogHistory.h` | Le ultime righe del log, per chi le mostra, come una console (M7.5) |
| `CVar.h` | Le impostazioni del programma come variabili con un nome, e i comandi (M7.5) |
| `Reflection.h` | I tipi descritti una volta: campi con nome, tipo, intervallo e unità, letti e scritti per nome (M12.1) |
| `ReflectionCVars.h` | Le variabili fatte dai campi di una struct descritta (M12.1) |
| `Assert.h` | `KAY_ASSERT`, `KAY_ASSERT_MSG`, `KAY_VERIFY`, `KAY_UNREACHABLE`, `kay::panic` |
| `StackTrace.h` | Le chiamate di un thread, con i nomi delle funzioni (M7.6, solo su Linux) |
| `CrashHandler.h` | Un crash del programma lascia il suo stack nel log (M7.6, solo su Linux) |
| `Handle.h` | Handle generazionali a 32 bit e il contenitore `HandlePool` |
| `File.h` | Lettura e scrittura di file interi, senza eccezioni |
| `ReadOnlyFile.h` | Un file che resta aperto e si legge a pezzi, da più thread |
| `Thread.h` | Il nome del thread che lo chiede, per gdb, `top -H` e Tracy (M11.1) |
| `Time.h` | Orologio monotono e `Stopwatch` |
| `Environment.h` | Lettura delle variabili d'ambiente |
| `Version.h` | Versione dell'engine e commit git della build |
| `JobSystem.h` | Job system: lavori su più thread, cicli paralleli, dipendenze, lavori del thread principale (M7.1, su enkiTS) |
| `LinearArena.h` | Memoria che si libera tutta insieme, per ciò che si costruisce a ogni frame (M7.4) |
| `Memory.h` | La memoria del processo e quella dei contenitori (M7.4) |
| `Profile.h` | Zone, frame e nomi dei thread per il profiler Tracy, vuote fuori dal preset `profile` (M7.3) |
| `Config.h` | Macro di piattaforma (`KAY_PLATFORM_LINUX`, `KAY_PLATFORM_WINDOWS`), di compilatore e degli assert |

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

Per un [file](#log-su-file) e per le [ultime righe](#ultime-righe-del-log) c'è già tutto. Per mandare i messaggi altrove, registra una destinazione (al massimo 8):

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

`kay::formatLogLine(record)` dà la riga come la scrive stderr, senza colori e senza l'a capo finale.

### Log su file

```cpp
#include "kay/core/LogFile.h"

// Prima di tutto il resto, così il file riceve ogni riga.
std::optional<kay::LogFile> logFile = kay::LogFile::open(*userData / "gioco.log");
```

- Finché l'oggetto vive, ogni messaggio del log finisce anche nel file, una riga per messaggio, come su stderr ma senza colori. La prima riga dice quando il file è stato aperto, in UTC.
- Ogni riga viene scritta subito su disco: se il programma si chiude male, il file arriva fino all'ultimo messaggio.
- Il file che c'era prende il nome con `.old` in fondo (`LogFile::previousPath`), al posto del `.old` precedente: dopo un crash il log della volta prima resta da mandare.
- Se la cartella non esiste o il file non si apre, `open` scrive un errore e restituisce `std::nullopt`; il programma può andare avanti senza.
- Usa una delle 8 destinazioni del log. Due programmi che aprono lo stesso file scrivono due file, ma quello del primo finisce con il nome `.old`.
- La sandbox lo apre in `kay-sandbox.log`, nella cartella dei dati utente ([platform](platform.md)).

### Ultime righe del log

```cpp
#include "kay/core/LogHistory.h"

// Presto: conosce solo ciò che viene scritto da qui in poi.
const std::optional<kay::LogHistory> storia = kay::LogHistory::create(); // le ultime 1000 righe
std::vector<kay::LogHistory::Line> righe;                                // una volta, poi si riusa

// A ogni frame, o quando serve:
if (storia->update(righe)) { /* c'è qualcosa di nuovo: righe è aggiornato, dalla più vecchia */ }
```

- Ogni riga ha il suo numero, il livello e il testo, come nel file. Un messaggio di più righe diventa altrettante righe.
- `update` copia solo le righe nuove e toglie quelle uscite dalla storia: il vettore va lasciato com'è tra una chiamata e l'altra.
- Si legge da qualsiasi thread, mentre gli altri scrivono nel log. Usa una delle 8 destinazioni.
- La usa la console di [render](render.md#la-console).

### Variabili e comandi

```cpp
#include "kay/core/CVar.h"

bool vsync = true;
kay::f32 scala = 1.0f;

kay::CVarRegistry registro; // dopo i valori: ne tiene i riferimenti
registro.addBool({"r.vsync", "Shows the frames in step with the display", kay::CVarFlags::Saved}, vsync);
registro.addReal({"r.resolutionScale", "Size of the 3D image", kay::CVarFlags::Saved}, scala, 0.25f, 1.0f);
registro.addCommand({"luce.sposta", "Moves a light"}, "NAME X Y Z",
                    [&](std::span<const std::string> argomenti)
                    {
                        // ...
                        return kay::CVarReply{true, "Moved"};
                    });

const kay::CVarReply risposta = registro.execute("r.resolutionScale 2");
// scala vale 1; risposta.text: "r.resolutionScale = 1 (2 is out of its range, from 0.25 to 1)"
```

Il registro dà un nome alle impostazioni di un programma, per leggerle e cambiarle da una console, dalla riga di comando e da un file ([io](io.md#le-impostazioni-salvate)). **Appartiene al programma:** non ci sono variabili globali. **Non possiede i valori:** legge e scrive quelli del programma, quindi un pannello e la console vedono sempre la stessa cosa. I valori devono vivere più del registro.

| Funzione | Tipo | Come si scrive |
| --- | --- | --- |
| `addBool` | booleano | `on`, `off`, `true`, `false`, `1`, `0`. Con due funzioni al posto del riferimento, per un valore che si cambia solo chiamando qualcosa |
| `addInt` | intero (`u32`) | `60`; con un intervallo |
| `addReal` | reale (`f32`) | `0.5`; con un intervallo |
| `addString` | testo | tra virgolette doppie se ha spazi |
| `addEnum` | un nome di una lista | `pbr-neutral`: per un'enum del programma, i nomi del suo `toString` in minuscolo, con il trattino al posto dello spazio |

- **Nomi:** lettere, cifre, `.` e `_`; prima il modulo, poi l'impostazione. Maiuscole e minuscole non contano. Un nome già preso è un errore di programmazione (assert).
- **Default:** il valore al momento della registrazione, o quello dato poi con `setDefault`. Si registra quindi prima di applicare le scelte dell'utente.
- **Intervalli:** un valore fuori diventa l'estremo più vicino, e la risposta lo dice. Un testo che non è un valore del tipo giusto viene rifiutato e non cambia nulla.
- **Flag:** `Saved`, da ricordare tra un avvio e l'altro, con [`io::SettingsFile`](io.md#le-impostazioni-salvate); `ReadOnly`, si vede ma la cambia solo il programma; `Development`, solo per chi sviluppa il gioco. Con `CVarRegistry(false)` ciò che ha quest'ultimo flag non viene registrato: per il gioco come lo avranno i giocatori.
- **Una riga** (`execute`): `NOME` mostra una variabile, `NOME VALORE` e `NOME = VALORE` la cambiano, `COMANDO ARGOMENTI` esegue un comando. Per un nome sconosciuto la risposta propone quelli simili.
- **Comandi del registro:** `help [NOME]`, `list [TESTO]`, che elenca le variabili e i comandi con quel testo nel nome, e `reset NOME`, che rimette il default.
- **`complete`** completa l'ultima parola di una riga, per il tasto Tab: i nomi, i valori di un booleano o di un'enum.
- **Dal codice:** `find(nome)` dà la variabile con tipo, valore, default, intervallo e flag; `variables()` le dà tutte in ordine alfabetico; `setValue` cambia un valore già tipizzato e `setFromText` uno scritto, che per un testo è preso com'è. `remove` toglie una variabile o un comando prima che muoia ciò che usa.
- **`setDefault`** cambia il default di una variabile, come fanno i [preset di qualità](render.md#i-preset-di-qualità): chi è al default lo segue, chi è stato cambiato resta com'è.
- Un thread solo: quello che usa i valori.

Le impostazioni di `render` si registrano con [`registerCVars`](render.md#le-variabili).

### Descrivere un tipo

```cpp
// Reflection.h del tuo modulo
#include "kay/core/Reflection.h"
KAY_DESCRIBED(LampShape);
KAY_DESCRIBED(Lamp);

// Reflection.cpp, nel namespace del tipo
KAY_REFLECT_ENUM(LampShape, "game.LampShape", KAY_ENUM_VALUE(Round, "round"), KAY_ENUM_VALUE(Flat, "flat"))
KAY_REFLECT(Lamp, "game.Lamp", 1,
            KAY_FIELD(shape, .description = "What it looks like"),
            KAY_FIELD(intensity, .description = "How bright it is", .unit = "cd", .min = 0.0, .max = 500.0))

// Chi lo usa
Lamp lamp;
kay::writeField(lamp, "intensity", 12.0f);                      // true
kay::writeField(lamp, "intensity", -1.0f);                      // false, con il motivo nel log
std::optional<kay::f32> now = kay::readField<kay::f32>(lamp, "intensity"); // 12
kay::enumToText(LampShape::Flat);                               // "flat"
```

Una descrizione dice una volta i campi di un tipo, e serve a tutti: ai file, alle variabili della console, all'ispettore dell'editor (M13).

- **Sta fuori dal tipo**, in un `.cpp`: chi usa la struct e non la descrizione non include nulla in più, e il programma non fa nulla all'avvio.
- **Il nome** (`"game.Lamp"`) è quello che i file tengono: puoi cambiare il nome in C++, non quello. Il numero è la versione del tipo, che sale quando i file di prima si leggerebbero male.
- **Tipi dei campi:** `bool`, interi, `f32` e `f64`, enum e struct descritti, `std::string`, `Guid`, `std::array` di 2, 3 o 4 `f32`, i vettori, il quaternione e la posa di [math](math.md) (con `kay/math/Reflection.h`), e `std::vector` o `std::optional` di questi (un optional si tratta come una lista di zero o un elemento). Una struct può contenere una lista di sé stessa.
- **Di ogni campo** puoi dire, tutto facoltativo: `.description`, `.unit`, `.min` e `.max`, `.choices` (i soli valori possibili di un `u32`), `.hint` (`Color`, `Angle`), `.flags`, tra cui `OmitDefault`, per i campi che [nei file](io.md#le-struct-scritte-da-sole) ci sono solo se non valgono il default. L'intervallo vale per ogni componente di un vettore e per ogni elemento di una lista di numeri. Due cose servono a chi gioca [in più persone](net.md#un-mondo-condiviso): `.step`, la precisione con cui un numero viaggia, e `FieldFlags::Local`, per ciò che non viaggia. Una struct senza campi, come un evento che dice tutto con il nome, si descrive con `KAY_REFLECT_EMPTY(DoorRang, "game.DoorRang", 1)`.
- **Un campo si trova per nome**, anche dentro un'altra struct: `"exposure.mode"`. Con il tipo sbagliato, o fuori dall'intervallo, la scrittura fallisce e il campo resta com'era; un numero infinito o NaN non passa mai. Chi riceve un valore dall'utente lo porta prima dentro l'intervallo.
- **`findInvalid`** controlla un oggetto intero e dice dove sbaglia: `spares[2].power is 101: it must be from 0 to 100`.
- **Un errore nella descrizione non compila:** due campi con lo stesso nome, un intervallo rovesciato, un enum con due valori uguali.
- **`TypeRegistry`** trova i tipi per nome o per identificatore. Lo crea il programma, che ci aggiunge i suoi: non c'è un elenco globale.

Sono già descritti: `math::Pose`; `assets::Light`; `scene::Camera` e `scene::Name`; `render::RenderLight` e `render::RenderSettings`. Gli header sono `kay/<modulo>/Reflection.h`.

**Le variabili da una struct.** `addVariables(registry, "r", settings)` fa una [variabile](#variabili-e-comandi) per ogni campo, con il nome, la descrizione e l'intervallo della descrizione: `r.exposure.mode`. Così sono fatte tutte quelle di [render](render.md). `FieldFlags::Saved` e `Development` diventano i `CVarFlags`, e `.variable` dà un altro nome.

### Assert ed errori

| Situazione | Cosa usare |
| --- | --- |
| Errore di programmazione: un invariante violato, un indice fuori dai limiti | `KAY_ASSERT(cond)` o `KAY_ASSERT_MSG(cond, "formato {}", x)` |
| Errore recuperabile: un file mancante, una GPU non adatta | Restituisci `std::optional` o `bool` e scrivi un `logError` |
| Errore irrecuperabile | `kay::panic("formato {}", x)` |

- Un assert fallito o un `panic` scrivono il messaggio con file e riga, poi le [chiamate che hanno portato lì](#stack-e-crash), si fermano nel debugger se ce n'è uno collegato, poi chiudono il programma con `std::abort()`.
- Gli assert sono attivi nei preset `debug` e `profile`, spenti in `release`. Da spenti, `KAY_ASSERT` **non valuta** la condizione: non metterci chiamate con effetti.
- `KAY_VERIFY(cond)` valuta sempre la condizione e la controlla solo con gli assert attivi: serve per le chiamate di cui vuoi controllare il risultato solo in debug.
- `KAY_UNREACHABLE()` segna codice che non deve mai essere eseguito. In `release` diventa un'indicazione per l'ottimizzatore: raggiungerlo è comportamento indefinito.
- `kay::isDebuggerAttached()` e `kay::debugBreak()` si possono chiamare anche direttamente.

### Stack e crash

```cpp
#include "kay/core/CrashHandler.h"
#include "kay/core/StackTrace.h"

// Presto, dopo aver aperto il log: vale finché l'oggetto vive.
std::optional<kay::LogFile> logFile = kay::LogFile::open(percorso);
const std::optional<kay::CrashHandler> crashHandler = kay::CrashHandler::install(percorso);

kay::logInfo("Chi mi chiama:\n{}", kay::StackTrace::capture().toString());
```

Un assert fallito scrive da solo il suo stack, dalla chiamata più interna:

```text
[    0.145] [fatal] Assertion failed: i < hits.size() (Player.cpp:4): hit 5 of 2
[    0.145] [fatal] Call stack, from the innermost call:
    #0  kay::fatalError(...) [game+0x403255]
    #1  kay::detail::assertFailed(...) [game+0x4033d5]
    #2  game::(anonymous namespace)::damage(...) [game+0x400822]
    #3  game::Player::update(float) [game+0x400d04]
    #4  main [game+0x400847]
    addr2line -Cfipe '/percorso/game' 0x403255 0x4033d5 0x400822 0x400d04 0x400847
```

**Come si legge**

- Ogni riga ha la funzione, il programma o la libreria e l'indirizzo dentro quel file.
- L'ultima riga è un comando da incollare in un terminale: dà file e numero di riga, se la build ha i simboli di debug (`debug` e `profile`). Vuole lo stesso file eseguibile che ha scritto lo stack.
- `?` al posto del nome: il file è senza simboli, come i driver di Mesa. Gli eseguibili dell'engine li hanno in tutti i preset.
- In `release` le funzioni brevi sono fuse in chi le chiama, e non compaiono.

**`CrashHandler`** copre gli accessi a memoria non valida (SIGSEGV, SIGBUS), le istruzioni illegali (SIGILL), gli errori aritmetici (SIGFPE) e `std::abort()`, da qualsiasi thread e anche dentro una libreria. Scrive su stderr e in fondo al file del log: il segnale, l'indirizzo, il nome del thread e lo stack.

- Il programma finisce poi come sarebbe finito senza: stesso segnale, stesso core dump.
- I nomi delle funzioni restano come li scrive il compilatore (`_ZN3kay3rhi6Device10beginFrame...`), perché dopo un crash non si può allocare memoria: `c++filt < kay-sandbox.log` li rende leggibili.
- Una chiamata a un puntatore a funzione nullo dà `#0 ? [0x0]`, e subito sotto chi l'ha fatta.
- Un errore già scritto da un assert o da `panic` non viene ripetuto.
- Uno per processo. Lo stack esaurito si vede solo sul thread che ha chiamato `install`: gli altri non hanno uno stack di riserva.
- Un segnale non porta con sé dati del programma: per questo `CrashHandler.cpp` tiene un puntatore globale, la seconda eccezione alla regola che li vieta, dopo la configurazione del log.

Su Windows, fino al port, `capture` dà uno stack vuoto e `install` non installa nulla.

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
- `replaceBinaryFile`, con gli stessi argomenti, cambia il file tutto in una volta o per niente: scrive accanto un file temporaneo (il nome più `.tmp`), poi gli fa prendere il posto del vecchio. Se qualcosa fallisce, o il programma muore a metà, il file di prima resta com'era. È da preferire per ciò che non si vuole perdere: la usano la cache delle pipeline di [rhi](rhi.md) e il file delle luci di [import](import.md#salvare-le-luci).
- `replaceFile` è solo l'ultimo passo, per un file troppo grande per stare tutto in memoria: chi lo scrive a pezzi in un file temporaneo gli fa poi prendere il posto del vecchio.
- `ReadOnlyFile` (`kay/core/ReadOnlyFile.h`) tiene un file aperto e ne legge i pezzi, `read(inizio, byte)`, da qualunque thread e anche insieme. Lo usa il pacchetto di [io](io.md#i-pacchetti).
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

### Versione

```cpp
#include "kay/core/Version.h"

kay::logInfo("KayEngine {}, commit {}", kay::versionString(), kay::buildCommit()); // 0.1.2, 35f2b06
const kay::Version version = kay::engineVersion(); // {0, 1, 2}
```

- La versione è quella di `project()` nel `CMakeLists.txt` principale.
- `buildCommit()` è il commit da cui viene la build, con le prime 7 cifre come le scrive git, seguito da `-dirty` se c'erano file modificati non ancora nel commit; `unknown` se i sorgenti non sono un clone git o git manca.
- CMake legge il commit a ogni build, non solo quando configura, e scrive un file sorgente generato (`build/<preset>/engine/core/generated/Version.cpp`, dal modello `engine/core/src/Version.cpp.in`) solo quando cambia. Un header generato farebbe ricompilare a ogni commit tutti i file che lo includono: così si ricompila un file e i programmi vengono ricollegati.
- La sandbox lo scrive nella prima riga del log e con `--version`.

### Hash e GUID

```cpp
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"

kay::Hasher hasher; // XXH3 a 128 bit
hasher.add("stanza");
hasher.addBytes(contenuto);
const kay::Hash128 chiave = hasher.finish();

const kay::Guid scena = kay::createGuid();                              // 128 bit a caso
const kay::Guid mesh = kay::derivedGuid(scena, "mesh", "Divano");       // sempre lo stesso, dagli stessi argomenti
kay::logInfo("{}", kay::toString(mesh));                                // 32 cifre esadecimali
```

- `hash64` e `hash128` calcolano l'hash di un blocco di byte in un colpo solo. Servono a riconoscere contenuti uguali o rovinati, non a proteggerli: non sono hash crittografici.
- `Hasher::add` di un testo ne conta anche la lunghezza, quindi `"ab"` e `"c"` non danno lo stesso hash di `"a"` e `"bc"`.
- `guidFromText` e `hash128FromText` leggono ciò che `toString` scrive, e danno `std::nullopt` per ogni altro testo.

### Job system

```cpp
#include "kay/core/JobSystem.h"

// Una volta, sul thread principale: un thread per thread hardware, quello principale compreso.
std::optional<kay::JobSystem> jobs = kay::JobSystem::create();

// Un ciclo diviso tra tutti i thread, quello chiamante compreso, a gruppi di almeno 64 indici.
jobs->parallelFor(count, 64, [&](kay::u32 begin, kay::u32 end, kay::u32 thread) {
    for (kay::u32 i = begin; i < end; ++i) { risultati[i] = calcola(i); }
    // thread: da 0 a jobs->threadCount() - 1, per i dati di ogni thread
});

// Lavori con dipendenze: b e c partono quando a ha finito, d quando hanno finito b e c.
kay::Job a(leggi), b(decodifica, immagini, 1), c(prepara), d(carica);
b.dependsOn(a);
c.dependsOn(a);
d.dependsOn(b);
d.dependsOn(c);
jobs->submit(a);   // solo a: gli altri partono da soli
jobs->wait(d);     // intanto chi aspetta esegue altri lavori

// Un lavoro che deve girare sul thread principale (le chiamate che SDL vuole lì), anche chiesto da un altro thread.
kay::MainThreadJob mostra([&] { window.setTitle(titolo); });
jobs->submit(mostra);
jobs->runMainThreadJobs(); // oppure jobs->wait(mostra)
```

- **Thread.** `JobSystemDesc::threadCount` conta i thread che eseguono lavori, compreso quello che crea il job system, il principale, che ha il numero 0: di default uno per thread hardware, al massimo `maxThreads` (32; nella sandbox è la variabile `jobs.maxThreads`, letta all'avvio). Con 1 non si crea nessun thread e i lavori girano sul thread chiamante mentre aspetta: serve ai test e ai confronti. I thread si chiamano `kay-job-1`, `kay-job-2`... in gdb, in `top -H` e in Tracy. `threadIndex()` dà il numero del thread corrente, `kNoThread` fuori dal job system.
- **Lavori.** Un `Job` è una funzione chiamata sugli indici da 0 a `count`, a gruppi (`begin`, `end`) di almeno `minBatch` indici, su qualunque thread e su più gruppi insieme: ciò che scrive non deve sovrapporsi tra gruppi. Non si sposta e vive finché non ha finito: si aspetta con `wait`, prima di distruggerlo o di inviarlo di nuovo. Un lavoro può inviare e aspettare altri lavori. Ogni thread ha la sua coda e prende lavori dalle altre quando è vuota (*work stealing*); chi aspetta esegue altri lavori, quindi aspettare dentro un lavoro non ferma un thread.
- **Dipendenze.** `dependsOn` si chiama prima di inviare: si inviano solo i lavori da cui gli altri dipendono, e i dipendenti partono da soli quando quelli hanno finito. Inviare di nuovo la radice di una catena la fa ripartire tutta.
- **Il thread principale.** Un `MainThreadJob` gira solo sul thread principale, quando chiama `runMainThreadJobs` o aspetta: l'eccezione per le chiamate che SDL vuole lì.
- **La distruzione** aspetta tutti i lavori inviati, poi ferma i thread; la fa il thread principale.
- **Un solo job system alla volta per processo:** enkiTS tiene il numero di ogni thread in una variabile `thread_local` (ARCHITECTURE.md §8). I test ne creano uno per caso.
- **Nei lavori** niente finestra né input, e di `rhi` solo la registrazione di una [parte di un rendering](rhi.md#disegni-registrati-da-più-thread); il log sì, ha un mutex.
- **Memoria:** `parallelFor` non alloca, quindi si può chiamare a ogni frame (M7.7). Creare un `Job` alloca, e così una `std::function` che cattura più di due puntatori: nel frame si cattura un riferimento a una struct.
- **Costo** (17 dicembre 2026, build `release`, Ryzen 5 7520U con 8 thread, alimentatore collegato, tre prove): un lavoro vuoto inviato e aspettato da solo costa 0,53–0,81 µs; 100.000 lavori vuoti inviati insieme 134–140 ns l'uno; un `parallelFor` di 4 milioni di indici con un po' di conti va da 72–74 ms su un thread a 12,7–14,6 su tutti, 5,0–5,7 volte più veloce, con 4 core fisici. La misura è un test saltato di default: `kay-tests --test-case='core::JobSystem: cost*' --no-skip -s`. Sulla Ryzen 7 2700 (16 thread) va fatta da una persona.
- **ThreadSanitizer:** `cmake --preset debug -B build/tsan -DKAY_SANITIZERS=thread` (su Fedora chiede `sudo dnf install libtsan`); enkiTS si compila anche lui con il sanitizer, altrimenti segnalerebbe corse che non ci sono. Una corsa formale dentro enkiTS, quando un lavoro finisce e i suoi dipendenti vengono distrutti, è soppressa in `tests/tsan.supp`, con la spiegazione; ctest la passa da solo, a mano serve `TSAN_OPTIONS=suppressions=$PWD/tests/tsan.supp`.

### Arena lineare

```cpp
#include "kay/core/LinearArena.h"

kay::LinearArena arena; // vive tra un frame e l'altro; blocchi da 16 KiB, o quanto chiede il costruttore

// A ogni frame:
arena.reset();                                            // riprende tutto, e tiene i blocchi
Comando* comando = arena.create<Comando>(a, b);           // un oggetto senza distruttore
std::string_view nome = arena.copy(testo);                // la copia di un testo
void* byte = arena.allocate(256, 64);                     // memoria non inizializzata, allineata a 64 byte
```

- **A che serve:** un'allocazione sposta solo un segno in avanti, e `reset()` riprende tutto insieme. Un ciclo che dopo ogni `reset()` chiede le stesse quantità arriva allo heap solo la prima volta. La usa il render graph per i nomi e le funzioni dei pass.
- **Quando un blocco è pieno** l'arena passa al successivo o lo aggiunge, senza spostare ciò che ha già dato: non si esaurisce. Un'allocazione più grande di un blocco ne ha uno su misura.
- **Niente distruttori:** `create` accetta solo tipi che non ne hanno bisogno, e lo controlla in compilazione.
- **Un thread alla volta:** chi alloca su più thread tiene un'arena per ognuno, con `JobSystem::threadIndex`.
- `usedBytes()` e `capacityBytes()` dicono quanto è occupato e quanto è riservato.

### Memoria del processo

```cpp
#include "kay/core/Memory.h"

if (std::optional<kay::u64> byte = kay::processMemoryBytes()) { /* memoria del processo in RAM */ }

// Quanto tiene un sistema: la somma dei suoi contenitori.
kay::u64 byte = kay::heapBytes(m_nemici) + kay::heapBytes(m_nome) + m_oggetti.heapBytes(); // vettore, stringa, HandlePool
```

- `processMemoryBytes()` legge `/proc/self/statm`: programma, librerie e dati che sono in RAM, compresi quelli condivisi con altri processi. Fuori da Linux restituisce `nullopt`.
- **L'engine non intercetta `malloc`:** sono i sistemi con molti dati a dichiarare quanto tengono, con una funzione `systemMemoryBytes()`. Ce l'hanno `assets::SceneAsset`, `scene::Scene`, e in `render` `Renderer`, `RenderGraph` e `GpuAssets`.
- `heapBytes` conta la capacità riservata, non gli elementi in uso, e non la memoria che gli elementi tengono per conto loro.
- Il totale del processo può restare alto dopo aver liberato molta memoria: l'allocatore di sistema non la restituisce subito ([ottimizzazioni](../ottimizzazioni.md#memoria-di-sistema-dopo-il-caricamento)).

### Profiling

```cpp
#include "kay/core/Profile.h"

void Mondo::aggiorna()
{
    KAY_PROFILE_ZONE("Update world");        // da qui alla fine del blocco; il nome è un letterale
    for (const Sistema& sistema : m_sistemi)
    {
        KAY_PROFILE_ZONE_DYNAMIC(sistema.nome); // un nome noto solo a runtime: Tracy lo copia ogni volta
        sistema.aggiorna();
    }
}

device->endFrame();
KAY_PROFILE_FRAME();                         // la fine del frame, una volta per frame
```

- **Solo nel preset `profile`** (`KAY_TRACY=ON`): altrove le macro non fanno nulla e i programmi non contengono Tracy, come controlla la voce di ctest `kay-tracy-symbols`.
- **Raccolta su richiesta:** Tracy raccoglie dati solo mentre un profiler della stessa versione (0.15.0) è collegato, da questa macchina. Per vedere anche il caricamento si parte con [`--wait-for-profiler`](sandbox.md#opzioni).
- **Le zone dell'engine** ci sono già, dentro le funzioni dei moduli: un programma che li usa le ha senza scrivere nulla.
  - Avvio e caricamento: `Start platform`, `Create window`, `Create device`, `Create renderer`, `Build graphics pipeline` e `Build compute pipeline`, `Load glTF`, `Decode images`, `Decode image` e `Generate mips` (una per immagine, sul thread che la decodifica), `Scene to GPU`, `Submit uploads and wait`.
  - Frame: `Frame-rate limit`, `Pump events`, `Begin frame` con le attese `Wait for GPU` e `Acquire image`, `Update transforms`, `Add frame passes` con `Frame geometry` e `Frustum culling`, `Compile render graph`, `Execute render graph` con una zona per pass, che ha il nome del suo timer della GPU, `End frame` con `Submit` e `Present`.
  - GPU: una zona per ogni timer di `rhi`, quindi per ogni pass, con lo stesso nome (vedi [rhi](rhi.md#tempi-della-cpu-e-della-gpu)).
  - Lavori: `Job` per ogni gruppo di indici, `Main-thread job`, `Wait for job`. I thread hanno il loro nome, `kay-job-1`, `kay-job-2`...
- **La memoria video** compare in Tracy ("Memory") divisa per categoria, un pool ciascuna: `Video memory: textures`, `targets`, `buffers` e `staging` (M7.4). Si vedono solo le allocazioni fatte mentre il profiler è collegato: per averle tutte si parte con `--wait-for-profiler`. Per la memoria di un proprio sistema ci sono `KAY_PROFILE_ALLOCATION(id, byte, pool)` e `KAY_PROFILE_FREE(id, pool)`, dove `pool` è sempre lo stesso letterale. La memoria di sistema non c'è: l'engine non intercetta `malloc`.
- **Catturare e controllare:** in [tools/tracy](../../tools/tracy/README.md) ci sono i comandi per compilare gli strumenti di Tracy e prendere una cattura della sandbox, e `check_alignment.py`, che controlla che le zone della CPU e della GPU siano allineate.

## Regole

- Niente stato globale modificabile, tranne la configurazione del log; enkiTS, dietro il job system, ha il suo numero di thread `thread_local`.
- Il log si può usare da qualsiasi thread; `HandlePool` no.

La matematica non fa parte di `core`: vettori, matrici e quaternioni sono nel modulo [math](math.md), cioè GLM 1.0.3 con le convenzioni del progetto, da M2.4.
