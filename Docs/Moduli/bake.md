# bake

> **Stato: assente.** Non c'è ancora codice. Il baker arriva nella v0.3.

| | |
| --- | --- |
| Target CMake | `kay::bake` (previsto) |
| Dipende da | `render`, `scene` |
| Dove gira | Solo negli strumenti, mai nel gioco |

## Cosa dovrà fare

Precalcolare la luce della scena: il gioco ottiene un'illuminazione globale di qualità al costo di una lettura di texture.

- **Lightmap:** un path tracer su GPU, con un'anteprima che migliora man mano, calcola lightmap direzionali (armoniche sferiche L1) con luce indiretta, occlusione ambientale e luce diretta delle luci fisse.
- **Sonde di irradianza:** griglie o volumi di sonde (armoniche sferiche L2) che illuminano oggetti mobili e personaggi, senza far passare la luce attraverso i muri.
- **Sonde di riflessione:** cubemap HDR prefiltrate, con la correzione della parallasse su un box, perché al chiuso il riflesso deve corrispondere alla stanza.

Il ray tracing serve solo qui: il gioco non lo usa a runtime.

## Cosa c'è già

Niente. Il baker ha bisogno di [render](render.md), [scene](scene.md) e almeno di una parte dell'[editor](editor.md).

## Quando arriva

Nella v0.3, nel piano di [TODO.md](../../TODO.md): lightmap in M14 e sonde in M15, dopo la reflection e il formato dei livelli (M12) e l'editor minimo (M13), da cui il baker si lancia. Fino ad allora la luce ambientale è un ambiente uniforme, applicato dal pass di illuminazione di M5.
