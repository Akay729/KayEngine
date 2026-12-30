# editor

> **Stato: assente.** Non c'è ancora codice. L'editor minimo arriva nella v0.3: reflection e formato dei livelli in M12, il programma `kay-editor` in M13 (piano in [TODO.md](../../TODO.md)). L'editor completo, con prefab, celle e browser degli asset, è proposto per la v0.6 (M29).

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

Da M4.4 il pannello mostra a schermo ogni target del G-buffer, e da M6.2 c'è il disegno di debug. Da M7.5 una [console](render.md#la-console) legge e cambia le variabili dell'engine.

## Da decidere

- Se l'editor sarà un programma separato o una modalità del gioco. Il documento sui sottosistemi consiglia un programma separato che contiene il gioco, con "gioca nell'editor"; da decidere prima della v0.3.
- Come l'ispettore legge le proprietà degli oggetti (reflection): il documento consiglia delle macro; da decidere prima della v0.3.
- Il baker della v0.3 ha bisogno almeno di poter avviare l'editor e di mostrarne l'anteprima: per questo l'editor minimo viene prima del baker.
