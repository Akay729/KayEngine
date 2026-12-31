# audio

> **Stato: parziale.** Ci sono l'uscita sul dispositivo del sistema, il mixer con i suoi bus e i suoni in WAV (M11.1), gli eventi con varianti, limiti e priorità (M11.2), la direzione da cui arrivano e la musica in Ogg Vorbis, decodificata mentre suona (M11.3). I passi, gli urti e le entità che suonano sono in [game](game.md#i-suoni-del-gioco).

| | |
| --- | --- |
| Header | `kay/audio/` |
| Target | `kay::audio` |
| Usa | `core`, `math`, `io` |
| Librerie | miniaudio 0.11.26 e stb_vorbis 1.25, che nessun altro modulo vede |

## A cosa serve

Fa sentire i suoni del gioco: li legge, sceglie quali si sentono, li mescola in gruppi con volumi separati e li manda agli altoparlanti o alle cuffie, seguendo il dispositivo che l'utente sceglie. Non conosce la scena: chi vuole un suono lo chiede.

Il gioco non suona file, suona **eventi**, come "Test.Knock": un file dice quali suoni ha ognuno, quanto forte, fin dove si sente e quanti insieme. Così chi cura i suoni li cambia senza toccare il codice.

## Come si usa

```cpp
#include "kay/audio/Mixer.h"
#include "kay/audio/Output.h"
#include "kay/audio/SoundPlayer.h"

using namespace kay::audio;

std::optional<Mixer> mixer = Mixer::create(&jobs); // il job system decodifica la musica
SoundPlayer player(*mixer); // dopo il mixer, e distrutti prima di lui
Output output(*mixer);

if (!player.load(files, "content:/sounds/sandbox.sounds.json")) { /* il log dice perché */ }
const std::optional<SoundEventId> knock = player.find("Test.Knock"); // una volta sola

player.play(*knock, {.position = where, .volume = 0.5f});

// A ogni frame:
player.setListener(camera.viewMatrix()); // dove sono le orecchie, e da che parte guardano
player.update();
mixer->update();
output.update();
```

### Il file degli eventi

Un file che finisce in `.sounds.json`, per esempio `content/sounds/sandbox.sounds.json`:

```json
{
    "version": 1,
    "events": {
        "Test.Knock": {
            "sounds": ["knock_1.wav", "knock_2.wav", "knock_3.wav"],
            "volume": [0.7, 1.0],
            "pitch": [0.92, 1.08],
            "maxInstances": 8,
            "distance": [1, 15]
        }
    }
}
```

