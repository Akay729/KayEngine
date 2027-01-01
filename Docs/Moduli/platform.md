# platform

> **Stato: pronto.** Finestra, tastiera, mouse e input di testo funzionano su Linux, con Wayland, X11 e senza display; da M10.3 ci sono i gamepad, provati per ora con uno virtuale; da M3.6 `Process` lancia un programma senza fermare il ciclo dei frame, da M8.6 `FileWatcher` dice quali file di una cartella sono cambiati, per ora solo su Linux, e da M13.1 `FileDialog` apre la finestra del sistema per scegliere un file. Mancano gli appunti del sistema; Windows non è ancora provato.

| | |
| --- | --- |
| Target CMake | `kay::platform` (porta con sé `kay::core`) |
| Header | `#include "kay/platform/<Nome>.h"` |
| Namespace | `kay::platform` |
| Dipende da | `core` |

## A cosa serve

Collega l'engine al sistema operativo: apre la finestra, riceve gli eventi e tiene lo stato di tastiera, mouse e gamepad. È l'unico modulo che usa SDL3, e i suoi header pubblici non includono SDL: il tuo codice non lo vede mai.

## Cosa fa già

| Classe | Compito |
| --- | --- |
| `Platform` | Avvia SDL, raccoglie gli eventi a ogni frame, apre i gamepad e li fa vibrare, sa dove si trova l'eseguibile e dove salvare i dati dell'utente |
| `Window` | Una finestra in cui Vulkan può disegnare: dimensione in pixel e in coordinate della finestra, ridimensionamento, riduzione a icona, frequenza del monitor, titolo, cattura del mouse, input di testo |
| `Input` | Lo stato di tastiera e mouse in un frame: tasti tenuti, premuti e rilasciati, posizione e movimento del mouse, rotellina, testo scritto, pulsanti e assi dei gamepad |
| `Process` | Un programma lanciato dall'engine che gira mentre i frame continuano, con l'output raccolto: per esempio la build degli shader che F5 avvia nella sandbox |
| `FileWatcher` | Quali file di una cartella sono cambiati, per ricaricare ciò che si salva mentre il programma gira. Solo su Linux |
| `FileDialog` | La finestra del sistema per scegliere un file da aprire o da scrivere, mentre i frame continuano |

## Come si usa

### Creare piattaforma e finestra

```cpp
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"

using namespace kay::platform;

PlatformDesc platformDesc;
platformDesc.appName = "Il mio gioco";
std::optional<Platform> platform = Platform::create(platformDesc);
if (!platform)
{
    return 1; // il motivo è già nel log
}
WindowDesc windowDesc;
windowDesc.title = "Il mio gioco";
std::optional<Window> window = Window::create(*platform, windowDesc);
if (!window)
{
    return 1;
}
```

Assegna i campi uno per uno, come qui: con `-Wextra` un inizializzatore designato parziale, come `PlatformDesc{.appName = "..."}`, dà un avviso, e nei preset dell'engine gli avvisi sono errori.

| Campo di `PlatformDesc` | Default | Significato |
| --- | --- | --- |
| `organization` | `"KayEngine"` | Chi pubblica l'applicazione: con `appName` dà il nome alla cartella dei dati utente |
| `appName`, `appVersion` | `"KayEngine"`, la versione dell'engine (`kay::versionString()`) | Nome e versione dell'applicazione |
| `appIdentifier` | `"kayengine"` | Identificativo con cui il desktop riconosce l'applicazione |
| `videoDriver` | vuoto | Driver video di SDL. Vuoto: sceglie SDL; `"offscreen"`: niente display. La variabile d'ambiente `SDL_VIDEO_DRIVER` ha sempre la precedenza |
| `endsThroughEvents` | `true` | Una richiesta di chiudersi dal sistema (Ctrl+C in un terminale, SIGTERM) chiede alla finestra di chiudersi, e il programma la vede in `pumpEvents`. `false` per un programma che non chiama mai `pumpEvents`, come `kay-bake`: lì la richiesta lo termina subito, mentre altrimenti andrebbe persa |

| Campo di `WindowDesc` | Default | Significato |
| --- | --- | --- |
| `title` | `"KayEngine"` | Titolo della finestra |
| `width`, `height` | 1280×720 | Dimensione in coordinate della finestra, non in pixel |
| `resizable` | `true` | Se l'utente può ridimensionarla |

