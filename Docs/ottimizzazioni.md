# Ottimizzazioni possibili

Tutto ciò che si potrebbe rendere più veloce o più piccolo, con quanto costa oggi, le soluzioni possibili, il guadagno atteso e come controllarlo. Qui si annota. Si applica quando il progetto lo decide, una voce alla volta.

Ultimo aggiornamento: 16 dicembre 2026, con M6.3.

- [Come si usa](#come-si-usa)
- [Come si misura](#come-si-misura)
- [Dove va il tempo oggi](#dove-va-il-tempo-oggi)
- [Le voci in ordine di importanza](#le-voci-in-ordine-di-importanza)
- [Geometria](#geometria), [Pixel](#pixel), [Ombra](#ombra), [Memoria](#memoria), [CPU](#cpu), [Caricamento](#caricamento), [Sviluppo](#sviluppo)
- [Già fatte](#già-fatte) e [Provate e scartate](#provate-e-scartate)

## Come si usa

- **Chi vede un'ottimizzazione possibile la scrive qui**, anche se non la farà: dove, quanto costa oggi, le soluzioni, quanto si può guadagnare. Se le soluzioni sono più di una, la prima è quella consigliata.
- **Una voce si applica con una decisione del progetto**, di solito nella tappa indicata nella voce, e una sola alla volta: con due insieme non si sa quale ha reso.
- **Si misura prima e dopo**, sulla stessa macchina e dalla stessa vista. L'immagine deve restare la stessa, oppure la differenza si guarda e si accetta.
- **Quando è fatta** passa in [Già fatte](#già-fatte), con il guadagno misurato. **Se non rende** passa in [Provate e scartate](#provate-e-scartate), con i numeri, così nessuno la riprova.
- Ogni numero dice da dove viene: **misurato** (macchina e data), **calcolato** (con un programma, sui dati della stanza) o **stimato**.

Le macchine sono quelle di [ARCHITECTURE.md §5](../ARCHITECTURE.md#macchine-di-sviluppo-e-budget): la RTX 4060, il riferimento (budget: 16,6 ms a 2560×1440), e la Radeon 610M, la minima (33 ms a 1280×720). La scena è sempre la [stanza di prova](Moduli/sandbox.md#la-stanza-di-prova).

> **Da unire:** sul portatile con la Radeon 610M c'è un altro `Docs/ottimizzazioni.md`, scritto prima di questo e mai pubblicato, con misure e fonti che qui mancano. Va copiato altrove prima di scaricare questo branch, perché git lo sovrascriverebbe senza avvisare, e poi unito a questo file.

## Come si misura

```sh
./build/release/bin/kay-sandbox --scene shapespark-example-room.glb --no-vsync --no-interface --frames 1200 \
    --camera -0.20,1.53,0.39,0,0 --window 2560x1440
```

- Il log finale riporta la mediana di ogni pass: si confronta quella, non la media. Si ripete tre volte e si prende il valore più basso.
- `--camera` fissa la vista. Le tre usate qui: **divano** (la vista iniziale, `-0.20,1.53,0.39,0,0`), **parete** (`-0.20,1.53,0.39,-90,0`) e **angolo** (`-5.0,1.6,-5.5,-135,-15`, da cui si vede quasi tutta la stanza).
- Nessun altro programma deve usare la GPU: una condivisione dello schermo basta a raddoppiare un pass. Se non si può evitare, si confronta la mediana del singolo pass, non quella del frame.
- Per l'immagine: `--exposure 4.4 --capture prima.ppm`, e lo stesso dopo. Con `--capture` lo sfondo resta fermo, quindi due catture uguali sono uguali byte per byte.
- Per misurare senza aprire finestre sul proprio desktop si può usare una sessione virtuale di KWin: [sandbox](Moduli/sandbox.md#misurare-senza-disturbare-il-desktop).

## Dove va il tempo oggi

Misurato il 15 dicembre 2026 nella stanza, dal divano, con le sue sei luci e le impostazioni di default. Millisecondi, mediana:

| Pass | RTX 4060, 2560×1440 | RTX 4060, 1280×720 | Radeon 610M, 1280×720 |
| --- | --- | --- | --- |
| "GBuffer" | 0,50 | 0,18 | 6,0–6,8, senza culling |
| "Shadow", con la spot del soffitto (M6.3) | 0,20 | 0,19 | da misurare |
| "GBuffer" con la velocity (M6.4), in più | 0,10 | 0,04 | da misurare |
| "TAA" (M6.5) | 0,31 | 0,067 | da misurare |
| "Tonemap" con lo sharpening della TAA (M6.5), in più | 0,04 | 0,013 | da misurare |
| Occlusione ambientale, due pass | 0,92 | 0,19 | 4,7–5,0 |
| "Lighting", sei luci | 0,51 | 0,13 | 3,0–3,1 |
| "Exposure" | 0,05 | 0,02 | 0,19–0,24 |
| "Tonemap" | 0,05 | 0,015 | 0,25 |
| **Tutta la GPU** | **2,1** | **0,53** | **16–18** |
| CPU | 0,14 | 0,11 | 0,49 |

- I numeri della 610M sono di M5.5, prima del culling e con il portatile a batteria, che costa fino al 10% in più. Vanno rifatti con M6.1.
- "Shadow" c'è solo quando una luce fa ombra (`--shadow "Ceiling spot"`): misurato il 16 dicembre con la shadow map a 2048, e non contato in "Tutta la GPU". Il suo costo non dipende dalla camera.
- La velocity c'è solo con la TAA (M6.5) o con la vista `Velocity`: misurata il 16 dicembre, e anche lei non contata in "Tutta la GPU".
- La TAA è l'antialiasing di default da M6.5: "TAA", lo sharpening e la velocity, misurati il 16 dicembre con `--aa taa` contro `--aa none`, aggiungono al frame della GPU 0,13 ms a 1280×720 e 0,50 a 2560×1440, e non sono contati in "Tutta la GPU".
- Le due macchine sono dentro il budget (16,6 e 33 ms), ma mancano ancora l'MSAA, la luce indiretta e i riflessi.

## Le voci in ordine di importanza

| Voce | Cosa migliora | Guadagno atteso | Lavoro | Quando |
| --- | --- | --- | --- | --- |
| [Livelli di dettaglio](#livelli-di-dettaglio-delle-mesh) | "GBuffer", poi "Shadow" | Metà del pass o più | Medio | M8.2 |
| [Occlusione ambientale](#occlusione-ambientale) | I due pass del GTAO, i più cari su entrambe le GPU | Da un terzo a due terzi | Da piccolo a medio | Il primo passo quando si vuole; il quarto, con la TAA, si può fare da M6.5 |
| [Shadow map ridisegnata a ogni frame](#la-shadow-map-ridisegnata-a-ogni-frame) | "Shadow" | Tutto il pass quando nulla si muove: 0,19 ms sulla RTX 4060 | Medio | Quando si vuole, al più tardi con M10.4 |
| [Texture compresse](#texture-compresse) | Memoria video, banda | 90 MiB su 206 | Medio, già pianificato | M8.3 |
| [Ordine dei disegni](#ordine-dei-disegni) | "GBuffer" | Dall'1 al 18% del pass, misurato | Piccolo | Quando si vuole |
| [Materiali a doppia faccia](#materiali-a-doppia-faccia) | "GBuffer", poi "Shadow" | Dal 10 al 14% del pass, misurato | Piccolo | M8.2 |
| [Ordine degli indici](#ordine-degli-indici) | "GBuffer", poi "Shadow" | Dal 5 al 10% del pass, misurato | Piccolo | M8.2 |
| [Luci che non arrivano](#luci-che-non-arrivano) | "Lighting" | Poco nella stanza, molto in un livello | Medio, già pianificato | M9.3 |
| [Filtro dell'ombra](#il-filtro-dellombra) | "Lighting" sulla 610M | Da misurare; sulla RTX 4060 niente | Piccolo | Se la 610M lo chiede |
| [Velocity di ciò che sta fermo](#la-velocity-di-ciò-che-sta-fermo) | "GBuffer" con la TAA | Quasi tutta la velocity: 0,04–0,10 ms sulla RTX 4060 | Medio | Se la 610M lo chiede |
| [Il pass della TAA](#il-pass-della-taa) | "TAA" | Da misurare: una parte del pass, che costa 0,07–0,31 ms sulla RTX 4060 | Da piccolo a medio | Se la 610M lo chiede |
| [Vertici e indici più piccoli](#vertici-e-indici-più-piccoli) | Memoria video, banda della 610M | 30 MiB su 206 | Medio | M8.2 |
| [Immagini più veloci da preparare](#immagini-più-veloci-da-preparare) | Caricamento della stanza | Da 2,5 s a meno di 1 | Piccolo il primo passo, poi M7.2 | Quando si vuole |
| [Ciò che è nascosto](#ciò-che-è-nascosto) | "GBuffer" | Da misurare | Grande, già pianificato | M9.2, M24 |
| [Dati delle istanze](#dati-delle-istanze-a-ogni-frame) e [disegni uno per uno](#disegni-registrati-uno-per-uno) | CPU del frame | Niente oggi; conta da qualche migliaio di parti | Medio | M7, M24 |
| [Durata dei test](#durata-dei-test) | Il lavoro di ogni giorno | Da un minuto a una ventina di secondi | Piccolo | Quando si vuole |
| [Memoria delle temporanee](#memoria-delle-temporanee) | Memoria video, soprattutto con l'MSAA | Da misurare con M6.6 | Medio | Dopo M6.6 |
| [Ricostruzione della swapchain](#ricostruzione-della-swapchain), [atlante dei font](#atlante-dei-font-di-imgui), [copie della sfera](#copie-della-sfera) | Casi rari | Piccolo | Piccolo | Se danno fastidio |

## Geometria

### Livelli di dettaglio delle mesh

**Oggi.** Ogni mesh si disegna sempre con tutti i suoi triangoli. La stanza ne ha 1,16 milioni, più dei 920.000 pixel di un'immagine 1280×720. Calcolato sui triangoli inquadrati:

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

**Quando.** M8.2, dove arriva meshoptimizer, che è una dipendenza da approvare. Il piano di M8.2 non comprende ancora i livelli di dettaglio: va deciso.

### Materiali a doppia faccia

**Oggi.** Tutti i 74 materiali della stanza sono a doppia faccia (`doubleSided` nel glTF), quindi la GPU non scarta mai le facce che voltano le spalle alla camera. Calcolato: sono il 49% dei triangoli inquadrati dal divano, il 45% dalla parete, il 49% dall'angolo. Quasi nessuna si vede, perché quasi tutti gli oggetti sono chiusi e la faccia davanti le copre.

**Soluzioni.**

1. **Il cooker riconosce le mesh chiuse** (ogni spigolo appartiene a due triangoli, percorso in versi opposti) e toglie la doppia faccia ai loro materiali opachi. Nessun lavoro per chi fa i contenuti.
2. **Correggere il materiale in Blender** (Backface Culling): gratis per i modelli nostri, non per quelli scaricati.
3. **Un avviso nel log del caricatore** quando quasi tutti i materiali sono a doppia faccia, così chi fa i contenuti lo sa. Da fare comunque.

**Guadagno.** Misurato sulla RTX 4060 il 15 dicembre 2026 trattando tutti i materiali come a faccia singola: "GBuffer" −11% dal divano e −10% dall'angolo a 1280×720, −12 e −14% a 2560×1440. Il lavoro sui vertici resta.

**Attenzione.** Le foglie e i paralumi sono davvero a doppia faccia. E per le ombre (M6.3) una parete fatta di un solo piano deve restare a doppia faccia, altrimenti la luce la attraversa da dietro.

### Ordine degli indici

**Oggi.** I triangoli si disegnano nell'ordine del file. La GPU ricorda solo gli ultimi vertici trasformati. Calcolato con una memoria di 16 vertici: la stanza ne trasforma 1,35 per triangolo, quando ne basterebbero 0,75 se nessuno si ripetesse.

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

**Quando.** È la più semplice di tutte: si può fare quando si vuole.

### Ciò che è nascosto

**Oggi.** Il frustum culling (M6.1) scarta ciò che è fuori dall'inquadratura, non ciò che è dietro un muro o un mobile. In media, su 300 camere a caso nella stanza, restano 42 parti su 140 e il 29% dei triangoli.

**Soluzioni.**

1. **Celle e portali** (M9.2): le altre stanze si disegnano solo attraverso le porte aperte. È la tecnica giusta per un gioco al chiuso, e costa poco alla CPU.
2. **Meshlet** (M24.1): ogni mesh divisa in gruppi di circa 100 triangoli, ognuno con il suo box e il cono delle sue normali, scartati uno per uno da un compute shader.
3. **Occlusione dalla profondità del frame precedente** (M24.2): una piramide della profondità dice quali box sono coperti; ciò che compare si disegna in un secondo passaggio.

**Guadagno.** Da misurare: nella stanza, che è un ambiente solo, sarà piccolo; in un livello di molte stanze è la voce più importante.

### Materiali con la maschera

**Oggi.** Il 7% dei triangoli della stanza (78.000) usa materiali con l'alpha mask, o trasparenti disegnati come maschere perché il loro pass non c'è ancora. Il loro shader può scartare il pixel (`discard`), e la GPU non può saltarlo con il test di profondità anticipato.

**Soluzioni.**

1. Il pass dei trasparenti (M9.4) toglie da qui i materiali `BLEND`.
2. Per le maschere vere, per esempio le foglie: un passaggio della sola profondità che scarta, poi "GBuffer" con il test di uguaglianza e senza `discard`. Conviene solo con molte foglie sovrapposte.

**Guadagno.** Stimato piccolo nella stanza.

## Pixel

### Occlusione ambientale

**Oggi.** Con il culling è la voce più cara sulla RTX 4060, e probabilmente anche sulla 610M (da rimisurare). Misurato il 15 dicembre 2026, i due pass insieme, a qualità Media:

| Macchina | Costo | Parte del frame |
| --- | --- | --- |
| RTX 4060, 2560×1440 | 0,92 ms | circa il 44% |
| RTX 4060, 1280×720 | 0,19 ms | circa il 36% |
| Radeon 610M, 1280×720 | 4,4 ms (M5.3) | circa il 30% |

- Sulla 610M metà del primo pass va nei campioni e il 38% nella preparazione del pixel e delle fette.
- Sulla RTX 4060 il costo cresce più dei pixel: 4 volte i pixel, 5 volte il tempo. Il raggio è mezzo metro, quindi a risoluzione doppia i campioni sono due volte più lontani tra loro e la cache delle texture serve meno.

**Soluzioni**, nell'ordine consigliato; si sommano:

1. **Alta a mezza risoluzione** come default delle GPU deboli: 2,9 ms invece di 4,4 sulla 610M, già misurato, e più vicina a Ultra di quanto lo sia Media. Sulla RTX 4060 a 2560×1440: 0,75 ms invece di 0,92. Serve solo una scelta del default per macchina, che arriva con i preset (M17.3).
2. **Stessi campioni, meno conti:** ciò che è uguale per tutti i pixel calcolato sulla CPU, una tabella delle direzioni al posto di `cos` e `sin`, una variante dello shader per ogni qualità. Stimato: un decimo del primo pass.
3. **Mezza risoluzione più economica:** campioni letti da una profondità ridotta, filtro a mezza risoluzione, salita a quella piena dentro "Lighting".
4. **Con la TAA (M6.5):** uno schema che cambia a ogni frame e una sola fetta per pixel. La TAA fa la media di più frame, quindi la qualità resta e i campioni si dimezzano. Toglie anche le righe chiare verticali che a qualità Media si vedono dietro gli oggetti sottili, come il tubo della stufa, dove solo una parte dei punti dello schema trova l'oggetto.
5. **Una piramide della profondità**, come in XeGTAO: i campioni lontani leggono un livello più piccolo e la cache torna a servire. È la soluzione per 1440p; chiede al render graph le temporanee con mipmap. È nel piano di M32.1.
6. **Conti a 16 bit**, facoltativi (`shaderFloat16`), poi il calcolo solo nei riquadri che ne hanno bisogno: dal divano il 60% dell'immagine non ha occlusione.

### Luci che non arrivano

**Oggi.** Ogni pixel somma tutte le luci, anche quelle che non lo raggiungono. Con le sei luci della stanza "Lighting" costa 3,0 ms sulla 610M a 1280×720 e 0,50 sulla RTX 4060 a 2560×1440 (misurato il 15 dicembre 2026); una luce puntiforme in più costa circa 0,4 ms sulla 610M. Le lampade della stanza non hanno una portata (`range` 0), quindi illuminano tutto, almeno in teoria.

**Soluzioni.**

1. **Luci clustered** (M9.3): lo spazio davanti alla camera diviso in celle, ognuna con l'elenco delle sue luci. Ogni pixel calcola solo quelle. È già nel piano.
2. **Dare una portata alle luci**, la distanza a cui non contano più: per una lampada da 64 candele, 11 metri se ci si ferma a mezzo lux. Senza, nessun'altra soluzione può scartare nulla. Si può proporre da sola nella finestra "Scene".
3. **Scartare sulla CPU le luci la cui sfera è fuori dall'inquadratura:** `math::Frustum::intersects(Sphere)` c'è già. Poche righe, ma serve la portata.
4. **Un rettangolo per luce:** ogni luce disegnata solo sui pixel che la sua sfera copre. Conviene con poche luci piccole.

**Guadagno.** Piccolo nella stanza, dove le lampade arrivano quasi ovunque. In un livello con molte stanze è ciò che permette centinaia di luci.

### Risoluzione più bassa

**Oggi.** L'immagine 3D si può disegnare al 25–100% della finestra, ma si stira con un filtro bilineare, che la sfuoca. Sulla 610M al 50% la stanza passa da circa 60 a 124 fps (misurato con M5.5).

**Soluzioni**, tutte già nel piano: risoluzione dinamica (M16.4), FSR 3.1 (M17.1) e SGSR 2 (M17.2), che ricostruiscono l'immagine piena dai frame precedenti. Servono il jitter e il velocity buffer di M6.4.

### Una variante dello shader per ogni materiale

**Oggi.** `gbuffer.slang` controlla per ogni pixel quali texture ha il materiale (`kNoTexture`), e `ambient_occlusion.slang` la qualità.

**Soluzioni.** Costanti di specializzazione: una pipeline per combinazione, scelta per parte. Le combinazioni usate davvero dalla stanza sono poche.

**Guadagno.** Da misurare sulla 610M. I rami sono uguali per tutto il disegno e di solito costano poco.

## Ombra

### La shadow map ridisegnata a ogni frame

**Oggi.** Il pass "Shadow" ridisegna la shadow map a ogni frame, anche quando la luce e gli oggetti che vede stanno fermi, come sempre nella stanza. Misurato il 16 dicembre 2026 sulla RTX 4060 con la spot del soffitto: 0,186 ms a 2048 × 2048, 0,118 a 1024 e 0,108 a 512, cioè un quarto del frame della GPU a 1280×720. È quasi tutto geometria: 36 parti, con i vertici interi. Sulla 610M non è ancora misurato.

**Soluzioni**, nell'ordine consigliato:

1. **Ridisegnarla solo quando serve:** la shadow map diventa una texture che resta tra i frame, invece di una temporanea del grafo, e si ridisegna solo quando cambiano la luce, le impostazioni dell'ombra o un'istanza dentro il suo frustum. Nella stanza ferma il pass non costa più nulla. Serve che la `RenderView` dica quali istanze si sono mosse: `scene` ha già i flag di modifica, ma `render` non li vede.
2. **Separare ciò che sta fermo da ciò che si muove**, quando arriveranno gli oggetti dinamici (M10.4): una shadow map degli oggetti fermi, ridisegnata di rado, e sopra, a ogni frame, solo quelli che si muovono.
3. **Vertici di sola posizione** per i pass di profondità: il vertex shader leggerebbe 12 byte per vertice invece di 48 (vedi [Vertici e indici più piccoli](#vertici-e-indici-più-piccoli)).
4. Valgono anche qui le voci della geometria: [livelli di dettaglio](#livelli-di-dettaglio-delle-mesh), [ordine degli indici](#ordine-degli-indici), [materiali a doppia faccia](#materiali-a-doppia-faccia).

**Guadagno.** Con la prima soluzione, nella stanza ferma, tutto il pass: 0,19 ms per frame sulla RTX 4060 (misurato: è il costo del pass), di più sulla 610M. **Come controllarlo:** la cattura con l'ombra resta identica byte per byte, e una luce spostata dalla finestra "Scene" porta con sé l'ombra nello stesso frame.

### Il filtro dell'ombra

**Oggi.** Il PCF 3 × 3 fa 9 confronti per pixel, solo dove la spot arriva. Sulla RTX 4060 costa quasi niente: aggiunge a "Lighting" 0,002–0,003 ms a 1280×720 e 0,007–0,012 a 2560×1440, contro 0,001–0,002 e 0,003–0,004 del confronto singolo (misurato il 16 dicembre 2026). Sulla 610M va misurato.

**Soluzioni**, se la 610M lo chiede:

1. **Meno confronti per la stessa area:** quattro confronti bilineari, con posizioni e pesi calcolati, danno un filtro di area simile a quella del 3 × 3 (la tecnica è descritta da Ignacio Castaño per The Witness). L'immagine cambia un poco e va guardata. Guadagno stimato: metà del costo del filtro.
2. **Il confronto singolo come default delle GPU deboli**, con i preset (M17.3).

## Velocity

### La velocity di ciò che sta fermo

**Oggi.** Con la velocity, cioè con la TAA o con la vista `Velocity`, il pass "GBuffer" scrive un target in più, `Rg16Float`, in ogni pixel, e il vertex shader calcola due posizioni in più per ogni vertice, anche di ciò che non si muove: nella stanza, tutto. Misurato il 16 dicembre 2026 sulla RTX 4060: +0,04 ms a 1280×720 (+17% del pass) e +0,10 ms a 2560×1440 (+20%), con 3,7 e 15 MiB di memoria video in più. Sulla 610M non è ancora misurato.

**Soluzioni:**

1. **La velocity di ciò che sta fermo dalla profondità:** per un punto fermo basta la camera, e il pass della TAA può ricavarla dalla profondità e da `previousClipFromWorld` senza leggerla da un target. Il G-buffer la scriverebbe solo per le istanze che si muovono, quelle con `previousWorld` diverso da `world`, con le pipeline con la velocity; le altre tornerebbero alle pipeline senza, e i loro vertici non farebbero più i calcoli in più. Il target resta, perché va pulito, e la TAA riconosce i pixel scritti da un valore riservato o da un bit dello stencil.
2. Non conviene invece mettere la velocity nei canali liberi di `material`: 8 bit per componente non bastano a una velocity precisa al decimo di pixel.

**Guadagno.** Con la prima soluzione, nella stanza ferma, quasi tutto il costo della velocity: 0,04–0,10 ms per frame sulla RTX 4060 (misurato: è il costo del target), di più sulla 610M. **Come controllarlo:** l'immagine della TAA resta la stessa con la camera ferma e in movimento, e i test di `render::Velocity` passano.

## TAA

### Il pass della TAA

**Oggi.** Il pass "TAA" (M6.5) è un triangolo a schermo intero. Per ogni pixel legge 9 colori di `hdr` e 9 profondità, con 18 `Load`, una velocity e la storia con 5 letture bilineari (Catmull-Rom); comprime e porta in YCoCg 10 colori, e scrive 8 byte. Misurato il 16 dicembre 2026 sulla RTX 4060, nella stanza: 0,067 ms a 1280×720 e 0,308 a 2560×1440, cioè 4,6 volte con 4 volte i pixel. Le due immagini della storia occupano 14,7 MiB a 1280×720 e 59 MiB a 2560×1440. Sulla 610M non è ancora misurato.

**Soluzioni:**

1. **Un compute shader con la memoria del gruppo:** ogni gruppo di 8 × 8 pixel legge una volta sola il suo riquadro più un pixel di bordo, colori già compressi in YCoCg e profondità, nella memoria condivisa, e ogni pixel prende da lì i suoi nove vicini: le letture da `hdr` e dalla profondità passano da 9 a circa 1,6 per pixel ciascuna (100 texel per 64 pixel), e così le conversioni dei colori. Scrive la storia con una storage image (`Rgba16Float` è già nel set bindless). È la soluzione che rende di più.
2. **La profondità con `GatherRed`:** quattro letture invece di nove per cercare il pixel più vicino, se la prima soluzione non si fa.
3. **La storia a 4 byte per pixel** (`B10G11R11_UFLOAT`, senza alpha, che la TAA non usa): metà della memoria e della banda della storia. Va controllato che le sfumature scure non cambino colore, con 6 bit di mantissa sul blu, e che il formato sia attachment di colore sulle GPU minime; `rhi` dovrebbe aggiungerlo.
4. **La storia con una lettura bilineare sola** invece del Catmull-Rom, solo nel preset delle GPU deboli (M17.3): quattro letture in meno, al prezzo di un'immagine più morbida, che lo sharpening recupera in parte.
5. **Calcoli a 16 bit** (`half`), dove la GPU ha `shaderFloat16` veloce: la 610M (RDNA 2) fa due operazioni a 16 bit al posto di una a 32; le GTX 10 no, quindi serve una variante dello shader.

**Guadagno.** Da misurare. La prima soluzione toglie quasi tutte le letture ripetute, che a 1440p sono la parte più grande del pass; la terza dimezza la banda della storia, che conta sulla 610M, dove la memoria è condivisa con la CPU. **Come controllarlo:** i test di `render::Taa` passano con le stesse soglie, e la cattura della stanza con la TAA cambia di pochissimo (la differenza media sotto 1 su 255).

## Memoria

La stanza usa 206 MiB di memoria video a 1280×720 e 288 a 2560×1440 (misurato sulla RTX 4060 il 15 dicembre 2026). Calcolato dai suoi dati:

| Cosa | Oggi | Possibile |
| --- | --- | --- |
| Texture (31, con le mipmap) | 120 MiB | 30 MiB in BC7 |
| Vertici (860.000) | 39 MiB | 13–16 MiB |
| Indici | 13 MiB | 8 MiB, o meno con i livelli di dettaglio |
| Target a 1280×720, occlusione compresa | 26 MiB | vedi [Memoria delle temporanee](#memoria-delle-temporanee) |

### Texture compresse

**Oggi.** Quattro byte per pixel, e per questo il limite di 1024×1024, che riduce 17 immagini della stanza su 31.

**Soluzione.** BC7, BC5 e BC4 calcolate dal cooker (M8.3), già nel piano: un quarto della memoria. Il limite sale a 2048, e la 610M, che legge le texture dalla RAM di sistema, usa un quarto della banda.

### Vertici e indici più piccoli

**Oggi.** Un vertice occupa 48 byte, tutti `float` a 32 bit, e gli indici sono sempre a 32 bit.

**Soluzioni.**

1. **Vertici da 16–20 byte**, preparati dal cooker: posizione a 16 bit per asse dentro il box della mesh, normale e tangente in codifica ottaedrica, uv a 16 bit. Cambiano `assets::MeshVertex` e la funzione che gli shader usano per leggerlo.
2. **Indici a 16 bit** dove la mesh ha al massimo 65.536 vertici: 62 mesh della stanza su 64. `rhi` ha già `IndexType::U16`.
3. **Le posizioni in un buffer a parte**, per i pass che leggono solo quelle: la shadow map (M6.3) e un eventuale passaggio della sola profondità.

**Guadagno.** Calcolato: da 53 a circa 22 MiB. Sul tempo conta soprattutto sulla 610M, dove i vertici arrivano dalla RAM di sistema: da misurare.

**Quando.** M8.2, insieme all'[ordine degli indici](#ordine-degli-indici).

### Memoria delle temporanee

**Oggi.** Ogni texture temporanea del render graph ha la sua memoria, anche quando due non servono mai nello stesso momento. Il G-buffer occupa 24 byte per pixel: 21 MiB a 1280×720, 84 a 2560×1440. Con l'MSAA 4× (M6.6) diventano 96 byte per pixel: 338 MiB a 2560×1440.

**Soluzione.** Aliasing: il grafo sa quando ogni temporanea nasce e muore, e può metterne due nella stessa memoria. Serve un allocatore nel `TexturePool` e una barriera in più a ogni riuso.

**Guadagno.** Piccolo oggi, perché quasi tutte le temporanee servono fino a "Lighting". Da rivalutare con i numeri dell'MSAA.

### Copie della sfera

La griglia di `--scene spheres` tiene 49 copie della stessa mesh, perché una parte porta con sé il suo materiale. Riguarda solo quella scena di prova. Anche la stanza ha tre mesh ripetute nel file (sedie e cornici, 1,8 MiB in tutto, calcolato): il cooker potrebbe riconoscerle dal contenuto. **Guadagno:** trascurabile.

## CPU

Il frame costa alla CPU 0,14 ms in `release` sul Ryzen 7 2700 (misurato il 15 dicembre 2026, stanza, dal divano): oggi il limite è sempre la GPU. Le voci che seguono contano quando le parti da disegnare diventano migliaia.

### Dati delle istanze a ogni frame

**Oggi.** `FrameGeometry::update` ricalcola per ogni istanza la matrice delle normali, il determinante e i box delle sue parti, e riscrive il buffer delle istanze, anche se nulla si è mosso e anche per ciò che poi si scarta. Con il culling fa 0,010 ms per 140 parti (misurato): con 10.000 parti sarebbero circa 0,7 ms.

**Soluzioni.**

1. **Ricalcolare solo ciò che si è mosso:** `scene` sa già quali nodi sono cambiati. La `RenderView` porterebbe un numero di versione per istanza.
2. **Un buffer che resta sulla GPU**, aggiornato solo dove serve. È ciò che chiede il culling sulla GPU (M24).
3. **Dividere il ciclo tra i lavori** del job system (M7.1): ogni istanza è indipendente.
4. **Otto box alla volta con le istruzioni SIMD**, o un albero di box, se il test del frustum pesa da solo.

### Disegni registrati uno per uno

**Oggi.** Una chiamata di disegno e 48 byte di push constant per parte, circa 0,12 µs l'una (misurato: 0,033 ms per 140 parti, 0,019 per 22). Con 10.000 parti sarebbero 1,2 ms.

**Soluzioni.**

1. **Disegni indiretti:** tutte le mesh in un solo buffer dei vertici e uno degli indici, e una lista di disegni in un buffer (`vkCmdDrawIndexedIndirect`; il device chiede già `multiDrawIndirect`). Una chiamata per pipeline. È la base del culling sulla GPU (M24.2).
2. **Istanze:** una chiamata per tutte le copie di una mesh. Nella stanza renderebbe poco, perché una mesh sola è usata due volte.
3. **Più thread che registrano**, con i command buffer secondari, dopo M7.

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

Il caricamento sulla GPU costa solo 63–73 ms.

**Soluzioni.**

1. **Mipmap più veloci:** una tabella al posto di `pow` e un ciclo apposta per i lati pari, in `downsample` (`engine/assets/src/Image.cpp`). Provato fuori dal repository il 15 dicembre 2026 su immagini delle stesse misure: da 1119 a 341 ms, con gli stessi byte. È piccola e si somma alle altre.
2. **Un lavoro per immagine** nel job system (M7.2), già nel piano: le immagini sono indipendenti. Con 8 core, stimato sotto il mezzo secondo; l'immagine più grande da sola ne prende 0,16.
3. **Il cooker** (M8.2, M8.3): a runtime si leggono texture già compresse e con le mipmap, senza decodificare nulla. Il tempo diventa quello del disco.
4. **Caricare mentre il gioco gira** (M8.5), già nel piano: non si aspetta più.

## Sviluppo

### Durata dei test

**Oggi.** Una passata della suite dura un minuto: 61 s in `debug` e 50 in `release` sulla RTX 4060 (misurato il 15 dicembre 2026 con `kay-tests --duration=true`), e `ctest` la ripete su llvmpipe. Circa 110 casi su 241 creano un `rhi::Device`, e ogni creazione costa circa 0,3 s nel driver NVIDIA, anche senza validation: più di metà del tempo. Nessun caso supera i 2,5 s.

**Soluzioni.**

1. **Dividere la suite in più voci di ctest**, con `--first` e `--last` di doctest, da lanciare insieme con `ctest --parallel`. Provato a mano: 26 s con quattro processi, 23 con otto. Attenzione: con quel filtro doctest scrive comunque 241 casi passati in ogni processo, quindi il numero nel log non dice quanti ne ha eseguiti.
2. **Un device condiviso** tra i casi che non ne provano la creazione. Si somma alla prima, ma un caso può lasciare qualcosa a quello dopo.

## Già fatte

| Cosa | Dove | Guadagno misurato |
| --- | --- | --- |
| Frustum culling: non si disegnano le parti fuori dall'inquadratura | `FrameGeometry`, `GBufferPass`, M6.1 | "GBuffer" a 1280×720: −47% dal divano, −64% dalla parete, −4% dall'angolo; a 2560×1440 −22, −27 e −2% (RTX 4060) |
| Ciò che della BRDF non dipende dalla luce, calcolato una volta per pixel | `common/brdf.slang`, M5.2 | −4% di "Lighting" con 32 luci (RTX 4060) |
| I conti del GTAO in due dimensioni | `ambient_occlusion.slang`, M5.3 | Da 3,8 a 3,3 ms a qualità Media, da 21,0 a 13,6 a Ultra (610M) |
| Il filtro del GTAO con i `Gather`: 10 letture al posto di 23 | `ambient_occlusion.slang`, M5.3 | Da 2 a 1 ms a piena risoluzione, da 3 a 1 a metà (610M) |
| L'esposizione automatica conta un pixel ogni quattro, e somma prima nella memoria del gruppo | `exposure.slang`, M5.4 | Da 0,54 a 0,19 ms, con lo stesso EV100; 1,8 ms con le atomiche dirette sul buffer (610M) |

## Provate e scartate

| Cosa | Perché no |
| --- | --- |
| Un secondo test del culling sugli assi del box (M6.1) | Su 300 camere a caso nella stanza i cinque piani tengono 42,1 parti in media; con il secondo test 41,9; quelle con almeno un triangolo inquadrato sono 40,5. I falsi positivi sono troppo pochi |
| Disegnare dalla parte più vicina alla più lontana, misurando dal punto più vicino del box o dal centro | Peggiora: 2,03 e 2,35 pixel calcolati per ogni pixel dal divano, contro 1,51 senza ordinare ([Ordine dei disegni](#ordine-dei-disegni)) |
| Non pulire i tre target del G-buffer che la geometria copre comunque (`LoadOp::DontCare`) | Nessuna differenza sulla RTX 4060, a 1280×720 e a 2560×1440: la pulizia è già gratis |
| Campioni del GTAO più vicini, o senza lo schema delle direzioni (M5.3) | Sulla 610M il costo non cambia: il primo pass è limitato dai calcoli, non dalla memoria |
| Più immagini nella swapchain, contro gli fps bassi durante la condivisione dello schermo (M3.5) | Con 4 o 5 non cambia nulla: è KWin a rallentare ([ARCHITECTURE.md §9](../ARCHITECTURE.md#9-stato)) |
