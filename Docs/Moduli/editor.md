# editor

> **Stato: parziale.** `kay-editor` apre un livello, lo mostra come lo disegna il gioco, ci si muove dentro e lo salva (M13.1). Oggetti e luci si scelgono con un clic e si spostano con i gizmo (M13.2), si aggiungono, si cancellano e si cambiano nell'ispettore, e ogni modifica si annulla (M13.3). "Gioca nell'editor" (M13.4) arriva nella prossima sotto-tappa di M13 ([TODO.md](../../TODO.md)). L'editor completo, con prefab, celle e browser degli asset, è proposto per la v0.6 (M29).

| | |
| --- | --- |
| Programma | `build/<preset>/bin/kay-editor`, in `tools/editor/` |
| Si compila con | `KAY_BUILD_EDITOR` (acceso di default; vuole anche la sandbox, di cui usa i contenuti) |
| Dipende da | tutti i moduli dell'engine; il gioco non lo collega mai |

## A cosa serve

A costruire i [livelli](scene.md): i file `content/levels/<nome>.level.json`, che dicono quali mesh di quali glTF stanno dove, con le luci, le stanze e le impostazioni del posto. Mesh e materiali si fanno altrove, e arrivano dai glTF; l'editor li colloca.

È un programma a parte, e non una modalità del gioco (decisione D17): così nel gioco non entra niente di ciò che serve a modificarlo.

## Come si usa

```sh
cmake --build --preset release
./build/release/bin/kay-editor --level room    # content/levels/room.level.json
./build/release/bin/kay-editor                 # il livello aperto l'ultima volta, o uno vuoto
```

| Opzione | Cosa fa |
| --- | --- |
| `--level NOME\|FILE` | apre un livello: per nome, tra quelli di `levels/`, o per percorso. Esce con codice 1 se non si legge |
| `--content CARTELLA` | la cartella dei contenuti, con dentro `.cooked/`, ciò che `kay-cook` ne ha fatto; senza, quella del repository |
| `--window LARGHEZZAxALTEZZA` | la dimensione della finestra, 1600x900 se non si dice altro |
| `--frames N` | esce dopo N frame, senza leggere né scrivere le preferenze |
| `--capture FILE` | con `--frames`: l'ultimo frame, finestre comprese, in un PPM |
| `--set NOME=VALORE` | una variabile dell'engine, come nella [console](render.md#la-console); si ripete |

Esce con codice 1 anche quando la validation o il loader Vulkan hanno segnalato qualcosa, come la sandbox.

### Le finestre

