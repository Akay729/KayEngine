# net

> **Stato: parziale.** Ci sono le partite (MR.2) e il mondo condiviso (MR.3): le entità e i componenti di chi ospita compaiono, cambiano e spariscono negli altri computer, e comandi ed eventi passano da uno all'altro come struct. Con MR.4 il proprio personaggio risponde subito anche su una rete lenta: questa parte sta in [game](game.md#i-personaggi-in-una-partita).

| | |
| --- | --- |
| Header | `kay/net/` |
| Target | `kay::net` |
| Usa | `core`, `math`, `scene` |
| Librerie | GameNetworkingSockets 1.6.1, con protobuf 21.12 e OpenSSL, che nessun altro modulo vede |

## A cosa serve

Collega i programmi di chi gioca insieme e porta messaggi tra loro. È pensato per partite tra poche persone, in cui uno ospita e gli altri entrano.

Di solito un gioco usa tre cose:

- **`Session`**, la partita: chi la ospita, chi entra, chi c'è e perché qualcuno è uscito.
- **`LocalGameAnnouncer`** e **`LocalGameSearch`**, per trovarsi in rete locale senza scrivere indirizzi.
- **`SharedTypes`**, **`WorldHost`** e **`WorldGuest`**, per avere lo stesso mondo su tutti i computer.
- **`SharedEvents`**, per chiedere qualcosa a chi ospita e per dire a tutti ciò che è successo.
- **`BitWriter`** e **`BitReader`**, per scrivere messaggi corti e leggerli senza fidarsi di chi li manda: servono solo a chi vuole un messaggio tutto suo.

Sotto ci sono due modi di viaggiare, con la stessa interfaccia, `Transport`:

- **`MemoryNetwork`**, dentro il programma. Serve a chi gioca da solo, così il codice del gioco è lo stesso con e senza rete, e ai test.
- **`NetworkLibrary`**, sulla rete vera, in UDP, con la libreria di Valve. È la stessa interfaccia dell'SDK di Steam.

Il resto dell'engine vede solo `Transport`. Una versione nostra, o quella di un negozio, ne può prendere il posto.

## Una partita

```cpp
#include "kay/net/NetworkLibrary.h"
#include "kay/net/Session.h"

using namespace kay::net;

const std::unique_ptr<NetworkLibrary> library = NetworkLibrary::create(); // una per programma
if (!library) { /* il log dice perché */ }

SessionDesc desc;
desc.version = "My game 1.0";  // entra solo chi ha la stessa versione
desc.contentHash = levelHash;  // e gli stessi file: un numero che il gioco calcola come vuole
desc.players = {"Anna"};       // due nomi se due persone dividono lo schermo
Session session(library->createTransport(), desc);

session.host();                                                       // comincia, da soli
if (!session.open(Address::everyNetwork(kDefaultPort))) { /* porta occupata */ }
// oppure, su un altro computer:
if (!session.join(*Address::parse("192.168.1.7"))) { /* non c'è rete */ }

// A ogni frame:
session.update(seconds);
while (const SessionEvent* event = session.next())
{
    switch (event->kind)
    {
    case SessionEvent::Kind::PlayerEntered: // anche i propri, e anche da soli
        spawnCharacter(event->player); // id, slot, name, peer: il computer dove sta
        break;
    case SessionEvent::Kind::PlayerLeft: // event->reason dice perché
        removeCharacter(event->player.id);
        break;
    case SessionEvent::Kind::Message: // event->peer, event->channel, event->bytes
        break;
    case SessionEvent::Kind::Ended: // la partita è finita, o non ci hanno fatto entrare
        showMessage(toString(event->reason), event->text);
        break;
    default:
        break;
    }
}
session.sendToAll(kMyChannel, Delivery::Unreliable, Lane::Urgent, bytes);
session.flush(); // dopo l'ultimo messaggio del frame
```

