# VOICE MASTER PRO: guia para Windows 10/11 y FL Studio

## Estructura
```
VoiceMasterPro/
  CMakeLists.txt
  compilar.bat
  cmake/InstallVst3.cmake
  Source/
    PluginProcessor.h / .cpp     APVTS, cadena DSP, presets, A/B, undo
    PluginEditor.h / .cpp        interfaz, visualizador, medidores
    CustomLookAndFeel.h          perillas, botones y temas
    DSP/AutoEQAnalyzer.h  AutoDeEsser.h  VocalCompressor.h
        VocalSpaceFX.h    OversampledClipper.h
  Tests/DspTests.cpp             pruebas automaticas (opcional)
```

## 1. Instalar herramientas (una sola vez)
En PowerShell:
```powershell
winget install --id Microsoft.VisualStudio.2022.Community --override "--add Microsoft.VisualStudio.Workload.NativeDesktop --includeRecommended --passive"
winget install --id Kitware.CMake
winget install --id Git.Git
```
Cierre y vuelva a abrir PowerShell.

## 2. Compilar
Descomprima en una ruta CORTA, por ejemplo `C:\Dev\VoiceMasterPro` (evita errores por rutas largas).

```powershell
cd C:\Dev\VoiceMasterPro
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```
O haga doble clic en `compilar.bat`. La primera vez descarga JUCE 8.0.14 y tarda varios minutos.
Si prefiere JUCE local, copie su carpeta como `VoiceMasterPro\JUCE`.

Resultado:
- `build\VoiceMasterPro_artefacts\Release\VST3\VOICE MASTER PRO.vst3`
- `build\VoiceMasterPro_artefacts\Release\Standalone\VOICE MASTER PRO.exe`

## 3. Instalar el VST3
La compilacion intenta copiarlo a `C:\Program Files\Common Files\VST3`. Sin permisos solo avisa.
En ese caso, abra PowerShell **como Administrador**:
```powershell
cd C:\Dev\VoiceMasterPro
Copy-Item -Recurse -Force "build\VoiceMasterPro_artefacts\Release\VST3\VOICE MASTER PRO.vst3" "$env:CommonProgramFiles\VST3\"
```

## 4. Cargar en FL Studio (64 bits)
1. `Options > Manage plugins`.
2. Pulse `Find installed plugins`.
3. Marque VOICE MASTER PRO como favorito.
4. En el Mixer, seleccione la pista del microfono y elija un slot > VOICE MASTER PRO.
5. En la pista, elija la entrada de su interfaz de audio (con driver ASIO).

## 5. Como usarlo
1. Elija un preset.
2. Pulse **ANALYZE & FLATTEN** y hable 4-5 segundos a su volumen normal.
3. Ajuste BODY, CLARITY y AIR.
4. Suba DE-ESS hasta que las "S" dejen de molestar.
5. Baje THRESHOLD hasta ver 4-8 dB de GR en locucion (8-12 dB para perifoneo agresivo).
6. Suba DRIVE escuchando: la barra CLIPPING indica cuanto se recorta.

Perillas: arrastre para mover, doble clic para volver al valor por defecto. TEMA alterna rojo y cian/ambar.
Standalone: en `Options > Audio/MIDI Settings` elija el microfono y desactive "Mute audio input"
(use audifonos para evitar acople).

## 6. Pruebas (opcional)
```powershell
cmake -S . -B build -DVMP_BUILD_TESTS=ON
cmake --build build --config Release --target VmpTests
.\build\VmpTests_artefacts\Release\VmpTests.exe
```

## Decisiones de diseno (donde me aparte o interprete el encargo)
- **Aplanado:** el Auto-EQ corrige la desviacion respecto a una curva de voz con caida natural hacia
  los agudos. Un espectro literalmente plano sonaria chillon. Aplica el 65 % de la desviacion, con
  un maximo de -6/+4 dB (menos en los extremos). Hay un pasa-altos fijo en 70 Hz.
- **AUTO y SPLIT:** AUTO activa el de-esser. SPLIT encendido baja solo la banda 5-10 kHz por
  cruce; apagado usa un EQ dinamico en 7 kHz.
- **DECAY y SPACE:** la reverb de JUCE no separa tamano y cola. DECAY controla sobre todo la cola;
  SPACE, el pre-delay y la amplitud.
- **CEILING:** limita el pico de muestra, no el "true peak". Para entregar a radio o streaming use
  -1 dB. OUTPUT solo atenua, para no superar el techo.
- **Medidor VU / dBFS:** muestra picos en dBFS, sin balistica VU ni lectura LUFS.
- **SOFT / HARD:** perilla anadida para la curva ajustable del clipper.

## Licencia de JUCE
JUCE se distribuye bajo AGPLv3 o licencia comercial. Si va a vender el plugin, revise las
condiciones en juce.com.
