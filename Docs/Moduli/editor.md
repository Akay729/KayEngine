# editor

> **Stato: parziale.** `kay-editor` apre un livello, lo mostra come lo disegna il gioco, ci si muove dentro e lo salva (M13.1). Oggetti e luci si scelgono con un clic e si spostano con i gizmo (M13.2), si aggiungono, si cancellano e si cambiano nell'ispettore, e ogni modifica si annulla (M13.3). Play fa giocare il livello nella vista 3D, e Stop riporta a modificarlo (M13.4). Una finestra calcola le lightmap e le mostra (M14.4). È l'editor minimo di M13 ([TODO.md](../../TODO.md)). L'editor completo, con prefab, celle e browser degli asset, è proposto per la v0.6 (M29).

| | |
| --- | --- |
| Programma | `build/<preset>/bin/kay-editor`, in `tools/editor/` |
| Si compila con | `KAY_BUILD_EDITOR` (acceso di default; vuole anche la sandbox, di cui usa i contenuti) |
| Dipende da | tutti i moduli dell'engine; il gioco non lo collega mai. Lancia `kay-cook` e [`kay-bake`](bake.md), quelli della stessa build |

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
| `--play` | comincia subito a giocare, come il pulsante Play |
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
| Lightmaps | [calcola le lightmap](#calcolare-le-lightmap) del livello, e sceglie come guardarle |
| KayEngine | il [pannello di debug](render.md#il-pannello) del gioco: tempi di ogni pass, ultimi frame, memoria, impostazioni; in fondo i numeri del livello e il posto della camera. La [risoluzione dinamica](render.md#la-risoluzione-dinamica) qui parte spenta, perché nell'editor si guardano i dettagli |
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
| Ctrl+P | gioca, o smette; anche mentre si gioca |
| Ctrl+Shift+P | ferma il tempo del gioco, e lo fa ripartire |

I tasti della camera e di chi gioca sono in `content/input/editor.json`, con il formato di quelli del gioco ([game](game.md)). Un gamepad muove la camera anche senza tenere premuto niente.

### Spostare le cose

Il gizmo sta sul nodo scelto per ultimo: si trascina una freccia per andare lungo un asse, un quadratino per muoversi su un piano, il centro per seguire il puntatore.

- **Assi:** il pulsante World/Local della barra passa dagli assi del mondo a quelli del nodo. La scala va sempre lungo quelli del nodo.
- **Passi:** con Snap acceso il movimento va a scatti, grandi quanto dice la casella accanto, una per strumento. Ctrl tenuto premuto durante il movimento fa il contrario di Snap.
- **Più nodi insieme** si muovono come un blocco solo, attorno al gizmo. Un figlio scelto insieme al suo genitore si muove una volta sola.
- **Dove sta il gizmo:** sull'origine del nodo. Se l'origine è lontana dalla sua mesh, il gizmo sta al centro della mesh: nella stanza di prova succede a 25 nodi su 74, che hanno tutti l'origine nel centro del mondo.

Luci e nodi vuoti non hanno niente da mostrare, quindi la vista ci mette un segno: una sfera con la direzione della luce, o tre assi. Si cliccano come il resto, e `Window > Markers` li nasconde. Ciò che è scelto ha un box attorno, che le superfici davanti nascondono. `Window > Light probes` mostra invece le [sonde di luce](game.md#la-luce-di-un-livello) dell'ultimo calcolo, come sfere bianche; `Window > Reflection probes` le [sonde di riflessione](scene.md#i-riflessi), come sfere a specchio con la loro scatola.

Assi, passi e segni restano da un avvio all'altro.

### Aggiungere e cambiare le cose

Il menu Add mette nel livello, due metri davanti alla camera, un nodo vuoto, una luce o una mesh. Le mesh sono quelle di tutti i modelli che `kay-cook` ha fatto, con una riga per cercarle; il modello entra da solo nell'elenco del livello. "Start of the player" mette il punto di partenza dove si trova la camera, e "Reflection probe" una [sonda di riflessione](scene.md#i-riflessi): poi si allarga la sua scatola, che si vede quando è scelta, fino ai muri della stanza. Si vede nei riflessi dopo il prossimo [calcolo](#calcolare-le-lightmap).

L'ispettore nasce dalla [descrizione dei tipi](core.md#descrivere-un-tipo): nomi, intervalli, unità e spiegazioni sono quelli scritti nel codice, e un campo nuovo di `LevelNode` ci arriva da solo.

- Un valore si trascina, o si scrive dopo un Ctrl+clic. Resta sempre nel suo intervallo.
- Le rotazioni sono in gradi.
- Con più nodi scelti si cambia solo l'ultimo; il gizmo invece li muove tutti.

Ogni modifica è un passo che si annulla. Trascinare un valore, o scriverlo, è un passo solo; lo è anche ogni movimento del gizmo. I passi non hanno un numero massimo, ma insieme occupano al più 64 MiB: oltre, si dimenticano i più vecchi.

Un asterisco nel titolo dice che c'è qualcosa da salvare, e sparisce anche annullando fino a com'era il file. Chi chiude, o apre un altro livello, trova una domanda: salvare, non salvare, restare.

### Giocare il livello

Play, in mezzo alla barra dei menu, fa partire il gioco nella vista 3D: si cammina con il [personaggio](game.md#il-personaggio) del gioco, in prima persona. W A S D, Shift per correre, Spazio per saltare, C per accovacciarsi, il mouse per guardare.

- **Il mouse** è del gioco fino a Esc, che lo ridà alle finestre; intanto il gioco continua, e un clic nella vista lo riprende.
- **Si parte** dal punto di partenza del livello, o da dove si trova la camera: lo si sceglie nel menu Play, e resta da un avvio all'altro. Senza un punto di partenza vale il posto in cui la camera comincia.
- **Dove non si può stare in piedi**, per esempio senza un pavimento, il gioco gira lo stesso e la camera vola come nell'editor.
- **Stop** butta via il gioco: il livello, la sua selezione e la camera sono com'erano.
- **Si gioca una copia.** Ciò che si cambia intanto nell'ispettore è del livello, e si vede al prossimo Play.
- Le celle che nessun portale mostra non si disegnano, come nel gioco. Modificando si disegnano tutte.
- Gli oggetti con una massa cominciano addormentati, come nel gioco: uno lasciato a mezz'aria cade solo quando qualcosa lo tocca.

Sul Ryzen 3 5300U, in `release`, il gioco comincia in circa 2 ms, fino a 7 la prima volta, sia nella stanza sia nel livello di prova, che ha 939 nodi. Poi ogni frame costa di CPU, fisica compresa, 0,13 ms da fermi e 0,31 camminando nella stanza, 0,15 e 0,19 nel livello di prova.

### Calcolare le lightmap

La finestra "Lightmaps" calcola la luce che rimbalza tra gli oggetti fermi del livello, mentre si continua a lavorare.

1. Si sceglie la qualità: resta da un avvio all'altro.
2. "Bake" salva il livello, se serve, e comincia; una barra dice a che punto è.
3. Quando ha finito, la luce nuova è nella vista 3D. Se qualcuno sta giocando, arriva dopo Stop.

| Qualità | Campioni per texel | Per cosa | Nella stanza, sulla Radeon del Ryzen 3 5300U |
| --- | --- | --- | --- |
| Preview | 16 | vedere dove va la luce; ci sono macchie | meno di un minuto |
| Medium | 256 | quasi a posto: qualche alone sulle superfici strette | circa 4 minuti (stima) |
| Final | 1.024 | il gioco | circa un quarto d'ora (stima) |

- **"Cancel" ferma tutto subito**, e restano le lightmap di prima. Anche chiudere l'editor ferma il calcolo.
- **Ogni calcolo prende il posto di quello prima:** un'anteprima sostituisce anche il risultato finale.
- **"Show"** mostra il livello, la luce delle lightmap da sola, o i loro texel. "In the 3D view" le spegne, per fare un confronto.
- **Un oggetto spostato** tiene la luce del posto di prima, finché non si ricalcola. Uno nuovo, o a cui si cambia la mesh, intanto sta senza.
- **Cosa entra nel calcolo** si decide nell'ispettore: il modo di ogni luce (`bakeMode`), la densità di un oggetto, che a 0 lo esclude, e se ciò che emette conta. La densità di tutto il livello e la dimensione delle pagine si scrivono ancora nel [file](scene.md#le-lightmap-di-un-livello).
- **Il livello deve stare nella cartella dei contenuti**, dove `kay-cook` lo trova.
- **Serve una GPU con le ray query.** Su una AMD che non ha l'hardware per i raggi si lancia l'editor così: `RADV_EXPERIMENTAL=emulate_rt ./build/release/bin/kay-editor`. Senza, la finestra dice che cosa manca.

Il calcolo lo fanno `kay-cook` e `kay-bake`, lanciati come programmi a parte: un problema della GPU là non fa perdere ciò che qui non è ancora salvato. `kay-bake` lavora a passi di 25 ms, per lasciare la GPU alla vista 3D. Sulla Radeon, con la stanza in una finestra 1600×900, un frame passa in media da 7 a 13 ms, con punte di 31; il calcolo dura un quinto di più che da riga di comando.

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
| `PlaySession` | il livello mentre si gioca: una `scene::Scene` e un `physics::PhysicsWorld` suoi, fatti da una copia del livello, in cui girano i sistemi di [game](game.md) |
| `ModelLibrary` | i modelli cotti che il livello usa, interi e sulla GPU |
| `LightmapLibrary` | le lightmap cotte del livello sulla GPU, e quali oggetti le hanno ancora |
| `LevelBake`, `BakePanel` | i programmi che calcolano le lightmap, uno dopo l'altro, e la finestra che li comanda |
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
- Chi cambia un glTF mentre l'editor è aperto deve rifare i file cotti e riaprire il livello.
- Un solo livello aperto alla volta, e una sola vista.
- Non si modificano i materiali, che restano del glTF: ognuno avrà un file suo, con il suo GUID. È deciso dal 1º gennaio 2027, e resta da fare.
- Non si modificano celle, portali e impostazioni del livello, comprese quelle delle lightmap. Le prime due restano quelle che arrivano dal glTF, le altre si scrivono nel file.
- Le lightmap si calcolano con il cielo nero e le superfici luminose come dicono i materiali: altri valori si danno solo a [`kay-bake`](bake.md#calcolare-un-livello) da riga di comando.
- Nell'editor si gioca in prima persona e senza suoni; la terza persona e i suoni sono nella sandbox, con `--level`.
- L'ispettore cambia un nodo alla volta.
- Un modello resta nell'elenco del livello anche quando se ne cancella l'ultima mesh.
- Provato solo su Linux.