- **Chi gioca da solo ospita anche lui**, senza `open`: il gioco si scrive una volta sola. Per non accendere la rete, il trasporto può essere quello di una `MemoryNetwork`.
- **Il giro dei messaggi:** ogni ospite parla solo con chi ospita (`PeerId::Host`). Chi ospita parla con tutti quelli di `peers()`.
- **`Channel`** è un numero scelto dal gioco, da 0 a 199: ogni sistema legge solo i messaggi con il suo.
- **`slot`** è il posto del giocatore, da 0 a 3 con quattro giocatori: serve per il colore o il punto di partenza. Chi entra dopo può prendere il posto di chi è uscito. `id` invece non si ripete mai.
- **Chi non entra sa perché** (`EndReason`): partita piena, chiusa, versione o file diversi, nessuno a quell'indirizzo.
- **`remove`** mette fuori un computer, **`shut`** non fa più entrare nessuno, **`leave`** esce. Se esce chi ospita, la partita finisce per tutti (fino a MR.5).
- **Chi si blocca:** ogni computer manda qualcosa almeno 5 volte al secondo. Dopo 10 secondi di silenzio (`SessionDesc::timeoutSeconds`) è fuori. Un caricamento che ferma il programma deve durare meno, o chiamare `update` e `flush` ogni tanto.
- **I nomi** arrivano puliti: al massimo 24 lettere, senza caratteri invisibili, e chi ha il nome di un altro diventa `Anna (2)`.

### Trovarsi in rete locale

```cpp
#include "kay/net/LocalGames.h"

// Chi ospita, a ogni frame, finché si può entrare:
std::optional<LocalGameAnnouncer> announcer = LocalGameAnnouncer::start();
announcer->update(info); // GameInfo: nome, livello, giocatori, versione, porta

// Chi cerca, a ogni frame, mentre il giocatore guarda l'elenco:
std::optional<LocalGameSearch> search = LocalGameSearch::start();
search->update();
for (const LocalGameSearch::Game& game : search->games())
{
    // game.info per la riga dell'elenco, game.address per session.join
}
```

Chi cerca manda una domanda al secondo a tutta la rete, sulla porta 27183 UDP, e chi ospita risponde. Si vedono anche le partite dello stesso computer, utili per provare. Una partita che tace da 4 secondi sparisce dall'elenco. La domanda non passa i router: via internet, e nelle reti private come Tailscale, si entra con l'indirizzo.

### Un mondo condiviso

Chi ospita fa girare il gioco. Gli altri ne ricevono una copia, 30 volte al secondo, e solo ciò che è cambiato. Un componente si condivide perché il gioco lo elenca: nessuno scrive codice di rete.

```cpp
#include "kay/net/SharedTypes.h"
#include "kay/net/SharedWorld.h"

// Un componente del gioco, descritto come per i file (scheda core)
struct Health
{
    u32 points = 100;
    f32 shield = 0.0f;
    f32 flashSeconds = 0.0f; // solo per il disegno
};
KAY_DESCRIBED(Health);
// Nel .cpp:
KAY_REFLECT(Health, "game.Health", 1,
            KAY_FIELD(points, .min = 0, .max = 100),           // 7 bit
            KAY_FIELD(shield, .min = 0, .max = 1, .step = 0.01), // a centesimi: 7 bit invece di 32
            KAY_FIELD(flashSeconds, .flags = FieldFlags::Local)) // non viaggia

// Su ogni computer, gli stessi tipi nello stesso ordine:
SharedTypes types;
game::shareMotion(types); // il movimento delle entità: scheda game
types.add<Health>();
desc.contentHash = levelHash ^ types.hash(); // entra solo chi condivide le stesse cose

// Chi ospita:
WorldHost shared(session, world, types);
shared.shareFromStart(levelEntities);           // ciò che ogni computer ha già, dallo stesso livello
const SharedId door = shared.share(doorEntity); // ciò che nasce dopo: gli altri lo creano
// a ogni frame: shared.take(*event) per ogni evento della partita, poi, dopo i passi del gioco,
shared.update(seconds, step); // step: i passi fatti dal gioco, perché gli altri sappiano di quando è ogni stato

// Chi è ospite, quando arriva l'evento Joined:
WorldGuest shared(session, world, types);
shared.shareFromStart(levelEntities); // le stesse, nello stesso ordine
// a ogni frame: shared.take(*event), poi shared.update(seconds)
// dopo take, shared.takenMoment() è il passo di chi ospita a cui era così: lo usa game::HostClock
```

