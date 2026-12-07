# Test di EasyMatrix

Tre livelli, dal più veloce al più completo.

1. **Test unitari** (`ctest`, circa un secondo). Riguardano formato e regole, senza OBS:
   - `matrix-config`: configurazione, mappature, canvas, area attiva e zone di blending, scene custom, disposizioni del multiview, preset con Program;
   - `matrix-routing`: rotte, Preview/TAKE, preset;
   - `matrix-locale`: stesse chiavi in italiano e in inglese, segnaposto, nessun testo inutilizzato;
   - `matrix-config-stress`: dati casuali e geometria;
   - `matrix-load`: soglie dello Stato del sistema.

   Con l'app sperimentale si aggiungono `matrix-import` e `matrix-engine`.
2. **Laboratorio** (`matrix-harness --self-test`). Il plugin vero, con libobs vero, OpenGL o Metal (`--metal`): uscite in finestra, rendering letto dalla GPU, pannello, editor e multiview. Circa 280 controlli, un minuto per backend.
3. **Windows**: build incrociata dal Mac e `scripts/check-windows-dll.sh`, che controlla architettura, versione, punto d'ingresso e che ogni funzione importata esista nelle DLL di OBS 33.0.1.

## Lanciare solo i test che servono

```sh
scripts/test-changed.sh            # le modifiche non ancora committate
scripts/test-changed.sh main~3     # le modifiche da quel commit
scripts/test-changed.sh --dry-run  # dice cosa lancerebbe
scripts/test-changed.sh --all      # tutto: ogni sezione, OpenGL e Metal, Windows
```

Lo script compila, lancia sempre `ctest` e sceglie il resto dai file cambiati:

| File cambiati | Cosa lancia |
| --- | --- |
| `docs/`, `*.md` | solo `ctest` |
| test unitari, `src/monitor/load-model.*` | solo `ctest` |
| `data/locale/*`, `src/text.*` | sezione `panel`: la lunghezza dei testi cambia il pannello |
| `src/canvas-editor.*` | sezioni `canvas` e `mapping`, Windows |
| `src/wide-scene-editor.*` | sezione `wide`, Windows |
| `src/multiview-editor.*` | sezione `multiview`, Windows |
| `src/monitor/*` | sezione `multiview` su OpenGL e Metal, Windows |
| `scripts/check-windows-dll.sh`, `cmake/windows*` | solo Windows |
| `src/obs-surface.cpp`, `src/obs-render.hpp`, `src/obs-video-engine.*`, `src/render-surface.hpp`, `src/projector.cpp` | tutto il laboratorio su OpenGL e Metal, Windows |
| ogni altro `src/*`, `CMakeLists.txt`, `tests/harness.cpp` | tutto il laboratorio su OpenGL e Metal, Windows |

Prima di un rilascio si lancia sempre `--all`.

## Sezioni del laboratorio

Si lanciano a mano con `--only`, separate da virgole:

```sh
matrix-harness --self-test --only canvas,multiview
matrix-harness --list-sections
```

Un nome sbagliato ferma il laboratorio con un errore, invece di farlo passare senza controlli. Alcune parti girano sempre, circa 80 controlli in 10 secondi, perché le sezioni successive si appoggiano su di esse: avvio, persistenza, routing di base, cambi di collezione, eliminazione di una fonte, Preview/TAKE e chiusura. Con `EASY_MATRIX_TEST_TIMES=1` ogni riga riporta i millisecondi dall'inizio.

