# EasyMatrix per OBS Studio

[English](README.md)

Una matrice video per OBS Studio: manda scene e fonti su schermi e finestre indipendenti (LED wall, proiettori, monitor di palco, TV) senza toccare il Program principale di OBS, e le cambia tutte insieme con i preset e **Preview/TAKE**.

<img src="docs/images/easymatrix-panel.png" alt="Il pannello EasyMatrix in OBS: matrice ingressi × uscite in Preview/TAKE, con un cambio in attesa in arancione e il pulsante TAKE" width="460">

- **Matrice** scene/fonti → uscite: lo stesso ingresso su più uscite; **Follow Program** segue il Program di OBS con le sue transizioni.
- **Diretta** oppure **Preview/TAKE**, con una transizione privata per uscita e la durata delle transizioni di OBS; i video entrano con la transizione.
- **Colonna PGM**: il Program di OBS nella matrice, in modalità normale e Studio, con lo stesso TAKE delle uscite.
- **Preset** in elenco o griglia, anche con la scena del Program. Con [QuickOverlay](https://github.com/YearNorth/quick-overlay) e [TimeManager](https://github.com/YearNorth/time-manager) il TAKE di un preset manda in onda anche un titolo e un timer.
- **Canvas**: più uscite che mostrano un'immagine sola (LED wall, proiettori affiancati), disposte in un editor visivo con la loro **area attiva**; nello stesso editor anche le uscite singole.
- **Scene custom**: scene a livelli grandi quanto un canvas, con proporzioni reali, ritaglio, aggancio ai centri e allineamento.
- **Multiview** configurabile: disposizione automatica o su griglia, canvas interi, Program e Preview di OBS, scene e fonti, VU, segnale, stato del sistema, orologio, riquadri leggeri.
- **Comandi da remoto** via obs-websocket, che arriva con OBS: Bitfocus Companion o uno script possono instradare, richiamare i preset con un codice stabile, fare TAKE e Scarta, passare tra Diretta e Preview, fare il freeze e leggere lo stato ([richieste ed evento](docs/INTEGRATION.md)). Chi ha la password di obs-websocket può mandare in onda le uscite.
- **Test pattern** e identificazione delle uscite per allineare gli schermi.
- Etichette e mappature dell'impianto separate dalle collezioni di OBS; i dati non leggibili vengono conservati.
- Italiano e inglese, secondo la lingua di OBS.

Solo video: l'audio resta gestito da OBS. Non ci sono warping, edge blending né sincronismo garantito fra i display. Ogni uscita costa lavoro alla GPU.

Richiede OBS Studio 33.0.1 su macOS (Apple Silicon) o Windows (x64, oppure ARM64 con OBS ARM64 nativo).

EasyMatrix è **gratuito e open source** (GPL-2.0-or-later), senza account né attivazione. Se ti è utile puoi sostenerne lo sviluppo con un pagamento facoltativo su [yearnorth.com](https://yearnorth.com/it/easymatrix#get-plugin) o con [Buy Me a Coffee](https://buymeacoffee.com/yearnorth): nel plugin non cambia niente.

## Download

Scarica l'ultima versione dalle [Release](https://github.com/YearNorth/easy-matrix/releases/latest):

| Sistema | File |
| --- | --- |
| macOS, Apple Silicon (macOS 13 o successivo) | `EasyMatrix-<versione>-macOS-arm64.zip` |
| Windows x64 (anche Windows su ARM con OBS x64) | `EasyMatrix-<versione>-Windows-x64.zip` |
| Windows su ARM con OBS ARM64 nativo | `EasyMatrix-<versione>-Windows-arm64.zip` |

`SHA256SUMS.txt` contiene i checksum dei download; non è una firma digitale. Non c'è un pacchetto per Mac Intel né per Linux. Cosa è stato provato: [Compatibilità](docs/COMPATIBILITY.md).

## Installazione

**macOS.** Chiudi OBS, poi copia `easy-matrix.plugin` in `~/Library/Application Support/obs-studio/plugins/`. Il pacchetto ha una firma ad hoc e non è notarizzato: se macOS lo blocca, apri **Impostazioni di Sistema → Privacy e sicurezza** e scegli **Apri comunque**, oppure esegui `xattr -dr com.apple.quarantine` su `easy-matrix.plugin`.

**Windows.** Chiudi OBS, poi copia la cartella `easy-matrix` in `C:\ProgramData\obs-studio\plugins\`, in modo che esista `C:\ProgramData\obs-studio\plugins\easy-matrix\easy-matrix.dll`. Per OBS portable usa la cartella `plugins` nella sua radice. La DLL non ha firma Authenticode.

Riavvia OBS e apri **Pannelli → EasyMatrix**. Aggiornamento, recupero dei dati e disinstallazione sono nella guida.

## Uso

1. Nel pannello apri **Uscite** e avvia un'uscita su uno schermo, oppure aggiungi una finestra mobile con **+**.
2. Clicca un incrocio della matrice: le righe sono scene e fonti, le colonne sono le uscite. Il Program principale di OBS non cambia.
3. Passa a **Preview** per preparare più cambi, poi premi **TAKE** (Cmd/Ctrl+Invio) per mandarli in onda insieme.
4. Salva gli instradamenti come **preset** e richiamalo con un clic.
5. Per un LED wall o proiettori affiancati, riunisci le uscite in un **canvas** nell'editor dei canvas.

La guida completa è in [italiano](docs/GUIDA_IT.md) e in [inglese](docs/GUIDE_EN.md).

| Pannello | Cosa fa |
| --- | --- |
| Matrice | Ingressi (righe) verso uscite (colonne): rosso in onda, arancione pronto per il prossimo TAKE |
| Uscite | Avvio e arresto di ogni uscita, impostazioni, congelamento |
| Preset | Salva, richiama e carica in Preview, in elenco o griglia |
| Diretta / Preview | Ogni clic subito in onda, oppure preparato per il TAKE |
| **TAKE** | Manda in onda i cambi preparati con la transizione scelta |
| Multiview | Apre la multiview in una finestra o su uno schermo libero e ne sceglie la disposizione |

## Compilazione dai sorgenti

I pacchetti delle release vengono compilati e verificati dal maintainer, poi pubblicati nelle [Release](https://github.com/YearNorth/easy-matrix/releases) con i loro checksum. Il repository non ha build in CI.

Si compila tutto da un Mac con i Command Line Tools (senza Xcode): macOS contro OBS 33.0.1 installato in `/Applications/OBS.app`, Windows come build incrociata con clang-cl, lld e gli SDK Microsoft scaricati da xwin (scaricarli comporta accettarne la licenza, indicata dallo script). Gli hash delle dipendenze sono fissati negli script.

```sh
python3 scripts/bootstrap-macos.py
cmake -S . -B build-release-mac -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 -DEASY_MATRIX_BUILD_APP=OFF -DEASY_MATRIX_BUILD_HARNESS=ON
cmake --build build-release-mac --parallel 6
ctest --test-dir build-release-mac --output-on-failure
```

```sh
scripts/bootstrap-windows-cross.sh        # aggiungi "arm64" per Windows ARM64
cmake -S . -B build-release-win -DCMAKE_TOOLCHAIN_FILE=cmake/windows-clang-cl.cmake -DCMAKE_BUILD_TYPE=Release -DEASY_MATRIX_BUILD_APP=OFF -DEASY_MATRIX_BUILD_HARNESS=ON
cmake --build build-release-win --parallel 6
scripts/check-windows-dll.sh build-release-win/easy-matrix.dll
```

Per ARM64 nativo usa `cmake/windows-arm64-clang-cl.cmake`, la cartella `build-release-win-arm64` e `scripts/check-windows-dll.sh build-release-win-arm64/easy-matrix.dll arm64`. Una build nativa con Visual Studio su Windows usa `scripts/bootstrap-windows.ps1`, poi `cmake -S . -B build -A x64 -DEASY_MATRIX_BUILD_APP=OFF` e `--config Release`.

Il plugin usa Qt e libobs dell'OBS di destinazione: non distribuire copie di Qt, libobs, FFmpeg o del runtime NDI insieme al plugin.

`python3 scripts/package-release.py` crea i pacchetti e `SHA256SUMS.txt` in `release/<versione>` (`--packages Windows-arm64` per un solo pacchetto). `scripts/test-changed.sh` lancia i test che le modifiche richiedono, `--all` tutti: vedi [Test](docs/TESTS.md). Il laboratorio di test può aprire proiettori sullo schermo principale: non eseguirlo durante una regia in onda. Firma con Developer ID e notarizzazione: [Distribuzione](docs/DISTRIBUTION.md). Come funziona il codice: [Architettura](docs/ARCHITECTURE.md). I sorgenti contengono anche un'app autonoma sperimentale (`-DEASY_MATRIX_BUILD_APP=ON`), non inclusa nei download.

## Licenza

GPL-2.0-or-later, vedi [LICENSE](LICENSE) e [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Il plugin non ha telemetria né aggiornamenti automatici, e nessun pagamento passa da esso; le sorgenti di OBS instradate possono comunque usare la rete. EasyMatrix è un prodotto YearNorth, progetto indipendente non affiliato a OBS Studio. OBS e i marchi collegati appartengono ai rispettivi proprietari.