- **Decide chi ospita.** Se un ospite cambia un componente condiviso, il cambiamento sparisce al prossimo che arriva. Per cambiare qualcosa si manda un comando.
- **Il livello non viaggia.** `shareFromStart` vuole le stesse entità nello stesso ordine su ogni computer: poi passano solo i cambiamenti. Chi ospita un mondo che è già andato avanti usa `Start::Changed`.
- **Un riferimento tra entità** è un `SharedId`, non uno `scene::Entity`, che vale su un computer solo. `WorldGuest::entityOf` dà l'entità.
- **La gerarchia viaggia da sola:** se tutti e due i capi sono condivisi, chi è figlio lo resta.
- **`isComplete`** dice quando è arrivato tutto ciò che c'era all'ingresso: fino ad allora il gioco può mostrare un'attesa.
- **I byte:** 64 KiB al secondo per ospite (`WorldHost::Desc`). Quando non bastano, partono prima le cose vicine al punto di vista del giocatore (`setViewpoint`) e quelle che aspettano da più tempo: nessuna resta indietro per sempre.
- **Un tipo con una sua forma.** `types.add<Motion, MotionState>(read, write)` manda solo una parte di un componente, o qualcosa che si calcola. `write` può anche costruire ciò che non viaggia, come la mesh e il corpo di un oggetto: lo fa `SharedGame.cpp` della sandbox con `PlaygroundObject`.

### Comandi ed eventi

```cpp
#include "kay/net/SharedEvents.h"

struct OpenDoor { SharedId door; };
struct DoorCreaked { math::Vec3 position{0.0f}; };
// descritte con KAY_REFLECT, come Health; una struct vuota usa KAY_REFLECT_EMPTY

SharedEvents events;
events.addCommand<OpenDoor>([&](PlayerId player, const OpenDoor& command)
{
    // Solo su chi ospita. Il giocatore è quello vero; se è abbastanza vicino alla porta si controlla qui.
    openDoor(command.door);
    events.sendEvent(DoorCreaked{positionOf(command.door)});
});
events.addEvent<DoorCreaked>([&](const DoorCreaked& event) { playCreak(event.position); }); // su tutti
events.setSession(&session); // e events.take(*event) per ogni evento della partita

events.sendCommand(localPlayer, OpenDoor{door}); // da qualunque computer
```

- **Da soli funziona uguale:** senza partita, o per chi ospita, comandi ed eventi arrivano dentro la chiamata stessa.
- **Evento o componente?** Un evento è ciò che succede una volta sola: chi entra dopo non lo sa. Una porta aperta è un componente, il suo cigolio un evento.
- **Un evento può arrivare prima dell'entità di cui parla**, se è appena nata: conviene che porti anche la posizione.
- **`Delivery::Unreliable`**, come secondo argomento, per ciò che si ripete spesso e può andare perso.

### Scrivere e leggere un messaggio

```cpp
#include "kay/net/BitStream.h"

BitWriter writer(buffer);             // un std::vector<std::byte> da riusare
writer.boolean(isCrouched);           // 1 bit
writer.ranged(health, 0, 100);        // 7 bit
writer.quantized(height, 0, 10, 12);  // 12 bit, a meno di 1,3 mm
writer.text(name);
session.send(peer, kMyChannel, Delivery::Reliable, Lane::Urgent, writer.finish());

BitReader reader(event->bytes);
const bool crouched = reader.boolean(); // le stesse chiamate, nello stesso ordine
// ...
if (!reader.isDone()) { return; }       // non era un messaggio così: non si usa niente
```

Una lettura oltre la fine, o un valore fuori dai limiti, non fa danni: da lì in poi il lettore dà zeri, e `isDone` dice di no.

## Il trasporto

Serve a chi non usa `Session`, o scrive un altro modo di viaggiare.

```cpp
#include "kay/net/NetworkLibrary.h"

using namespace kay::net;

const std::unique_ptr<NetworkLibrary> library = NetworkLibrary::create(); // una per programma
if (!library) { /* il log dice perché */ }

// Chi ospita:
const std::unique_ptr<Transport> host = library->createTransport();
if (!host->listen(Address::everyNetwork(kDefaultPort))) { /* la porta è già di un altro programma */ }

// Chi entra, su un altro computer:
const std::unique_ptr<Transport> guest = library->createTransport();
const std::optional<Address> address = Address::parse("192.168.1.7"); // ciò che scrive il giocatore
const ConnectionId connection = guest->connect(*address);

// A ogni frame, da tutte e due le parti:
transport->update();
while (const TransportEvent* event = transport->next())
{
    switch (event->kind)
    {
    case TransportEvent::Kind::Request: // solo da chi ospita: qualcuno chiede di entrare
        transport->accept(event->connection); // o close(event->connection, 1, "the game is full")
        break;
    case TransportEvent::Kind::Connected: // da adesso si può mandare
        break;
    case TransportEvent::Kind::Message: // event->bytes, validi fino al prossimo next
        break;
    case TransportEvent::Kind::Disconnected: // event->reason, event->code, event->text
        break;
    }
}
transport->send(connection, Delivery::Unreliable, Lane::Urgent, bytes);
transport->flush(); // dopo l'ultimo messaggio del frame
```

