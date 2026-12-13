# scene

> **Stato: assente.** Non c'è ancora codice. Arriva in M4, insieme al caricamento della stanza.

| | |
| --- | --- |
| Target CMake | `kay::scene` (previsto) |
| Dipende da | `core` |

## Cosa dovrà fare

Descrivere il mondo del gioco:

- **Trasformazioni:** posizione, rotazione e scala di ogni oggetto, con la gerarchia dei nodi.
- **Istanze:** una mesh con un materiale in un punto del mondo.
- **Luci:** puntiformi e spot, con l'intensità in unità fisiche (lumen e candele).
- **Camera:** fisica, con l'esposizione in EV100.

A ogni frame il programma copia da `scene` ciò che serve in una struttura semplice, `RenderView` (camera, istanze, luci), e la passa a [render](render.md), che non conosce `scene`. Così il renderer si può provare da solo, e in futuro potrà girare su un altro thread.

Gli oggetti stanno in semplici array con handle (vedi `HandlePool` in [core](core.md)): niente ECS, perché una scena al chiuso non ne ha bisogno.

Convenzioni: sistema destrorso, Y verso l'alto, 1 unità = 1 metro.

## Cosa c'è già

`HandlePool` di [core](core.md), la base per gli array di oggetti.

## Quando arriva

| Tappa | Contenuto |
| --- | --- |
| M2 (sotto-tappa M2.4) | Il modulo nasce in anticipo con la sola `Camera` e il movimento libero, per esplorare il cubo. Deciso il 13 dicembre 2026 |
| M4 | Il modulo, con la stanza caricata da glTF |
| v0.2 | Portali e celle: le stanze che non si vedono vengono scartate prima del rendering |
