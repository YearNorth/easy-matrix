# EasyMatrix · plugin per OBS Studio

Matrice video nativa C++/Qt per OBS: instrada scene e fonti verso schermi e finestre indipendenti, senza toccare il Program principale. Un prodotto **YearNorth**, sviluppato da **Giordano Fiacchini**.

**EasyMatrix è gratuito e open source** (GPL-2.0-or-later). Funziona senza account, senza attivazione e senza collegamento al sito. Se ti è utile puoi sostenerne lo sviluppo con un pagamento facoltativo dalla [pagina di EasyMatrix](https://yearnorth.com/it/easymatrix) o con [Buy Me a Coffee](https://buymeacoffee.com/yearnorth): non cambia niente nel plugin.

## Download

Dalla [pagina delle release](https://github.com/YearNorth/easy-matrix/releases/latest), versione **2.0.0**:

- `EasyMatrix-2.0.0-macOS-arm64.zip`: Mac Apple Silicon, macOS 13 o successivo, OBS 33.0.1 nativo arm64. Firma ad hoc, senza notarizzazione Apple.
- `EasyMatrix-2.0.0-Windows-x64.zip`: OBS 33.0.1 x64 su Windows, anche in emulazione su Windows ARM.
- `EasyMatrix-2.0.0-Windows-arm64.zip`: OBS 33.0.1 ARM64 nativo su Windows ARM.
- `SHA256SUMS.txt`: checksum dei download. Non è una firma digitale.

Copertura dei sistemi e limiti delle prove: [Compatibilità](docs/COMPATIBILITY.md). Mac Intel e Linux non hanno un pacchetto.

## Installazione e uso

Leggi la **[guida italiana](docs/GUIDA_IT.md)** o l'**[English guide](docs/GUIDE_EN.md)** per installazione, aggiornamento, uso, recupero dei dati e disinstallazione.

Su Mac copia `easy-matrix.plugin` in `~/Library/Application Support/obs-studio/plugins/`, con OBS chiuso. Su Windows copia `easy-matrix` in `%ProgramData%\obs-studio\plugins\`; per OBS portable usa la cartella `plugins` nella sua radice. Riavvia OBS e apri **Pannelli / Docks → EasyMatrix**.

## Funzioni

- **Matrice** scene/fonti → uscite: lo stesso ingresso su più uscite, **Follow Program** che segue il Program di OBS con le sue transizioni.
- **Diretta** oppure **Preview/TAKE**, con transizioni private per uscita e la durata delle transizioni di OBS; i video entrano con la transizione.
- **Colonna PGM**: il Program di OBS nella matrice, in modalità normale e Studio, con lo stesso TAKE delle uscite.
- **Preset** in elenco o griglia, anche con la scena del Program.
- **Canvas**: più uscite che mostrano un'immagine sola (LED wall, proiettori affiancati), con un editor visivo per disporle e la loro **area attiva**; nello stesso editor anche le uscite singole.
- **Scene custom**: scene a livelli grandi quanto un canvas, con proporzioni reali, ritaglio, aggancio ai centri e allineamento.
- **Multiview** configurabile: disposizione automatica o su griglia, canvas interi, Program e Preview di OBS, scene e fonti, VU, segnale, Stato del sistema, orologio, riquadri leggeri.
- **Test pattern** e identificazione delle uscite per allineare gli schermi.
- Etichette e mappature dell'impianto separate dalle collezioni di OBS; dati non leggibili conservati.
- Italiano e inglese, secondo la lingua di OBS.

Solo video: l'audio resta gestito da OBS. Non ci sono warping, edge blending né sincronismo garantito fra i display. Ogni uscita costa lavoro alla GPU.

## Compilazione macOS

Servono OBS 33.0.1 in `/Applications/OBS.app`, Command Line Tools Apple, Python 3, CMake 3.24+ e gli SDK scaricati dal bootstrap. Gli hash delle dipendenze sono fissati negli script.

```sh
python3 scripts/bootstrap-macos.py
cmake -S . -B build-release-mac -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 -DEASY_MATRIX_BUILD_APP=OFF -DEASY_MATRIX_BUILD_HARNESS=ON
cmake --build build-release-mac --parallel 6
ctest --test-dir build-release-mac --output-on-failure
```

Il plugin usa Qt 6.11 e libobs dell'OBS di destinazione. Non distribuire copie di Qt, libobs, FFmpeg o del runtime NDI insieme al plugin. Gli SDK locali non sono inclusi nei pacchetti.

## Compilazione Windows x64 e ARM64 dal Mac

Il bootstrap richiede Homebrew, LLVM, LLD e xwin. Scaricare gli SDK Microsoft con xwin comporta accettarne la licenza, indicata nello script.

```sh
scripts/bootstrap-windows-cross.sh
cmake -S . -B build-release-win -DCMAKE_TOOLCHAIN_FILE=cmake/windows-clang-cl.cmake -DCMAKE_BUILD_TYPE=Release -DEASY_MATRIX_BUILD_APP=OFF -DEASY_MATRIX_BUILD_HARNESS=ON
cmake --build build-release-win --parallel 6
scripts/check-windows-dll.sh build-release-win/easy-matrix.dll
```

Per OBS ARM64 nativo (`aarch64-pc-windows-msvc`; OBS 33.0.1 `Windows-arm64`, Qt 6.11.1 arm64 di obs-deps 2026-07-15, in `.deps/win-arm64`):

```sh
scripts/bootstrap-windows-cross.sh arm64
cmake -S . -B build-release-win-arm64 -DCMAKE_TOOLCHAIN_FILE=cmake/windows-arm64-clang-cl.cmake -DCMAKE_BUILD_TYPE=Release -DEASY_MATRIX_BUILD_APP=OFF -DEASY_MATRIX_BUILD_HARNESS=ON
cmake --build build-release-win-arm64 --parallel 6
scripts/check-windows-dll.sh build-release-win-arm64/easy-matrix.dll arm64
```

Su Windows usa Developer PowerShell x64 di Visual Studio, `scripts/bootstrap-windows.ps1`, quindi `cmake -S . -B build -A x64 -DEASY_MATRIX_BUILD_APP=OFF`, build e test con `--config Release` / `-C Release`. Vedi lo script per cambiare il percorso di OBS. La compilazione nativa Visual Studio resta distinta dalla build incrociata distribuita.

## Test e pacchetti

`scripts/test-changed.sh` lancia i test che le modifiche richiedono, `--all` tutti: vedi [Test](docs/TESTS.md). A mano:

```sh
QT_PLUGIN_PATH="$PWD/.deps/qt6/plugins" build-release-mac/matrix-harness.app/Contents/MacOS/matrix-harness --self-test
QT_PLUGIN_PATH="$PWD/.deps/qt6/plugins" build-release-mac/matrix-harness.app/Contents/MacOS/matrix-harness --self-test --metal
QT_PLUGIN_PATH="$PWD/.deps/qt6/plugins" build-release-mac/matrix-harness.app/Contents/MacOS/matrix-harness --windows 4 --benchmark-seconds 300
python3 scripts/package-release.py
# solo il pacchetto ARM64, lasciando invariati gli altri già in release/<versione>:
python3 scripts/package-release.py --packages Windows-arm64
```

Il laboratorio usa dati temporanei e sorgenti sintetiche. Può aprire proiettori sullo schermo principale: eseguilo fuori da una regia in onda. `--verify-plugin <binario>` verifica il caricamento ABI tramite libobs; il test non invoca l'inizializzazione del dock nel frontend completo. Lo script `windows-validation.ps1 -Harness` esegue i test Windows con le librerie dell'OBS installato.

Per firmare con Developer ID passa `--mac-sign-identity` allo script di packaging, poi completa la notarizzazione e rigenera/verifica gli archivi come descritto in [Distribuzione](docs/DISTRIBUTION.md). I pacchetti standard sono firmati ad hoc e la procedura non dichiara una notarizzazione inesistente.

## Codice

[Architettura](docs/ARCHITECTURE.md), [test](docs/TESTS.md), [novità](CHANGELOG.md). I sorgenti contengono anche un'app autonoma sperimentale, che dipende da `suite-engine`, FFmpeg e NDI SDK, si abilita con `-DEASY_MATRIX_BUILD_APP=ON` e non è inclusa nei download.

## Autore e licenza

Copyright © 2026 YearNorth · Giordano Fiacchini. [Licenza GPL-2.0-or-later](LICENSE), [dipendenze](THIRD_PARTY_NOTICES.md). Il plugin non ha telemetria né aggiornamenti automatici e nessun pagamento passa da esso. Le sorgenti di OBS instradate possono comunque usare la rete e servizi propri.
