# Fisica

> **Stato: assente.** Non c'è ancora codice. Arriva nella v0.2, con la tappa M10 e la libreria Jolt Physics, che va ancora approvata.

| | |
| --- | --- |
| Libreria prevista | Jolt Physics |
| Modulo | `physics`, previsto in M10.4: userà `core`, `math` e `assets` |

## Cosa dovrà fare

- **Collisioni con la stanza:** pareti, pavimenti e oggetti fissi come corpi statici.
- **Controller del personaggio:** muoversi nelle stanze, salire gradini e pendenze, non attraversare i muri.
- **Raggi e volumi:** linea di vista, interazione con gli oggetti, zone che fanno scattare eventi.
- **Corpi rigidi:** oggetti che cadono, si spingono e si urtano.

## Cosa c'è già

Niente che urti o cada. La camera si muove libera, senza collisioni. Il ciclo che farà avanzare la fisica c'è già: il passo fisso di [game](game.md), con `Motion`, il componente in cui i corpi scriveranno la loro posa.

## Quando arriva

Nella v0.2, con la tappa M10, divisa in quattro sotto-tappe nel piano ([TODO.md](../../TODO.md)):

- M10.1, fatta: ECS, con la scena che diventa un mondo di entità;
- M10.2, fatta: passo fisso, con il movimento disegnato tra un passo e l'altro ([game](game.md));
- M10.3: input ad azioni e gamepad;
- M10.4: mondo, corpi statici e query (Jolt si chiede al progetto prima di cominciare);
- M10.5: personaggio in prima e in terza persona, oggetti dinamici.

Il job system arriva prima, in M7, e distribuirà il calcolo della fisica su più thread.

Dopo la v0.2, nella proposta del piano: trigger e interazioni in M20.2, collisione della camera in M21.1, occlusione del suono con i raycast in M23.2, ragdoll e oggetti da lanciare in M27.3 (v0.6), insieme all'animazione.

## Da decidere

- Da dove vengono le forme di collisione, prima di M10. Il piano raccomanda che il cooker le ricavi dalle mesh del glTF, semplificate, e che una mesh di Blender chiamata `<mesh>.collision` le sostituisca; forme semplici messe nell'editor si aggiungeranno con l'editor.
