# Scene di prova

Le scene glTF che la sandbox carica con `--scene`. I file non stanno nel repository: si scaricano dalla fonte con

```sh
cmake -P content/scenes/download.cmake
```

Lo script mette i file in questa cartella e ne controlla lo SHA256; un file già scaricato non si scarica di nuovo. La build successiva copia le scene in `bin/content/scenes/`, dove la sandbox le trova per nome:

```sh
./build/release/bin/kay-sandbox --scene shapespark-example-room.glb
```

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

Cosa ne fa l'engine nella v0.1:

- le 17 immagini con un lato oltre 1024 pixel perdono i livelli più grandi, con un avviso ciascuna (`assets::kMaxImageSize`);
- i 9 materiali `BLEND` si disegnano come maschere con soglia 0,5, con un avviso ciascuno, finché non ci sarà un pass per le superfici trasparenti;
- il vetro delle finestre e quello dei bicchieri sono materiali `OPAQUE` con alpha 0,1 e 0,02: glTF ignora l'alpha dei materiali opachi, e l'engine li disegna opachi;
- `KHR_materials_clearcoat` e il secondo set di coordinate UV (`TEXCOORD_1`, in 17 primitive) si ignorano;
- la camera parte dal centro della stanza, a circa 1,5 m da terra, e guarda verso −Z (`sandbox::startingView`).

Le misure dell'engine con questa stanza stanno in ARCHITECTURE.md §9.

Attenzione: alcune immagini dei quadri hanno i nomi di foto di Unsplash (`steve-johnson-…-unsplash` e simili). Il repository dichiara CC0 tutto il suo contenuto, ma quelle foto nascono con la licenza di Unsplash, che non è CC0. Anche per questo il file non entra nel repository di KayEngine e si scarica dalla fonte.