| Sezione | Cosa controlla | Tempo in più |
| --- | --- | --- |
| `panel` | dimensioni minime del pannello in italiano e in inglese, stile, icone, filtro, modalità | ~1 s |
| `presets` | viste dei preset, cambio di modalità | ~1 s |
| `screens` | schermi identici, proiettori, cambio di geometria, riapertura quando lo schermo torna | ~25 s |
| `floating` | uscite in finestra, dimensione della finestra, rimozione dai preset | ~3 s |
| `mapping` | mappature salvate, impostazioni dell'uscita, editor dei canvas per un'uscita singola, area attiva disegnata col mouse | ~1 s |
| `labels` | nomi delle uscite | ~1 s |
| `patterns` | barre, griglia e identificazione disegnate e rilette, menu | ~2 s |
| `canvas` | canvas condiviso, adattamento, area attiva di un membro, blending disegnato e riletto, nero, Preview/TAKE sul canvas, editor con sovrapposizione e blending, aggancio, salvataggio | ~4 s |
| `multiview` | riquadro del canvas, PGM di OBS, disposizioni su griglia, editor, indicatori (VU, segnale, Stato del sistema, Orologio), riquadri leggeri, sopra la finestra di OBS (anche dopo un clic su OBS già attivo e con il multiview attivo; su macOS agganciato a OBS sul suo schermo, libero a schermo intero, spostabile da solo; i dialoghi sopra il multiview), tally di fonti in scene annidate, nascoste, preparate per il TAKE e senza eventi, finestra e schermo intero | ~10 s |
| `wide` | scene custom: costruzione, livelli, editor con proporzioni, 1:1, ritaglio e trascinamento, TAKE verso una scena standard, scene custom nel multiview | ~10 s |
| `program` | colonna PGM in modalità normale e Studio, coda durante una transizione Studio, preset con Program | ~3 s |
| `transitions` | transizione dell'utente e impostazioni seguite dalle copie | ~2 s |
| `suite` | titoli, timer e cue nei preset con il codice vero di QuickOverlay e TimeManager (controller e interfaccia) e lo stato vero di CuePlayer (il suo modello, dietro un sostituto delle sue chiamate che segue il suo `INTEGRATION.md`: il suo TAKE ha bisogno del lettore di OBS), compilati dalla cartella della suite che contiene questo repository, solo su Mac: stato per codice, finestra «Salva preset», richiamo in Preview, TAKE unico, niente spuntato, Scarta, Diretta, icone e suggerimento nell'elenco, menu del preset, titolo mancante, cue con il file mancante, senza plugin. Se la cartella non si trova, CMake lo dice con un avviso e la sezione non c'è | ~2 s |
| `freeze` | freeze di un canvas dal pulsante della riga: un'immagine sola per tutte le uscite, rotta che cambia dietro e resta attiva, rilascio con la transizione, fine del freeze quando le uscite si fermano o i canvas cambiano | ~3 s |

Ogni sezione passa anche da sola: le sezioni dipendono solo dalle parti che girano sempre. `canvas` contiene il proprio setup, che serve anche a `multiview`, `wide` e `freeze`, quindi selezionarne una lo fa girare.

## Prove facoltative

Non fanno parte del laboratorio normale. Si attivano con variabili d'ambiente e usano file o plugin dell'utente:

| Variabile | Cosa prova |
| --- | --- |
| `EASY_MATRIX_TEST_IDLE_VIDEO=file` | la dimensione di un video fermo, letta da una copia privata (editor delle scene custom) |
| `EASY_MATRIX_TEST_VIDEO=file` | riproduzione dei media se mostrati o attivi, cue nel TAKE (stampa misure, poi esce) |
| `EASY_MATRIX_TEST_FLYING=dir` | Flying Layers installato, da solo e attraverso il motore |
| `EASY_MATRIX_TEST_FLYING_USER=dir` con `EASY_MATRIX_TEST_COLLECTION`, `_FROM`, `_TO` | un TAKE di una collezione reale con Flying Layers |

`--save-patterns DIR` salva le immagini da guardare: pattern, editor, multiview.

## Cosa resta fuori

Questi casi si provano a mano in OBS:
- **Frontend di OBS:** cambio di scena, modalità Studio, transizione Studio, durata condivisa con OBS. Il laboratorio simula il Program (`setLabProgram`) ma non usa il frontend.
- **Anteprima dell'editor delle disposizioni:** il laboratorio controlla quali riquadri riceve, non la vede, perché la cattura di Qt non vede la superficie OBS.
- **GPU:** i valori dello Stato del sistema dipendono dalla macchina; il laboratorio controlla che il pannello ci sia.
- **Windows:** solo build e controllo della DLL, non l'esecuzione.
- **QuickOverlay, TimeManager e CuePlayer in OBS:** la sezione `suite` usa il codice vero di QuickOverlay e TimeManager ma non i loro pannelli né il disegno in onda, e di CuePlayer solo lo stato; transizioni, durata comune e partenza del cue si vedono in OBS.
- **Stati dei media ERRORE e FERMO**, Flying Layers, video veri: si provano con le variabili sopra.

## Quando si aggiunge una funzionalità

- I controlli vanno nella sezione del laboratorio che la riguarda, oppure nei test unitari se non serve OBS.
- Una parte nuova, con file suoi, va in una sezione nuova:
  - il blocco nel laboratorio si racchiude in `if (runs("nome")) { ... }` e si aggiunge il nome a `sections`;
  - si aggiunge una riga in `scripts/test-changed.sh` e una in questo file;
  - si controlla che la sezione passi da sola: `--only nome`.
- Un controllo che dipende dal tempo deve avere margine su una macchina occupata, come la dissolvenza di 1600 ms del TAKE controllata a 350 ms.

**Un solo schermo.** Su un portatile senza schermi esterni l'uscita provata dal laboratorio è lo schermo stesso del pannello. Prima di aprire il menu Opzioni il test ferma quell'uscita, se è avviata lì, e aspetta che la finestra del pannello sia attiva: altrimenti la finestra a schermo intero dell'uscita, o l'attivazione tardiva del pannello, fanno chiudere a macOS il menu prima che il test lo legga. L'uscita riparte alla fine del controllo.
