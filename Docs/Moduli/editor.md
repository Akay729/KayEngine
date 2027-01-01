# editor

> **Stato: parziale.** `kay-editor` apre un livello, lo mostra come lo disegna il gioco, ci si muove dentro e lo salva (M13.1). Selezione e gizmo (M13.2), annulla, ripeti e ispettore (M13.3) e "gioca nell'editor" (M13.4) arrivano nelle prossime sotto-tappe di M13 ([TODO.md](../../TODO.md)). L'editor completo, con prefab, celle e browser degli asset, è proposto per la v0.6 (M29).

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
| Viewport | la vista 3D, disegnata dallo stesso [`Renderer`](render.md#il-frame-standard) del gioco in un'immagine grande quanto la finestra |
| Outliner | i nodi del livello ad albero, con il loro tipo; la riga in alto cerca un nome, e allora i nodi trovati stanno uno sotto l'altro |
| Inspector | il nodo scelto: per ora vuota, si riempie in M13.3 |
| KayEngine | il [pannello di debug](render.md#il-pannello) del gioco: tempi di ogni pass, ultimi frame, memoria, impostazioni; in fondo i numeri del livello e il posto della camera |
| Console | il log e le [variabili](render.md#la-console) |

Si spostano e si agganciano trascinando il loro titolo. I posti restano da un avvio all'altro in `user:/editor.ini`, che è di ImGui; `Window > Default layout` rimette quelli di partenza. Le altre preferenze stanno in `user:/editor.json`.

### I comandi

| Comando | Cosa fa |
| --- | --- |
| Tasto destro tenuto nel Viewport | gira la camera; intanto W A S D la muovono, Q ed E la abbassano e la alzano, Shift va più veloce |
| Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S | livello nuovo, apri, salva, salva con nome |
| Ctrl+Q | esce |

I tasti della camera sono in `content/input/editor.json`, con il formato di quelli del gioco ([game](game.md)). Un gamepad muove la camera anche senza tenere premuto niente.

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
| `EditorDocument` | il livello che si modifica, `scene::Level`, e il suo file |
| `LevelScene` | la `scene::Scene` che lo mostra: segue il documento, aggiornando ciò che è cambiato o rifacendosi da capo quando cambiano nodi, mesh o stanze |
| `ModelLibrary` | i modelli cotti che il livello usa, interi e sulla GPU |
| `ViewportPanel` | l'immagine della vista 3D, che si rifà quando la finestra cambia dimensione |
| `OutlinerPanel` | l'albero dei nodi: disegna solo le righe in vista |
| `EditorPreferences` | ciò che l'editor ricorda di chi lo usa |
| `Editor` | li mette insieme: menu, finestre, camera, frame |

Conta il documento: la scena si costruisce da lui e non il contrario, quindi salvare non dipende da ciò che succede nella vista. L'editor non conosce Vulkan né SDL: usa le stesse API di chi fa un gioco.

`Editor` non ha né la finestra né il ciclo, che sono di `main.cpp`: i test (`tests/editor/`) lo fanno girare in una finestra che non si vede, con tasti e clic simulati.

## Cosa manca

- Le mesh di un livello si caricano tutte prima del primo frame: la stanza di prova ferma il programma per un attimo.
- Chi cambia un glTF mentre l'editor è aperto deve riaprire il livello.
- Un solo livello aperto alla volta, e una sola vista.
- Non si modificano materiali, celle e portali: le celle restano quelle che arrivano dal glTF.
- Provato solo su Linux.
