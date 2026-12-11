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

Niente. Due strumenti arriveranno prima, dentro il programma stesso:

- in M3, l'interfaccia di debug con ImGui, con i tempi di ogni pass e i parametri modificabili;
- in M4, l'ispezione a schermo di ogni target del G-buffer.

## Da decidere

- Se l'editor sarà un programma separato o una modalità del gioco.
- In quale release arriva. Il baker della v0.3 ha bisogno almeno di poterlo avviare e di mostrarne l'anteprima.
