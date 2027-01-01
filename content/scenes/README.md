# Scene di prova

Le scene glTF che la sandbox carica con `--scene`, e le loro luci. I file delle scene non stanno nel repository. La stanza si scarica dalla fonte, il livello lo genera uno script:

```sh
cmake -P content/scenes/download.cmake             # shapespark-example-room.glb
python3 -I content/scenes/make_test_level.py       # test-level.glb
```

Il primo mette i file in questa cartella e ne controlla lo SHA256; un file già scaricato non si scarica di nuovo. La build successiva le cuoce con [`kay-cook`](../../Docs/Moduli/cook.md), in `content/.cooked/`, e la sandbox le trova per nome:

```sh
./build/release/bin/kay-sandbox --scene shapespark-example-room.glb
```

Accanto a ogni scena c'è il suo file `.meta`, che sta nel repository anche se la scena non ci sta: contiene il GUID dell'asset e come cuocerlo.

La stanza e il livello si aprono anche come [livelli](../levels/README.md) nel formato dell'engine, con `--level room` e `--level test`.

Le luci invece sono nostre e stanno nel repository. Ogni scena può avere accanto un file `<nome>.lights.gltf`, un glTF di sole luci: la sandbox lo carica con la scena, e le sue luci prendono il posto di quelle del file. Lo scrive il pulsante "Save lights" della finestra "Scene" della sandbox, in questa cartella ([scheda della sandbox](../../Docs/Moduli/sandbox.md#il-file-delle-luci)).

## Livello di prova

`test-level.glb`: un livello di fantascienza di più stanze, unite da corridoi. Serve alle celle e ai portali, alle molte luci e ai materiali trasparenti (M9), e poi alla fisica, all'audio e all'editor. È nostro, con la licenza del progetto (MIT), e lo script usa solo la libreria standard di Python 3.

| Opzione | Default | Effetto |
| --- | --- | --- |
| `--rooms N` | 12 | Quante stanze |
| `--lights N` | quelle delle stanze | Quante luci, almeno: oltre a quelle dei soffitti e dei corridoi, puntiformi colorate |
| `--seed N` | 1 | Un altro livello. Le stesse opzioni danno sempre lo stesso file, byte per byte |
| `--texture-size N` | 512 | Il lato delle texture, in pixel |
| `--plain` | | Un box al posto di ogni pezzo e niente texture: è il file dei test (`tests/scene/data/level.glb`) |
| `--output FILE` | in questa cartella | Dove scrivere |

| Contenuto, con i default | |
| --- | --- |
| Celle e portali | 25 celle (12 stanze e 13 corridoi) e 26 portali, dai nomi dei nodi ([convenzione](../../Docs/Moduli/import.md#celle-e-portali)) |
| Geometria | 891 oggetti da 19 mesh, 2902 triangoli in tutto |
| Materiali | 12: metalli, pannelli, un pavimento con la normal map, schermi e luci emissive in cd/m², un vetro `BLEND` |
| Luci | 48: spot nei soffitti, puntiformi nei corridoi |
| Dimensione | 0,8 MiB |

**Aggiungere un pezzo:** una funzione con `@piece` che restituisce una `Mesh`, fatta di pannelli, box e cilindri con il loro materiale; poi la si colloca in `Level.furnish` (gli oggetti nelle stanze) o in `Level.add_walls` (le pareti). Tutto è in metri, su una griglia di quadrati da 3 m.

Chi cambia lo script rifà anche il file dei test, altrimenti la voce di ctest `kay-test-level` fallisce e scrive il comando da lanciare.

## Shapespark example room

| | |
| --- | --- |
| File | `shapespark-example-room.glb`, 62 826 300 byte (circa 63 MB) |
| Fonte | repository [shapespark/shapespark-assets](https://github.com/shapespark/shapespark-assets), cartella `shapespark-example-room`, commit `0e55e42306dfa8d173c134094e019dc7ceb65b36` del 26 settembre 2022 |
| Anteprima | <https://demo.shapespark.com/example-room/> |
| Licenza | CC0 1.0: "All provided content is free to use. License type: CC0 1.0, no rights reserved" (README e LICENSE del repository) |
| SHA256 | `f14bb3a64d3cfda07cd54e601bbd8917cfd64e6051a6be40a1fce757fe582c20` |

Un soggiorno con balcone, esportato da Blender 3.2. L'interno misura circa 8 × 14 m, con il pavimento a quota 0 e il soffitto a 3,5 m; il file intero, con i muri esterni e il balcone, sta tra (−6,3; −0,8; −7,0) e (5,9; 3,9; 7,8) m.

| Contenuto | |
| --- | --- |
| Geometria | 65 nodi, 64 mesh, 138 primitive a triangoli: 860 000 vertici e 1,15 milioni di triangoli |
| Materiali | 74 PBR metallic-roughness, tutti double-sided: 65 opachi e 9 con alpha `BLEND` (quadri, cornici, passe-partout, due lampade e un legno); uno emissivo, i globi della lampada da tavolo |
| Immagini | 31 incluse nel file (26 JPEG, 5 PNG), da 512 a 2048 pixel per lato |
| Mancano | normal map, mappe metallic-roughness e di occlusione, luci e camere |
| Estensioni | solo `KHR_materials_clearcoat`, usata e non richiesta |

Cosa ne fa l'engine:

- `kay-cook` ne riordina i triangoli, calcola i livelli di dettaglio di 84 primitive e ne riconosce 18 come solidi chiusi, di cui non si disegnano le facce interne anche se i materiali sono double-sided;
- `kay-cook` comprime le 31 immagini in BC7, con il lato fino a 2048 pixel, che nessuna supera. Letta dal sorgente, le 17 con un lato oltre 1024 perdono i livelli più grandi, con un avviso ciascuna (`assets::kMaxImageSize`);
- i 9 materiali `BLEND` hanno alpha 1 ovunque, quindi diventano opachi, con una riga nel log;
- i vetri veri sono cinque materiali che il file dichiara `OPAQUE`. Li rende trasparenti il `.meta` accanto alla scena, con `transparentMaterials` ([cook](../../Docs/Moduli/cook.md#il-file-meta)): è una prova, solo per questo file. L'alpha è quella scritta nel file, che glTF ignora nei materiali opachi, tranne quella dei bicchieri, alzata da 0,02 a 0,15 perché si vedano:

  | Materiale | Alpha |
  | --- | --- |
  | `Window glass`, le finestre | 0,1 |
  | `Glass set`, i bicchieri | 0,15 |
  | `Stove glass`, la stufa | 0,3 |
  | `Glass table`, il tavolo | 0,42 |
  | `Lamp glass`, i globi della lampada | 0,5 |

- il `.meta` dice anche che cosa si può spostare, con il peso: le sette sedie (7 kg), il vaso grande con la pianta (15), il vaso di marmo (6), la lampada sul ripiano (4), i libri con i loro fermalibri (4), la candela e la lampada della scrivania (2). Tutto il resto sta fermo. E dice di che cosa sono fatti i materiali principali, per i passi e gli urti: il pavimento è `wood`, il tappeto `carpet`, il balcone `stone`;
- le luci accanto alla scena non seguono le due lampade che si possono spostare;
- `KHR_materials_clearcoat` e il secondo set di coordinate UV (`TEXCOORD_1`, in 17 primitive) si ignorano;
- le luci, che il file non ha, vengono da `shapespark-example-room.lights.gltf` (qui sotto);
- la camera parte dal centro della stanza, a circa 1,5 m da terra, e guarda verso −Z (`sandbox::startingView`).

Le misure dell'engine con questa stanza stanno in ARCHITECTURE.md §9.

Attenzione: alcune immagini dei quadri hanno i nomi di foto di Unsplash (`steve-johnson-…-unsplash` e simili). Il repository dichiara CC0 tutto il suo contenuto, ma quelle foto nascono con la licenza di Unsplash, che non è CC0. Anche per questo il file non entra nel repository di KayEngine e si scarica dalla fonte.

### Le luci della stanza

`shapespark-example-room.lights.gltf`, sette luci messe a mano:

| Luce | Dove | Intensità |
| --- | --- | --- |
| `Lamp_01` | Spot, nella lampada con lo stesso nome, rivolta verso il basso | 189 candele, con i coni a 43,8° e 54,3° dall'asse e una portata di 3,25 m |
| `Lamp_02`, `Lamp_03`, `Lamp_05` | Puntiformi, nelle lampade con lo stesso nome: al centro del paralume o dei globi | 64 candele ciascuna, cioè circa 800 lumen: una lampadina LED da 8–9 W, dal colore caldo. `Lamp_03` ha una portata di 2,5 m |
| `Lamp_04` | Spot, nella lampada con lo stesso nome, rivolta quasi in verticale verso il basso. Fa ombra con `--shadow Lamp_04`, al posto di `Ceiling spot` | 65,89 candele, con i coni a 31,2° e 33,5° dall'asse e una portata di 1,55 m |
| `Ceiling spot` | Spot giallo-arancio, dal soffitto verso il divano e il tappeto. Fa ombra già al caricamento, senza `--shadow` | 913,1 candele, con i coni a 20,1° e 27,8° dall'asse |
| `Light 1` | Puntiforme verde, a 35 cm da terra | 55,75 candele, con una portata di 1,25 m |

Le luci sono cambiate tre volte il 30 dicembre 2026. Per confrontare misure o catture nuove con quelle di prima si riprende il file di allora:

| Luci | Com'erano | Come si riprendono |
| --- | --- | --- |
| Fino a M7.2 | Sei: le cinque lampade puntiformi da 64 candele, `Ceiling spot` bianca, con i coni a 22° e 38°. Nessuna faceva ombra da sola | `git show eaebe68:content/scenes/shapespark-example-room.lights.gltf` |
| Da M7.3 a M7.5 | Le sette di oggi, ma con `Lamp_01` più stretta, `Lamp_03` senza portata, `Lamp_04` puntiforme da 64 candele | `git show d1bd843:content/scenes/shapespark-example-room.lights.gltf` |
| In M7.6 | Le sette di oggi, ma con l'ombra di `Lamp_04` al posto di quella di `Ceiling spot` | `git show a2469ea:content/scenes/shapespark-example-room.lights.gltf` |

I nodi delle lampade non dicono dove sta la lampadina: alcuni hanno l'origine alla base, uno non ha traslazione. Le posizioni vengono quindi dalla geometria delle lampade, corretta a occhio.
