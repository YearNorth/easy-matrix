# Distribuzione EasyMatrix

## Preparazione

1. Compila `build-release-mac` e `build-release-win` in Release con `EASY_MATRIX_BUILD_APP=OFF` e versione coerente in CMake.
2. Esegui `scripts/test-changed.sh --all` (vedi `docs/TESTS.md`) e aggiorna `docs/COMPATIBILITY.md` con prove effettive, ambiente e limiti.
3. Esegui `python3 scripts/package-release.py`. Lo script installa in directory temporanee, verifica binari e firma, include guide/licenza, produce archivio sorgenti e calcola `SHA256SUMS.txt`.
4. Controlla i contenuti con `unzip -l`, estrai nuovamente i pacchetti, verifica checksum e firma del bundle estratto. Non modificare i file dopo avere calcolato i checksum.

Il packaging si esegue su macOS, con gli SDK già preparati. Le directory di build devono contenere la stessa versione del sorgente; lo script ne controlla la versione CMake. Il binario distribuito non include strumenti di test o librerie Qt/OBS aggiuntive. La DLL Windows viene controllata contro le esportazioni reali OBS/Qt dello SDK fissato dal bootstrap.

## Firma Mac

Senza identità specificata viene applicata una firma ad hoc: `codesign --verify` ne controlla l'integrità locale, senza certificare l'identità dell'autore né la notarizzazione. Nel collaudo del 18 novembre non erano disponibili identità Developer ID.

Per una distribuzione notarizzata, predisponi un'identità **Developer ID Application** e le credenziali Apple nel portachiavi. Firma con `--mac-sign-identity '<identità>'`, invia lo ZIP a `xcrun notarytool submit ... --keychain-profile <profilo> --wait` e controlla l'esito. Per un flusso con ticket allegato prepara un installer `.pkg`, firmalo con un’identità Developer ID Installer, notarizzalo e applica/verifica lo staple del `.pkg`. Collauda un download realmente messo in quarantena su un altro Mac prima di descriverlo come notarizzato. Non usare la rimozione globale di Gatekeeper per validare il download.

Lo script non invia automaticamente file ad Apple e non inventa certificati o credenziali. Firma e notarizzazione cambiano i file: rigenera sempre checksum e artefatti finali dopo ogni modifica.

## Pubblicazione

EasyMatrix è gratuito, come FlyingLayers: i pacchetti sono le release del repository pubblico [YearNorth/easy-matrix](https://github.com/YearNorth/easy-matrix). Per ogni versione crea il tag (per esempio `2.0.0`) e una release con gli ZIP binari, lo ZIP dei sorgenti e `SHA256SUMS.txt`; il sito porta a `releases/latest`. Il pagamento facoltativo è un Payment Link di Stripe a prezzo libero (`EASYMATRIX_BUY_URL` nel sito): non sblocca nulla.

Indica chiaramente Apple Silicon e Windows x64, versione OBS verificata, firma/notarizzazione, lingua dell'interfaccia e stato dei test. Il target macOS 13 non va presentato come un collaudo di tutte le versioni da 13 in poi. Il test in Windows ARM con emulazione x64 non equivale a un test su PC x64 con GPU e monitor reali.

Prima di dichiarare completo il collaudo sul campo, esegui la checklist nel rapporto: Windows x64 fisico, più display, hotplug, media/browser, cambio collezione nel frontend OBS e una sessione reale prolungata. Conserva i log e gli hash dei file collaudati.

Riferimenti: [notarizzazione Apple](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution), [flussi personalizzati](https://developer.apple.com/documentation/security/customizing-the-notarization-workflow).
