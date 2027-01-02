# Ottimizzazioni possibili

Tutto ciò che si potrebbe rendere più veloce o più piccolo, con quanto costa oggi, le soluzioni possibili, il guadagno atteso e come controllarlo. Qui si annota. Si applica quando il progetto lo decide, una voce alla volta.

Ultimo aggiornamento: 1º gennaio 2027, con M14.4 (le lightmap nel gioco e nell'editor).

- [Come si usa](#come-si-usa)
- [Come si misura](#come-si-misura)
- [Dove va il tempo oggi](#dove-va-il-tempo-oggi)
- [Le voci in ordine di importanza](#le-voci-in-ordine-di-importanza)
- [Geometria](#geometria), [Pixel](#pixel), [Ombra](#ombra), [Velocity](#velocity), [TAA](#taa), [MSAA](#msaa), [Memoria](#memoria), [CPU](#cpu), [Caricamento](#caricamento), [Sviluppo](#sviluppo)
- [Valgono per tutto il renderer](#valgono-per-tutto-il-renderer)
- [Già fatte](#già-fatte), [Provate e scartate](#provate-e-scartate) e [Fonti](#fonti)

## Come si usa

- **Chi vede un'ottimizzazione possibile la scrive qui**, anche se non la farà: dove, quanto costa oggi, le soluzioni, quanto si può guadagnare. Se le soluzioni sono più di una, la prima è quella consigliata.
- **Una voce si applica con una decisione del progetto**, di solito nella tappa indicata nella voce, e una sola alla volta: con due insieme non si sa quale ha reso.
- **Si misura prima e dopo**, sulla stessa macchina e dalla stessa vista. L'immagine deve restare la stessa, oppure la differenza si guarda e si accetta.
- **Quando è fatta** passa in [Già fatte](#già-fatte), con il guadagno misurato. **Se non rende** passa in [Provate e scartate](#provate-e-scartate), con i numeri, così nessuno la riprova.
- Ogni numero dice da dove viene: **misurato** (macchina e data), **calcolato** (con un programma, sui dati della stanza) o **stimato**.

Le macchine sono quelle di [ARCHITECTURE.md §5](../ARCHITECTURE.md#macchine-di-sviluppo-e-budget): la RTX 4060, il riferimento (budget: 16,6 ms a 2560×1440), e la Radeon 610M, la minima (33 ms a 1280×720). La scena è sempre la [stanza di prova](Moduli/sandbox.md#la-stanza-di-prova).

Il 16 dicembre 2026 vi è stato unito il promemoria scritto sul portatile con la Radeon 610M il 15 dicembre, mai pubblicato: la scomposizione del costo dell'occlusione ambientale, le sue soluzioni nel dettaglio, alcune voci che qui mancavano e le [fonti](#fonti).

## Come si misura

```sh
./build/release/bin/kay-sandbox --scene shapespark-example-room.glb --no-vsync --no-interface --frames 1200 \
    --camera -0.20,1.53,0.39,0,0 --window 2560x1440
```

- Il log finale riporta la mediana di ogni pass: si confronta quella, non la media. Si ripete tre volte e si prende il valore più basso.
- `--camera` fissa la vista. Le tre usate qui: **divano** (la vista iniziale, `-0.20,1.53,0.39,0,0`), **parete** (`-0.20,1.53,0.39,-90,0`) e **angolo** (`-5.0,1.6,-5.5,-135,-15`, da cui si vede quasi tutta la stanza).
- Nessun altro programma deve usare la GPU: una condivisione dello schermo basta a raddoppiare un pass. Se non si può evitare, si confronta la mediana del singolo pass, non quella del frame.
- Per un giro intero invece di una vista ferma: `--camera-path`, con i numeri in un file (`--csv`), e il [test di prestazioni](Moduli/sandbox.md#il-test-di-prestazioni), che li confronta da solo.
- **Il tempo della CPU vale solo se è lei il limite.** Se aspetta la GPU si addormenta e rallenta: nella stanza, sul Ryzen 3 5300U, lo stesso lavoro dura 0,38, 0,63 o 0,87 ms secondo il minuto (misurato il 2 gennaio 2027). Si misura con un'immagine piccolissima e molti disegni: `--copies 20000 --window 640x360 --resolution 25`.
- Per l'immagine: `--exposure 4.4 --capture prima.ppm`, e lo stesso dopo. Con `--capture` lo sfondo resta fermo, quindi due catture uguali sono uguali byte per byte.
- Per misurare senza aprire finestre sul proprio desktop si può usare una sessione virtuale di KWin: [sandbox](Moduli/sandbox.md#misurare-senza-disturbare-il-desktop).
- Sul portatile con la Radeon 610M: alimentatore collegato, nessuna compilazione in corso (CPU e GPU si dividono lo stesso limite di consumo) e nessun altro programma che usi la GPU. A batteria tutto costa fino al 10% in più.
- Tra due prove uguali i tempi possono cambiare del 10%: un guadagno più piccolo va ripetuto prima di crederci.
- Lo scarto tra due immagini, da 0 a 1, per esempio tra una qualità dell'occlusione e Ultra: `--view ambient-occlusion --ambient-occlusion ultra --capture ultra.ppm`, la stessa cattura con l'altra qualità, poi `magick compare -metric RMSE prova.ppm ultra.ppm null:`.
- Per sapere dove va il tempo di uno shader se ne toglie un pezzo alla volta, con la condizione letta dalle push constant: altrimenti il compilatore elimina anche il resto.

## Dove va il tempo oggi

Misurato il 15 dicembre 2026 sulla RTX 4060 e il 16 sulla Radeon 610M, nella stanza, dal divano, con le sue sei luci e le impostazioni di default, senza TAA e senza ombra: le righe di M6.3, M6.4 e M6.5 dicono quanto aggiungono. Millisecondi, mediana; per la 610M l'intervallo di tre prove:

| Pass | RTX 4060, 2560×1440 | RTX 4060, 1280×720 | Radeon 610M, 1280×720 |
| --- | --- | --- | --- |
| "GBuffer" | 0,50 | 0,18 | 3,25–3,49 |
| "Shadow", con la spot del soffitto (M6.3) | 0,20 | 0,19 | 2,64–2,79 |
| "GBuffer" con la velocity (M6.4), in più | 0,10 | 0,04 | 0,57 |
| "TAA" (M6.5) | 0,31 | 0,067 | 3,27–3,42; in compute 2,29–2,44 |
| "Tonemap" con lo sharpening della TAA (M6.5), in più | 0,04 | 0,013 | 0,27 |
| Occlusione ambientale, due pass | 0,92 | 0,19 | 4,27–4,43 |
| "Lighting", sei luci | 0,51 | 0,13 | 2,99–3,09 |
| "Exposure" | 0,05 | 0,02 | 0,19–0,22 |
| "Tonemap" | 0,05 | 0,015 | 0,25 |
| **Tutta la GPU** | **2,1** | **0,53** | **11,2–11,7** |
| CPU | 0,14 | 0,11 | 0,45–0,47 |

- I numeri della 610M sono del 16 dicembre 2026, con M6.5 e l'alimentatore collegato, in tre prove alternate di 1200 frame con `--aa none`; "Shadow", velocity e TAA vengono dalla camera rivolta alla spot (`1.5,1.6,2.0,41,-12`). Le note di lavoro di M6.1–M6.5 in [TODO.md](../TODO.md) hanno tutte le cifre.
- **Sulla 610M "TAA" era sproporzionata:** costava 50 volte quanto sulla RTX 4060, mentre gli altri pass da 15 a 23 volte tanto. Lo stesso giorno è diventata un compute shader, con la correzione del tremolio, e costa 2,29–2,44 ms (misurato con un'altra sandbox aperta, che non cambia i tempi dei pass ma quelli del frame): [il pass della TAA](#il-pass-della-taa).
- "Shadow" c'è solo quando una luce fa ombra (`--shadow "Ceiling spot"`): misurato il 16 dicembre con la shadow map a 2048, e non contato in "Tutta la GPU". Il suo costo non dipende dalla camera.
- La velocity c'è solo con la TAA (M6.5) o con la vista `Velocity`: misurata il 16 dicembre, e anche lei non contata in "Tutta la GPU".
- La TAA è l'antialiasing di default da M6.5: "TAA", lo sharpening e la velocity, misurati il 16 dicembre con `--aa taa` contro `--aa none`, aggiungono al frame della GPU 0,13 ms a 1280×720 e 0,50 a 2560×1440 sulla RTX 4060, circa 4,5 ms sulla 610M (da 11,5–11,9 a 16,2–16,3), e non sono contati in "Tutta la GPU".
- Le due macchine sono dentro il budget (16,6 e 33 ms), ma mancano ancora l'MSAA, la luce indiretta e i riflessi. Con tutto acceso, la TAA e l'ombra a 2048, la 610M dal divano fa 19,4–19,6 ms, cioè 50 fps, con 245,7 MiB di memoria video.

## Le voci in ordine di importanza

| Voce | Cosa migliora | Guadagno atteso | Lavoro | Quando |
| --- | --- | --- | --- | --- |
| [Livelli di dettaglio](#livelli-di-dettaglio-delle-mesh) | "Shadow" | Fatti in M8.2; altri 0,25 ms con livelli apposta per la shadow map | Piccolo | Quando si vuole |
| [Occlusione ambientale](#occlusione-ambientale) | I pass del GTAO | Le soluzioni 1 e 3 fatte in M7.0 (metà del costo a 1080p sulla 610M); restano la 2, la 5 e la 6 | Da piccolo a medio | Quando si vuole |
| [Gli antialiasing dell'immagine finita e l'SSAA](#gli-antialiasing-dellimmagine-finita-e-lssaa) | "SmaaWeights", "SMAA", "Tonemap" con l'SSAA | Da misurare: fino a mezzo millisecondo con SMAA a 1280×720 | Medio | Deciso: dopo le tappe |
| [La TAA in movimento](#la-taa-in-movimento) | La nitidezza dell'immagine mentre si cammina | Un quarto dell'errore in meno, a costo zero | Piccolo | Da decidere |
| [FSR 3.1 con numeri a 16 bit](#fsr-31-con-numeri-a-16-bit) | GPU del frame, con `--aa fsr3` | Da misurare: AMD li usa dove ci sono | Medio | Con la RTX 4060 |
| [Il pass della TAA](#il-pass-della-taa) | "TAA", soprattutto sulla 610M | Una parte dei 2,3–2,6 ms che il pass costa sulla 610M dopo il passaggio al compute | Medio | Quando si vuole |
| [Shadow map ridisegnata a ogni frame](#la-shadow-map-ridisegnata-a-ogni-frame) | "Shadow" | Tutto il pass quando nulla si muove: 2,6–2,8 ms sulla 610M, 0,19 sulla RTX 4060 | Medio | Quando si vuole, al più tardi con M10.5 |
| [Texture compresse](#texture-compresse) | Memoria video, banda | Fatte in M8.3: le texture della stanza da 144 a 88 MiB, con quattro volte i pixel | Piccolo: i preset | M17.3 |
| [Ordine dei disegni](#ordine-dei-disegni) | "GBuffer" | Dall'1 al 18% del pass sulla RTX 4060 da ferma; sulla 610M peggio in movimento, scartato in M7.0 | Piccolo | Da riprovare con la camera in movimento |
| [Materiali a doppia faccia](#materiali-a-doppia-faccia) | "GBuffer", poi "Shadow" | Fatto in M8.2 per i solidi chiusi; il resto sta nei modelli | Piccolo, per modello | Con i contenuti nuovi |
| [Luci che non arrivano](#luci-che-non-arrivano) | "Lighting" | I cluster e la lettura per gruppi di pixel sono fatti (M9.3). Restano gli indici a 16 bit, da misurare | Piccolo | Quando si vuole |
| [Vetri tra molte luci](#vetri-tra-molte-luci) | "Transparent" | Fino a circa 1 ms, nel caso peggiore provato | Medio | Se un livello lo fa vedere |
| [Sonde di riflessione](#le-sonde-di-riflessione) | "Lighting" e "Transparent" | Una parte degli 0,24 ms che costano sulla Radeon del Ryzen 3 5300U | Piccolo | Con i preset (M17.3) |
| [Conti a 16 bit](#conti-a-16-bit-in-lighting-e-taa) | "Lighting" e "TAA" sulle GPU che li fanno veloci, come la 610M | Dal 5 al 25% dei due pass, stimato | Medio: una variante degli shader e una regola per GPU | Rimandata il 17 dicembre 2026 (era M7.0b) |
| [Filtro dell'ombra](#il-filtro-dellombra) | "Lighting" sulla 610M | 0,3 ms con la mappa a 2048, quasi niente a 1024; sulla RTX 4060 niente | Piccolo | Con i preset (M17.3) |
| [Vertici e indici più piccoli](#vertici-e-indici-più-piccoli) | Memoria video, banda delle GPU integrate | Circa 33 MiB su 268 | Medio | Quando si vuole |
| [Immagini più veloci da preparare](#immagini-più-veloci-da-preparare) | Caricamento della stanza | Da 2,5 s a meno di 1 | Piccolo il primo passo, poi M7.2 | Quando si vuole |
| [Copia nello staging](#la-copia-nello-staging-durante-un-caricamento) e [lavori lunghi in un frame](#i-lavori-lunghi-che-capitano-dentro-un-frame) | I frame durante un caricamento | Da 1 a 6 ms nei frame che caricano | Medio | M15.3, M9 |
| [Memoria di sistema dopo il caricamento](#memoria-di-sistema-dopo-il-caricamento) | RAM del processo | Nella stanza 180 MiB sul picco e 100–125 dopo | Piccolo | Quando si vuole |
| [Ciò che è nascosto](#ciò-che-è-nascosto) | "GBuffer" | Le stanze nascoste non si disegnano più (M9.2); il resto è da misurare | Grande, già pianificato | M24 |
| [Dati delle istanze](#dati-delle-istanze-a-ogni-frame) e [disegni uno per uno](#disegni-registrati-uno-per-uno) | CPU del frame | Niente oggi; conta da qualche migliaio di parti | Medio | M7, M24 |
| [Copia della scena](#la-copia-della-scena) | CPU del frame, nei livelli con decine di migliaia di oggetti | 0,05 ms con 900 oggetti, 0,4 con 34.000 | Piccolo | Se servono livelli così grandi |
| [La fisica su un computer occupato](#la-fisica-su-un-computer-occupato) | CPU del frame, quando girano anche altri programmi | 3 ms in media e fino a 12 nei frame peggiori, su 8 thread occupati | Piccolo | Da decidere |
| [Quando si muove tutto](#quando-si-muove-tutto) | CPU del frame, con decine di migliaia di entità in movimento | 1,2 ms ogni 30.000 | Medio | Con gli oggetti dinamici (M10.5), se sono così tanti |
| [L'interpolazione di ciò che si muove](#linterpolazione-di-ciò-che-si-muove) | CPU del frame, con migliaia di oggetti in movimento | 1,3 ms ogni 20.000 | Piccolo | Con gli oggetti dinamici (M10.5), se sono così tanti |
| [Celle degli oggetti che si muovono](#le-celle-degli-oggetti-che-si-muovono) | CPU del frame, nei livelli con centinaia di stanze | Niente con una ventina di celle; 2 ms ogni mille oggetti in movimento con 900 | Piccolo | Con gli oggetti dinamici (M10.5), se servono livelli così grandi |
| [Dispositivo audio aperto dal thread principale](#il-dispositivo-audio-aperto-dal-thread-principale) | Uno scatto quando un dispositivo ritorna | Circa 20 ms, una volta | Piccolo | Se si nota |
| [Altezza delle voci](#laltezza-delle-voci) | CPU del thread dell'audio | Fino all'1,7% di un core con 64 voci | Piccolo | Se le voci diventano molte di più |
| [Durata dei test](#durata-dei-test) | Il lavoro di ogni giorno | Da un minuto a una ventina di secondi | Piccolo | Quando si vuole |
| [Sovrapposizione del disegno di debug](#la-sovrapposizione-del-disegno-di-debug) | "Tonemap" con le linee, sulla 610M | 0,16–0,22 ms, solo nel debug | Piccolo | Se dà fastidio |
| [Forme di collisione nel disegno di debug](#le-forme-di-collisione-nel-disegno-di-debug) | CPU del frame mentre si guardano | Quasi tutti gli 8,4 ms della stanza | Piccolo | Se dà fastidio |
| [Memoria delle temporanee](#memoria-delle-temporanee) | Memoria video, soprattutto con l'MSAA | Da misurare con M6.6 | Medio | Dopo M6.6 |
| [Ricostruzione della swapchain](#ricostruzione-della-swapchain), [atlante dei font](#atlante-dei-font-di-imgui), [copie della sfera](#copie-della-sfera) | Casi rari | Piccolo | Piccolo | Se danno fastidio |

## Geometria

### Livelli di dettaglio delle mesh

**Fatti in M8.2** (31 dicembre 2026) con la soluzione 1: costi e guadagni sono nella [scheda di render](Moduli/render.md#livelli-di-dettaglio). Restano due idee:

- **Livelli apposta per la shadow map.** L'errore dei livelli conta anche le normali, che alla shadow map non servono: con un peso delle normali di 0,3 al posto di 1 i suoi triangoli scendono, nella stanza, da 179.000 a 113.000, e "Shadow" di 0,24 ms sulla "Lucienne" (misurato). Costa altri indici in memoria video, circa 8 MiB.
- **Una soglia più alta sulle GPU deboli.** `r.maxDetailError` si può legare ai preset (M17.3).

**Com'era prima.** Ogni mesh si disegnava sempre con tutti i suoi triangoli. La stanza ne ha 1,16 milioni, più dei 920.000 pixel di un'immagine 1280×720. Calcolato sui triangoli inquadrati:

| Vista | Triangoli disegnati, con il culling | Più piccoli di un pixel a 1280×720 | a 2560×1440 |
| --- | --- | --- | --- |
| divano | 390.000 | 82% | 69% |
| parete | 154.000 | 68% | 46% |
| angolo | 1.067.000 | 91% | 80% |

Un triangolo più piccolo di un pixel costa quanto uno grande nella parte di geometria e non aggiunge nulla all'immagine. Poche mesh fanno quasi tutto: il tronco di una pianta, alta 80 cm, ha 166.000 triangoli, il 14% della stanza; il divano 68.000, le foglie di un'altra pianta 59.000, la ringhiera 47.000, una lampada 41.000.

**Soluzioni.**

1. **Livelli calcolati dal cooker** con meshoptimizer (`meshopt_simplify`): tre o quattro per mesh, ognuno con il suo errore in metri. A ogni frame la CPU sceglie, per ogni parte, il più semplice il cui errore resta sotto un pixel. `FrameGeometry` ha già il box di ogni parte nel mondo, quindi la distanza. Il cambio di livello si può vedere: si nasconde con la TAA (M6.5) o con una dissolvenza a retino.
2. **Semplificare i modelli a mano**, in Blender, per le poche mesh più pesanti. Nessun codice, ma va rifatto per ogni modello nuovo, e da vicino si perde dettaglio.
3. **Meshlet con livelli continui**, come Nanite. Troppo per una stanza, e senza mesh shader sulle GTX 10: si rivaluta con M24.

**Guadagno.** Misurato sulla RTX 4060 il 15 dicembre 2026 disegnando solo un quinto dei triangoli delle parti grandi, cioè ciò che lascerebbe un buon livello di dettaglio: a 1280×720 "GBuffer" scende del 44% dal divano e del 63% dall'angolo; a 2560×1440 del 24 e del 46%. Sulla 610M, dove la geometria è quasi tutto il pass, di più. Lo stesso vale per la shadow map (M6.3), che ridisegna la geometria dalla luce.

**Quando.** M8.2, dove arriva meshoptimizer, che è una dipendenza da approvare. Deciso il 31 dicembre 2026: i livelli si fanno in M8.2.

### I tagli delle lightmap nei livelli di dettaglio

Le UV delle [lightmap](Moduli/bake.md) tagliano le mesh, e lungo i tagli un livello di dettaglio non può togliere niente.

- **Costo di oggi:** nella stanza, a 1280×720 sulla Radeon del Ryzen 3 5300U, "GBuffer" passa da 1,84 a 1,90 ms, "Shadow" da 1,74 a 1,81 e il frame da 7,50 a 7,66 (mediane di 4 prove). Il pass "GBuffer" disegna 175.636 triangoli invece di 164.134, e i buffer crescono di 5,5 MiB. Il livello di prova non cambia.
- **Soluzioni:** chiedere a xatlas meno isole (`maxCost`, `normalDeviationWeight`), che nelle prime prove non ha cambiato molto; oppure UV fatte a mano in `TEXCOORD_1` per le mesh più pesanti.
- **Quando:** quando una scena vera è limitata dai triangoli.

### Texel delle lightmap che nessuno vede

- **Costo di oggi:** nel livello di prova, 598.000 dei 2,39 milioni di texel della prima pagina (il 25%) stanno contro un altro oggetto, per esempio il retro di un pannello appoggiato al muro. Occupano posto nell'atlante e tempo nel [path tracer](Moduli/bake.md#calcolare-la-luce). Nella stanza sono pochi dentro i solidi (5.853 su 790.776), ma 260.000 sono le facce esterne di muri e soffitto, che dal gioco non si vedono. Misurato il 1º gennaio 2027.
- **Soluzioni:** togliere nei modelli le facce che nessuno vede; oppure farle trovare al baker, che sa già riconoscere i texel dentro un solido (`insideFraction`), e dare loro un posto minimo nell'atlante.
- **Quando:** quando la memoria o il tempo del calcolo pesano su un livello vero.

### Materiali a doppia faccia

**Fatto in M8.2** (31 dicembre 2026) con la soluzione 1, per le parti e non per le mesh intere. Nella stanza sono chiuse solo 18 parti su 138, il 13% dei triangoli: le altre hanno bordi aperti o pezzi rovesciati. Bastano a togliere 0,35 ms al frame sulla "Lucienne", tra "GBuffer" e "Shadow". Il resto si guadagna correggendo i modelli (soluzione 2).

**Com'era prima.** Tutti i 74 materiali della stanza sono a doppia faccia (`doubleSided` nel glTF), quindi la GPU non scarta mai le facce che voltano le spalle alla camera. Calcolato: sono il 49% dei triangoli inquadrati dal divano, il 45% dalla parete, il 49% dall'angolo. Quasi nessuna si vede, perché quasi tutti gli oggetti sono chiusi e la faccia davanti le copre.

**Soluzioni.**

1. **Il cooker riconosce le mesh chiuse** (ogni spigolo appartiene a due triangoli, percorso in versi opposti) e toglie la doppia faccia ai loro materiali opachi. Nessun lavoro per chi fa i contenuti.
2. **Correggere il materiale in Blender** (Backface Culling): gratis per i modelli nostri, non per quelli scaricati.
3. **Un avviso nel log del caricatore** quando quasi tutti i materiali sono a doppia faccia, così chi fa i contenuti lo sa. Da fare comunque.

**Guadagno.** Misurato sulla RTX 4060 il 15 dicembre 2026 trattando tutti i materiali come a faccia singola: "GBuffer" −11% dal divano e −10% dall'angolo a 1280×720, −12 e −14% a 2560×1440. Il lavoro sui vertici resta.

**Attenzione.** Le foglie e i paralumi sono davvero a doppia faccia. E per le ombre (M6.3) una parete fatta di un solo piano deve restare a doppia faccia, altrimenti la luce la attraversa da dietro.

### Ordine degli indici

**Fatto in M8.2** (31 dicembre 2026) con la soluzione 1. Sulla stanza, con una memoria di 16 vertici, i vertici trasformati scendono da 1,35 a 0,87 per triangolo, l'overdraw dentro le parti da 1,15 a 1,03, i byte di vertici letti da 62 a 43 MiB. Sulla "Lucienne" da solo vale poco: tra −0,3 e +0,1 ms sul frame.

**Com'era prima.** I triangoli si disegnano nell'ordine del file. La GPU ricorda solo gli ultimi vertici trasformati. Calcolato con una memoria di 16 vertici: la stanza ne trasforma 1,35 per triangolo, quando ne basterebbero 0,75 se nessuno si ripetesse.

**Soluzioni.**

1. **meshoptimizer nel cooker** (M8.2): `meshopt_optimizeVertexCache`, poi `meshopt_optimizeOverdraw`, che nella mesh disegna prima ciò che copre il resto, e `meshopt_optimizeVertexFetch`, che mette in fila anche i vertici.
2. **Un riordino nostro al caricamento** (algoritmo di Forsyth, un centinaio di righe): nessuna dipendenza, ma allunga il caricamento, e il cooker lo renderebbe inutile.

**Guadagno.** Misurato sulla RTX 4060 il 15 dicembre 2026 con la soluzione 2, scritta per la prova: "GBuffer" −10% dal divano e −9% dall'angolo a 1280×720, −5% da entrambi a 2560×1440.

### Ordine dei disegni

**Oggi.** Le parti si disegnano nell'ordine della scena, raggruppate per pipeline. Se una parte lontana viene prima di una vicina, i suoi pixel si calcolano per niente. Calcolato con un rasterizzatore software, quante volte "GBuffer" calcola ogni pixel:

| Ordine | divano | parete | angolo |
| --- | --- | --- | --- |
| oggi, quello della scena | 1,51 | 1,48 | 2,05 |
| per l'angolo più lontano del box | 1,35 | 1,33 | 1,52 |
| per il centro del box | 2,35 | 2,13 | 1,62 |
| per il punto più vicino del box | 2,03 | 1,51 | 2,37 |
| dopo un passaggio della sola profondità | 1,00 | 1,00 | 1,00 |

L'ordine classico, dal punto più vicino, qui peggiora: i box di pavimento, pareti e soffitto contengono la camera, quindi la loro distanza è zero e si disegnano per primi, dietro a tutto il resto.

**Soluzioni.**

1. **Ordinare le parti visibili per l'angolo più lontano del loro box**, dentro ogni pipeline. Bastano poche righe in `GBufferPass::addPass`, dopo `FrameGeometry::partsInside`.
2. **Un passaggio della sola profondità** prima di "GBuffer", con i vertici delle sole posizioni. Azzera i pixel sprecati ma disegna la geometria due volte, e la geometria è la parte più cara. Si rivaluta quando i livelli di dettaglio l'avranno ridotta, o se i materiali diventano molto più pesanti.

**Guadagno.** Misurato sulla RTX 4060 il 15 dicembre 2026 con la soluzione 1: a 1280×720 nessuno dal divano e −9% dall'angolo; a 2560×1440 −5 e −18%. La CPU ordina al massimo 140 numeri.

**Provata in M7.0 sulla Radeon 610M e scartata.** A 1920×1080, con l'alimentatore, il 17 dicembre 2026, "GBuffer" in due prove alternate, in ms:

| Vista | Ordine della scena | Per l'angolo più lontano | Per il punto più vicino, i box che contengono la camera per ultimi |
| --- | --- | --- | --- |
| spot, ferma | 6,36–6,63 | 6,52–6,61 | 6,72 |
| divano, fermo | 6,22–6,33 | 6,09–6,25 | 6,48–6,54 |
| angolo, fermo | 11,64–12,03 | 10,90–10,96 | 11,74–12,02 |
| camera che gira dalla spot (`--camera-move 0,0,0,0.2`) | 4,86–5,11 | 6,29–6,46 | 6,70–6,74 |
| camera che cammina dal divano | 5,84–5,95 | 5,86–5,89 | 6,33–6,39 |

L'angolo più lontano rende solo dall'angolo (−0,8 ms) e costa 1,4 ms quando la camera gira; il punto più vicino perde quasi ovunque. Il rasterizzatore software contava solo i pixel calcolati in tre viste ferme: la GPU paga anche altro, per esempio parti della stessa mesh non più vicine, e l'ordine della scena, che il file glTF dà per oggetti, resta il migliore in movimento. Prima di riprovare: misurare con la camera in movimento, non solo da ferma, e controllare l'ordine dei legami delle mesh.

### Ciò che è nascosto

**Oggi.** Il frustum culling (M6.1) scarta ciò che è fuori dall'inquadratura, e i portali (M9.2) le stanze che non si vedono; ciò che sta dietro un mobile, o in una stanza che si vede ma fuori dalla sua porta, si disegna ancora. In media, su 300 camere a caso nella stanza, restano 42 parti su 140 e il 29% dei triangoli.

**Soluzioni.**

1. **Celle e portali: fatto in M9.2** ([Già fatte](#già-fatte)). Le altre stanze si disegnano solo attraverso le porte.
2. **Il rettangolo del portale:** oggi una cella visibile si disegna tutta, anche ciò che sta fuori dal rettangolo in cui la porta la mostra. Basta confrontare il box di ogni istanza con `VisibleCells::rectOf` della sua cella. Il guadagno è da misurare: "GBuffer" con 80 parti costa quanto con 269, quindi sulla GPU sarà piccolo.
3. **Meshlet** (M24.1): ogni mesh divisa in gruppi di circa 100 triangoli, ognuno con il suo box e il cono delle sue normali, scartati uno per uno da un compute shader.
4. **Occlusione dalla profondità del frame precedente** (M24.2): una piramide della profondità dice quali box sono coperti; ciò che compare si disegna in un secondo passaggio.

**Guadagno.** Dei portali, misurato in M9.2: da 1,7 a 2,6 ms di GPU. Del resto è da misurare, e con le stanze già divise sarà più piccolo.

### Materiali con la maschera

**Oggi.** Lo shader di un materiale con l'alpha mask può scartare il pixel (`discard`), e la GPU non può saltarlo con il test di profondità anticipato. Da M9.4 la stanza non ne ha: i 78.000 triangoli che lo facevano, il 7%, erano materiali `BLEND`, oggi opachi.

**Soluzioni.**

1. **Trasparenti a parte e `BLEND` con alpha 1 opachi: fatto in M9.4.**
2. Per le maschere vere, per esempio le foglie: un passaggio della sola profondità che scarta, poi "GBuffer" con il test di uguaglianza e senza `discard`. Conviene solo con molte foglie sovrapposte.

**Guadagno.** Nella stanza, più nulla. Da misurare quando ci sarà una scena con le foglie.

## Pixel

### Occlusione ambientale

**Oggi.** Con il culling è la voce più cara su entrambe le GPU. Misurato il 15 dicembre 2026 sulla RTX 4060 e il 16 sulla 610M, i due pass insieme, a qualità Media, dal divano:

| Macchina | Costo | Parte del frame |
| --- | --- | --- |
| RTX 4060, 2560×1440 | 0,92 ms | circa il 44% |
| RTX 4060, 1280×720 | 0,19 ms | circa il 36% |
| Radeon 610M, 1280×720 | 4,27–4,43 ms | circa il 38%, senza TAA né ombra |

- Sulla 610M metà del primo pass va nei campioni e il 38% nella preparazione del pixel e delle fette.
- Sulla RTX 4060 il costo cresce più dei pixel: 4 volte i pixel, 5 volte il tempo. Il raggio è mezzo metro, quindi a risoluzione doppia i campioni sono due volte più lontani tra loro e la cache delle texture serve meno.

**Soluzioni**, nell'ordine consigliato; si sommano:

1. **Alta a mezza risoluzione** come default delle GPU deboli: 2,9 ms invece di 4,4 sulla 610M, già misurato, e più vicina a Ultra di quanto lo sia Media. Sulla RTX 4060 a 2560×1440: 0,75 ms invece di 0,92. Serve solo una scelta del default per macchina, che arriva con i preset (M17.3).
2. **Stessi campioni, meno conti:** ciò che è uguale per tutti i pixel calcolato sulla CPU, una tabella delle direzioni al posto di `cos` e `sin`, una variante dello shader per ogni qualità. Stimato: un decimo del primo pass.
3. **Mezza risoluzione più economica:** campioni letti da una profondità ridotta, filtro a mezza risoluzione, salita a quella piena dentro "Lighting".
4. **Con la TAA (M6.5):** uno schema che cambia a ogni frame e una sola fetta per pixel. La TAA fa la media di più frame, quindi la qualità resta e i campioni si dimezzano. Toglie anche le righe chiare verticali che a qualità Media si vedono dietro gli oggetti sottili, come il tubo della stufa, dove solo una parte dei punti dello schema trova l'oggetto.
5. **Una piramide della profondità**, come in XeGTAO: i campioni lontani leggono un livello più piccolo e la cache torna a servire. È la soluzione per 1440p; chiede al render graph le temporanee con mipmap. È nel piano di M32.1.
6. **Conti a 16 bit**, facoltativi (`shaderFloat16`), poi il calcolo solo nei riquadri che ne hanno bisogno: dal divano il 60% dell'immagine non ha occlusione.

**Dove va il tempo del primo pass sulla 610M.** Misurato il 15 dicembre 2026 togliendo un pezzo alla volta, a qualità Media e piena risoluzione:

| Parte | Costo | Quota |
| --- | --- | --- |
| Pass vuoto, con le sue barriere | 0,06 ms | 2% |
| Prima lettura della profondità | 0,37 ms | 10% |
| Preparazione del pixel: normale, raggi, pendenza del piano | 0,60 ms | 17% |
| Preparazione delle 2 fette | 0,76 ms | 21% |
| Gli 8 campioni | 1,75 ms | 50% |

- Metà del costo non sta nei campioni: ridurli soltanto non basta, serve anche alleggerire la preparazione (soluzione 2).
- A piena risoluzione il limite sono i calcoli, circa 580 istruzioni vettoriali per pixel: accorciare la distanza dei campioni, che aiuterebbe la cache, non ha cambiato nulla. A mezza risoluzione pesa anche la memoria: a parità di pixel un campione costa più del doppio, probabilmente perché i pixel vicini leggono texel lontani tra loro.
- **Termine di paragone:** XeGTAO di Intel, la stessa tecnica, dichiara 2,39 ms a 1920×1080 in qualità Alta su una Iris Xe (i7-1195G7). In proporzione ai pixel e alla potenza di calcolo, sulla 610M sarebbero circa 4,7 ms a 1280×720, contro i nostri 6,6 (stimato, grossolanamente): c'è margine senza cambiare tecnica.
- **Obiettivo proposto:** al massimo 2 ms in tutto sulla 610M a 1280×720, e 0,6 sulla RTX 4060 a 2560×1440.

**Le soluzioni nel dettaglio.** Guadagni sulla 610M; ogni passo si controlla con `tests/render/AmbientOcclusionTests.cpp` e con lo scarto da Ultra nella vista `ambient-occlusion`.

| Soluzione | Cosa | Guadagno | Attenzione a |
| --- | --- | --- | --- |
| 1 | Alta a mezza risoluzione al posto di Media a piena | Da 4,4 a 2,9 ms, misurato; lo scarto da Ultra scende da 0,035 a 0,026 | Bordi degli oggetti sottili meno precisi |
| 2 | Sulla CPU ciò che è uguale per tutti i pixel: `topLeft`, `rayPerPixel`, `falloff`, il raggio in pixel a 1 m (oggi ogni pixel fa due prodotti per una matrice) | 0,1–0,3 ms dei 0,60 della preparazione, stimato | Le push constant hanno posto: 40 byte su 128 |
| 2 | Una tabella delle direzioni delle fette al posto di `cos` e `sin` (lo schema 3 × 3 ha 9 rotazioni per fetta), e una sola divisione per i due lati in `pixelsToEdge` | 0,2–0,3 ms dei 0,76 delle fette, stimato | Una tabella per qualità |
| 2 | Una variante dello shader per qualità, con fette e passi costanti: il compilatore srotola i cicli e raggruppa le letture | 0,2–0,5 ms, stimato | `rhi` non ha le costanti di specializzazione: servono quelle, o un entry point per qualità |
| 3 | A mezza risoluzione, campioni letti da una copia ridotta della profondità (un texel ogni 2 × 2, lo stesso che il pass usa come centro) | 0,4–0,6 ms, meno circa 0,1 per la copia, stimato | Prima va confermato che lì il limite sia la cache |
| 3 | A mezza risoluzione, il filtro a mezza risoluzione e la salita a quella piena dentro "Lighting", che la profondità la legge già | Circa 0,5 ms oltre la soluzione 1, stimato | Il costo non si vede più come pass a sé; con l'MSAA (M6.6) va ripensato |
| 4 | Con la TAA lo schema cambia a ogni frame e la TAA accumula: la qualità Bassa si avvicina ad Alta | Da 4,4 a circa 2,1 ms, il costo misurato di Bassa a mezza risoluzione; con la soluzione 3 circa 1,5, stimato | Scie dietro gli oggetti che si muovono; senza TAA lo schema fermo deve restare |
| 4 | Una storia dell'occlusione tutta sua, riproiettata con la velocity (M6.4) | Come la riga sopra, anche con l'MSAA al posto della TAA | Un'immagine e una lettura in più: circa 0,3 ms, stimato |
| 6 | Conti a 16 bit per angoli, pesi e somme; le posizioni restano a 32 | Dal 5 al 20% secondo XeGTAO: 0,2–0,6 ms | La 610M li ha (`shaderFloat16`); sulle GTX 10 vanno controllati e restano facoltativi |
| 6 | Un compute pass classifica i riquadri di 8 × 8 pixel e il GTAO gira solo su quelli che servono (dispatch indiretto); dal divano il 60% non ha occlusione, misurato a Ultra | 1–1,5 ms su 3,3, stimato, tolta la classificazione | È il lavoro più lungo. Un riquadro giudicato male lascia un buco |

Altre strade, da tenere a mente: il filtro come compute shader con le letture condivise tra pixel vicini (0,2–0,5 ms, stimato; usa già i `Gather`, quindi il margine è minore); una scacchiera, metà dei pixel per frame e gli altri ricostruiti dai vicini (circa il 45% del primo pass, stimato); fermarsi dopo la prima fetta se non ha trovato nulla (poche righe, ma può perdere un oggetto sottile); meno passi quando il raggio copre pochi pixel (utile solo negli ambienti grandi); con le lightmap (M14) un raggio più corto e la qualità Bassa, fino a spegnerlo nel preset Basso; una tecnica più semplice per il preset Basso, la *Scalable Ambient Obscurance* di McGuire (2012), circa metà del primo pass ma una seconda tecnica da mantenere; una coda compute asincrona (poco sulla 610M, già occupata al 100%).

### Luci che non arrivano

**Oggi.** Da M9.3 ogni pixel calcola solo le luci del suo [cluster](Moduli/render.md#le-luci-per-cluster), lette una volta sola per tutto il gruppo di pixel quando il gruppo sta in un cluster.

Prima dei cluster ogni pixel sommava tutte le luci, anche quelle che non lo raggiungevano. Con le sei luci della stanza "Lighting" costa 3,0 ms sulla 610M a 1280×720 e 0,50 sulla RTX 4060 a 2560×1440 (misurato il 15 dicembre 2026); una luce puntiforme in più costa circa 0,4 ms sulla 610M. Le lampade della stanza non hanno una portata (`range` 0), quindi illuminano tutto, almeno in teoria.

**Soluzioni.**

1. **Luci clustered** (M9.3, fatta): lo spazio davanti alla camera diviso in blocchi, ognuno con l'elenco delle sue luci.
2. **Leggere le luci una volta per gruppo di pixel** (fatta il 31 dicembre 2026, [Già fatte](#già-fatte)): `WaveActiveAllEqual` e `WaveReadLaneFirst` in `lighting.slang`. Nei gruppi a cavallo di due cluster ogni pixel legge le sue.
3. **Indici a 16 bit negli elenchi:** metà memoria (0,43 MiB invece di 0,86) e metà delle letture. Da misurare.
4. **Dare una portata alle luci**, la distanza a cui non contano più: per una lampada da 64 candele, 11 metri se ci si ferma a mezzo lux. Senza, nessun'altra soluzione può scartare nulla. Si può proporre da sola nella finestra "Scene".

**Provate e scartate con M9.3:** una griglia di 32 × 18 riquadri ("Lighting" −1–3%, "LightClusters" più del doppio) e il ciclo senza elenco quando il cluster contiene tutte le luci (nessun guadagno). Un numero di luci sotto cui spegnere i cluster non serve: con 8 il costo è uguale o minore.

**Il costo di ogni luce sulla 610M.** A 1920×1080 "Lighting" costa 6,6–6,7 ms con le sei luci della stanza (16 dicembre 2026), ed è limitato dai calcoli: RADV conta circa 150 istruzioni vettoriali per luce, 50 moltiplicazioni e 48 FMA, che per sei luci e 2 milioni di pixel sui 128 canali della 610M fanno proprio 6,6 ms. Luci e costanti del frame arrivano già con letture scalari (`s_load`), quindi non c'è nulla da guadagnare lì. La BRDF è già snella (GGX, Smith correlato, Schlick, Lambert); restano i conti a 16 bit, che la 610M fa due alla volta, ma la rugosità alla quarta delle superfici lucide va sotto la precisione dei 16 bit e le GTX 10 li fanno lenti: una variante dello shader, da decidere con i preset ([Valgono per tutto il renderer](#valgono-per-tutto-il-renderer)).

### Vetri tra molte luci

**Oggi.** Ogni frammento trasparente calcola tutte le luci del suo cluster, e dove più vetri si sovrappongono il conto si ripete ([costo](Moduli/render.md#costo-dei-trasparenti)). Nella stanza e nel livello di prova sono 0,10–0,21 ms; con un vetro grande in un livello da 8 stanze e 1024 luci, 1,17 (Radeon "Lucienne", 1280×720).

**Soluzioni.**

1. **Meno luci per i trasparenti:** solo le più forti del cluster. Poco lavoro, ma un vetro cambia aspetto quando una luce entra o esce dall'elenco.
2. **Disegnarli a mezza risoluzione** e riportarli a quella piena guardando la profondità: un quarto dei pixel, con i bordi più morbidi. Converrà di più con le particelle (M36).

**Guadagno.** Quasi niente nelle scene di oggi.

### Le sonde di riflessione

**Oggi.** Ogni pixel di "Lighting" e di "Transparent" scorre l'elenco delle sonde di riflessione visibili, al massimo 16, dalla scatola più piccola, e si ferma appena una lo copre del tutto. Le superfici con rugosità 1 non lo scorrono affatto. Nella stanza, con tre sonde, costano 0,24 ms in "Lighting" e da 0,06 a 0,12 in "Transparent" (misurato, Radeon del Ryzen 3 5300U, 1280×720, `release`, 2 gennaio 2027).

**Soluzioni.**

1. **Nelle liste dei cluster,** come le luci: un pixel vedrebbe solo le sonde che toccano il suo blocco. Conta con molte scatole in vista, e costa un po' di lavoro al pass "LightClusters".
2. **Spente nel preset più basso** (M17.3): restano i riflessi della luce ambiente.

**Guadagno.** Con la prima quasi niente, finché un pixel ha una o due sonde attorno. Con la seconda tutto il costo. **Come controllarlo:** con la prima l'immagine deve restare identica.

### Risoluzione più bassa

**Oggi.** L'immagine 3D si può disegnare al 25–100% della finestra, ma si stira con un filtro bilineare, che la sfuoca. Sulla 610M al 50% la stanza passa da circa 60 a 124 fps (misurato con M5.5).

**Soluzioni**, tutte già nel piano: risoluzione dinamica (M16.4), FSR 3.1 (M17.1) e SGSR 2 (M17.2), che ricostruiscono l'immagine piena dai frame precedenti. Servono il jitter e il velocity buffer di M6.4.

### Le stesse immagini lette da più pass

**Oggi.** Sulla 610M un pass a schermo intero vuoto costa solo 0,06 ms, ma la prima lettura di un'immagine intera ne costa 0,3–0,4 (misurato il 15 dicembre 2026 su profondità e normali). Profondità, normali e `hdr` le leggono più pass, ognuno per conto suo.

**Soluzioni.**

1. Far leggere le stesse immagini a meno pass, quando due pass vicini possono diventare uno: 0,1–0,4 ms secondo le letture tolte, stimato.
2. L'istogramma dell'esposizione calcolato dentro un pass che legge già `hdr`, come la TAA, al posto di un pass a parte: fino a 0,15 ms sulla 610M, stimato.
3. Con ACES, le due matrici unite all'esposizione, o la curva letta da una tabella: fino a 0,1 ms, stimato, e solo se ACES diventa il default di qualcuno.

### Anisotropia sulle GPU deboli

**Oggi.** Le superfici si leggono con l'anisotropia 8× su ogni GPU. **Soluzione:** 2× o 4× nel preset delle GPU deboli (M17.3); il pannello la cambia già, quindi si può misurare subito. **Guadagno:** da misurare sulla 610M.

### Una variante dello shader per ogni materiale

**Oggi.** `gbuffer.slang` controlla per ogni pixel quali texture ha il materiale (`kNoTexture`), e `ambient_occlusion.slang` la qualità.

**Soluzioni.** Costanti di specializzazione: una pipeline per combinazione, scelta per parte. Le combinazioni usate davvero dalla stanza sono poche.

**Guadagno.** Da misurare sulla 610M. I rami sono uguali per tutto il disegno e di solito costano poco.

## Ombra

### La shadow map ridisegnata a ogni frame

**Oggi.** Il pass "Shadow" ridisegna la shadow map a ogni frame, anche quando la luce e gli oggetti che vede stanno fermi, come sempre nella stanza. Misurato il 16 dicembre 2026 sulla RTX 4060 con la spot del soffitto: 0,186 ms a 2048 × 2048, 0,118 a 1024 e 0,108 a 512, cioè un quarto del frame della GPU a 1280×720. È quasi tutto geometria: 36 parti, con i vertici interi. Sulla 610M, il 16 dicembre: 2,64–2,79 ms a 2048, 1,38–1,45 a 1024 e 1,02–1,05 a 512, quasi un quarto del frame anche lì. Sulla 610M pesa di più la risoluzione: con un modello lineare la geometria vale circa 0,9 ms e i texel il resto, 1,8 ms a 2048 (calcolato dalle tre misure).

**Soluzioni**, nell'ordine consigliato:

1. **Ridisegnarla solo quando serve:** la shadow map diventa una texture che resta tra i frame, invece di una temporanea del grafo, e si ridisegna solo quando cambiano la luce, le impostazioni dell'ombra o un'istanza dentro il suo frustum. Nella stanza ferma il pass non costa più nulla. Serve che la `RenderView` dica quali istanze si sono mosse: `scene` ha già i flag di modifica, ma `render` non li vede.
2. **Separare ciò che sta fermo da ciò che si muove**, quando arriveranno gli oggetti dinamici (M10.5): una shadow map degli oggetti fermi, ridisegnata di rado, e sopra, a ogni frame, solo quelli che si muovono.
3. **Vertici di sola posizione** per i pass di profondità: il vertex shader leggerebbe 12 byte per vertice invece di 48 (vedi [Vertici e indici più piccoli](#vertici-e-indici-più-piccoli)).
4. Valgono anche qui le voci della geometria: [livelli di dettaglio](#livelli-di-dettaglio-delle-mesh), [ordine degli indici](#ordine-degli-indici), [materiali a doppia faccia](#materiali-a-doppia-faccia).
5. **Il lato 1024 come default delle GPU deboli**, con i preset (M17.3): sulla 610M 1,3 ms in meno di "Shadow" e 0,3 di "Lighting" (misurato), con un'ombra meno precisa.

**Guadagno.** Con la prima soluzione, nella stanza ferma, tutto il pass: 0,19 ms per frame sulla RTX 4060 e 2,6–2,8 sulla 610M (misurato: è il costo del pass). **Come controllarlo:** la cattura con l'ombra resta identica byte per byte, e una luce spostata dalla finestra "Scene" porta con sé l'ombra nello stesso frame.

### Il filtro dell'ombra

**Oggi.** Il PCF 3 × 3 fa 9 confronti per pixel, solo dove la spot arriva. Sulla RTX 4060 costa quasi niente: aggiunge a "Lighting" 0,002–0,003 ms a 1280×720 e 0,007–0,012 a 2560×1440, contro 0,001–0,002 e 0,003–0,004 del confronto singolo (misurato il 16 dicembre 2026). Sulla 610M, lo stesso giorno a 1280×720, rispetto a "Lighting" senza ombra (3,00–3,05 ms): il PCF aggiunge 0,3 ms con la mappa a 2048 (3,33–3,39) e quasi niente con quella a 1024 o a 512 (3,02–3,13); il confronto singolo a 2048 0,03–0,10 ms. Il costo è probabilmente della cache: con la mappa grande pixel vicini dell'immagine leggono texel più lontani, e i 9 confronti toccano più memoria.

**Soluzioni**, se la 610M lo chiede:

1. **Meno confronti per la stessa area:** quattro confronti bilineari, con posizioni e pesi calcolati, danno un filtro di area simile a quella del 3 × 3 (la tecnica è descritta da Ignacio Castaño per The Witness). L'immagine cambia un poco e va guardata. Guadagno stimato: metà del costo del filtro.
2. **Il confronto singolo, o la mappa a 1024, come default delle GPU deboli**, con i preset (M17.3). La mappa a 1024 toglie quasi tutto il costo del filtro e metà di "Shadow" (vedi sopra).

## Velocity

### La velocity di ciò che sta fermo

**Oggi.** Con la velocity, cioè con la TAA o con la vista `Velocity`, il pass "GBuffer" scrive un target in più, `Rg16Float`, in ogni pixel, e il vertex shader calcola due posizioni in più per ogni vertice, anche di ciò che non si muove: nella stanza, tutto. Misurato il 16 dicembre 2026 sulla RTX 4060: +0,04 ms a 1280×720 (+17% del pass) e +0,10 ms a 2560×1440 (+20%), con 3,7 e 15 MiB di memoria video in più. Sulla 610M, il 16 dicembre: +0,57 ms a 1280×720 (da 3,69–3,80 a 4,27–4,36, +15%), con 3,8 MiB in più.

**Soluzioni:**

1. **La velocity di ciò che sta fermo dalla profondità:** per un punto fermo basta la camera, e il pass della TAA può ricavarla dalla profondità e da `previousClipFromWorld` senza leggerla da un target. Il G-buffer la scriverebbe solo per le istanze che si muovono, quelle con `previousWorld` diverso da `world`, con le pipeline con la velocity; le altre tornerebbero alle pipeline senza, e i loro vertici non farebbero più i calcoli in più. Il target resta, perché va pulito, e la TAA riconosce i pixel scritti da un valore riservato o da un bit dello stencil.
2. Non conviene invece mettere la velocity nei canali liberi di `material`: 8 bit per componente non bastano a una velocity precisa al decimo di pixel.

**Guadagno.** Con la prima soluzione, nella stanza ferma, quasi tutto il costo della velocity: 0,04–0,10 ms per frame sulla RTX 4060 e 0,57 sulla 610M (misurato: è il costo del target). **Come controllarlo:** l'immagine della TAA resta la stessa con la camera ferma e in movimento, e i test di `render::Velocity` passano.

**Fatta in M7.0** con la prima soluzione e un valore riservato, `kVelocityFromDepth`: [Già fatte](#già-fatte). La prima versione ricostruiva la velocity nella TAA con le tre matrici delle costanti del frame, lette per ogni pixel, e "TAA" passava da 5,3 a 8,6–9,4 ms sulla 610M a 1920×1080: più dei 0,2–1,2 ms risparmiati da "GBuffer". Con una matrice di 3 righe calcolata dalla CPU, nelle push constant, e nessun conto a camera ferma, "TAA" costa come prima da ferma e 0,2 ms in più in movimento.

## TAA

### Il pass della TAA

**Oggi.** Dal 16 dicembre 2026 il pass "TAA" è un compute shader a gruppi di 8 × 8 pixel: ogni gruppo legge nella memoria condivisa il suo riquadro di 10 × 10 colori di `hdr`, già compressi e in YCoCg, e di profondità; ogni pixel prende da lì i nove vicini, legge una velocity e la storia, con un `Load` dove la velocity è 0 e con 5 letture bilineari (Catmull-Rom) altrove. Scrive 8 byte, l'alfa con il blocco dei dettagli sottili. Le due immagini della storia occupano 14,7 MiB a 1280×720 e 59 MiB a 2560×1440.

| | Prima, triangolo a schermo intero | Dopo, compute |
| --- | --- | --- |
| Radeon 610M, 1280×720, camera ferma | 3,30–3,38 ms | 2,26–2,28 ms |
| Radeon 610M, 1280×720, camera che gira | 3,44–3,48 ms | 2,59–2,60 ms |
| RTX 4060, 1280×720 e 2560×1440 | 0,067 e 0,308 ms | da misurare |

Misurato senza display, 600 frame, mediana di due prove, dalla camera rivolta alla spot (`1.5,1.6,2.0,41,-12`), con `--camera-move 0,0,0,0.2` per la camera che gira. Il pass nuovo fa anche più lavoro, il filtro del frame nuovo e il blocco, che costa 0,15 ms.

**Dove va il tempo sulla 610M.** Il pass è limitato dai calcoli più che dalle letture, perché la 610M ha solo 128 corsie (misurato togliendo un pezzo alla volta):

- prima: le 9 letture della profondità costavano 1,34 ms, le 9 dei colori 1,57, il Catmull-Rom 0,43; l'indice non uniforme niente;
- con il riquadro condiviso le letture scendono a 1,6 per pixel, ma il pass restava a 3,2 ms: RADV contava 583 istruzioni, 452 vettoriali, per pixel;
- con i pesi del filtro calcolati dalla CPU e la lettura singola della storia ferma: 2,1 ms, 399 istruzioni vettoriali. Il riquadro costa circa 0,6 ms, i 3 × 3 vicini 0,67, il resto, storia, box e uscita, circa 0,6; le barriere prima del pass 0,22.

**Soluzioni**, per il resto:

1. **Calcoli a 16 bit** (`half`), dove la GPU ha `shaderFloat16` veloce: la 610M (RDNA 2) fa due operazioni a 16 bit al posto di una a 32, e il pass è limitato dai calcoli. Le GTX 10 non sono veloci a 16 bit, quindi serve una variante dello shader.
2. **La storia con una lettura bilineare sola** invece del Catmull-Rom, solo nel preset delle GPU deboli (M17.3): 0,4 ms in meno con la camera in movimento, al prezzo di un'immagine più morbida, che lo sharpening recupera in parte.
3. **I 3 × 3 vicini con meno conti:** statistiche e filtro sui 5 pixel della croce invece che su 9. Il filtro quasi non cambia, perché i pesi delle diagonali sono minimi; il box diventa meno affidabile, e vanno rifatte le misure del tremolio e delle scie.
4. **La storia a 4 byte per pixel** (`B10G11R11_UFLOAT`): metà della memoria e della banda della storia, ma il formato non ha l'alfa, dove oggi sta il blocco dei dettagli sottili; servirebbe un'immagine `R8` a parte. Va controllato che le sfumature scure non cambino colore, con 6 bit di mantissa sul blu.

**Guadagno.** Da misurare: la prima soluzione può dimezzare i calcoli dei colori. **Come controllarlo:** i test di `render::Taa` passano con le stesse soglie, la cattura della stanza con la TAA cambia di pochissimo (la differenza media sotto 1 su 255) e il tremolio, misurato come in [Il tremolio della TAA](#il-tremolio-della-taa), non cresce.

**Lo sharpening in "Tonemap".** Sulla 610M a 1920×1080 (16 dicembre 2026, a batteria) "Tonemap" costa 1,55 ms con la TAA e 0,69 senza: lo sharpening ne vale circa 0,87, per le sue 4 letture `Rgba16Float` in più per pixel, con la 610M limitata dalle letture delle texture. Leggere con il campionamento nearest invece del bilineare non cambia nulla (1,61 ms). Le strade possibili: lo sharpening sulla sola luminanza, con un'immagine `R16Float` della luminanza scritta dalla TAA e due `Gather` (stimato: metà del costo, ma l'immagine cambia un poco), oppure uno sharpening più debole o spento nel preset delle GPU deboli (M17.3).

### La TAA in movimento

**Proposta, da decidere.** Il progetto ha lasciato la TAA fuori dalle ottimizzazioni degli antialiasing (1º gennaio 2027), quindi qui non è cambiato niente. Scrivendo la [risoluzione dinamica](Moduli/render.md#la-risoluzione-dinamica) è venuto fuori che in movimento l'immagine piena è più lontana dal riferimento di quella ingrandita dal 67%.

La causa è il peso del frame nuovo, 5%: in movimento la storia si rifiltra a ogni frame e si sfoca prima che i campioni nuovi la sostituiscano. Pesandolo di più solo dove qualcosa si muove (`currentWeight` in `csMain`), con la stanza a 1280×720 e la camera che cammina, contro l'SSAA al 200%:

| Peso in movimento | Errore, su 255 gradini | Tremolio tra due frame |
| --- | --- | --- |
| 5%, oggi | 3,63 | 3,67 |
| 10% | 3,09 | 3,38 |
| 20% | 2,66 | 3,14 |
| 40% | 2,54 | 3,29 |

Gli altri upscaler dicono la stessa cosa: con le casse che cadono, al 100%, FSR 3.1 e SGSR 2 sbagliano di 1,1 e 1,0 gradini, la TAA di 1,8.

**Guadagno:** con il 20% un quarto dell'errore in meno e meno tremolio, a costo zero; da fermi non cambia niente. **Lavoro:** una riga dello shader, poi le prove di `tests/render/TaaTests.cpp` e uno sguardo in movimento.

### FSR 3.1 con numeri a 16 bit

Gli shader di AMD hanno due versioni, con numeri a 32 e a 16 bit (`FFX_HALF`). Noi compiliamo la prima, che gira ovunque. Oggi, sulla Radeon di workstation1 a 1280×720 dal 50%, costano 4,3 ms, e 3,0 sono di "FSR accumulate".

**Soluzione:** compilare anche la seconda e sceglierla quando la GPU dichiara `shaderFloat16`, che `rhi` oggi non chiede. Serve un secondo SPIR-V per ogni pass, e le prove di `tests/render/UpscalerTests.cpp` su tutti e due.

### Il tremolio della TAA

Si misura con otto frame consecutivi a camera ferma, uno per ciascun punto del jitter: la sandbox è deterministica con `--capture`, quindi `--frames 120` ... `--frames 127`, con `--exposure 4.3`, danno gli otto frame. Per ogni pixel si guarda di quanto cambia la luminanza dell'immagine finale tra il più chiaro e il più scuro dei frame. Senza TAA non cambia nulla. Il 16 dicembre 2026, sulla 610M a 1280×720:

| Vista | Pixel che cambiano di almeno 8 livelli su 255, prima → dopo | Di almeno 16 livelli |
| --- | --- | --- |
| angolo | 1,44% → 0,105% | 0,27% → 0,009% |
| divano | 1,21% → 0,16% | 0,36% → 0,027% |

Restano pochi pixel di bordi molto luminosi e sottili, come l'orlo illuminato del paralume, e i dettagli sottili che si muovono, per i quali il blocco non vale. Le idee per il resto: un blocco anche per ciò che si muove, con la profondità del frame prima per riconoscere ciò che è comparso da dietro un oggetto, come fa FSR 2; un filtro di ricostruzione più largo con uno sharpening più forte.

## Gli antialiasing dell'immagine finita e l'SSAA

Il progetto ha deciso il 1º gennaio 2027 che, dopo le tappe, tutti gli antialiasing tranne la TAA vengano ottimizzati a fondo e che SMAA diventi una versione nostra. Qui c'è da dove partire. Misure sulla Radeon di workstation1, 2 gennaio 2027.

| | 1280×720 | 1920×1080 |
| --- | --- | --- |
| "FXAA" Alta | 0,46 ms | 0,93 ms |
| "SmaaEdges", "SmaaWeights" e "SMAA", Alta | 0,13 + 0,35 + 0,32 ms | 0,30 + 0,61 + 0,59 ms |
| "Tonemap" al 141%, filtro di Mitchell-Netravali | 3,5 ms | 7,9 ms |
| "Tonemap" al 200%, media di 2 × 2 | 0,92 ms | 2,1 ms |

**Soluzioni:**

1. **I pesi di SMAA solo dove c'è un bordo.** Il riferimento segna i pixel dei bordi nello stencil e salta gli altri prima dello shader. In alternativa un compute shader scrive la lista dei riquadri con un bordo e un *dispatch* indiretto li calcola. Nella stanza cambia 1 pixel su 80.
2. **L'ultimo pass di SMAA solo su quei riquadri:** gli altri pixel sono già giusti. Vale quasi tutti gli 0,32 ms, ma chiede che "Tonemap" scriva la stessa immagine che SMAA corregge, e la swapchain non si può leggere.
3. **Il filtro dell'SSAA con meno letture.** Mitchell-Netravali è separabile: due pass, uno per asse, leggono circa 12 pixel invece di 32, con un'immagine intermedia in più. Oppure letture bilineari, che ne prendono due alla volta.

**Come controllarlo:** i test di `tests/render/SmaaTests.cpp`, `FxaaTests.cpp` e `TonemapTests.cpp`, che confrontano i pixel con un riferimento.

## MSAA

### Il costo dell'MSAA

**Oggi.** Con l'MSAA (M6.6) il G-buffer ha 2, 4 o 8 campioni, e la luce si calcola in due pass: "Lighting", il campione 0 di ogni pixel e la maschera dei bordi, e "LightingEdges", tutti i campioni dei soli bordi ([render](Moduli/render.md#lantialiasing-a-campioni-multipli)). Sulla Radeon 610M, stanza a 1280×720, dalla camera della spot, in ms:

| | Senza | MSAA 2× | MSAA 4× | MSAA 8× |
| --- | --- | --- | --- | --- |
| "GBuffer" | 4,15 | 7,25 | 10,5 | 16,3 |
| "AmbientOcclusion" | 3,5 | 3,95 | 4,1 | 4,6 |
| "Lighting" + "LightingEdges" | 3,08 | 3,96 + 0,82 | 4,95 + 1,96 | 7,29 + 5,10 |
| Frame della GPU | 12,1 | 17,5 | 23,0 | 34,9 |

**Dove va il tempo.**

- "GBuffer": le scritture dei campioni, 4 volte i byte per pixel con 4 campioni. Su RADV la compressione dei target pesa: con `RADV_DEBUG=nodcc` il pass scende di 2,5 ms con 4 campioni (e "Lighting" sale), con `nofmask` sale a 12,8. È il driver.
- "Lighting": il test dei bordi legge per ogni pixel la normale e il materiale di tutti i campioni, e, nei pixel con un frammento parziale, anche albedo e profondità; costa circa 1,5 ms con 4 campioni. Il resto è il campione 0, come senza MSAA.
- "LightingEdges": il 5% dei pixel, ognuno con 4 campioni, ma sparsi: i pixel di bordo isolati riempiono male i gruppi di 2 × 2 dello shader.
- "AmbientOcclusion" legge la normale da una texture a più campioni: +0,6 ms con 4 campioni.

**Soluzioni:**

1. **Il segno dei bordi già a livello di pixel:** se "GBuffer" potesse dire in un valore per pixel che i campioni sono tutti uguali, il test leggerebbe una texture sola. Con i target a più campioni ogni frammento scrive solo i suoi campioni; servirebbe un pass che riduca il segno, che costa a sua volta (la maschera in un pass a parte costava 2,1 ms: vedi [Provate e scartate](#provate-e-scartate)).
2. **`VK_AMD_shader_fragment_mask`**, dove c'è (RADV): legge direttamente quanti frammenti diversi ha un pixel, senza leggere i campioni. Solo AMD, quindi una variante dello shader.
3. **"AmbientOcclusion" con una normale risolta** a un campione, scritta da "GBuffer" con un resolve: 3,5 MiB in più a 1280×720, e la lettura torna quella senza MSAA. Il resolve fa la media delle normali ottaedriche, che sui bordi non è una normale vera; per l'occlusione basterebbe, ma va guardato.
4. **Meno campioni sulle GPU deboli:** il preset della 610M (M17.3) può usare 2 campioni (17,5 ms) o la TAA (15,2).

**Guadagno.** Da misurare; la terza soluzione circa 0,5 ms con 4 campioni sulla 610M. **Come controllarlo:** i test di `render::Msaa` passano con le stesse soglie, e la vista "MSAA edges" segna gli stessi pixel.

## Memoria

La stanza usa 206 MiB di memoria video a 1280×720 e 288 a 2560×1440 (misurato sulla RTX 4060 il 15 dicembre 2026). Calcolato dai suoi dati:

| Cosa | Oggi | Possibile |
| --- | --- | --- |
| Texture (31, con le mipmap) | circa 12 MiB dalla vista iniziale, a 1280×720, con lo streaming (M15.3); erano 88 in BC7 con il lato fino a 2048 (M8.3), e 144 in RGBA8 fino a 1024 | vedi [Lo streaming delle texture](#lo-streaming-delle-texture) |
| Vertici (860.000) | 39 MiB | 13–16 MiB |
| Indici | 13 MiB | 8 MiB, o meno con i livelli di dettaglio |
| Target a 1280×720, occlusione compresa | 26 MiB | vedi [Memoria delle temporanee](#memoria-delle-temporanee) |

### Texture compresse

**Oggi.** Fatte in M8.3: BC7, BC5 e BC4 calcolate dal cooker, con il lato fino a 2048. Sulla stanza le texture passano da 144 a 88 MiB pur avendo fino a quattro volte i pixel; la lettura scende da 94 a 57 ms. Il tempo del frame della GPU non cambia in modo misurabile sulla Radeon "Lucienne" (31 dicembre 2026).

**Cosa resta.**

1. **Un budget nel preset delle GPU deboli** (M17.3): `r.textureBudgetMiB`, al posto di `r.textureMaxSize` a 1024 come si pensava prima di M15.3. Il budget toglie nitidezza solo quando serve.
2. **Meno disco** con `textureReduction` nel `.meta`: a 0,25 l'8% in meno per 0,8 dB. Conviene solo se il disco o il download pesano.
3. **Cottura più veloce:** 9,3 s per la stanza, sei dei quali per la BC7. Un encoder vettoriale (ISPC, `bc7e`) la farebbe in una frazione del tempo, ma è una dipendenza e un compilatore in più. Se ne riparla quando i contenuti saranno molti: oggi si ricuoce solo ciò che cambia.

### Lo streaming delle texture

**Oggi.** Fatto in M15.3. Quando una texture cambia livello si rilegge dal disco tutto ciò che deve restare, anche i livelli che sulla GPU ci sono già, e si crea un'immagine nuova. Nella stanza, sul Ryzen 3 5300U, costa 7 µs per frame in media sul thread principale; il frame peggiore, mentre la scena si carica, 2 ms (2 gennaio 2027).

**Soluzioni**, se un livello grande lo chiederà:

1. **Copiare da GPU a GPU i livelli che ci sono già:** crescendo di un livello si rilegge un quarto dei byte che si avevano, e rimpicciolendo si rilegge tutto ciò che resta. Con la copia, rimpicciolire non leggerebbe niente. Serve in `rhi` una copia tra texture dentro un caricamento asincrono.
2. **Leggere dal file solo i livelli nuovi:** oggi si legge dall'inizio, perché i livelli piccoli stanno davanti. Ha senso solo insieme alla prima.
3. **Meno tabelle dei materiali:** ogni gruppo di texture che arriva ne fa una nuova, intera. Con 31 texture non si misura; con migliaia di materiali converrebbe cambiare solo le righe toccate.

### Vertici e indici più piccoli

**Oggi.** Un vertice occupa 48 byte, tutti `float` a 32 bit, e gli indici sono sempre a 32 bit.

**Soluzioni.**

1. **Vertici da 16–20 byte**, preparati dal cooker: posizione a 16 bit per asse dentro il box della mesh, normale e tangente in codifica ottaedrica, uv a 16 bit. Cambiano `assets::MeshVertex` e la funzione che gli shader usano per leggerlo.
2. **Indici a 16 bit** dove la mesh ha al massimo 65.536 vertici: 62 mesh della stanza su 64. `rhi` ha già `IndexType::U16`.
3. **Le posizioni in un buffer a parte**, per i pass che leggono solo quelle: la shadow map (M6.3) e un eventuale passaggio della sola profondità.

**Guadagno.** Calcolato: da 53 a circa 22 MiB. Sul tempo conta soprattutto sulla 610M, dove i vertici arrivano dalla RAM di sistema: da misurare.

**Quando.** Rimandata in M8.2 (31 dicembre 2026). Con i livelli di dettaglio gli indici sono 5,6 milioni, 21 MiB: a 16 bit scenderebbero a circa 11. Ma la memoria video non manca, e M8.3 ne libera molta di più con le texture. Si fa quando una misura dice che i vertici pesano sulla banda.

### Memoria delle temporanee

**Oggi.** Ogni texture temporanea del render graph ha la sua memoria, anche quando due non servono mai nello stesso momento. Il G-buffer occupa 24 byte per pixel: 21 MiB a 1280×720, 84 a 2560×1440. Con l'MSAA 4× (M6.6) diventano 96 byte per pixel: 338 MiB a 2560×1440.

**Soluzione.** Aliasing: il grafo sa quando ogni temporanea nasce e muore, e può metterne due nella stessa memoria. Serve un allocatore nel `TexturePool` e una barriera in più a ogni riuso.

**Guadagno.** Piccolo oggi, perché quasi tutte le temporanee servono fino a "Lighting". Da rivalutare con i numeri dell'MSAA.

### `hdr` a 4 byte per pixel

**Oggi.** `hdr` è `Rgba16Float`, 8 byte per pixel, e lo toccano "GBuffer", "Lighting", "Exposure", la TAA e "Tonemap". L'alpha non serve a nessuno.

**Soluzione.** `B10G11R11_UFLOAT` (11 e 10 bit senza segno): metà della banda di `hdr` in ogni pass che lo tocca, che conta sulla 610M, dove la memoria è quella del sistema. Va controllato che le sfumature scure non prendano bande di colore, che il formato sia attachment di colore sulle GPU minime e che il blending additivo di "Lighting" lo accetti; `rhi` deve aggiungerlo. Vale anche per la storia della TAA ([Il pass della TAA](#il-pass-della-taa)).

**Regola da tenere sempre:** nessuna usage `Storage` sui target che non la usano, perché su alcune GPU spegne la compressione.

### Copie della sfera

La griglia di `--scene spheres` tiene 49 copie della stessa mesh, perché una parte porta con sé il suo materiale. Riguarda solo quella scena di prova. Anche la stanza ha tre mesh ripetute nel file (sedie e cornici, 1,8 MiB in tutto, calcolato): il cooker potrebbe riconoscerle dal contenuto. **Guadagno:** trascurabile.

## CPU

Il frame costa alla CPU 0,14 ms in `release` sul Ryzen 7 2700 (misurato il 15 dicembre 2026, stanza, dal divano): oggi il limite è sempre la GPU. Le voci che seguono contano quando le parti da disegnare diventano migliaia.

### Dati delle istanze a ogni frame

**Oggi.** `FrameGeometry::update` ricalcola per ogni istanza la matrice delle normali, il determinante e i box delle sue parti, e riscrive il buffer delle istanze, anche se nulla si è mosso e anche per ciò che poi si scarta. Con il culling fa 0,010 ms per 140 parti (misurato): con 10.000 parti sarebbero circa 0,7 ms.

**Soluzioni.**

1. **Ricalcolare solo ciò che si è mosso:** `scene` sa già quali nodi sono cambiati. La `RenderView` porterebbe un numero di versione per istanza.
2. **Un buffer che resta sulla GPU**, aggiornato solo dove serve. È ciò che chiede il culling sulla GPU (M24).
3. **Dividere il ciclo tra i lavori** del job system (M7.1): ogni istanza è indipendente. Da M7.7 `parallelFor` non alloca, quindi si può chiamare a ogni frame. È il passo con più da guadagnare: con 10.000 cubi, sulla Ryzen 3 5300U, il culling costa 0,88 ms e la copia della scena nella `RenderView` con il resto del frame 1,08, contro gli 0,70 di "GBuffer" registrato su 8 thread (misurato, 31 dicembre 2026).
4. **Otto box alla volta con le istruzioni SIMD**, o un albero di box, se il test del frustum pesa da solo.

### Disegni registrati uno per uno

**Oggi.** Una chiamata di disegno e 48 byte di push constant per parte, circa 0,12 µs l'una (misurato: 0,033 ms per 140 parti, 0,019 per 22). Con 10.000 parti sarebbero 1,2 ms.

**Soluzioni.**

1. **Disegni indiretti:** tutte le mesh in un solo buffer dei vertici e uno degli indici, e una lista di disegni in un buffer (`vkCmdDrawIndexedIndirect`; il device chiede già `multiDrawIndirect`). Una chiamata per pipeline. È la base del culling sulla GPU (M24.2).
2. **Istanze:** una chiamata per tutte le copie di una mesh. Nella stanza renderebbe poco, perché una mesh sola è usata due volte.
3. **Più thread che registrano:** fatto in M7.7, da 1024 disegni in su ([Già fatte](#già-fatte)).

### Le celle degli oggetti che si muovono

**Oggi.** `scene::CellGraph::findCells` confronta il box di un oggetto con ogni cella del livello, a ogni frame in cui l'oggetto si muove (M9.1). Con 25 celle fa 0,09 µs per oggetto. Con 938 celle fa 1,9 µs: mille oggetti in movimento costerebbero 2 ms, e i 30.000 del livello, al caricamento, 58 ms (misurato, Ryzen 3 5300U, `release`, 31 dicembre 2026). Ciò che sta fermo non costa nulla.

**Soluzioni.**

1. **Partire dalle celle di prima:** un oggetto che si muove resta nella sua cella o passa in una vicina. Si provano le celle dell'ultimo frame e quelle oltre i loro portali, e tutto il livello solo se non basta.
2. **Una griglia sul piano**, con in ogni quadrato le celle che lo toccano: serve anche al caricamento.

### La copia della scena

**Oggi.** `fillRenderView` passa tutte le istanze a ogni frame, anche quelle delle celle che non si vedono: 0,06 ms con 891 istanze, 0,39 ms con 33.755 (misurato, Ryzen 3 5300U, `release`, 31 dicembre 2026). Con l'ECS (M10.1) è scesa da 0,92, perché istanze e posizioni stanno in array compatti. La visita dei portali ne costa meno di 0,005.

**Soluzione.** Tenere per ogni cella l'elenco delle sue istanze, aggiornato quando `updateTransforms` trova le loro celle, e passare solo quelli delle celle visibili. **Guadagno:** quasi tutti i 0,39 ms nei livelli enormi, nulla in quelli di oggi.

### Quando si muove tutto

**Oggi.** `Scene::updateTransforms` visita un ramo alla volta, cercando ogni figlio negli array dei componenti. Se si muovono tutte le entità costa 1,2 ms ogni 30.000, contro gli 0,99 della scena di M9, che scorreva i nodi in fila; con 900, 0,013 ms contro 0,006 (misurato, Ryzen 3 5300U, `release`, 31 dicembre 2026). A scena ferma, o con pochi oggetti in movimento, costa invece 0,03 ms con 30.000 entità, contro 0,75.

**Soluzioni.**

1. **Un lavoro per gruppo di rami:** due rami non hanno entità in comune, quindi si calcolano su più thread. Un sistema da quattro prodotti di matrici per entità, su 8 thread, va circa quattro volte più veloce (misurato).
2. **Entità ordinate per profondità:** i genitori prima dei figli nell'array, come in M9. Va rifatto a ogni cambio di genitore.

### La fisica su un computer occupato

**Oggi.** Ogni passo della fisica si divide tra tutti i thread, anche quando si muove solo un personaggio, e il frame aspetta che finiscano tutti. Se un altro programma tiene occupato un processore, il thread che stava lì resta in coda e il frame aspetta anche lui. Misurato camminando, a 60 fps, con una build a 8 processi in corso (Ryzen 3 5300U, 8 thread, `release`, 2 gennaio 2027):

| Scena | Un thread (`--threads 1`) | Otto thread |
| --- | --- | --- |
| Il livello di prova | 0,09 ms, al più 0,2 | 2,9 ms, p95 5,8, al più 12,2 |
| La stanza | 0,18 ms, al più 3,2 | 2,2 ms, p95 5,9, al più 9,3 |
| Il livello di prova con la camera libera, niente di sveglio | 0,016 ms | 0,016 ms |

A computer fermo la differenza è piccola, ma un thread solo resta più veloce: nel livello 0,08 ms contro 0,13, nella stanza 0,16 contro 0,20.

Conta per chi prova una partita con due sandbox sullo stesso computer, e per chi gioca con un browser o un programma di registrazione aperti.

**Soluzioni.**

1. **Un thread solo finché c'è poco da fare:** prima di ogni passo si guarda quanti corpi sono svegli, e sotto una soglia Jolt lavora solo sul thread che chiama. La soglia si trova con la scena della fisica e con il livello in cui si muove tutto. Il risultato dei passi non cambia: Jolt dà lo stesso con qualsiasi numero di thread.
2. **Meno thread per la fisica**, anche quando c'è molto da fare: lasciarne liberi due aiuta gli altri programmi e il driver.

### L'interpolazione di ciò che si muove

**Oggi.** `game::interpolateMotion` calcola a ogni frame la posa di ogni oggetto in movimento tra gli ultimi due passi, e la scrive nel suo `Transform`: 0,07 ms con 1.000 oggetti che girano, 1,3 ms con 20.000 (misurato con `--copies N --spin 90`, passi compresi, Ryzen 3 5300U, `release`, 31 dicembre 2026). Quasi tutto è l'interpolazione sferica delle rotazioni (`glm::slerp`), con un arcocoseno e tre seni per oggetto. Poi `updateTransforms` ricalcola le posizioni nel mondo ([Quando si muove tutto](#quando-si-muove-tutto)).

**Soluzioni.**

1. **Rotazioni vicine, conto semplice:** tra due passi un oggetto gira quasi sempre di pochi gradi, e lì la media normalizzata dei due quaternioni è indistinguibile da quella sferica. Quella sferica resta per gli angoli grandi.
2. **Su più thread:** `World::parallelEach`, perché ogni oggetto è indipendente.

### Il confronto degli oggetti condivisi

**Oggi.** Chi ospita una partita confronta 30 volte al secondo tutti i campi di tutti gli oggetti condivisi, anche di quelli fermi (`net::WorldHost`, MR.3). Con 3 ospiti costa 0,27 ms per frame, in media, con 2000 oggetti fermi, e 0,013 con 100 (misurato, Ryzen 3 5300U, `release`, 2 gennaio 2027). Si manda un frame sì e uno no, e il frame che manda costa il doppio. Chi gioca da solo non paga niente.

**Soluzioni.**

1. **Saltare chi dorme:** un `Motion` fermo da più passi non può essere cambiato, e lo dice già con `m_settled`. Serve un modo, per ogni tipo condiviso, di dire "da allora non sono cambiato".
2. **Dividere il confronto tra i due frame:** metà degli oggetti per volta. Il frame peggiore costa la metà, e il ritardo cresce di un sessantesimo di secondo per metà degli oggetti.
3. **Su più thread:** ogni oggetto si confronta da solo; l'invio resta in serie.

**Quando:** quando una partita vera condivide più di 1000 oggetti.

### La luce delle sonde per chi sta fermo

**Oggi.** `game::LevelLight::lightInstances` chiede a `scene::probeLight` la luce di ogni oggetto senza lightmap, a ogni frame, anche se l'oggetto non si è mosso. Costa 1,0 µs per oggetto (misurato, Ryzen 3 5300U, `release`, 1º gennaio 2027). Nella stanza sono una ventina, quasi tutti vetri fermi: niente. Con 1.000 sarebbe 1 ms per frame.

**Soluzioni.**

1. **Ricordare la luce di ogni oggetto**, insieme al punto in cui l'ha presa, e chiederla di nuovo solo quando si sposta di qualche centimetro.
2. **Su più thread:** ogni oggetto è indipendente dagli altri.
3. **Solo per gli oggetti visibili:** oggi la si calcola prima del culling.

**Quando:** quando un livello vero ne ha qualche centinaio.

### L'altezza delle voci

**Oggi.** Una voce con l'altezza diversa da 1 si ricampiona a ogni blocco e costa 3,3 µs invece di 0,4: 64 voci così usano il 2% di un core del thread dell'audio (misurato, Ryzen 3 5300U, `release`, 31 dicembre 2026).

**Soluzioni.**

1. **Niente,** finché le voci sono 64: il limite scelto per l'audio è il 10% di un core.
2. **Togliere il filtro passa basso** del ricampionamento di miniaudio (`ma_engine_config.pitchResampling.linear.lpfOrder`): costa meno, ma un suono alzato di altezza può stridere. Va ascoltato.

### Il dispositivo audio aperto dal thread principale

**Oggi.** `audio::Output` apre il dispositivo in 21 ms (misurato, stessa macchina, PulseAudio): all'avvio non si nota, ma quando un dispositivo sparito ritorna è uno scatto di un frame o due.

**Soluzione.** Aprirlo in un job a priorità bassa, e far usare il dispositivo nuovo al frame in cui è pronto.

### Ricostruzione della swapchain

**Oggi.** Quando la finestra cambia dimensione o cambia il vsync, `rhi` aspetta che la GPU sia ferma (`vkDeviceWaitIdle`): uno scatto di uno o due frame.

**Soluzione.** Distruggere la vecchia swapchain quando i suoi frame sono finiti, come già si fa per buffer e texture, con `VK_EXT_swapchain_maintenance1` dove c'è. **Guadagno:** uno scatto in meno in un momento in cui l'immagine salta comunque.

### Atlante dei font di ImGui

**Oggi.** Quando compaiono glifi nuovi si ricarica tutta la texture e la CPU aspetta la GPU. Succede di rado, e solo con il pannello aperto.

**Soluzione.** Copiare solo il rettangolo cambiato, da un buffer del frame.

## Caricamento

### Immagini più veloci da preparare

**Oggi.** La stanza si carica in 2,5 s in `release` e 11,8 in `debug` sul Ryzen 7 2700 (misurato il 15 dicembre 2026). Le immagini si preparano una alla volta, su un solo thread, e prendono quasi tutto il tempo. Dentro `loadGltf` (2,2 s, `release`):

| Cosa | Tempo | Parte |
| --- | --- | --- |
| Mipmap delle 31 immagini (56 milioni di pixel) | 1,43 s | 65% |
| Decodifica delle immagini (26,5 MB, quasi tutte JPEG) | 0,64 s | 29% |
| File, vertici, tangenti e box | 0,14 s | 6% |

Pesano quindi le mipmap, non la decodifica: ogni canale di ogni pixel torna in sRGB con un `pow`.

Il caricamento sulla GPU costa solo 63–73 ms. Sul portatile con la Radeon 610M la stanza si apre in circa 2,3 s in `release` (misurato il 15 dicembre 2026): 2,0 per leggere il `.glb` e 0,1–0,4 per la GPU.

**Soluzioni.**

1. **Mipmap più veloci:** una tabella al posto di `pow` e un ciclo apposta per i lati pari, in `downsample` (`engine/assets/src/Image.cpp`). Provato fuori dal repository il 15 dicembre 2026 su immagini delle stesse misure: da 1119 a 341 ms, con gli stessi byte. È piccola e si somma alle altre.
2. **Un lavoro per immagine** nel job system (M7.2), già nel piano: le immagini sono indipendenti. Con 8 core, stimato sotto il mezzo secondo; l'immagine più grande da sola ne prende 0,16.
3. **Il cooker** (M8.2, M8.3), fatto: a runtime si leggono texture già compresse e con le mipmap, e resta solo zstd da decomprimere. La stanza si legge in 57 ms.
4. **Caricare mentre il gioco gira** (M8.5), fatto: la finestra disegna subito e la stanza arriva in circa 200 ms, senza un frame più lungo del doppio della mediana.

### La copia nello staging durante un caricamento

**Oggi.** Misurato il 31 dicembre 2026 sulla stanza, Ryzen 3 5300U con la Radeon "Lucienne", `release`. Il thread principale copia fino a 8 MiB a frame dalla memoria di sistema all'anello di staging: 1,2 ms se nessun altro lavora, fino a 6 mentre gli altri thread decomprimono i file, perché la memoria è condivisa. È quasi tutto ciò che un frame di caricamento costa in più.

**Soluzioni.**

1. **Decodificare direttamente nell'anello**, senza passare da un vettore: la copia sparisce dal thread principale. Chi decodifica deve però chiedere il posto a `rhi` prima di sapere se il file è buono, e `assets` non conosce la GPU: serve un'interfaccia tra i due.
2. **Copiare in un lavoro** del job system, che finisce prima della sottomissione. Più semplice, ma il frame lo aspetta comunque se è breve.
3. **Meno MiB per frame** (`r.uploadMiBPerFrame`): con 4 il caricamento dura 250–260 ms invece di 200, e il frame più lungo non cambia. Con 16 dura 127 ms, con un frame da 17–19 ms.

**Quando.** Se le misure lo chiedono. Con lo streaming delle texture (M15.3) si copia anche durante il gioco, ma poco: camminando nel livello di prova il frame peggiore spende 0,5 ms.

### I lavori lunghi che capitano dentro un frame

**Oggi.** Non misurato: è un rischio letto nel codice. Quando un frame con molti disegni aspetta i suoi lavori, il thread principale aiuta, e può prendere un file da decodificare, che dura millisecondi. La stanza ha 56 disegni, sotto i 512 che servono a dividerli su più thread, e quindi non succede.

**Soluzioni.** Lavori a bassa priorità per la decodifica, che chi aspetta non prende: enkiTS ha le priorità, `JobSystem` non le mostra ancora.

**Quando.** Con i livelli grandi (M9), se lo storico dei frame lo fa vedere.

### I modelli di un livello letti in parte

**Oggi.** Un livello (M12.3) carica tutte le mesh e le immagini dei suoi modelli, anche quelle che nessun nodo usa. Con i livelli di oggi non costa nulla: hanno un modello ciascuno e lo usano tutto. Costerà con un modello che fa da libreria di pezzi, di cui un livello ne usa pochi.

**Soluzioni.** In `scene::buildLevel` si tengono solo le mesh che i nodi indicano, con i loro materiali e le loro immagini: i GUID dicono già quali sono. L'editor invece le vuole tutte, per poterle collocare.

**Quando.** Con il primo livello fatto di una libreria di pezzi: si confrontano la memoria video e il tempo di caricamento con quelli del solo usato.

### Memoria di sistema dopo il caricamento

**Oggi.** Misurato il 30 dicembre 2026 sulla stanza, Ryzen 3 5300U, `release`, con un programma che chiama solo `loadGltf`:

| Dati dell'asset | In uso | Riservati |
| --- | --- | --- |
| Pixel delle immagini | 120,1 MiB | 284,9 MiB |
| Vertici | 39,4 MiB | 50,8 MiB |
| Indici | 13,2 MiB | 20,5 MiB |

- **Metà della memoria riservata non serve.** Un'immagine oltre 1024 pixel si prepara intera e poi scarta i livelli grandi con `erase`, che non restituisce la memoria (`engine/assets/src/Image.cpp`). Vertici e indici crescono raddoppiando.
- **La memoria liberata resta al processo.** Liberato l'asset, il processo occupa ancora 251 MiB con 0,1 in uso: l'allocatore di glibc la tiene per dopo. Con `malloc_trim(0)` scende a 5. Nella sandbox, a scena caricata, `malloc` ha 3 MiB in uso e ne trattiene 128 liberi: il processo ne occupa 168, e 59 dopo `malloc_trim`. In altre tre prove, senza display, è passato da 203–265 MiB a 102–142.

**Soluzioni.**

1. **Copiare solo i livelli tenuti** in un vettore della misura giusta, e riservare vertici e indici prima di riempirli (`cgltf` dice quanti sono). Toglie quasi tutto il riservato in più; non cambia ciò che resta dopo.
2. **`malloc_trim(0)` dopo il caricamento**, solo con glibc: una riga, che costa 13–18 ms, ma va deciso dove. Il punto giusto è il programma, o il futuro cambio di livello (M12).
3. **Un altro allocatore.** Provato mimalloc 3.7.3 (M7.4, note in [TODO.md](../TODO.md)): carica la stanza in 0,1 s in meno, ma di suo tiene ancora più memoria, 522 MiB; se la restituisce subito il guadagno sparisce.
4. **Il cooker** (M8.2, M8.3): a runtime non si decodifica più nulla, e i dati vanno alla GPU senza una copia intera in RAM.

**Come controllarlo:** "System memory" e "Scene on the GPU ... from N MiB" nel log della sandbox.

## Sviluppo

### Il path tracer delle lightmap

- **Costo di oggi:** 764 ms per un campione di ogni texel della stanza, sulla Radeon del Ryzen 3 5300U con le ray query emulate: 256 campioni sono 3 minuti, e i 1.024 del risultato finale circa 13 minuti. Con 256 un texel tipico sbaglia ancora del 16% prima del denoiser. Misurato il 1º gennaio 2027; la RTX 4060 è da misurare.
- **Soluzioni**, dalla più promettente:
  1. campioni distribuiti in modo più regolare (una sequenza di Sobol o R2, spostata a caso per ogni texel) almeno per il primo rimbalzo: meno rumore con lo stesso tempo;
  2. fermarsi prima nei texel che hanno già poco rumore;
  3. leggere i colori delle superfici da un livello piccolo delle texture, invece che dal più grande, tranne per i buchi delle maschere;
  4. strutture più piccole con la compattazione: oggi quelle della stanza sono 112 MiB.
  5. raggi che puntano alle superfici luminose, come oggi alle lampade: oggi un cammino le trova per caso. Nella scatola di Cornell, illuminata da un pannello di 50×40 cm, con 256 campioni l'immagine è ancora a 3,2 livelli su 255 da quella con 4.096, e con 1.024 a 1,6 (misurato il 1º gennaio 2027). Serve un elenco dei triangoli che emettono, scelti in base a quanta luce danno, e la stessa luce non va contata due volte quando un cammino li trova anche da sé. Gioverebbe anche alle sonde, che non hanno un denoiser: nella stanza, con 512 campioni, quella tipica sbaglia del 6,5% e una su cento del 18%, quasi sempre vicino a un pannello piccolo.
- **Provato e scartato:** far partire una parte dei cammini dalle lampade invece che dai texel. La luce in media è la stessa, ma a parità di tempo il rumore è più alto.
- **Quando:** dopo la misura sulla RTX 4060. Il denoiser c'è da M14.3: con lui servono 1.024 campioni perché gli aloni spariscano, o quasi.

### La GPU ferma tra un passo e l'altro di `kay-bake`

- **Costo di oggi:** `kay-bake` manda un passo di raggi, aspetta che finisca e prepara il prossimo; intanto la GPU non fa niente. Con passi di 100 ms si nota poco. Con quelli di 25 ms, che l'editor usa per restare fluido, il calcolo rallenta di circa un quinto, e con 12 ms di oltre un terzo. Misurato il 1º gennaio 2027 sulla Radeon del Ryzen 3 5300U.
- **Soluzione:** tenere sempre due passi in coda, e aspettare il primo mentre gira il secondo. In `rhi` serve un invio che non aspetta: `submitImmediate` oggi aspetta sempre.
- **Guadagno:** quasi tutto quel quinto, mentre si lavora nell'editor.
- **Come controllarlo:** il file `.lightmaps` resta identico, e i frame dell'editor durano come prima.

### I texel delle lightmap che nessuno vede

- **Costo di oggi:** nella stanza 378.000 texel su 790.776 non ricevono nessuna luce. Un terzo della pagina è di due oggetti che dal dentro non si vedono, l'esterno dei muri ("Walls outside") e il sopra del soffitto ("Ceiling top"). Si calcolano, si comprimono e occupano memoria come gli altri: quei due da soli circa 1,2 MB su 3,8. Misurato il 1º gennaio 2027.
- **Soluzioni:**
  1. escluderli a mano nel livello, che si può già fare (`lightmapDensity` a 0, anche dall'ispettore dell'editor);
  2. dopo i primi campioni, togliere dal calcolo i texel che non hanno ricevuto nessuna luce e non hanno vicini illuminati: risparmia tempo, non memoria;
  3. fare un secondo atlante, più piccolo, con i soli pezzi che hanno ricevuto luce.
- **Guadagno:** fino a metà del tempo, e un terzo della memoria, in un livello come la stanza.
- **Come controllarlo:** "million texels" nel log di `kay-bake` e la dimensione del file `.lightmaps`; le viste della stanza dall'interno restano uguali.

### Durata dei test

**Oggi.** Una passata della suite dura un minuto: 61 s in `debug` e 50 in `release` sulla RTX 4060 (misurato il 15 dicembre 2026 con `kay-tests --duration=true`), e `ctest` la ripete su llvmpipe. Circa 110 casi su 241 creano un `rhi::Device`, e ogni creazione costa circa 0,3 s nel driver NVIDIA, anche senza validation: più di metà del tempo. Nessun caso supera i 2,5 s.

**Soluzioni.**

1. **Dividere la suite in più voci di ctest**, con `--first` e `--last` di doctest, da lanciare insieme con `ctest --parallel`. Provato a mano: 26 s con quattro processi, 23 con otto. Attenzione: con quel filtro doctest scrive comunque 241 casi passati in ogni processo, quindi il numero nel log non dice quanti ne ha eseguiti.
2. **Un device condiviso** tra i casi che non ne provano la creazione. Si somma alla prima, ma un caso può lasciare qualcosa a quello dopo.

### La sovrapposizione del disegno di debug

**Oggi.** Con delle linee, "Tonemap" legge in ogni pixel anche l'immagine `Rgba8Srgb` del pass "DebugDraw" e la sovrappone. Sulla RTX 4060 costa quasi niente (0,002 ms a 1280×720), sulla 610M 0,16–0,22 ms, più del pass che disegna le linee (0,06 ms; misurato il 16 dicembre 2026 con `--debug-draw boxes,lights`). Conta solo mentre si guarda il disegno di debug.

**Soluzioni.**

1. **La sovrapposizione solo dove ci sono linee:** "DebugDraw" segna in un buffer i riquadri di 16 × 16 pixel che ha toccato, e "Tonemap" legge l'immagine solo lì. Dal divano, con i box e le luci, gran parte dell'immagine resta senza linee.
2. **Le linee disegnate dopo "Tonemap"**, direttamente sulla sua immagine, con la profondità del G-buffer: costano solo dove ci sono. Va controllato che i colori restino quelli chiesti, che oggi la sovrapposizione dopo la curva e il dithering garantisce, e che la cattura le contenga ancora.

**Guadagno.** 0,16–0,22 ms sulla 610M, solo con il disegno di debug acceso. **Come controllarlo:** i test di `render::DebugDraw` sulla GPU passano, e la cattura con `--debug-draw boxes,lights` resta identica.

**Fatte in M7.0** le soluzioni 1 e 3, sulla 610M a 1920×1080 (16 e 17 dicembre 2026), con la regola dei blocchi per le fessure sottili; i numeri sono in [Già fatte](#già-fatte):

- **Alta a mezza risoluzione è il default** su ogni GPU, non solo su quelle deboli: costa meno di Media a piena risoluzione anche sulla RTX 4060 (0,75 ms contro 0,92 a 2560×1440, misurato il 15 dicembre) e si avvicina di più a Ultra. Lo scarto da Ultra della vista `ambient-occlusion`: 0,029, 0,029 e 0,027 dalla spot, dal divano e dall'angolo, contro 0,027, 0,037 e 0,038 di Media a piena risoluzione; Media e Bassa a mezza risoluzione arrivano a 0,040–0,051.
- **La copia della profondità e della normale a mezza risoluzione** ("AmbientOcclusionDepth"): il primo pass legge punti vicini in memoria come a piena risoluzione.
- **Un difetto visto e corretto:** con la profondità del solo pixel in alto a sinistra di ogni blocco, lungo le fessure larghe un pixel, come quella tra le ante, si vedeva una fila di puntini scuri: la fessura vinceva nei blocchi dove attraversava quel pixel e non negli altri. Oggi il blocco sceglie la superficie che copre più pixel, e a pari pixel la più rivolta alla camera.
- **La salita a piena risoluzione dentro "Lighting"** (soluzione 3, seconda riga) è stata provata e scartata: [Provate e scartate](#provate-e-scartate).

Restano da fare le soluzioni 2 (meno conti per gli stessi campioni), 5 (piramide della profondità, M32.1) e 6 (16 bit e riquadri).

### Le forme di collisione nel disegno di debug

**Oggi.** Con `--debug-draw collision` la sandbox richiede a ogni frame tutti i triangoli entro 20 m dalla camera, al più 60.000, e ne fa tre linee l'uno. Nella stanza la CPU per frame passa da 0,7 a 9,1 ms (misurato il 31 dicembre 2026 in `release` sul Ryzen 3 5300U); nella scena della fisica, che ha forme semplici, da 0,6 a 1,2. Non è misurato quanto vada nella raccolta e quanto nelle linee. Conta solo mentre si guardano.

**Soluzioni.**

1. **Tenere le linee di ciò che non si muove mai**, e rifarle solo quando la camera si sposta di qualche metro: nella stanza sono quasi tutte.
2. **Ogni spigolo una volta sola:** due triangoli vicini disegnano due volte quello in comune. Dimezza circa le linee.

**Come controllarlo:** "CPU time" con `--debug-draw collision --frames 300`, e la cattura identica.

### Conti a 16 bit in "Lighting" e "TAA"

**Oggi.** Sulla 610M "Lighting" (6,6–6,9 ms a 1080p) e "TAA" (4,9–5,2) sono limitati dai calcoli ([Il costo di ogni luce sulla 610M](#luci-che-non-arrivano), [Il pass della TAA](#il-pass-della-taa)). Era la sotto-tappa M7.0b, una prova decisa il 17 dicembre 2026 e rimandata lo stesso giorno, prima di scrivere codice: si fa quando il progetto lo decide.

**Base di partenza** (build `release` di `3b09f48`, Mesa 26.2.8, `RADV_DEBUG=shaderstats`):

| Shader | VGPR | Istruzioni | Vettoriali (VALU) | Wave per SIMD |
| --- | --- | --- | --- | --- |
| "Lighting" `psMain` | 40 | 435 | 302 | 24 |
| "Lighting" `psMainMultisampled` / `psMainEdges` | 48 / 56 | 603 / 542 | 360 / 351 | 20 / 18 |
| "TAA" `csMain` (2048 byte di memoria condivisa) | 40 | 649 | 468 | 24 |

**Già chiaro:**

- `kay_add_shaders` scrive uno SPIR-V per sorgente, con tutti i suoi entry point. La capability `Float16` vale per tutto il modulo e un device senza `shaderFloat16` lo rifiuta (VUID-VkShaderModuleCreateInfo-pCode-08740): la variante a 16 bit vuole un modulo suo, con un sorgente in più o una variante in CMake (per esempio `-D KAY_HALF=1`, da verificare con i moduli importati).
- `shaderFloat16` sta in `VkPhysicalDeviceVulkan12Features`; vk-bootstrap ha `enable_extension_features_if_present`, ma va controllato come si combina con la struttura 1.2 già richiesta in `Device.cpp`.
- Chi la fa veloce: le AMD con i conti a coppie (Vega, RDNA, quindi la 610M e lo Steam Deck), le Intel recenti e le NVIDIA Turing, due operazioni al posto di una; le Ampere e le Ada, come la RTX 4060, alla stessa velocità dei 32 bit; le GTX 10 molto più lente. Serve una regola per GPU, in un solo punto, e una variabile d'ambiente che la forzi per i test e le misure.
- La D di GGX per le superfici lisce (alpha² circa 4·10⁻⁶) supera il massimo dei 16 bit (65504): D e visibilità restano a 32 bit, o si limitano come fa Filament (`saturateMediump`). Posizioni, profondità, attenuazione e somma della luce restano a 32 bit.
- Nella TAA i colori sono compressi da Karis in [0, 1) e in YCoCg, adatti ai 16 bit anche nel riquadro della memoria condivisa; la varianza (E[x²] − E[x]²) perde cifre a 16 bit e va controllata.

**Come provarla.** Prima un prototipo economico, la sola TAA con i colori e il riquadro a 16 bit, misurato sulla 610M contro la base (tempo del pass in tre prove alternate e statistiche di RADV). Solo se rende: la funzione facoltativa in `rhi`, la regola delle GPU, la variante di "Lighting", i test con le due varianti e un test che le confronta. Se non rende, va in [Provate e scartate](#provate-e-scartate).

**Ricerca interrotta.** Il 17 dicembre quattro agenti hanno cominciato a studiare Slang e SPIR-V (provati con `slangc`), i driver (RADV/ACO, NVIDIA, llvmpipe), come riconoscere le GPU veloci a 16 bit e la precisione di ogni valore dei due shader; sono stati fermati prima della fine, senza risultati consolidati. Le trascrizioni, finché Claude Code le conserva, sono in `~/.claude/projects/-home-alec-Documenti-project-KayEngine/7270394f-2254-43fd-af30-59caaa2bf148/subagents/workflows/wf_d7c74512-ae1/` (un file `agent-*.jsonl` per agente, il nome nel `.meta.json` accanto).

**Guadagno.** Da misurare: dal 5 al 25% dei due pass, stimato, se il compilatore raggruppa i conti a coppie. **Attenzione:** la variante raddoppia gli shader da mantenere.

## Valgono per tutto il renderer

- **Preset di qualità (M17.3).** Ogni tecnica ha una versione economica e un interruttore: è il modo più sicuro per reggere la macchina minima.
- **Varianti degli shader.** Costanti note alla compilazione al posto delle push constant: cicli srotolati e rami in meno. Serve una strada comune in `rhi` (costanti di specializzazione), utile all'occlusione, a "Lighting" e alla TAA.
- **Conti a 16 bit.** Rendono sulle AMD recenti, come la 610M, e sulle Turing; su Ampere e successive, compresa la RTX 4060, vanno alla stessa velocità dei 32 bit, e le GTX 10 li fanno lenti. Sempre facoltativi, con una variante dello shader.
- **Coda compute asincrona.** Per l'occlusione, l'esposizione e i cluster mentre la GPU disegna le ombre. Rende soprattutto sulle GPU dedicate; oggi c'è una coda sola (ARCHITECTURE.md §4).

## Già fatte

| Cosa | Dove | Guadagno misurato |
| --- | --- | --- |
| Luci per cluster: ogni pixel calcola solo le luci che arrivano nel suo blocco della vista | `light_clusters.slang`, `LightClustersPass`, M9.3 | "Lighting" da 1,00 a 0,60 ms con 8 luci, da 5,15 a 0,92 con 64, da 19,4 a 1,7 con 256 e da 78,9 a 1,75 con 1024 in 40 stanze, con il pass nuovo e la lettura della riga qui sotto compresi (Radeon "Lucienne" a 1280×720) |
| Le luci di un cluster lette una volta per gruppo di pixel (subgroup) | `lighting.slang`, dopo M9.3 | "Lighting" da 1,14 a 0,89 ms con 64 luci, da 2,09 a 1,59 con 256, da 1,23 a 0,97 nella stanza e da 11,4 a 7,1 con 32 luci che arrivano ovunque; con l'MSAA a 4 campioni −13% (Radeon "Lucienne" a 1280×720) |
| Celle e portali: non si disegna ciò che sta nelle stanze che non si vedono, e "Lighting" non ne riceve le luci | `scene::VisibleCells`, `engine/game/src/SceneView.cpp`, M9.2 | Frame della GPU da 6,9 a 5,2 ms nel livello da 25 celle, da 6,6 a 4,0 in quello da 938, dove la CPU passa da 7,1 a 2,3 (Radeon "Lucienne" a 1280×720) |
| Frustum culling: non si disegnano le parti fuori dall'inquadratura | `FrameGeometry`, `GBufferPass`, M6.1 | "GBuffer" a 1280×720: −47% dal divano, −64% dalla parete, −4% dall'angolo; a 2560×1440 −22, −27 e −2% (RTX 4060) |
| Ciò che della BRDF non dipende dalla luce, calcolato una volta per pixel | `common/brdf.slang`, M5.2 | −4% di "Lighting" con 32 luci (RTX 4060) |
| I conti del GTAO in due dimensioni | `ambient_occlusion.slang`, M5.3 | Da 3,8 a 3,3 ms a qualità Media, da 21,0 a 13,6 a Ultra (610M) |
| Il filtro del GTAO con i `Gather`: 10 letture al posto di 23 | `ambient_occlusion.slang`, M5.3 | Da 2 a 1 ms a piena risoluzione, da 3 a 1 a metà (610M) |
| L'esposizione automatica conta un pixel ogni quattro, e somma prima nella memoria del gruppo | `exposure.slang`, M5.4 | Da 0,54 a 0,19 ms, con lo stesso EV100; 1,8 ms con le atomiche dirette sul buffer (610M) |
| Cache delle pipeline su disco | `rhi`, M2.3 | Da 30 a 0,3 ms per pipeline, dal secondo avvio |
| La TAA come compute shader, con il riquadro di ogni gruppo nella memoria condivisa, i pesi del filtro dalla CPU e la storia ferma letta con un `Load` | `taa.slang`, `TaaPass`, dopo M6.5 | Da 3,30–3,38 a 2,26–2,28 ms a camera ferma, da 3,44–3,48 a 2,59–2,60 in movimento, con il filtro e il blocco in più (610M) |
| L'occlusione ambientale Alta a mezza risoluzione come default, con la copia della profondità e della normale di ogni blocco di 2 × 2 pixel ("AmbientOcclusionDepth") | `ambient_occlusion.slang`, `AmbientOcclusionPass`, `RenderSettings`, M7.0 | Tutti i pass dell'occlusione da 10,6–11,6 a 5,2–5,5 ms a 1920×1080 dalla spot, più vicina a Ultra (610M, con l'alimentatore, 17 dicembre 2026) |
| La velocity solo per ciò che si muove; per il resto la TAA la ricava dalla profondità, con una matrice calcolata dalla CPU | `GBufferPass`, `FrameGeometry`, `taa.slang`, `TaaPass`, `rhi::GraphicsPipelineDesc::keptColorTargets`, M7.0 | "GBuffer" con la TAA −0,5 ms dalla spot, −1,5 dall'angolo, −0,6 con la camera che gira e −0,8 camminando dal divano; "TAA" uguale da ferma, +0,2 ms in movimento (610M a 1920×1080, 16 dicembre 2026, a batteria) |
| I disegni di "GBuffer" e "Shadow" registrati su più thread, con almeno 512 disegni per thread | `RenderGraph`, `rhi::CommandList::beginPart`, M7.7 | CPU di "GBuffer" −36% e del frame −13% con 10.000 cubi, a 1280×720; niente nella stanza, che ne disegna 56 (Ryzen 3 5300U, Radeon "Lucienne") |
| Mesh riordinate, livelli di dettaglio e solidi chiusi, calcolati dal cooker | `import::optimizeMesh`, `FrameGeometry::partsInside`, M8.2 | GPU del frame −0,8 e −1,1 ms a 1280×720 rispetto alla scena letta dal sorgente (Radeon "Lucienne", 31 dicembre 2026) |
| Texture compresse in BC7, BC5 e BC4, con zstd sul disco | `import::buildTexture`, `assets::readKtx2`, `rhi`, M8.3 | Memoria delle texture della stanza da 144 a 88 MiB, con il lato fino a 2048 invece di 1024; lettura da 94 a 57 ms (Ryzen 3 5300U, Radeon "Lucienne", 31 dicembre 2026) |
| Immagini già decodificate e con le mipmap, lette dai file cotti | `kay-cook`, `assets::loadCookedScene`, M8.2 | Lettura della stanza da 573 a 67 ms, memoria di sistema dopo il caricamento da 229 a 98 MiB (Ryzen 3 5300U) |
| Un thread solo legge, e i lavori decomprimono e decodificano, da un pacchetto che si legge in sequenza | `io::AsyncReader`, `io::Package`, M8.4 | Stanza letta dal disco in 72 ms contro 81–110 degli altri modi; con 4 thread e i file in memoria, 54 contro 91 (Ryzen 3 5300U, 31 dicembre 2026) |
| La scena si carica mentre i frame vanno avanti, con blocchi di memoria video da 8 MiB invece di 64 e i file letti liberati dai lavori | `rhi` (`DeviceUpload.cpp`), `render::GpuAssets`, `sandbox::SceneLoader`, M8.5 | Il frame più lungo durante il caricamento da 19–22 a 10–13 ms; memoria video riservata da 256 a 219 MiB, per 211 in uso (Radeon "Lucienne", 31 dicembre 2026) |

## Provate e scartate

| Cosa | Perché no |
| --- | --- |
| SSAA: i pesi delle colonne del filtro calcolati una volta per riga, in un array (M16.3) | "Tonemap" al 141% da 3,5 a 3,9 ms a 1280×720 sulla Radeon di workstation1: leggere l'array costa più che rifare il conto |
| Un secondo test del culling sugli assi del box (M6.1) | Su 300 camere a caso nella stanza i cinque piani tengono 42,1 parti in media; con il secondo test 41,9; quelle con almeno un triangolo inquadrato sono 40,5. I falsi positivi sono troppo pochi |
| Disegnare dalla parte più vicina alla più lontana, misurando dal punto più vicino del box o dal centro | Peggiora: 2,03 e 2,35 pixel calcolati per ogni pixel dal divano, contro 1,51 senza ordinare ([Ordine dei disegni](#ordine-dei-disegni)) |
| Non pulire i tre target del G-buffer che la geometria copre comunque (`LoadOp::DontCare`) | Nessuna differenza sulla RTX 4060, a 1280×720 e a 2560×1440: la pulizia è già gratis |
| Campioni del GTAO più vicini, o senza lo schema delle direzioni (M5.3) | Sulla 610M il costo non cambia: il primo pass è limitato dai calcoli, non dalla memoria |
| Più immagini nella swapchain, contro gli fps bassi durante la condivisione dello schermo (M3.5) | Con 4 o 5 non cambia nulla: è KWin a rallentare ([ARCHITECTURE.md §9](../ARCHITECTURE.md#9-stato)) |
| GTAO senza il limite ai bordi dell'immagine (M5.3) | Nessuna differenza di costo sulla 610M, e la lettura fuori dall'immagine diventa indefinita |
| Esposizione: un blocco di 8 × 8 pixel ogni quattro, invece di un pixel ogni quattro (M5.4) | Solo 0,02 ms in meno sulla 610M, e i buchi tra i blocchi sono larghi |
| TAA: i 3 × 3 vicini in due passate nella memoria condivisa, prima le righe e poi le colonne | Più lenta, 3,34 ms invece di 2,1 sulla 610M: con gruppi di 64 thread i cicli da 80 e 100 elementi costano due giri interi, e le scritture nella memoria condivisa pesano più delle somme risparmiate |
| TAA: il filtro di ricostruzione largo come quello di Unreal, exp(−2,29 d²) | Trema meno (0,09% dei pixel oltre 8 livelli invece di 0,18, senza il blocco), ma l'immagine ferma si allontana dalla media dei frame con il jitter oltre la soglia dei test: 54% dell'errore senza antialiasing, contro il 30% ammesso |
| MSAA: la luce in un pass solo, con il ciclo sui campioni nei pixel dei bordi (M6.6) | 9,3 ms sulla 610M con 4 campioni, contro 6,9 dei due pass: una wave con un solo pixel di bordo aspetta i suoi campioni, e le wave toccate dai bordi sono molte più dei pixel |
| MSAA: la luce in compute, con i pixel dei bordi raccolti nella memoria condivisa e ridistribuiti ai thread del gruppo (M6.6) | 16–18 ms sulla 610M: 72 registri e la memoria condivisa dimezzano l'occupazione, e la scrittura in una storage texture costa già 0,8 ms; wave32 non cambia nulla |
| MSAA: la maschera dei bordi in un pass a parte, solo profondità, prima di "Lighting" (M6.6) | 7,5 ms in tutto contro 6,9: la maschera da sola costa 2,1 ms, perché legge di nuovo i campioni che "Lighting" leggeva comunque |
| MSAA: il segno dei frammenti parziali come solo criterio dei bordi (M6.6) | Segna tutti gli spigoli dei triangoli, il 13% dei pixel della stanza invece del 5%: "LightingEdges" costava 3,9 ms invece di 1,96 |
| GTAO: lo schema delle direzioni che cambia a ogni frame, lasciato da mediare alla TAA (M7.0) | Non toglieva i puntini lungo le fessure sottili, che venivano dalla mezza risoluzione, e l'immagine cambiava da un frame all'altro il 12% in più (scarto tra frame consecutivi 0,00147 contro 0,00130, 610M a 1920×1080) |
| GTAO: nel filtro, ignorare un pixel isolato più scuro dei vicini (M7.0) | Nessun effetto sui puntini lungo le fessure: il difetto stava nella scelta della profondità di ogni blocco, corretta in "AmbientOcclusionDepth" |
| Velocity di ciò che sta fermo ricostruita nella TAA con le tre matrici delle costanti del frame, lette per ogni pixel (M7.0) | "TAA" da 5,3 a 8,6–9,4 ms sulla 610M a 1920×1080, più di quanto "GBuffer" risparmiava. Con una matrice di 3 righe calcolata dalla CPU e niente conti a camera ferma costa come prima ([La velocity di ciò che sta fermo](#la-velocity-di-ciò-che-sta-fermo)) |
| Lo sharpening di "Tonemap" con il campionamento nearest invece del bilineare (M7.0) | Nessun guadagno sulla 610M a 1920×1080: 1,61 ms contro 1,55; il costo sono le letture, non il filtro |
| Le parti di "GBuffer" ordinate per distanza dalla camera, per l'angolo più lontano o per il punto più vicino del box (M7.0) | Sulla 610M a 1920×1080 l'angolo più lontano toglie 0,8 ms dall'angolo e ne aggiunge 1,4 quando la camera gira; il punto più vicino peggiora quasi ovunque ([Ordine dei disegni](#ordine-dei-disegni)) |
| GTAO: la salita a piena risoluzione dentro "Lighting", senza il pass "AmbientOcclusionUpsample" e la sua immagine (M7.0) | Sulla 610M a 1920×1080, con l'alimentatore, "Lighting" passava da 6,6–6,9 a 7,6–8,8 ms, quanto costava il pass tolto (1,1–1,4 ms): sulle sette viste le mediane del frame cambiavano in media di −0,06 ms, nel rumore, e "Lighting" variava di più tra le prove. "Lighting" è limitato dai calcoli, e i 93 conti per pixel della salita gli pesano più che in un pass a sé. L'immagine era la stessa, a meno dell'arrotondamento a 8 bit dell'occlusione (al massimo lo 0,6% della luce, con un test che lo confrontava) |
| I disegni su più thread in command buffer secondari, invece che in primari con il rendering sospeso e ripreso (M7.7) | "GBuffer" della stanza a 1920×1080 da 4,5 a 5,4–5,5 ms di GPU sulla Radeon "Lucienne", già con due parti; con i primari 4,4–4,5, e la CPU guadagna uguale |
| LTO, `-march=x86-64-v3` e le due insieme nella build `release` (M7.3) | La CPU per frame non cambia oltre il rumore, e il resto non vale il prezzo: i numeri sono [qui sotto](#lto-e-x86-64-v3) |

### LTO e x86-64-v3

Misurato il 30 dicembre 2026 su un Ryzen 3 5300U (8 thread) con la Radeon "Lucienne", GCC 16, con l'alimentatore. Quattro build `release`, provate alternandole: la stanza con `--no-vsync --no-interface --resolution 25`. CPU per frame: mediana di cinque prove da 800 frame. Caricamento: mediana di dieci prove; una serie di cinque aveva dato −6, −3 e −4%.

| | `release` | LTO | x86-64-v3 | Entrambe |
| --- | --- | --- | --- | --- |
| CPU per frame | 0,432 ms | 0,425 | 0,425 | 0,428 |
| Tra la prova più veloce e la più lenta | 0,418–0,451 | 0,419–0,433 | 0,418–0,434 | 0,418–0,432 |
| Lettura della stanza | 596 ms | 571 (−4%) | 577 (−3%) | 568 (−5%) |
| Caricamento sulla GPU | 65 ms | 65 | 65 | 65 |
| `kay-sandbox` | 3,48 MB | 3,09 (−11%) | 3,55 (+2%) | 3,12 (−10%) |
| Build da zero, 6 processi | 80 s | 78 | 80 | 81 |
| Build dopo la modifica di un file | 2,8 s | 7,4 | 2,8 | 7,4 |

- Le suite di test passano in tutte e tre le varianti.
- Le opzioni valgono per i moduli dell'engine, la sandbox e i test, non per le librerie di terzi compilate a parte, tranne Jolt, che da M10.4 segue x86-64-v3. stb_image, che decodifica le immagini, è compilata dentro `assets` e quindi le prende: il guadagno nella lettura viene da lì e dalle mipmap, che ne sono la parte più lunga.
- Con LTO GCC 16 dà al link tre `-Wstringop-overread` in `Process::readOutput`: falsi allarmi, perché non sa che `SDL_ReadIO` non restituisce mai più byte di quanti ne ha chiesti. Se un giorno si adotta LTO vanno tolti.

**Riprovata x86-64-v3 il 31 dicembre 2026**, con la fisica e il personaggio di M10.5, sulla stessa macchina. Mediana di sei prove alternate da 500 frame, un passo del gioco per frame, `--no-interface --resolution 25`:

| | Fisica: `release` | Fisica: x86-64-v3 | CPU per frame: `release` | CPU per frame: x86-64-v3 |
| --- | --- | --- | --- | --- |
| Stanza, camminando contro sedie e tavolo | 0,325 ms | 0,243 (−25%) | 0,76 ms | 0,69 (−8%) |
| Scena della fisica, camminando | 0,133 | 0,113 (−15%) | 0,30 | 0,26 (−12%) |
| Livello, tutti gli oggetti mossi dal gioco | 0,315 | 0,311 (−1%) | 0,77 | 0,67 (−14%) |

- Ora il guadagno si misura, ma vale al più 0,1 ms per frame, e l'engine non partirebbe più sulle CPU senza AVX2. L'opzione resta spenta.
- LTO non è stata riprovata: vale per i nostri moduli, che nel passo contano poco.
- **Quando riprovare:** quando fisica, animazione o intelligenza artificiale peseranno almeno 1 ms per frame.

## Il controllo dei suoni in `kay-cook`

A ogni giro `kay-cook` decodifica tutti i suoni, anche quelli che non sono cambiati, per controllarli.

- **Costo di oggi:** 28 ms per 32 secondi di musica, sul Ryzen 3 5300U. Un'ora di musica costerebbe circa 3 secondi a ogni build che tocca `content/`.
- **Soluzione:** ricordare l'hash e la durata dei suoni già controllati accanto a `index.json`, e decodificare solo quelli nuovi.
- **Quando:** quando il controllo supera mezzo secondo, cioè con circa dieci minuti di musica.

## Fonti

- Jimenez e altri, *Practical Real-Time Strategies for Accurate Indirect Occlusion* (2016): il GTAO, con mezza risoluzione e accumulo nel tempo.
- [XeGTAO](https://github.com/GameTechDev/XeGTAO) di Intel (MIT): tempi di riferimento, conti a 16 bit, piramide della profondità.
- McGuire e altri, *Scalable Ambient Obscurance* (2012).
- Ignacio Castaño, gli articoli sulle ombre nel blog di The Witness: il PCF con meno confronti bilineari.
- [Tom's Hardware](https://www.tomshardware.com/news/amd-fsr-only-7percent-slower-in-fp32-mode): la velocità dei conti a 16 bit sulle diverse GPU, misurata con FSR.