### Il ciclo degli eventi

```cpp
Input input;
while (!window->shouldClose())
{
    platform->pumpEvents(*window, input); // una volta per frame, prima di leggere l'input

    if (input.wasKeyPressed(Key::Escape))
    {
        window->requestClose();
    }
    if (input.isKeyDown(Key::W))
    {
        // avanti
    }
    const kay::f32 turn = input.mouseDeltaX();
    // ... aggiorna e disegna ...
}
```

`pumpEvents` cancella i dati del frame precedente in `input`, poi applica alla finestra e all'input tutti gli eventi arrivati.

### La finestra

- `shouldClose()` diventa vero quando l'utente chiude la finestra; `requestClose()` fa lo stesso dal codice. `cancelClose()` lo riporta a falso: serve a un programma che, prima di chiudere, chiede che cosa fare di ciò che non è salvato.
- `pixelSize()` è la dimensione in pixel della superficie in cui si disegna. Su uno schermo HiDPI può essere più grande di quella chiesta in `WindowDesc`, che è in coordinate della finestra.
- `size()` è la dimensione in coordinate della finestra, le stesse del mouse. Con una scala di 2, una finestra di 1280×720 ha `size()` 1280×720 e `pixelSize()` 2560×1440. Serve a chi lavora con il mouse sopra l'immagine, come ImGui ([render](render.md#imgui)).
- `consumeResized()` restituisce `true` una sola volta dopo ogni cambio della dimensione in pixel.
- `isMinimized()` è vero mentre la finestra è ridotta a icona. **Su Wayland può restare falso** anche a finestra ridotta, perché il protocollo non ha questo stato. Per decidere se disegnare non serve: `rhi::Device::beginFrame` lo controlla da sé, insieme alla dimensione della finestra e al tempo di attesa delle immagini (vedi [rhi](rhi.md)).
- `hasFocus()` è vero mentre la finestra riceve la tastiera, cioè mentre l'utente è nel gioco e non in un altro programma. Serve, per esempio, a [tacere in sottofondo](audio.md#i-volumi).
- `displayRefreshRate()` è la frequenza in Hz del monitor su cui sta la finestra, per esempio 143,86, oppure 0 se il sistema non la dice: con il driver `offscreen` dei test è 0. Cambia quando la finestra passa a un altro monitor, quindi va chiesta quando serve, non conservata: costa poco, e la sandbox la chiede a ogni frame per il limite agli fps ([render](render.md#le-impostazioni)).
- `setTitle(testo)` cambia il titolo (UTF-8).
- `setSize(larghezza, altezza)` chiede una nuova dimensione, in coordinate della finestra. Il sistema può modificarla o ignorarla, per esempio se la finestra è massimizzata; la nuova dimensione in pixel arriva con gli eventi.
- `setRelativeMouseMode(true)` nasconde il cursore, lo blocca nella finestra e riporta solo il movimento: serve per una camera in prima persona. Restituisce `false` se non riesce.
- `setTextInput(true)` fa arrivare il testo scritto in `Input::text()`; `isTextInputEnabled()` dice se è acceso. È spento quando la finestra nasce: accendilo solo mentre un campo di testo ha il focus, perché su alcuni sistemi apre anche un metodo di input o una tastiera a schermo. Chiamarlo con lo stato che ha già non fa nulla; se non riesce restituisce `false` e scrive il motivo nel log.
- `vulkanInstanceExtensions()` e `createVulkanSurface()` servono a `rhi`: il tuo codice non ne ha bisogno.

`Platform` offre anche `basePath()`, la cartella dell'eseguibile, dove si trovano gli shader compilati e i file di `content/`, e `videoDriver()`, il nome del driver video in uso (`"wayland"`, `"x11"`, `"offscreen"`, ...).

### La cartella dei dati utente

```cpp
if (const std::optional<std::filesystem::path> folder = platform->userDataPath())
{
    deviceDesc.pipelineCachePath = *folder / "pipeline-cache.bin";
}
```

`userDataPath()` è la cartella in cui l'applicazione salva i suoi file: cache, impostazioni, salvataggi. Il percorso viene da `organization` e `appName` (`SDL_GetPrefPath`): su Linux `$XDG_DATA_HOME/<organization>/<appName>/`, di solito `~/.local/share/...`; su Windows `%APPDATA%\<organization>\<appName>\`. La cartella si crea alla prima chiamata; se non si può creare, il motivo finisce nel log e il risultato è `nullopt`, e l'applicazione può continuare senza salvare nulla. Accanto all'eseguibile non si scrive: in un'installazione vera quella cartella può essere di sola lettura.

`Platform::userDataPath(desc)`, statica, dà la stessa cartella per l'`organization` e l'`appName` di un `PlatformDesc` anche prima di `create`: la sandbox la usa per aprire il [log su file](core.md#log-su-file) prima di ogni altra cosa, così il file riceve anche le righe di `create`.

### Tastiera e mouse

- I tasti indicano posizioni fisiche, con i nomi della tastiera americana: `Key::W` è il tasto in quella posizione qualunque sia il layout, e su una tastiera francese corrisponde alla Z. Va bene per muoversi e per le scorciatoie, non per scrivere: il testo arriva da `text()`, qui sotto.
- Oltre a lettere, cifre, tasti funzione, frecce e modificatori ci sono il tastierino numerico (`Keypad0`…`Keypad9`, `KeypadEnter`, `KeypadPlus`, ...), `NumLock`, `Menu` e i due tasti delle tastiere ISO, come quella italiana: `NonUsBackslash`, a sinistra della Z (`<` e `>`), e `NonUsHash`, a sinistra di Invio.
- `isKeyDown` vale per tutto il tempo in cui il tasto resta premuto; `wasKeyPressed` e `wasKeyReleased` solo nel frame in cui il tasto cambia stato. Se un tasto viene premuto e rilasciato nello stesso frame, si vedono entrambe le cose.
- La ripetizione automatica dei tasti viene ignorata: tenere premuto un tasto dà una sola pressione.
- I pulsanti del mouse (`MouseButton::Left`, `Middle`, `Right`, `X1`, `X2`) funzionano allo stesso modo, con `isMouseButtonDown`, `wasMouseButtonPressed` e `wasMouseButtonReleased`.
- `mouseX()` e `mouseY()` danno l'ultima posizione del cursore, in coordinate della finestra. `mouseDeltaX()` e `mouseDeltaY()` danno il movimento del frame, anche con il mouse catturato. `wheelDelta()` dà il giro della rotellina verticale nel frame, positivo allontanandola da sé.
- Quando la finestra perde il focus, tasti e pulsanti risultano rilasciati in quel frame: un personaggio non continua a camminare da solo.
- `text()` è il testo scritto nel frame, in UTF-8 e in ordine: i caratteri prodotti dal layout della tastiera e dal metodo di input, comprese le ripetizioni di un tasto tenuto premuto. Arriva solo mentre la finestra accetta testo (`Window::setTextInput`), altrimenti è vuoto.
- `toString(Key)` e `keyFromName` traducono un tasto nel suo nome e viceversa (`"Space"`, `"LeftCtrl"`, `"Keypad5"`), senza badare alle maiuscole; `toString(MouseButton)` e `mouseButtonFromName` fanno lo stesso con i pulsanti. Sono i nomi che si scrivono nel file dei [collegamenti](game.md).
- `Input` non dipende da SDL: nei test lo si alimenta direttamente con `onKey`, `onMouseButton`, `onMouseMove`, `onMouseWheel`, `onText` e le funzioni `onGamepad…`.

### I gamepad

```cpp
if (input.wasGamepadButtonPressed(GamepadButton::South))
{
    // salta
}
const kay::f32 right = input.gamepadAxis(GamepadAxis::LeftX);

if (const GamepadInfo* gamepad = input.activeGamepad(); gamepad != nullptr && gamepad->canRumble)
{
    platform->rumble(gamepad->id, 0.2f, 0.6f, 0.15f); // motore lento, motore veloce, secondi
}
```

- Non c'è niente da aprire: `pumpEvents` apre i gamepad già collegati alla prima chiamata, e gli altri quando arrivano. Il collegamento e lo scollegamento sono nel log. Tieni un solo `Input` per tutto il programma, perché ogni gamepad si annuncia una volta sola.
- I pulsanti hanno il nome della posizione, non quello scritto sopra: `South` è A su un pad Xbox, la croce su uno PlayStation e B su uno Nintendo. `GamepadInfo::type` dice quale famiglia è, per scrivere il nome giusto a schermo.
- Il gioco è per un giocatore solo, quindi `isGamepadButtonDown`, `wasGamepadButtonPressed` e `wasGamepadButtonReleased` valgono per qualunque gamepad collegato, e `gamepadAxis` dà lo spostamento più grande tra tutti. `activeGamepad()` è l'ultimo usato: quello da far vibrare, e di cui mostrare i pulsanti.
- Gli assi degli stick vanno da -1 a 1, con x positivo a destra e **y positivo in basso**, come li dà SDL; i grilletti da 0 a 1. Sono i valori grezzi: uno stick fermo non è mai a zero esatto, e la zona morta la toglie [game](game.md).
- Quando la finestra perde il focus i gamepad risultano fermi, come la tastiera. Al ritorno gli assi riprendono subito la posizione vera; un pulsante tenuto premuto nel frattempo conta di nuovo solo quando lo si ripreme.
- Uno scollegamento rilascia tutto ciò che quel gamepad teneva premuto.
- Se SDL non riesce ad avviare i gamepad c'è solo un avviso nel log, e il programma va avanti con tastiera e mouse. Cercarli costa circa 33 ms, una volta sola, in `Platform::create` (Ryzen 3 5300U).
- Il database che riconosce i modelli è quello di SDL3. Un joystick che SDL non conosce come gamepad si ignora.

### Lanciare un programma

```cpp
#include "kay/platform/Process.h"

const std::vector<std::string> arguments = {"/usr/bin/cmake", "--build", "build/debug", "--target", "kay-shaders"};
std::optional<Process> build = Process::start(arguments);
// a ogni giro del ciclo dei frame:
if (build && build->poll())
{
    if (build->exitCode() != 0)
    {
        kay::logError("Build fallita:\n{}", build->output());
    }
    build.reset();
}
```

- `start` lancia il programma `arguments[0]` con gli altri argomenti, nella cartella di lavoro corrente. Dagli un percorso assoluto: se un nome senza cartella venga cercato nel `PATH` dipende dal sistema. Se il programma non parte, per esempio perché non esiste, il motivo finisce nel log e il risultato è `nullopt`.
- `poll()` raccoglie l'output scritto fin lì e dice se il programma è finito, senza aspettare. Chiamala spesso mentre il programma gira, per esempio una volta per frame: un programma il cui output nessuno legge si ferma quando la pipe tra i due è piena (64 KiB su Linux). Quando restituisce `true`, `output()` contiene tutto e `exitCode()` è definitivo.
- `wait()` aspetta la fine, raccogliendo l'output: blocca il chiamante, quindi è per test e strumenti, non per il ciclo dei frame.
- `output()` contiene l'uscita normale e gli errori del programma insieme, nell'ordine in cui arrivano; l'ingresso del programma è vuoto. Si tengono al massimo `Process::kMaxOutputBytes` (4 MiB): il resto si legge e si scarta, e l'output finisce con la nota `[output truncated]`.
- `exitCode()`: 0 di solito vuol dire successo. Su Linux un programma terminato da un segnale dà meno il numero del segnale.
- Distruggere un `Process` che gira ancora gli chiede di terminare e lo aspetta; dopo `Process::kStopTimeoutSeconds` (2 s) lo termina d'autorità. Un `Process` spostato altrove resta vuoto: si può solo distruggere o assegnare.
- Non serve una `Platform`: `Process` usa l'API dei processi di SDL3, che funziona anche prima di `SDL_Init`, su Linux come su Windows.

### Sapere quando un file cambia

```cpp
#include "kay/platform/FileWatcher.h"

std::optional<kay::platform::FileWatcher> watcher = kay::platform::FileWatcher::create(cartella);

// a ogni giro del ciclo:
for (const std::filesystem::path& file : watcher->update())
{
    // un percorso dentro la cartella, come "textures/checker.png"
}
```

- Serve durante lo sviluppo: la sandbox lo usa per [ricaricare i contenuti](sandbox.md#la-ricarica-dei-contenuti). Osserva la cartella e tutte quelle che contiene, anche quelle create dopo.
- `update()` non aspetta mai. Dà insieme tutto ciò che è cambiato, ogni percorso una volta sola, quando non cambia più nulla da 200 ms (`kQuietMilliseconds`): un salvataggio è spesso più di un evento, perché molti editor scrivono un file nuovo e poi gli danno il nome di quello vecchio. Se qualcosa non smette mai di cambiare, lo dà comunque dopo 2 s (`kLongestMilliseconds`).
- Dice che un file è cambiato, non come: creato, scritto, rinominato (con tutti e due i nomi) o cancellato. Una cartella che compare porta anche i file che contiene; una che sparisce, solo se stessa.
- I nomi che cominciano con un punto non contano, e nemmeno ciò che c'è dentro quelle cartelle: così `content/.cooked/`, che `kay-cook` riscrive, non fa partire un altro giro. Le cartelle che sono collegamenti non si seguono.
- Il percorso `"."` vuol dire che è cambiato troppo tutto insieme per dire cosa: chi legge ricontrolla tutto.
- `create` dà `nullopt`, con il motivo nel log, se la cartella non si può osservare. Su Linux usa inotify; sugli altri sistemi dà sempre `nullopt`, finché non arriva il port.

### Scegliere un file

```cpp
#include "kay/platform/FileDialog.h"

kay::platform::FileDialog dialog;
kay::platform::FileDialogDesc desc;
desc.kind = kay::platform::FileDialogKind::Open; // o Save
desc.filterName = "Levels";
desc.filterExtension = "level.json";
desc.location = cartella; // o un file, da cui prende anche il nome
dialog.show(*window, desc);

// a ogni giro del ciclo, dopo Platform::pumpEvents:
if (const std::optional<kay::platform::FileDialogResult> result = dialog.takeResult())
{
    // result->path: vuoto se l'utente ha rinunciato
}
```

- Il programma continua a disegnare mentre la finestra è aperta: la risposta arriva con `takeResult`, una volta sola. Fino ad allora `isOpen` è vero e non se ne apre un'altra.
- Con `failed` la finestra non si è potuta mostrare: il motivo è nel log. Su Linux serve il portale del desktop (`xdg-desktop-portal`, che GNOME e KDE hanno) oppure il programma `zenity`.
- Il filtro è un aiuto: l'utente può scegliere un file con un altro nome, e chi lo riceve controlla.
- Con `Save` il sistema chiede conferma se il file c'è già; non aggiunge l'estensione, che è compito di chi scrive.
- Chi distrugge il `FileDialog` mentre la finestra è aperta perde la risposta, e nient'altro.

## Regole

- Una sola `Platform` per processo, creata prima di ogni finestra e distrutta dopo l'ultima. Dichiarala per prima: le variabili locali si distruggono in ordine inverso.
- Tutto si chiama dal thread principale, come richiede SDL.
- Un device Vulkan creato su una finestra va distrutto prima di essa: dichiara il `rhi::Device` dopo la `Window`.
- `pumpEvents` gestisce una sola finestra.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Giroscopio, touchpad e luci dei gamepad | Quando servono | SDL3 li offre già |
| Più giocatori con un gamepad ciascuno | Non pianificato | `Input` li tiene separati, ma si leggono insieme |
| Appunti del sistema | Quando servono | ImGui oggi copia e incolla solo al suo interno; con SDL bastano `SDL_GetClipboardText` e `SDL_SetClipboardText` |
| Composizione del testo (IME) | Non pianificato | Il testo composto arriva già in `text()`, ma senza mostrare la composizione in corso, che serve per esempio al giapponese |
| Più finestre | Non pianificato | `pumpEvents` lavora con una finestra |
| Schermo intero | Non pianificato | |
| Windows | Port | Non ancora provato; potrebbe servire `SDL_SetMainReady()`. `FileWatcher` va scritto, con `ReadDirectoryChangesW` |
| Ingresso, ambiente e cartella di lavoro di un `Process` | Quando servono | SDL3 li offre già (`SDL_PROP_PROCESS_CREATE_*`): oggi l'ingresso è vuoto, e ambiente e cartella sono quelli dell'engine |
