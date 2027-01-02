# AMD FidelityFX Super Resolution 3.1 (shader)

Gli header HLSL dell'upscaler di FSR 3.1, presi senza modifiche dal
[FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK), versione 1.1.4, commit
`c6efa6bf7f2027b3ec94f28578bb5965eabb9e55`, cartella `sdk/include/FidelityFX/gpu/`. Licenza MIT:
[LICENSE.txt](LICENSE.txt).

Ci sono solo i file che i nostri pass includono. Manca apposta `ffx_fsr3upscaler_callbacks_hlsl.h`: al suo posto c'è
[../../fsr3/callbacks.slang](../../fsr3/callbacks.slang), che lega FSR alle texture bindless dell'engine. I pass
sono in `shaders/fsr3/`, chi li lancia è `render::Fsr3Upscaler`.

Per passare a un'altra versione si ricopiano gli stessi file e si confronta il file delle callback nuovo con il nostro.
Questi file non si toccano: né clang-format, né correzioni.
