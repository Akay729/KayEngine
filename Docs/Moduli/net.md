# net

> **Stato: parziale.** C'è il trasporto (MR.1): due programmi si collegano e si mandano messaggi, in memoria o sulla rete. Le partite, con i giocatori e l'elenco in rete locale, arrivano in MR.2; il mondo condiviso in MR.3.

| | |
| --- | --- |
| Header | `kay/net/` |
| Target | `kay::net` |
| Usa | `core` |
| Librerie | GameNetworkingSockets 1.6.1, con protobuf 21.12 e OpenSSL, che nessun altro modulo vede |

## A cosa serve

Collega i programmi di chi gioca insieme e porta messaggi tra loro. È pensato per partite tra poche persone, in cui uno ospita e gli altri entrano.

Ci sono due modi di viaggiare, con la stessa interfaccia, `Transport`:

- **`MemoryNetwork`**, dentro il programma. Serve a chi gioca da solo, così il codice del gioco è lo stesso con e senza rete, e ai test.
- **`NetworkLibrary`**, sulla rete vera, in UDP, con la libreria di Valve. È la stessa interfaccia dell'SDK di Steam.

Il resto dell'engine vede solo `Transport`. Una versione nostra, o quella di un negozio, ne può prendere il posto.

## Come si usa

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
- **Via internet** chi ospita deve aprire la porta 27182 UDP sul suo router verso il suo computer. In rete locale non serve, ma il firewall del sistema deve lasciarla passare.
- **Chi sparisce senza salutare** si scopre dopo `TransportDesc::timeoutSeconds`, 10 secondi di partenza, contati dalla prima domanda rimasta senza risposta. Sulla rete vera la libreria fa quella domanda ogni 5–7 secondi, quindi in tutto ne possono passare 18.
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

- Le partite, con giocatori, nomi e ricerca in rete locale (MR.2).
- I nomi dei computer al posto dell'indirizzo, come `pc-di-marco.local`.
- I servizi dei negozi (MR.7): `Address` oggi è solo un indirizzo IP.
- La prova tra due computer veri, che aspetta il desktop con la RTX 4060.
- Windows: il codice c'è, con la cifratura del sistema, ma nessuno l'ha mai compilato (M18).