| Finestra | Cosa mostra |
| --- | --- |
| Viewport | la vista 3D, disegnata dallo stesso [`Renderer`](render.md#il-frame-standard) del gioco in un'immagine grande quanto la finestra; in alto a sinistra gli strumenti |
| Outliner | i nodi del livello ad albero, con il loro tipo; un clic li sceglie, e chi si sceglie nella vista si vede anche qui. Trascinando un nodo su un altro lo si fa suo figlio, e nel vuoto lo si stacca: resta dov'è nel mondo. La riga in alto cerca un nome, e allora i nodi trovati stanno uno sotto l'altro |
| Inspector | i campi del nodo scelto per ultimo: nome, posa, mesh, luce, massa, punto di partenza |
| KayEngine | il [pannello di debug](render.md#il-pannello) del gioco: tempi di ogni pass, ultimi frame, memoria, impostazioni; in fondo i numeri del livello e il posto della camera |
| Console | il log e le [variabili](render.md#la-console) |

Si spostano e si agganciano trascinando il loro titolo. I posti restano da un avvio all'altro in `user:/editor.ini`, che è di ImGui; `Window > Default layout` rimette quelli di partenza. Le altre preferenze stanno in `user:/editor.json`.

### I comandi

| Comando | Cosa fa |
| --- | --- |
| Tasto destro tenuto nel Viewport | gira la camera; intanto W A S D la muovono, Q ed E la abbassano e la alzano, Shift va più veloce |
| Clic nel Viewport | sceglie ciò che si vede lì; nel vuoto non sceglie niente. Con Ctrl aggiunge a ciò che è scelto, o toglie |
| Clic nell'Outliner | sceglie il nodo; con Ctrl aggiunge o toglie, con Shift prende anche tutti quelli in mezzo |
| W, E, R | il gizmo sposta, ruota o scala |
| F | porta la camera davanti a ciò che è scelto |
| Esc | non sceglie niente |
| Ctrl+Z, Ctrl+Y | annulla, ripeti; il menu Edit dice che cosa |
| Ctrl+D, Canc | duplica o cancella ciò che è scelto, con tutto ciò che ha sotto |
| Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S | livello nuovo, apri, salva, salva con nome |
| Ctrl+Q | esce |

I tasti della camera sono in `content/input/editor.json`, con il formato di quelli del gioco ([game](game.md)). Un gamepad muove la camera anche senza tenere premuto niente.

### Spostare le cose

Il gizmo sta sul nodo scelto per ultimo: si trascina una freccia per andare lungo un asse, un quadratino per muoversi su un piano, il centro per seguire il puntatore.

- **Assi:** il pulsante World/Local della barra passa dagli assi del mondo a quelli del nodo. La scala va sempre lungo quelli del nodo.
- **Passi:** con Snap acceso il movimento va a scatti, grandi quanto dice la casella accanto, una per strumento. Ctrl tenuto premuto durante il movimento fa il contrario di Snap.
- **Più nodi insieme** si muovono come un blocco solo, attorno al gizmo. Un figlio scelto insieme al suo genitore si muove una volta sola.
- **Dove sta il gizmo:** sull'origine del nodo. Se l'origine è lontana dalla sua mesh, il gizmo sta al centro della mesh: nella stanza di prova succede a 25 nodi su 72, che hanno tutti l'origine nel centro del mondo.

Luci e nodi vuoti non hanno niente da mostrare, quindi la vista ci mette un segno: una sfera con la direzione della luce, o tre assi. Si cliccano come il resto, e `Window > Markers` li nasconde. Ciò che è scelto ha un box attorno, che le superfici davanti nascondono.

Assi, passi e segni restano da un avvio all'altro.

### Aggiungere e cambiare le cose

Il menu Add mette nel livello, due metri davanti alla camera, un nodo vuoto, una luce o una mesh. Le mesh sono quelle di tutti i modelli che `kay-cook` ha fatto, con una riga per cercarle; il modello entra da solo nell'elenco del livello. "Start of the player" mette il punto di partenza dove si trova la camera.

L'ispettore nasce dalla [descrizione dei tipi](core.md#descrivere-un-tipo): nomi, intervalli, unità e spiegazioni sono quelli scritti nel codice, e un campo nuovo di `LevelNode` ci arriva da solo.

- Un valore si trascina, o si scrive dopo un Ctrl+clic. Resta sempre nel suo intervallo.
- Le rotazioni sono in gradi.
- Con più nodi scelti si cambia solo l'ultimo; il gizmo invece li muove tutti.

Ogni modifica è un passo che si annulla. Trascinare un valore, o scriverlo, è un passo solo; lo è anche ogni movimento del gizmo. I passi non hanno un numero massimo, ma insieme occupano al più 64 MiB: oltre, si dimenticano i più vecchi.

Un asterisco nel titolo dice che c'è qualcosa da salvare, e sparisce anche annullando fino a com'era il file. Chi chiude, o apre un altro livello, trova una domanda: salvare, non salvare, restare.

### Aprire e salvare

- I dialoghi sono quelli del sistema ([platform](platform.md#scegliere-un-file)): su Linux il portale del desktop, o `zenity`.
- Un livello aperto e salvato senza cambiare niente è lo stesso file, byte per byte.
- Il file si scrive tutto in una volta: se qualcosa va storto resta quello di prima.
- L'editor scrive il sorgente, in JSON. Il gioco legge ciò che `kay-cook` ne fa: dopo aver salvato serve una build, o `./build/release/bin/kay-cook content`.
- Le mesh arrivano dai file cotti. Un livello i cui modelli non sono stati cotti si apre lo stesso, senza di loro e con un avviso, e si salva com'era.
- Le variabili dell'engine scritte nel livello valgono mentre è aperto: quando se ne apre un altro tornano come prima.

## Com'è fatto

| File | Compito |
| --- | --- |
| `EditorDocument` | il livello che si modifica, `scene::Level`, il suo file e i suoi passi |
| `EditorCommand`, `CommandHistory` | un passo, cioè i nodi e i modelli com'erano e come sono, e la pila dei passi |
| `LevelEdits` | le modifiche al documento: aggiungere, cancellare, duplicare, cambiare genitore |
| `LevelScene` | la `scene::Scene` che lo mostra: segue il documento, aggiornando ciò che è cambiato o rifacendosi da capo quando cambiano nodi, mesh o stanze |
| `ModelLibrary` | i modelli cotti che il livello usa, interi e sulla GPU |
| `ViewportPanel` | l'immagine della vista 3D, che si rifà quando la finestra cambia dimensione |
| `Selection` | i nodi scelti, e quello scelto per ultimo |
| `NodeMove` | sposta i nodi scelti come un blocco, e ridà a ciascuno la sua posa rispetto al genitore |
| `Gizmo` | ImGuizmo, l'unico file che la conosce |
| `Markers` | i segni di luci e nodi vuoti, e il raggio che li trova |
| `ViewportTools` | la barra, i tasti e i clic della vista; il `Renderer` dice [che cosa c'è sotto il puntatore](render.md#scegliere-con-il-puntatore) |
| `OutlinerPanel` | l'albero dei nodi: disegna solo le righe in vista |
| `InspectorPanel`, `PropertyGrid` | i campi del nodo scelto; il secondo fa i widget per qualunque tipo descritto |
| `MeshPicker` | l'elenco delle mesh che si possono mettere nel livello |
| `EditorPreferences` | ciò che l'editor ricorda di chi lo usa |
| `Editor` | li mette insieme: menu, finestre, camera, frame |

Conta il documento: la scena si costruisce da lui e non il contrario, quindi salvare non dipende da ciò che succede nella vista. L'editor non conosce Vulkan né SDL: usa le stesse API di chi fa un gioco.

`Editor` non ha né la finestra né il ciclo, che sono di `main.cpp`: i test (`tests/editor/`) lo fanno girare in una finestra che non si vede, con tasti e clic simulati.

## Cosa manca

- Le mesh di un livello si caricano tutte prima del primo frame: la stanza di prova ferma il programma per un attimo.
- Chi cambia un glTF mentre l'editor è aperto deve riaprire il livello.
- Un solo livello aperto alla volta, e una sola vista.
- Non si modificano i materiali, che restano del glTF: servirebbe un file loro, e quel formato non è ancora deciso.
- Non si modificano celle, portali e impostazioni del livello. Le prime due restano quelle che arrivano dal glTF, le ultime si scrivono nel file.
- L'ispettore cambia un nodo alla volta.
- Un modello resta nell'elenco del livello anche quando se ne cancella l'ultima mesh.
- Provato solo su Linux.
