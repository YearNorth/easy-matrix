# EasyMatrix · compatibilità / compatibility

Versione / version 2.4.1 · 15 dicembre 2026

OBS di riferimento / reference OBS: **33.0.1, Qt 6.11.1 ([release](https://github.com/obsproject/obs-studio/releases/tag/33.0.1))**.

Livelli di prova / test levels: **provato su hardware** (macchina vera, prodotto usato in OBS) · **provato in emulazione** (macchina virtuale o emulazione) · **verifica statica** (pacchetto controllato senza avviarlo) · **non provato**. / **tried on hardware** (real machine, product used in OBS) · **tried in emulation** (virtual machine or emulation) · **static check** (package checked without running it) · **not tried**.

## Sistemi / Systems

| Sistema / System | Pacchetto / Package | Prova / Tested | Note / Notes |
| --- | --- | --- | --- |
| macOS 13+ Apple Silicon, OBS 33.0.1 arm64 | `EasyMatrix-2.4.1-macOS-arm64.zip` | **provato su hardware** / **tried on hardware** | Laboratorio completo su macOS 26.4, Apple M5, OpenGL e Metal (358 controlli), e uso in OBS; il cue di CuePlayer nei preset provato in OBS dall'autore il 7 dicembre 2026. / Full lab on macOS 26.4, Apple M5, OpenGL and Metal (358 checks), and use in OBS; the CuePlayer cue in presets tried in OBS by the author on 7 December 2026. |
| Windows 10/11 x64, OBS 33.0.1 x64 | `EasyMatrix-2.4.1-Windows-x64.zip` | **verifica statica** / **static check** | La 2.4.1 non è provata su un PC; la 2.3.0 è stata provata dall'autore su un PC Windows x64 con OBS 33.0.1, nessun problema (dicembre 2026). Importazioni della DLL verificate contro OBS 33.0.1. / 2.4.1 is not tried on a PC; 2.3.0 was tried by the author on a Windows x64 PC with OBS 33.0.1, no problems (December 2026). DLL imports checked against OBS 33.0.1. |
| Windows 11 ARM, OBS 33.0.1 ARM64 nativo / native | `EasyMatrix-2.4.1-Windows-arm64.zip` | **verifica statica** / **static check** | La 2.4.1 non è provata; la 2.3.0 è stata provata in OBS 33.0.1 ARM64 su Windows 11 ARM in macchina virtuale. Importazioni della DLL verificate contro OBS 33.0.1. / 2.4.1 is not tried; 2.3.0 was tried in OBS 33.0.1 ARM64 on Windows 11 ARM in a virtual machine. DLL imports checked against OBS 33.0.1. |
| Mac Intel, Linux | — | — | Nessun pacchetto. / No package. |

## Funzioni provate a parte / Features tried separately

| Funzione / Feature | macOS | Windows x64 | Windows ARM64 |
| --- | --- | --- | --- |
| Comandi da remoto / Remote commands (obs-websocket 5.7.6) | **provato su hardware** / **tried on hardware**: `scripts/remote-test.mjs`, 50 controlli; `RouteProgram` solo con la colonna PGM spenta / 50 checks; `RouteProgram` only with the PGM column off | **non provato** / **not tried** | **non provato** / **not tried** |
| Cue di CuePlayer nei preset / CuePlayer cue in presets (CuePlayer 0.1.0) | **provato su hardware** / **tried on hardware**: in OBS dall'autore, 7 dicembre 2026; sezione `suite` del laboratorio / in OBS by the author, 7 December 2026; lab section `suite` | **non provato** / **not tried** | **non provato** / **not tried** |

## Limiti / Limits

- Il target macOS 13 non è un collaudo di ogni versione dalla 13 in poi. / The macOS 13 target is not a test of every version from 13 on.
- Con un OBS diverso da quello di riferimento il plugin può non caricarsi: ABI e versione di Qt possono cambiare. / With an OBS other than the reference one the plugin may not load: ABI and Qt version can change.
- Firma: Mac ad hoc, non notarizzato; Windows senza Authenticode. / Signature: Mac ad hoc, not notarized; Windows without Authenticode.

## Test automatici / Automated tests

`scripts/test-changed.sh --all` sul Mac, OpenGL e Metal: vedi [Test](TESTS.md). / on the Mac, OpenGL and Metal: see [Tests](TESTS.md).

## Note specifiche di EasyMatrix

### Installazione Windows

Il pacchetto segue l'architettura di OBS, non quella del PC. Su Windows ARM: OBS ARM64 nativo (pacchetto `Windows-arm64` di OBS) → `EasyMatrix-2.4.1-Windows-arm64.zip`; OBS x64 in emulazione (per esempio installato con l'installer `.exe`, che OBS distribuisce solo per x64) → `EasyMatrix-2.4.1-Windows-x64.zip`. In Gestione attività → Dettagli, la colonna **Architettura** di `obs64.exe` indica ARM64 o x64.

Layout nuovo: `%ProgramData%\obs-studio\plugins\easy-matrix\easy-matrix.dll`, con `data` accanto. Portable: `<OBS>\plugins\easy-matrix\easy-matrix.dll`. La vecchia installazione in `obs-plugins/64bit` è legacy; la documentazione OBS ne prevede la rimozione dal caricamento dalla 34. [Percorsi e struttura ufficiali](https://obsproject.com/kb/legacy-plugin-developer-info).

### Rendering e display

Il plugin esegue passaggi GPU libobs per ciascuna uscita. La capacità dipende da contenuto, risoluzione, GPU, numero di uscite e backend. La prova sintetica 4×1080p descritta nel rapporto non è una garanzia per quattro flussi video reali o per qualunque computer.

L'identità del monitor dipende dai dati del sistema: display identici e adattatori privi di seriale richiedono verifica dell'associazione. I test di disconnessione simulati non sostituiscono un processore video o più monitor fisici. HDR, cambi di GPU, sospensione/riattivazione e combinazioni di scale DPI restano da provare sul campo.

Solo video: audio, sincronismo esatto tra uscite, compensazione della latenza, warping ed edge blending non sono previsti. Le finestre possono essere limitate dal gestore finestre e dalla dimensione del desktop, anche sotto il limite massimo GPU di 16384 pixel per lato.

### Firma e distribuzione

Pacchetto Mac con firma ad hoc verificata, senza Developer ID/notarizzazione. DLL Windows senza Authenticode. Le librerie Qt/libobs vengono dall'OBS installato; non sono incluse copie aggiuntive. Installazione, autorizzazione su macOS e rimozione sono nelle guide utente.

L'app autonoma sperimentale dei sorgenti ha dipendenze e requisiti diversi e non fa parte della release binaria del plugin.


Un problema su un sistema non provato? Scrivi a info@yearnorth.com con il log di OBS. / A problem on a system not tried? Write to info@yearnorth.com with the OBS log.
