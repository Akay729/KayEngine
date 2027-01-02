# io

> **Stato: parziale.** Da M8.1 (31 dicembre 2026) ha il file system virtuale, il JSON e il file che ricorda le impostazioni, da M8.3 la compressione, da M8.4 i pacchetti e la lettura asincrona, da M12.2 (1º gennaio 2027) le struct scritte e lette da sole.

| | |
| --- | --- |
| Target CMake | `kay::io` (porta con sé `kay::core`) |
| Header | `kay/io/FileSystem.h`, `kay/io/Json.h`, `kay/io/Serialize.h`, `kay/io/SettingsFile.h`, `kay/io/Compression.h`, `kay/io/Package.h`, `kay/io/PackageWriter.h`, `kay/io/AsyncReader.h` |
| Namespace | `kay::io` |
| Dipende da | `core` |

## A cosa serve

È la strada tra il programma e i suoi file:

- **`FileSystem`:** i file hanno un percorso logico, come `content:/textures/muro.png`, e il programma decide quale cartella, o quale pacchetto, c'è dietro ogni nome. Chi legge un file non sa dov'è sul disco.
- **`Json`:** legge e scrive JSON, per i file che anche una persona apre: le impostazioni, i file `.meta` e l'indice degli asset ([cook](cook.md)), i livelli (M12).
- **`Serialize.h`:** ogni tipo [descritto](core.md#descrivere-un-tipo) si scrive e si legge da solo, in JSON per chi lo modifica e in binario per il gioco.
- **`SettingsFile`:** ricorda da un avvio all'altro le [variabili](core.md#variabili-e-comandi) con il flag `Saved`.
- **`Package` e `PackageWriter`:** molti file in uno solo (`.kpak`), compressi, da montare al posto di una cartella.
- **`AsyncReader`:** legge i file mentre il programma fa altro.
- **`compress` e `decompress`:** rendono più piccoli i byte che vanno su disco, con zstd.

## Come si usa

### Il file system

```cpp
#include "kay/io/FileSystem.h"

using kay::io::FileSystem;
using kay::io::MountAccess;

FileSystem files; // del programma, uno
if (!files.mount("content", platform->basePath() / "content") ||          // sola lettura, di default
    !files.mount("user", *platform->userDataPath(), MountAccess::ReadWrite))
{
    return 1; // il log dice perché
}

std::optional<std::vector<std::byte>> muro = files.readFile("content:/textures/muro.png");
bool scritto = files.writeTextAtomic("user:/appunti.txt", "ciao");
```

| Funzione | Cosa fa |
| --- | --- |
| `readFile`, `readText` | Il file intero, come byte o come testo |
| `readRange(percorso, inizio, quanti)` | Un pezzo del file; se il file è più corto è un fallimento |
| `info` | Se c'è, se è una cartella, la dimensione e la data di modifica. Se non c'è nulla dà `nullopt` senza un errore nel log: è il modo di chiedere se un file esiste |
| `listDirectory` | Ciò che c'è in una cartella, in ordine di nome, senza scendere nelle sottocartelle |
| `writeFileAtomic`, `writeTextAtomic` | Scrive un file, creando le cartelle che servono |
| `readStored` | Il file com'è sul disco, da decomprimere dopo: per chi legge su un thread e decomprime sugli altri. Con il secondo parametro ne legge solo i primi byte |
| `nativePath` | Il percorso vero sul disco, per le librerie che ne vogliono uno. Un file di un pacchetto non ce l'ha, ed è un errore |

- **Percorsi:** il nome del punto di montaggio, `:/`, poi le cartelle separate da `/`, in UTF-8. `.` e `..` valgono, ma un `..` che uscirebbe dal punto di montaggio viene rifiutato, come le barre rovesciate e i due punti. Un collegamento simbolico dentro la cartella montata si segue ovunque porti.
- **Scrivere** si può solo dove il programma l'ha permesso (`MountAccess::ReadWrite`). Il file cambia tutto insieme o non cambia, anche se la corrente manca a metà: i dati vanno in un file temporaneo, si aspetta che siano sul disco (`fsync`) e il temporaneo prende il posto del vecchio. Su un SSD costa 2–3 ms: non è da fare a ogni frame.
- **Errori:** ogni fallimento è un `Error` nel log e un `nullopt` o `false`.
- **Thread:** prima si monta tutto, poi le altre funzioni si chiamano da qualunque thread, anche insieme.

### I pacchetti

```cpp
FileSystem files;
if (!files.mountPackage("content", platform->basePath() / "content.kpak")) // al posto di mount
{
    return 1; // il log dice perché
}
std::optional<std::vector<std::byte>> muro = files.readFile("content:/textures/muro.png"); // come prima
```

- **Chi legge non cambia:** tutte le funzioni valgono come per una cartella. Si può solo leggere, `nativePath` non c'è, e la data di modifica di ogni file è quella del pacchetto.
- **Farne uno:** per i contenuti lo fa [kay-cook](cook.md#il-pacchetto) con `--package`. Un altro strumento usa `PackageWriter`:

  ```cpp
  #include "kay/io/PackageWriter.h"

  std::optional<kay::io::PackageWriter> pacchetto = kay::io::PackageWriter::create("dati.kpak", jobs);
  bool fatto = pacchetto && pacchetto->add("testi/ciao.txt", byte) && pacchetto->finish();
  ```

  Il pacchetto compare solo con `finish`: fino ad allora, o se qualcosa va storto, resta quello di prima. Conviene aggiungere i file nell'ordine in cui il programma li leggerà.
- **Com'è fatto:** ogni file parte da un multiplo di 4 KiB ed è diviso in blocchi da 256 KiB, ognuno compresso da solo. Così `readRange` legge solo i blocchi che servono, e più thread decomprimono insieme lo stesso file. Un blocco che zstd non rimpicciolisce almeno del 2% resta com'è: succede a quasi tutte le texture, che sono già compresse. L'indice dei file, in ordine di percorso, è in fondo.
- **I danni** si riconoscono: l'intestazione, l'indice e ogni blocco hanno il loro hash. Un pacchetto con l'indice rovinato non si monta; un blocco rovinato fa fallire la lettura di quel pezzo di quel file, e gli altri si leggono.
- **Il file resta aperto** finché vive il `FileSystem`. Su Linux chi rifà il pacchetto nel frattempo non disturba: il programma continua a leggere quello che ha aperto.

### Leggere senza aspettare

`readFile` ferma chi la chiama finché il disco non ha finito. `AsyncReader` no: un thread suo, `kay-io`, legge un file alla volta, e il job system decomprime e decodifica.

```cpp
#include "kay/io/AsyncReader.h"

kay::io::AsyncReader lettore(files, jobs); // uno, dopo aver montato tutto

auto mesh = std::make_shared<std::optional<SceneMesh>>();
kay::io::ReadRequest richiesta;
richiesta.path = "content:/.cooked/0123.kmesh";
richiesta.priority = kay::io::ReadPriority::High;
richiesta.decode = [mesh](std::span<const std::byte> byte) // su un thread del job system
{
    *mesh = kay::assets::readCookedMesh(byte, "la sedia");
    return mesh->has_value();
};
richiesta.finished = [mesh](const kay::io::ReadResult& esito) // sul thread principale
{
    if (esito.succeeded) { /* la mesh è pronta */ }
};
kay::io::ReadTicket biglietto = lettore.read(std::move(richiesta));

while (inCorso)
{
    lettore.update(); // una volta per frame: chiama le finished
}
```

- **Le funzioni del lettore sono del thread principale.** Solo `decode` gira altrove, e segue le regole dei [lavori](core.md#job-system). `decode` si può omettere: allora i byte arrivano a `finished`, e valgono solo finché non ritorna. Con un `decode` in `finished` i byte sono vuoti: il lavoro che li ha letti li ha già liberati, perché liberare un file grande costa tempo che non deve pagare il thread principale.
- **`startBytes`**, se non è 0, legge solo i primi byte del file, o tutto se è più corto: serve ai file che hanno davanti ciò che si usa per primo, come le [immagini cotte](assets.md#leggere-i-file-cotti), con i livelli piccoli prima dei grandi. Da un pacchetto si leggono blocchi interi, da 256 KiB l'uno, e a `decode` arrivano comunque i byte chiesti.
- **L'ordine:** prima le richieste `High`, poi `Normal`, poi `Low`; a pari priorità, prima chi ha chiesto prima.
- **`cancel(biglietto)`** rinuncia: quando ritorna, nessuna delle due funzioni della richiesta gira, né girerà. Quindi dopo si può distruggere ciò che usano. Aspetta solo se `decode` sta girando in quel momento. Distruggere il lettore rinuncia a tutto.
- **Un file che non si legge, è rovinato o che `decode` rifiuta** arriva a `finished` con `succeeded` falso, e il log dice perché.
- **`waitForAll`** aspetta tutte le richieste, comprese quelle che le `finished` aggiungono, e intanto il thread principale aiuta con i lavori: è per le schermate di caricamento.
- **La memoria** tra il disco e `finished` ha un limite, `AsyncReaderDesc::maxBytesInFlight`, 64 MiB: oltre, il thread aspetta.
- **`stats`** dice quanti file e byte ha letto e in quanto tempo.

**Quanto è veloce:** tutta la stanza di prova, 97 file e 64 MiB, letta e decodificata (Ryzen 3 5300U, SSD NVMe, `release`, 8 thread, 31 dicembre 2026; mediane di 15 giri a cache calda e 8 a cache fredda):

| | Pacchetto | Cartella |
| --- | --- | --- |
| `AsyncReader`, cache calda | 56 ms, 1135 MiB/s | 59 ms, 1130 MiB/s |
| Ogni lavoro legge il suo file, cache calda | 67 ms, 949 MiB/s | 65 ms, 1022 MiB/s |
| `AsyncReader`, cache fredda | 72 ms, 885 MiB/s | 110 ms, 606 MiB/s |
| Ogni lavoro legge il suo file, cache fredda | 81 ms, 784 MiB/s | 84 ms, 798 MiB/s |

Con 4 thread `AsyncReader` resta a 54 ms, e l'altro modo sale a 91: i lavori non restano fermi ad aspettare il disco. Si rimisura con `kay-package-check` ([come](#misurare-la-lettura)).

### Misurare la lettura

`kay-package-check` carica tutto ciò che c'è in un pacchetto, o nella cartella dei contenuti, nei due modi della tabella, e scrive i tempi. È anche una voce di ctest: collega solo `kay::io` e `kay::assets`, quindi prova che per leggere i contenuti cotti `kay::import` non serve.

```sh
./build/release/bin/kay-package-check build/release/bin/content.kpak --runs 15 [--threads N]
```

A cache fredda i file vanno tolti dalla memoria prima di ogni giro: `sync; echo 3 | sudo tee /proc/sys/vm/drop_caches`, e poi `--runs 1`. Di quel giro vale solo la prima riga dei tempi, perché la seconda lettura trova i file già in memoria. I numeri della tabella vengono da una copia del programma che li toglieva da sé con `posix_fadvise`, prima di ognuna delle due letture.

### Il JSON

```cpp
#include "kay/io/Json.h"

using kay::io::Json;

Json livello = Json::object();
livello.set("nome", "hangar");
livello.set("stanze", 4);
std::optional<std::string> testo = livello.toText();

std::optional<Json> letto = Json::parse(*testo, "hangar.json"); // il nome serve ai messaggi
if (letto)
{
    const Json* stanze = letto->find("stanze");                 // nullptr se manca
    kay::i64 quante = stanze != nullptr ? stanze->toInteger().value_or(1) : 1;
}
```

- **Tipi:** `Null`, `Bool`, `Integer` (un `i64`), `Real`, `String`, `Array`, `Object`. Chiedere un valore con il tipo sbagliato non è un errore: `toBool`, `toInteger` e `toReal` danno `nullopt`, `string` dà `nullptr`. Un intero vale anche come reale; un intero troppo grande per un `i64` diventa un reale.
- **Ordine:** un oggetto tiene i suoi campi nell'ordine in cui sono stati aggiunti o letti, quindi un file riletto e riscritto cambia solo dove è cambiato.
- **Lettura:** solo JSON standard, senza commenti né virgole in fondo. Un errore va nel log con file, riga e colonna: `user:/settings.json:3:14: ...`. Oltre 100 livelli di annidamento il testo viene rifiutato.
- **Scrittura:** indentata con 4 spazi; una lista di numeri corta, come un vettore, sta su una riga. Un `f32` si scrive con le sue cifre: `0.7`, non `0.699999988079071`. Infiniti, NaN e testi che non sono UTF-8 non si possono scrivere, e `toText` dà `nullopt`.

### Le struct scritte da sole

```cpp
#include "kay/io/Serialize.h"

// Lamp è descritta con KAY_REFLECT: vedi la scheda di core
kay::io::Json json = kay::io::toJson(lamp);
std::optional<Lamp> letta = kay::io::fromJson<Lamp>(json, "lamp.json"); // il nome serve ai messaggi

std::vector<std::byte> blocco = kay::io::toBinary(lamp);
std::optional<Lamp> cotta = kay::io::fromBinary<Lamp>(blocco, "lamp.bin");
```

```json
{
    "$type": "game.Lamp",
    "$version": 1,
    "shape": "flat",
    "intensity": 12.5,
    "color": [1, 0.5, 0]
}
```

**In JSON**, per i file che persone e strumenti modificano:

- I campi vanno per nome, nell'ordine della descrizione. Un enum è il suo nome, un GUID il suo testo, un vettore o un quaternione una lista (`x, y, z, w`), un campo facoltativo senza valore `null`. Un campo con `FieldFlags::OmitDefault` non si scrive quando vale il default.
- **In lettura** un campo che manca tiene il default, uno sconosciuto si ignora con un avviso. Un tipo sbagliato, un nome che l'enum non ha o un numero fuori dall'intervallo fermano la lettura, e il messaggio dice dove: `Cannot read hangar.level.json: nodes[3].light.type ...`. Non si inventano valori.
- **I file vecchi** si aggiornano un passo alla volta. Il programma aggiunge a un `Migrations` una funzione per ogni salto di versione, che cambia il JSON prima della lettura, e lo passa in `JsonReadOptions`. Un file di una versione più nuova si rifiuta.

**In binario**, per ciò che il cooker prepara:

- Un blocco di byte con un'intestazione e offset al posto dei puntatori, senza nomi di campi. `BinaryValue::open` lo controlla tutto una volta; poi si legge dov'è, senza copie: `blocco->field("nodes").element(3).field("name").text()`. Una lista di numeri, di vettori o di struct che in memoria sono uguali al blocco si ha come `std::span`, con `elements<T>()`.
- Vale solo per la descrizione che l'ha scritto: se un campo cambia, il blocco vecchio si rifiuta e si rifà dal sorgente. `descriptionHash(typeOf<T>())` dice quando succede: chi tiene i blocchi lo mette nella chiave.
- Il blocco deve cominciare a un indirizzo multiplo di 8, come quelli di un `std::vector`.

### Le impostazioni salvate

```cpp
#include "kay/io/SettingsFile.h"

kay::io::SettingsFile impostazioni(files, variabili, {"user:/settings.json"});
impostazioni.load();              // dopo aver registrato le variabili
applicaRigaDiComando(variabili);
impostazioni.ignoreChanges();     // ciò che dice la riga di comando vale solo per questa volta
while (inCorso)
{
    // ...
    impostazioni.update(kay::monotonicNanoseconds());
}
impostazioni.save();
```

```json
{
    "$type": "io.SavedSettings",
    "$version": 2,
    "program": 1,
    "variables": [
        {
            "name": "r.antiAliasing",
            "value": "msaa"
        },
        {
            "name": "r.vsync",
            "value": "off"
        }
    ]
}
```

- I valori sono scritti come si digitano nella console. I file della v0.2, dove `variables` era un oggetto, si leggono ancora e si riscrivono in questa forma; la v0.2 invece non legge quelli nuovi, e riparte dai default.
- Nel file c'è **solo ciò che l'utente ha scelto**. Una variabile rimasta al default non c'è, così segue l'engine se un giorno il default cambia; una rimessa al default ne esce.
- `update` guarda le variabili quattro volte al secondo e scrive un secondo dopo l'ultimo cambiamento: trascinare un cursore scrive il file una volta. Chi cambia la variabile, il pannello, la console o il codice, non importa.
- **Un file rovinato** non ferma il programma: valgono i default, il log lo dice, e una copia resta accanto con `.bad` in fondo. Lo stesso per un file di una versione più nuova, che non viene toccato finché l'utente non cambia qualcosa. Le variabili sconosciute e i valori sbagliati si ignorano, con un avviso; gli altri si leggono.
- **Le versioni:** quando una variabile cambia nome o significato, il programma alza `SettingsFileDesc::version` e dà una funzione `upgrade`, che riceve le variabili del file vecchio, nomi e valori, e la sua versione, e le corregge.
- Due copie del programma aperte insieme scrivono lo stesso file: resta l'ultima.

### La compressione

```cpp
#include "kay/io/Compression.h"

std::optional<std::vector<std::byte>> piccolo = kay::io::compress(dati); // livello 9, dei 19 di zstd
std::vector<std::byte> grande(dati.size());                              // la dimensione va saputa
if (!piccolo || !kay::io::decompress(*piccolo, grande))
{
    return false; // memoria finita, o dati rovinati: il chiamante lo scrive nel log
}
```

- `decompress` riempie esattamente lo spazio che riceve: se i dati ne danno di più o di meno, o sono rovinati, restituisce `false`. Chi scrive il file ci mette anche la dimensione originale.
- Decomprimere costa lo stesso a ogni livello; comprimere no. Il livello 9 è il compromesso scelto sulle texture: il 19 toglie un altro 2% e ci mette molto di più.
- I file più piccoli sono anche più veloci da leggere, se il disco è più lento della CPU. La usano le texture cotte ([import](import.md#scrivere-i-file-cotti)), e i pacchetti, al livello 19.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Letture con io_uring | Se una misura lo chiede | Oggi una lettura alla volta con `pread` |
| Scrittura delle impostazioni fuori dal thread principale | Quando si vuole | `AsyncReader` legge soltanto. Oggi il frame in cui si salvano dura 2–3 ms in più, su un SSD |
| Scrittura durevole su Windows | Con il port | Il file cambia già tutto insieme, ma senza aspettare il disco |
