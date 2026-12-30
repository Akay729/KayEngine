# Catture di Tracy

Come si prende una cattura di Tracy della sandbox e come si controlla che le zone della CPU e della GPU siano allineate. Le zone e le macro sono descritte nella [scheda di core](../../Docs/Moduli/core.md#profiling).

## Gli strumenti

`tracy-capture` e `tracy-csvexport` si compilano dai sorgenti di Tracy che la build `profile` ha già scaricato, quindi hanno la stessa versione del client (0.15.0), come serve. Una volta sola, dalla radice del repository; serve `patch` (`sudo dnf install patch`):

```sh
export TMPDIR=$PWD/build/tmp && mkdir -p "$TMPDIR"
cmake -S build/profile/_deps/tracy-src/capture -B build/tracy-tools/capture -G Ninja \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O2 -g" -DNO_LTO=ON \
    -DGIT_REV=v0.15.0 -DCPM_SOURCE_CACHE=$PWD/build/tracy-tools/cpm
cmake --build build/tracy-tools/capture --target tracy-capture --parallel 2
cmake -S build/profile/_deps/tracy-src/csvexport -B build/tracy-tools/csvexport -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DNO_LTO=ON -DGIT_REV=v0.15.0 -DCPM_SOURCE_CACHE=$PWD/build/tracy-tools/cpm
cmake --build build/tracy-tools/csvexport --parallel 2
```

Senza `patch` il configure lascia nella cache una PPQSort non corretta, che i configure seguenti riusano in silenzio. Per controllare: `git -C build/tracy-tools/cpm/ppqsort/<hash> status --short` deve elencare `parameters.h` e `thread_pool.h`; se non lo fa, si cancella `build/tracy-tools/cpm/ppqsort` e si rifà il configure.

## Una cattura della stanza

```sh
./build/profile/bin/kay-sandbox --wait-for-profiler --scene shapespark-example-room.glb --frames 300 &
build/tracy-tools/capture/tracy-capture -o room.tracy -f
python3 tools/tracy/check_alignment.py room.tracy
```

- Con `--wait-for-profiler` la sandbox parte solo quando `tracy-capture` si collega: la cattura comprende il caricamento e tutti i frame, dal primo, come chiede lo script.
- Una cattura alla volta: la porta di Tracy è una sola. Vale solo la prima cattura di ogni programma, perché in una seconda le zone della GPU dei primi due frame sono spostate.
- I file `.tracy` non entrano nel repository.

## Che cosa controlla lo script

- Ogni pass ha tante zone della GPU quante della CPU, e ogni frame ne ha almeno una.
- Due zone della GPU non si accavallano: una sta dopo l'altra, o dentro l'altra.
- La GPU comincia ogni frame dopo che la CPU l'ha inviato (`Submit`), e la CPU smette di aspettarlo (`Wait for GPU`) dopo che la GPU l'ha finito. I due margini più piccoli dicono di quanto, al massimo, le zone della GPU possono essere in ritardo o in anticipo.

Esce con codice 1 se un controllo fallisce e 2 se la cattura non si può leggere o non comincia con il programma. Anche un frame saltato, per esempio con la finestra ridotta a icona, la rende inutilizzabile.

Il 30 dicembre 2026, nella stanza, sulla Radeon "Lucienne" con Mesa 26.3.2:

```
300 frames, 8853 CPU zones, 3299 GPU zones of 11 passes
Time from the submission to the start of the GPU's work: min 0.054 ms, median 8.616
Time from the end of the GPU's work to the end of the wait for it: min 0.080 ms, median 0.152
Aligned: the GPU zones are at most 0.054 ms late and 0.080 ms early
```
