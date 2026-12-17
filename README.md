# Pitcher Clone VST3

Clon funcional de FL Studio Pitcher (pitch correction) desarrollado desde cero sin copiar código propietario Image-Line.

Análisis original en `../docs/14-pitcher-plugin-analisis.md`:
- Pitcher 1.3.0 Rev2597 x64, 446KB, 1487 procedures, CreatePlugInstance @0xc60
- Parámetros: Correction Speed, Pitch Reference, Fine Tune, Key Bypass C..B, Formant, Gender, Pan, etc

Este clon:
- YIN pitch detection
- Escala con bypass por nota
- Pitch shifting con phase vocoder simple (JUCE DSP)
- Parámetros similares
- VST3 + AU (via JUCE)

## Build local
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## GitHub Actions
Compila VST3 en Windows, macOS, Linux via JUCE + CMake. Artifacts en Actions.

## Legal
No contiene binarios ni artwork de Image-Line. UI propia, nombre distinto (PitcherClone) para evitar trademark.
