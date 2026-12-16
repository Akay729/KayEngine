# Audio

> **Stato: assente.** Non c'è ancora codice: finora il progetto si è occupato solo della grafica. L'audio arriva nella v0.2, con la tappa M11. La libreria si sceglie all'inizio della tappa, come ha chiesto il progetto il 16 dicembre 2026; il piano raccomanda miniaudio.

| | |
| --- | --- |
| Libreria prevista | miniaudio |
| Modulo | `audio`, previsto in M11.1: userà `core`, `math`, `io` e `assets` |

## Cosa dovrà fare

- **Effetti sonori:** riprodurre suoni brevi, anche molti insieme.
- **Suono 3D:** volume e direzione che seguono la posizione della sorgente rispetto alla camera.
- **Musica e suoni d'ambiente:** brani lunghi letti a pezzi dal disco, con dissolvenze.
- **Mixer:** gruppi con volumi separati, per esempio effetti, musica e voci.

Un'idea da valutare, adatta ai giochi al chiuso: riverbero e attenuazione diversi per ogni stanza, sfruttando i portali e le celle della v0.2.

## Cosa c'è già

Niente. `platform` avvia solo il video di SDL; l'audio di SDL non è usato.

## Quando arriva

Nella v0.2, con la tappa M11, divisa in tre sotto-tappe nel piano ([TODO.md](../../TODO.md)):

- M11.1: dispositivo e mixer;
- M11.2: eventi, bus e voci;
- M11.3: suono 3D, streaming e collegamento al gioco.

Riverbero per stanza, occlusione e suono che passa dai portali arrivano dopo, nella v0.5 (proposta: M23), sopra le celle di M9. Gli stimoli sonori per l'IA sono proposti in M31, la prova di Steam Audio in M31.4, musica adattiva e dialoghi in M35.

## Da decidere

All'inizio di M11, con le raccomandazioni del piano:

- la strada: miniaudio con l'audio delle stanze scritto da noi (raccomandata), Steam Audio in più, oppure un middleware come FMOD o Wwise;
- l'uscita: miniaudio direttamente verso il sistema (raccomandata) o attraverso SDL;
- i formati: WAV per gli effetti e Vorbis per musica e voci (raccomandati);
- i suoni di prova.
