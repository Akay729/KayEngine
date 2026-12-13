# scene

> **Stato: parziale.** Per ora contiene solo la `Camera` e il suo movimento libero, nati in anticipo in M2 per esplorare il cubo della sandbox. Il resto della scena (trasformazioni, istanze, luci) arriva in M4, insieme al caricamento della stanza.

| | |
| --- | --- |
| Target CMake | `kay::scene` (porta con sé `kay::math` e `kay::core`) |
| Header | `#include "kay/scene/Camera.h"` |
| Namespace | `kay::scene` |
| Dipende da | `core`, `math` |

## A cosa serve

Descrive il mondo del gioco:

- **Trasformazioni:** posizione, rotazione e scala di ogni oggetto, con la gerarchia dei nodi (M4).
- **Istanze:** una mesh con un materiale in un punto del mondo (M4).
- **Luci:** puntiformi e spot, con l'intensità in unità fisiche, lumen e candele (M4 e M5).
- **Camera:** oggi la posizione e la direzione; l'esposizione in EV100 arriva con il PBR (M5).

A ogni frame il programma copia da `scene` ciò che serve in una struttura semplice, `RenderView` (camera, istanze, luci), e la passa a [render](render.md), che non conosce `scene`. Così il renderer si può provare da solo, e in futuro potrà girare su un altro thread.

`scene` non conosce nemmeno `platform`: tasti e mouse li traduce il programma (vedi sotto). Gli oggetti staranno in semplici array con handle (`HandlePool` di [core](core.md)): niente ECS, perché una scena al chiuso non ne ha bisogno.

## Cosa fa già

- **`Camera`:** posizione, direzione data da yaw e pitch (senza roll), campo visivo verticale e piano vicino; dà la matrice di vista e quella di proiezione con la Z invertita.
- **Movimento libero:** `applyFlyInput` gira e sposta la camera a partire da un `FlyCameraInput`, cioè da ciò che il giocatore chiede in un frame.

## Come si usa

### La camera

```cpp
#include "kay/scene/Camera.h"

kay::scene::Camera camera;
camera.position = kay::math::Vec3(1.6f, 1.3f, 2.4f);
camera.lookAt(kay::math::Vec3(0.0f)); // gira la camera verso l'origine

const kay::math::Mat4 clipFromWorld = camera.projectionMatrix(aspect) * camera.viewMatrix();
```

| Campo di `Camera` | Default | Significato |
| --- | --- | --- |
| `position` | (0, 0, 0) | Posizione in metri |
| `yaw` | 0 | Rotazione attorno a +Y, in radianti. Con 0 la camera guarda lungo -Z; un valore positivo gira a sinistra (in senso antiorario visto dall'alto) |
| `pitch` | 0 | Inclinazione in radianti: positivo guarda in alto. Resta entro ±89° (`kMaxPitch`) |
| `verticalFov` | 60° | Campo visivo verticale, in radianti |
| `nearPlane` | 0,1 m | Distanza del piano vicino; il piano lontano è all'infinito |

- `forward()` è la direzione in cui guarda la camera, `right()` quella alla sua destra: sempre orizzontale, perché la camera non ruota su sé stessa.
- `lookAt(punto)` calcola yaw e pitch per guardare il punto.
- `viewMatrix()` porta dal mondo allo spazio della camera; `projectionMatrix(aspect)` vuole il rapporto larghezza/altezza del target, per esempio quello di `Device::backbufferSize()`. Le convenzioni delle matrici sono in [math](math.md).

### Il movimento libero

```cpp
kay::scene::FlyCameraInput fly;
fly.move = kay::math::Vec3(right, up, forward); // ogni componente da -1 a 1
fly.yawDelta = -mouseDeltaX * 0.0025f;          // radianti: il mouse a destra gira a destra
fly.pitchDelta = -mouseDeltaY * 0.0025f;        // il mouse in basso guarda in basso
fly.speed = fast ? 12.0f : 3.0f;                // metri al secondo
kay::scene::applyFlyInput(camera, fly, deltaSeconds); // secondi dal frame precedente
```

- `move.z` sposta lungo la direzione dello sguardo, quindi anche in alto o in basso se la camera è inclinata; `move.x` va a destra, in orizzontale; `move.y` sale e scende lungo la Y del mondo.
- Un `move` più lungo di 1 viene accorciato: in diagonale non si va più veloci.
- Prima si gira, poi ci si sposta. Il pitch si ferma a ±89°, così la vista non si capovolge mai; lo yaw resta tra -π e π anche dopo molti giri.
- Come la sandbox traduce tasti e mouse in un `FlyCameraInput` è descritto nella sua [scheda](sandbox.md#comandi).

## Regole

- Gli angoli sono in radianti; per scriverli in gradi usa `kay::math::radians`.
- `scene` non legge l'input e non conosce la GPU: riceve valori già tradotti e restituisce matrici.

## Cosa manca

| Funzione | Quando | Note |
| --- | --- | --- |
| Trasformazioni, istanze, gerarchia dei nodi | M4 | Con la stanza caricata da glTF |
| Luci | M4 e M5 | Puntiformi e spot, in unità fisiche |
| `RenderView` | M4 | Ciò che il programma copia dalla scena e passa a `render` |
| Esposizione della camera (EV100) | M5 | Con il tonemapping |
| Portali e celle | v0.2 | Le stanze che non si vedono vengono scartate prima del rendering |
