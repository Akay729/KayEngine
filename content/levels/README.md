# Livelli di prova

I livelli che la sandbox apre con `--level`. Un livello è un file nostro, in JSON: dice dove stanno le mesh, le luci, le stanze e da dove si parte ([com'è fatto](../../Docs/Moduli/scene.md#il-livello)). Le mesh e i materiali restano nei file glTF di [`content/scenes/`](../scenes/README.md), che non stanno nel repository.

| Livello | Da quale scena | Contenuto |
| --- | --- | --- |
| `room.level.json` | `shapespark-example-room.glb`, da scaricare | 72 nodi: 64 oggetti e le 7 luci della stanza |
| `test.level.json` | `test-level.glb`, da generare | 939 nodi, 48 luci, 25 celle e 26 portali |

```sh
cmake -P content/scenes/download.cmake             # la stanza
python3 -I content/scenes/make_test_level.py       # il livello di prova
cmake --build --preset release                      # li cuoce
./build/release/bin/kay-sandbox --level room
./build/release/bin/kay-sandbox --level test
```

Se la scena di un livello non c'è, `kay-cook` lascia fuori il livello con un avviso, e la build riesce lo stesso.

## Cambiare un livello

- **Le luci** si cambiano dalla finestra "Scene" della sandbox, e "Save lights" le scrive qui. Gli altri campi si correggono a mano.
- **Ogni oggetto ha un `id`** che resta suo: chi ne aggiunge uno a mano prende un numero libero.
- **`git diff` mostra solo ciò che è cambiato**: salvare senza cambiare niente dà gli stessi byte.
- Il file `.meta` accanto contiene il GUID del livello: va nel repository insieme a lui, e non si copia.

## Rifare un livello dalla sua scena

I due livelli sono nati così, e con `--force` si rifanno. **Ciò che qualcuno ha cambiato nel livello si perde.**

```sh
./build/release/bin/kay-cook import-level content scenes/shapespark-example-room.glb levels/room.level.json --force
./build/release/bin/kay-cook import-level content scenes/test-level.glb levels/test.level.json --force
```

Serve dopo aver cambiato `make_test_level.py`: il livello non segue da solo le stanze nuove della scena.
