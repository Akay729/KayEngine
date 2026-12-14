# editor

> **Stato: assente.** Non c'è ancora codice e nessuna release lo prevede con una data: arriva dopo la v0.1.

| | |
| --- | --- |
| Dipende da | tutti i moduli |

## Cosa dovrà fare

Dare gli strumenti per costruire i livelli:

- posizionare oggetti, luci e sonde nella scena;
- creare portali e celle, che dividono il livello in stanze;
- lanciare il [baker](bake.md) e vederne l'anteprima mentre lavora;
- regolare materiali ed esposizione guardando il risultato.

## Cosa c'è già

Nessun editor, ma dentro il programma ci sono già strumenti che un editor potrà riusare:

- da M3, il pannello di debug con Dear ImGui ([render](render.md#impostazioni-e-pannello-di-debug)), con i tempi di ogni pass e le impostazioni che cambiano mentre il programma gira;
- da M3.6, la ricompilazione degli shader senza riavviare: `rhi::Device::reloadShaders` ricostruisce le pipeline cambiate, e `platform::Process` lancia un programma esterno, come la build, senza fermare i frame (F5 nella [sandbox](sandbox.md#ricompilare-gli-shader-f5)).

In M4 arriverà l'ispezione a schermo di ogni target del G-buffer.

## Da decidere

- Se l'editor sarà un programma separato o una modalità del gioco.
- In quale release arriva. Il baker della v0.3 ha bisogno almeno di poterlo avviare e di mostrarne l'anteprima.
