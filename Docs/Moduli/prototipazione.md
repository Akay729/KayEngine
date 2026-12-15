# Prototipazione

> **Stato: assente e non pianificato.** Non esiste uno strato che permetta di provare un'idea di gioco in poche righe: oggi bisogna usare direttamente i moduli dell'engine, come fa la [sandbox](sandbox.md).

## Cosa dovrà fare

Offrire uno strato sopra l'engine per costruire prototipi in fretta, senza conoscere Vulkan o il render graph:

- **Scheletro dell'applicazione:** crea piattaforma, finestra e device, gestisce il ciclo, il ridimensionamento e la riduzione a icona. Il prototipo scrive solo cosa fare all'avvio, a ogni aggiornamento (con il tempo trascorso) e alla chiusura.
- **Forme pronte:** cubo, sfera e piano con un materiale semplice, senza bisogno di file glTF.
- **Camera libera pronta**, da muovere con mouse e tastiera.
- **Disegno di debug:** linee, box, sfere e frecce visibili per un frame, per vedere posizioni, raggi e volumi.
- **Parametri modificabili a schermo**, con l'interfaccia di debug, che c'è da M3.
- **Iterazione veloce:** ricaricare i contenuti senza riavviare, come già si fa con gli shader (F5); più avanti, forse, anche la logica di gioco.

## Cosa c'è già

Nessuno strato dedicato, ma alcuni pezzi si usano già:

- la [sandbox](sandbox.md), con il suo programma minimo, da copiare come punto di partenza;
- `Input`, per tastiera e mouse ([platform](platform.md));
- `Stopwatch` per il tempo trascorso, il log e `HandlePool` per gli oggetti ([core](core.md));
- la camera libera di `scene` e il suo movimento ([scene](scene.md));
- Dear ImGui e il pannello di debug, per mostrare e cambiare valori mentre il programma gira ([render](render.md#imgui));
- il disegno di debug, da M6.2: linee, box, sfere, coni, frecce, frustum ed etichette, per un frame o per qualche secondo ([render](render.md#il-disegno-di-debug));
- la ricarica degli shader con F5 ([sandbox](sandbox.md#ricompilare-gli-shader-f5)), che si ottiene con `rhi::Device::reloadShaders` e `platform::Process`.

## Da decidere

- Se farlo, e in quale release. Le basi utili ci sono già: la camera di M2, l'interfaccia di debug e la ricarica degli shader di M3. Il disegno di debug c'è da M6.2; il piano in [TODO.md](../../TODO.md) aggiunge il modulo `game`, con il passo fisso e l'input ad azioni (M10).
- Il suo posto nella tabella dei moduli: starebbe sopra `render` e `scene`, come la sandbox.
- Il linguaggio della logica di gioco: solo C++, C++ ricaricato a programma avviato, oppure un linguaggio di scripting. Le ultime due strade aggiungono dipendenze o complessità.