Per giocare da soli basta cambiare la prima riga: `MemoryNetwork network;`, poi `network.createTransport()`.

### Quale messaggio scegliere

| Si manda | Consegna | Perché |
| --- | --- | --- |
| Ciò che cambia di continuo, come le posizioni | `Delivery::Unreliable` | Un messaggio perso non serve più: il successivo dice la stessa cosa, aggiornata |
| Ciò che succede una volta, come una porta che si apre | `Delivery::Reliable` | Arriva sempre, e nell'ordine in cui è partito |
| Ciò che è lungo e può aspettare, come tutto il mondo per chi entra | `Delivery::Reliable` su `Lane::Bulk` | Usa solo lo spazio che `Lane::Urgent` lascia libero, e non fa aspettare gli altri messaggi |

Un messaggio arriva fino a 512 KiB (`kMaxMessageBytes`). Uno non affidabile più lungo di circa 1200 byte viaggia in più pacchetti, e basta perderne uno per perderlo tutto.

## Da sapere

- **Ciò che arriva non è mai fidato.** Chiunque può mandare byte qualsiasi: chi legge un messaggio ne controlla lunghezza e valori.
- **È cifrato, ma non dice chi c'è dall'altra parte.** Chi sta in mezzo non può leggere. Per essere sicuri di chi è l'altro serve un servizio che conosca i giocatori, come quelli dei negozi.
- **Via internet** chi ospita deve aprire la porta 27182 UDP sul suo router verso il suo computer. In rete locale non serve, ma il firewall del sistema deve lasciar passare quella e la 27183, con cui ci si trova. Fedora Workstation le lascia passare già.
- **Chi sparisce senza salutare**, per chi usa `Transport` da solo, si scopre dopo `TransportDesc::timeoutSeconds`, 10 secondi di partenza, contati dalla prima domanda rimasta senza risposta. Sulla rete vera la libreria fa quella domanda ogni 5–7 secondi, quindi in tutto ne possono passare 18.
- **`send` dice di no** quando più di 4 MiB aspettano già di partire. La libreria manda al massimo 256 KiB al secondo verso ogni collegamento: 512 KiB arrivano in 2 secondi.
- **`close`** non perde i messaggi affidabili già mandati. Chi chiude non riceve più niente da quel collegamento, chi sta dall'altra parte riceve `Disconnected` con il motivo.
- **Un thread alla volta.** La libreria ha un thread suo, che non si vede.
- **Una `NetworkLibrary` alla volta**, controllata da un assert, e distrutta dopo i suoi trasporti.

## Provare con una rete cattiva

```cpp
network.setConditions({.delayMilliseconds = 75.0f, .jitterMilliseconds = 20.0f, .loss = 0.05f});
```

Vale per tutte e due le reti, per ciò che si manda da quel momento. Il ritardo è di sola andata: con 75 ms da ogni parte, tra domanda e risposta ne passano 150.

`MemoryNetwork` ha anche un suo tempo, che si muove solo con `advance`, e fa sempre le stesse perdite a partire da un seme: un test che fallisce si ripete uguale. `unplug` stacca il cavo a un trasporto.

## Cosa manca

- Una partita che continua quando chi ospita esce (MR.5).
- Un secondo giocatore che si aggiunge a metà partita sullo stesso computer (MR.6).
- La ricerca in rete locale con indirizzi IPv6.
- I nomi dei computer al posto dell'indirizzo, come `pc-di-marco.local`.
- I servizi dei negozi (MR.7): `Address` oggi è solo un indirizzo IP.
- La prova tra due computer veri, che aspetta il desktop con la RTX 4060.
- Windows: il codice c'è, con la cifratura del sistema, ma nessuno l'ha mai compilato (M18).
