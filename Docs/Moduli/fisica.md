# Fisica

> **Stato: assente.** Non c'è ancora codice. Arriva nella v0.2, con la libreria Jolt Physics.

| | |
| --- | --- |
| Libreria prevista | Jolt Physics |
| Modulo | Da definire: non è ancora nella tabella dei moduli |

## Cosa dovrà fare

- **Collisioni con la stanza:** pareti, pavimenti e oggetti fissi come corpi statici.
- **Controller del personaggio:** muoversi nelle stanze, salire gradini e pendenze, non attraversare i muri.
- **Raggi e volumi:** linea di vista, interazione con gli oggetti, zone che fanno scattare eventi.
- **Corpi rigidi:** oggetti che cadono, si spingono e si urtano.

## Cosa c'è già

Niente. Fino ad allora la camera di M2 si muove libera, senza collisioni.

## Quando arriva

Nella v0.2, insieme al job system, che permetterà di distribuire il calcolo della fisica su più thread.

## Da decidere

- Il nome del modulo e il suo posto nella tabella dei moduli.
- Da dove vengono le forme di collisione: dalle mesh del glTF, da forme semplici messe nell'editor, o da entrambe.
