# Audio

> **Stato: assente.** Non c'è ancora codice: finora il progetto si è occupato solo della grafica. L'audio arriva nella v0.2, con la libreria miniaudio.

| | |
| --- | --- |
| Libreria prevista | miniaudio |
| Modulo | Da definire: non è ancora nella tabella dei moduli |

## Cosa dovrà fare

- **Effetti sonori:** riprodurre suoni brevi, anche molti insieme.
- **Suono 3D:** volume e direzione che seguono la posizione della sorgente rispetto alla camera.
- **Musica e suoni d'ambiente:** brani lunghi letti a pezzi dal disco, con dissolvenze.
- **Mixer:** gruppi con volumi separati, per esempio effetti, musica e voci.

Un'idea da valutare, adatta ai giochi al chiuso: riverbero e attenuazione diversi per ogni stanza, sfruttando i portali e le celle della v0.2.

## Cosa c'è già

Niente. `platform` avvia solo il video di SDL; l'audio di SDL non è usato.

## Quando arriva

Nella v0.2.

## Da decidere

- Il nome del modulo e il suo posto nella tabella dei moduli.
- I formati dei file audio.