| Voce | Valori | Se manca |
| --- | --- | --- |
| `sounds` | I file, con percorsi a partire dalla cartella di questo. Ogni volta se ne sceglie uno a caso, mai due volte di fila lo stesso | È l'unica obbligatoria |
| `volume` | Un numero da 0 a 4, o due: allora se ne sceglie uno in mezzo a ogni volta | 1 |
| `pitch` | Lo stesso, da 0,25 a 4: con 2 è un'ottava sopra | 1 |
| `bus` | `main`, `effects`, `music`, `voices`, `interface`, `ambience` | `effects` |
| `priority` | Da 0 a 100: chi si sente quando i suoni sono troppi | 50 |
| `maxInstances` | Quante volte può suonare insieme | 0, senza limite |
| `whenFull` | Cosa fare oltre il limite: `stop-oldest` ferma la più vecchia, `stop-quietest` la più debole (che può essere la nuova, e allora non parte), `refuse` non fa partire la nuova | `stop-oldest` |
| `distance` | Due distanze in metri: fino alla prima si sente al massimo, dalla seconda non si sente | Si sente uguale dappertutto |
| `attenuation` | Come cala tra le due: `natural` dimezza a ogni raddoppio della distanza, come all'aperto; `linear` cala piano, per ciò che si deve sentire bene fino in fondo | `natural` |
| `loops` | Se ricomincia da capo finché non lo si ferma | `false` |
| `streams` | Se si legge a pezzi mentre suona ([musica](#la-musica)), invece di stare tutto in memoria | `false` |

Un errore, anche solo un nome sbagliato, lo trova [`kay-cook`](cook.md) durante la build; `SoundPlayer::load` lo trova di nuovo, e allora non carica nessun evento del file. Un programma può caricare più file: gli eventi devono avere nomi diversi.

### Suonare un evento

- `play` prende la posizione nel mondo, e un volume e un'altezza che moltiplicano quelli scelti per l'evento: quanto era forte l'urto, quanto veloce il passo.
- `stop`, `setPosition` e `setVolume` cambiano un'**istanza**, cioè un evento mentre suona. Un `SoundInstanceId` di un'istanza finita si può usare ancora, e non fa nulla.
- La posizione conta se l'evento ha una `distance`: decide quanto forte si sente e da che parte arriva.

### Da che parte arriva un suono

Un suono con una posizione si sente più forte dall'orecchio dalla sua parte. Tutto a destra, l'orecchio sinistro lo sente ancora, a circa un ottavo dell'altro: non sentire nulla, in cuffia, sarebbe innaturale. L'intensità totale resta la stessa mentre il suono gira attorno a chi ascolta.

- **Entro la distanza minima** dell'evento la direzione svanisce piano, e un suono nel punto in cui si ascolta è uguale nelle due orecchie: passando accanto a una sorgente, il suono non salta da un lato all'altro.
- **Davanti, dietro, sopra e sotto** suonano uguali: con due altoparlanti serve l'HRTF di Steam Audio per distinguerli.
- **Un file con due canali** si riduce a uno, perché ha già una sua direzione. Chi vuole tenere lo stereo non dà una `distance` all'evento.
- **L'effetto Doppler** non c'è: chi vuole un suono più acuto cambia il suo `pitch`.

Con il solo `Mixer` la direzione si dà a mano: `PlayDesc::direction`, con x verso destra, y in alto e −z davanti, e poi `setDirection`.

### Le voci virtuali

`SoundPlayer` segue fino a 256 istanze, ma ne mescola al più 64. Le altre sono **virtuali**: il loro tempo va avanti, e quando si possono sentire riprendono dal punto in cui sarebbero, con una dissolvenza di 10 ms. Un'istanza è virtuale quando:

- è troppo lontana, o il suo volume è a zero (sotto un millesimo);
- il suo bus è muto, o tutto lo è perché la finestra non ha la tastiera;
- altre 64 contano di più: conta di più chi ha la priorità più alta e, a parità, chi si sente più forte.

Chi ha già la voce la tiene finché un'altra non è più forte di un quarto: due suoni quasi uguali non si scambiano il posto a ogni frame.

### Il mixer senza gli eventi

`SoundPlayer` usa `Mixer`, che si può usare anche da solo, per un suono che non è di un evento:

```cpp
std::optional<SoundData> data = loadSound(files, "content:/sounds/bell.wav"); // nullopt se il file non va
const SoundHandle bell = mixer->addSound(std::move(*data));
const VoiceId voice = mixer->play(bell, {.bus = Bus::Interface, .volume = 0.5f});
```

### I suoni

- `loadSound` legge un WAV o un Ogg Vorbis con uno o due canali, attraverso i [percorsi logici](io.md); `decodeSound` lo legge dalla memoria. Tutte e due si possono chiamare da qualunque thread, e quando non riescono restituiscono `nullopt` e scrivono il motivo nel log.
- In memoria un suono è a 48 kHz e 16 bit: 94 KiB al secondo per canale. Un file con un'altra frequenza si converte mentre si legge.
- La durata massima è di 60 secondi: ciò che è più lungo si legge [a pezzi](#la-musica).
- `kay-cook` legge fino in fondo ogni `.wav` e `.ogg` di `content/`, e lo mette nel pacchetto com'è ([cook](cook.md)).

### La musica

Un evento con `"streams": true` non tiene i campioni in memoria: tiene il file, che in Vorbis è da 10 a 30 volte più piccolo, e lo decodifica mentre suona. È per la musica e per gli ambienti lunghi, fino a un'ora.

- **Mezzo secondo di anticipo.** Un job decodifica pezzi di 128 ms, quattro in anticipo. Se il gioco si ferma per più di mezzo secondo, la musica tace e poi riprende da dov'era. `Mixer::statistics().lateFrames` conta il silenzio, e la sezione "Audio" lo mostra.
- **Parte con un attimo di ritardo**, circa 1 ms, perché il primo pezzo va decodificato. Per un suono che deve partire insieme a ciò che si vede, tienilo in memoria.
- **Ogni voce decodifica per conto suo.** Va bene per la musica, non per un suono che si ripete spesso.
- **Quando ricomincia** (`loops`) non c'è silenzio tra la fine e l'inizio: se il file è fatto per ripetersi, la giuntura non si sente.
- Con il solo `Mixer` si usano `loadStream` e `addStream`, al posto di `loadSound` e `addSound`. `Mixer::create` senza un job system decodifica nel thread principale.

| Un'ora di musica | |
| --- | --- |
| In memoria tutta insieme | 659 MiB |
| In streaming, a 112 kbit/s | 48 MiB, il file |

| Costo dello streaming | Ryzen 3 5300U, `release`, 31 dicembre 2026 |
| --- | --- |
| Decodificare un pezzo di 128 ms, su un job | 0,11 ms, meno dello 0,1% di un core |
| Aprire il file, all'avvio e a ogni voce | 0,7 ms |
| Al thread principale, a ogni frame | 3 µs |
| Al thread dell'audio, a ogni blocco | 1 µs, come una voce in memoria |
| Memoria di una voce | 0,4 MiB |

### Le voci

Una **voce** è un suono mentre si sente. Lo stesso suono può averne più di una.

- `play` prende il bus, il volume, l'altezza (`pitch`: 2 è un'ottava sopra, e dura la metà), se ricominciare da capo (`loops`) e da quale campione partire (`startFrame`).
- Le voci sono al più 96: le 64 di `SoundPlayer` e 32 per quelle che si stanno spegnendo. Quando sono tutte occupate `play` restituisce un `VoiceId` non valido (`isValid()`), e il suono non si sente.
- `stop` abbassa il volume in 10 ms, perché un taglio netto si sente come uno schiocco. Anche `setVolume` ci mette 10 ms.
- Un `VoiceId` smette di valere quando il suono finisce: usarlo ancora non fa nulla, anche se il suo posto è di un'altra voce.
- `removeSound` toglie un suono dalla memoria e ferma subito le sue voci.
- `Mixer::update` libera il posto delle voci finite: va chiamata una volta per frame.

### I bus

| Bus | Per |
| --- | --- |
| `Main` | Tutto: gli altri finiscono qui |
| `Effects` | I suoni del mondo: passi, urti |
| `Music` | La musica |
| `Voices` | Chi parla |
| `Interface` | Menu e pulsanti |
| `Ambience` | Il suono di un luogo: vento, macchine |

`setBusVolume` moltiplica tutto ciò che passa dal bus, e ci arriva in 10 ms. `busLevel` dice quanto forte è adesso, dopo il volume: il picco, che poi cala piano, per disegnare un livello.

### I volumi

`AudioSettings` tiene le scelte del giocatore, da 0 a 1, e `applySettings`, una volta per frame, le passa al mixer. `registerCVars` ne fa [variabili](render.md#le-variabili) che si ricordano:

| Variabile | Cosa fa |
| --- | --- |
| `audio.volume.main`, `.effects`, `.music`, `.voices`, `.interface`, `.ambience` | Il volume di ogni bus |
| `audio.muteInBackground` | Tace mentre la finestra non ha la tastiera; accesa di default |

Il volume scelto si eleva al quadrato (`volumeGain`): l'orecchio sente i rapporti, e così metà della corsa si sente circa come metà.

### L'uscita

`Output` apre il dispositivo predefinito del sistema: attraverso PulseAudio su Linux, anche quella che offre PipeWire, o ALSA dove non c'è; attraverso WASAPI su Windows, da provare con il port.

- **Se il dispositivo cambia,** per esempio con le cuffie collegate, il sistema sposta il suono da sé; `deviceName()` dice dov'è adesso.
- **Se il dispositivo sparisce** o il server audio si ferma, entro due secondi il log lo dice e i suoni vanno nel vuoto, così finiscono comunque quando devono. `Output` riprova dopo 1 secondo, poi 2, 4 e così via fino a ogni 30.
- **Senza un dispositivo** il programma parte lo stesso, con un avviso.
- `OutputDesc::silent` non apre nulla: per i test e le misure.
- `latencySeconds()` è quanto aspetta un suono tra il mixer e il dispositivo, 32 ms. Ciò che aggiunge il sistema non c'è.

## Il thread dell'audio

Il dispositivo ha un thread suo, `kay-audio`, che chiama `Mixer::render`. Tutto il resto si chiama dal thread principale, e nessuno dei due aspetta l'altro più a lungo di quanto serve a mescolare un blocco. `render` non alloca memoria e non prende lock.

Il mixer lavora sempre a blocchi di 512 campioni (10,7 ms), a 48 kHz e in virgola mobile, qualunque quantità chieda il dispositivo: è ciò che vuole Steam Audio, che si potrà mettere al posto dello stadio che oggi dà la direzione a una voce, prima del suo bus (`Spatializer`).

Un blocco di 10,7 ms costa al thread dell'audio (misurato, Ryzen 3 5300U, `release`, 31 dicembre 2026):

| Voci | Altezza 1 | Con una direzione | Altezza diversa da 1 |
| --- | --- | --- | --- |
| 0 | 4,6 µs (0,04% di un core) | — | — |
| 1 | 5,5 µs (0,05%) | 6,4 µs (0,06%) | 8,4 µs (0,08%) |
| 16 | 11 µs (0,1%) | 25 µs (0,2%) | 58 µs (0,5%) |
| 64 | 30 µs (0,3%) | 86 µs (0,8%) | 216 µs (2%) |

- **L'altezza** costa otto volte tanto per voce, perché il suono va ricampionato.
- **Al thread principale** `play` costa meno di 1 µs, e `Mixer::update` con `Output::update` 0,3 µs a frame. `SoundPlayer::update` costa 2,3 µs con 64 istanze e 8,5 con 256; 15 se la camera corre e le voci cambiano di continuo. Aprire il dispositivo ferma il thread circa 20 ms: succede all'avvio e quando il dispositivo torna dopo essere sparito.
- **In memoria** il mixer occupa 326 KiB e `SoundPlayer` 19, più i suoni.

Nella sandbox questi numeri sono nella sezione ["Audio"](sandbox.md#la-sezione-audio) del pannello e nel log all'uscita; vengono da `Mixer::statistics()`.

## Provare senza sentire

I test non aprono mai il dispositivo: chiamano `Mixer::render` e guardano i campioni. `SoundPlayer` sceglie varianti, volumi e altezze con un generatore suo: con lo stesso `seed` sceglie le stesse. `tests/audio/AudioFixture.h` ha un generatore di toni e uno di file WAV.

## Cosa manca

| Funzione | Quando | Come fare intanto |
| --- | --- | --- |
| Leggere la musica dal disco un pezzo per volta, senza tenere il file in memoria | Non pianificato | Il file compresso è piccolo: un'ora a 112 kbit/s occupa 48 MiB |
| Due musiche che si danno il cambio sfumando | v0.5 *(proposta)* | `setVolume` a ogni frame sulle due istanze |
| Un limitatore sul bus principale: molti suoni forti insieme superano il massimo e si sentono distorti | Non pianificato | Tieni sotto 0,75 il volume degli eventi che suonano insieme, e limitane le istanze |
| Volumi che si abbassano da soli quando qualcuno parla (ducking) e insiemi di volumi per situazione | v0.5 *(proposta)* | `setBusVolume` |
| Riverbero per stanza, muri che attutiscono, suoni dai portali | M23 *(proposta)* | — |
| Steam Audio, con l'HRTF per le cuffie | M31.4 *(proposta)* | — |
| Scegliere un dispositivo diverso da quello del sistema | Non pianificato | Lo si sceglie dalle impostazioni del sistema |
