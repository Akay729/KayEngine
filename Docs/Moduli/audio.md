# audio

> **Stato: parziale.** Da M11.1 ci sono l'uscita sul dispositivo del sistema, il mixer con i suoi bus e i suoni in WAV. Eventi con variazioni e priorità arrivano in M11.2; suono 3D, musica in streaming e suoni del gioco in M11.3.

| | |
| --- | --- |
| Header | `kay/audio/` |
| Target | `kay::audio` |
| Usa | `core`, `io` |
| Librerie | miniaudio 0.11.26, che nessun altro modulo vede |

## A cosa serve

Fa sentire i suoni del gioco: li legge, li mescola in gruppi con volumi separati e li manda agli altoparlanti o alle cuffie, seguendo il dispositivo che l'utente sceglie. Non conosce la scena: chi vuole un suono lo chiede.

## Come si usa

```cpp
#include "kay/audio/Mixer.h"
#include "kay/audio/Output.h"

using namespace kay::audio;

std::optional<Mixer> mixer = Mixer::create();
Output output(*mixer); // dopo il mixer, e distrutto prima di lui

std::optional<SoundData> data = loadSound(files, "content:/sounds/bell.wav");
const SoundHandle bell = mixer->addSound(std::move(*data)); // nullopt se il file non va

const VoiceId voice = mixer->play(bell, {.bus = Bus::Interface, .volume = 0.5f});

// A ogni frame:
mixer->update();
output.update();
```

### I suoni

- `loadSound` legge un WAV con uno o due canali, attraverso i [percorsi logici](io.md); `decodeSound` lo legge dalla memoria. Tutte e due si possono chiamare da qualunque thread, e quando non riescono restituiscono `nullopt` e scrivono il motivo nel log.
- In memoria un suono è a 48 kHz e 16 bit: 94 KiB al secondo per canale. Un file con un'altra frequenza si converte mentre si legge.
- La durata massima è di 60 secondi: ciò che è più lungo è musica, che dalla M11.3 si legge a pezzi.
- `kay-cook` controlla ogni `.wav` di `content/` e lo mette nel pacchetto ([cook](cook.md)).

### Le voci

Una **voce** è un suono mentre si sente. Lo stesso suono può averne più di una.

- `play` prende il bus, il volume, l'altezza (`pitch`: 2 è un'ottava sopra, e dura la metà) e se ricominciare da capo (`loops`).
- Le voci sono al più 64. Quando sono tutte occupate `play` restituisce un `VoiceId` non valido (`isValid()`), e il suono non si sente. Chi togliere quando non c'è posto lo deciderà M11.2.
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

`setBusVolume` moltiplica tutto ciò che passa dal bus, e ci arriva in 10 ms.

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

Il mixer lavora sempre a blocchi di 512 campioni (10,7 ms), a 48 kHz e in virgola mobile, qualunque quantità chieda il dispositivo: è ciò che vuole Steam Audio, che si potrà aggiungere tra una voce e il suo bus.

Un blocco di 10,7 ms costa al thread dell'audio (misurato, Ryzen 3 5300U, `release`, 31 dicembre 2026):

| Voci | Altezza 1 | Altezza diversa da 1 |
| --- | --- | --- |
| 0 | 1,4 µs (0,01% di un core) | — |
| 1 | 2,5 µs (0,02%) | 5,5 µs (0,05%) |
| 16 | 8,5 µs (0,08%) | 55 µs (0,5%) |
| 64 | 27 µs (0,3%) | 214 µs (2%) |

- **L'altezza** costa otto volte tanto per voce, perché il suono va ricampionato.
- **Al thread principale** `play` costa meno di 1 µs, e `Mixer::update` con `Output::update` 0,2 µs a frame. Aprire il dispositivo ferma il thread circa 20 ms: succede all'avvio e quando il dispositivo torna dopo essere sparito.
- **In memoria** il mixer occupa 79 KiB, più i suoni.

Nella sandbox questi numeri sono nella sezione ["Audio"](sandbox.md#la-sezione-audio) del pannello e nel log all'uscita; vengono da `Mixer::statistics()`.

## Provare senza sentire

I test non aprono mai il dispositivo: chiamano `Mixer::render` e guardano i campioni. `tests/audio/AudioFixture.h` ha un generatore di toni e uno di file WAV.

## Cosa manca

| Funzione | Quando | Come fare intanto |
| --- | --- | --- |
| Eventi: varianti a caso, priorità, limiti alle voci | M11.2 | Scegliere il suono e il volume prima di `play` |
| Suono 3D, con la distanza e la direzione | M11.3 | — |
| Musica e file lunghi letti a pezzi, Ogg Vorbis | M11.3 | — |
| I suoni di passi, urti e ambienti | M11.3 | Passi e urti sono già [eventi](game.md) da ascoltare |
| Riverbero per stanza, muri che attutiscono, suoni dai portali | M23 *(proposta)* | — |
| Steam Audio, con l'HRTF per le cuffie | M31.4 *(proposta)* | — |
| Scegliere un dispositivo diverso da quello del sistema | Non pianificato | Lo si sceglie dalle impostazioni del sistema |
