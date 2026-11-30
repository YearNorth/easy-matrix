# Changelog

## Non pubblicato

- **In onda è rosso**, come nel multiview e in QuickOverlay e TimeManager: crosspoint in onda, bordo del preset in onda, striscia e pallino delle uscite in onda. Un'uscita in errore resta rossa con il segnale di avviso.
- **Editor dei canvas, delle scene custom e del multiview** come quelli di QuickOverlay: le modifiche vanno subito in onda; in fondo **Annulla le modifiche** rimette tutto com'era all'apertura e **Chiudi** le tiene (anche Esc e la chiusura della finestra). I due pulsanti restano della loro larghezza, a destra.
- Spazi uniformi nel pannello (6 px tra i controlli) e nei dialoghi (margini 10 px, 8 tra i blocchi); intestazioni della matrice come quelle della Scaletta; play e occhio disegnati come in TimeManager. Il pulsante con il focus non cambia più aspetto con il tema di OBS.

## 2.1.1 — 30 novembre 2026

- **Transizione anche in Diretta.** In Diretta ogni clic va in onda con la transizione scelta nella tendina; con un Taglio va in onda subito. La barra di avanzamento segue anche queste transizioni.
- **Tendina della transizione** come in QuickOverlay e TimeManager: **Follow Program** segue la transizione scelta in OBS, anche quando cambia, oppure una transizione di OBS solo per EasyMatrix. La durata è sempre quella di OBS: il campo Durata non c'è più. Una transizione eliminata in OBS torna a Follow Program.
- **Riga del TAKE** in fondo al pannello, sempre visibile (spenta in Diretta): tendina, TAKE e Scarta con icona, barra di avanzamento disegnata dal plugin. Il numero di uscite pronte è nel suggerimento del TAKE.
- Pulsanti a icona per Matrice/Preset e per Diretta/Preview; Preview resta arancione quando è attiva. TAKE e tendina prendono altezza e margini dal tema di OBS; nelle righe delle uscite i margini dei temi (come Yami) non tagliano più avvio e impostazioni. In modalità Preset la sezione Uscite si apre e si chiude come in Matrice.
- Editor delle scene custom più compatto: livelli a sinistra, la scena al centro con tutto lo spazio, a destra le impostazioni del livello raggruppate (posizione e dimensione, adattamento, occupa e allinea, ritaglio in una griglia 2×2). La riga del canvas e l'avviso «in onda» non occupano più una riga intera.
- Editor dei canvas con lo stesso schema: uscite a sinistra, il canvas al centro, a destra posizione e dimensione, area attiva, disposizione e adattamento; l'identificazione accanto ai pulsanti. Nelle liste dei due editor i nomi lunghi finiscono con «…» invece di aprire una barra di scorrimento.
- Elenco Uscite: uno schermo di regia non lascia più una riga vuota; l'elenco si accorcia.
- **Informazioni** uguale in tutti i plugin YearNorth: marchio Y→N↑ e «by YearNorth», «Sviluppato da Giordano Fiacchini», licenza e versione provata di OBS, link ai sorgenti, pulsanti Offrimi un caffè, Pagina del plugin e Chiudi. Copyright di YearNorth anche negli header dei sorgenti, nei metadati del pacchetto e come autore del modulo per OBS.

## 2.1.0 — 27 novembre 2026

- **Schermi di regia.** Dal pulsante Opzioni si spuntano gli schermi della regia (quello con OBS è indicato): spariscono da matrice, uscite, multiview automatico ed elenchi degli editor e non mostrano uscite; un'uscita accesa si ferma dopo una conferma. Restano disponibili per il multiview a schermo intero. Rotte e preset non cambiano. Scelta di questo computer, salvata con le mappature. Il pulsante Opzioni è ora sempre visibile.

## 2.0.0 — EasyMatrix diventa gratuito

**EasyMatrix è gratuito e open source**, come FlyingLayers: i pacchetti si scaricano dalle release di [github.com/YearNorth/easy-matrix](https://github.com/YearNorth/easy-matrix), senza account né attivazione. Chi vuole può sostenere lo sviluppo con un pagamento facoltativo sul sito o con Buy Me a Coffee. Il dialogo Informazioni, le guide e il README lo dicono; la licenza resta GPL-2.0-or-later.

Le novità della 2.0, dalla 1.0.1:

- Editor dei canvas: l'area attiva si disegna anche col mouse. Con Cmd (Ctrl su Windows) si disegna, si sposta o si ridimensiona dall'angolo dentro un'uscita; per un'uscita singola basta trascinare. Va in onda quando si lascia il mouse, come lo spostamento delle uscite.
- **Test.** Il laboratorio è diviso in sezioni (`--only`, `--list-sections`), ognuna verificata anche da sola. `scripts/test-changed.sh` lancia solo ciò che le modifiche richiedono: i test unitari sempre, le sezioni del laboratorio, Metal e Windows quando servono; `--all` prima di un rilascio. Controlli a tempo con più margine (il TAKE del laboratorio dura 1600 ms), tempi per riga con `EASY_MATRIX_TEST_TIMES=1`, nuovo controllo sul salvataggio di frequenza e risoluzione dei riquadri. Mappa completa in `docs/TESTS.md`.
- **Gli schermi si dispongono in un posto solo: l'editor dei canvas.** Come in un processore video: il canvas dice dove sono gli schermi, la scena custom cosa c'è sopra. L'editor elenca, dopo i canvas, le uscite singole, con adattamento (anche 1:1) e area attiva. Nuova **area attiva per ogni uscita di un canvas**, in pixel dell'uscita (un processore LED che usa solo parte del suo ingresso): la sua parte di immagine va lì, il resto è nero; disegnata nell'editor, salvata solo se impostata. Le impostazioni dell'uscita si alleggeriscono: nome, finestra, riapertura e «Disponi nel canvas…»; il ritaglio della sorgente si fa con le scene custom, e un ritaglio di una versione precedente resta finché è spuntato, quindi gli spettacoli esistenti non cambiano.
- Editor delle scene custom: la dimensione di un video che non sta suonando ora è nota. OBS non la dà finché il video non ha un fotogramma; EasyMatrix apre lo stesso file in una copia privata, muta e mai in onda, legge il primo fotogramma e la chiude, senza toccare la fonte vera. Solo per file locali; la dimensione resta ricordata anche quando il video finisce.
- **Riquadri leggeri nel multiview, dal plugin MultiMonitor.** Scene, fonti e scene custom disegnate una sola volta in un'immagine ridotta condivisa (SourceCapture), con frequenza (piena, metà, un terzo, un quarto) e risoluzione (270p–720p o piena) scelte dal menu del multiview; di partenza metà e 540p, salvate con le mappature. Stessi colori del disegno diretto, spazi colore compresi. La Preview di OBS si aggiorna a ogni fotogramma; uscite, canvas e Program restano a piena frequenza.
- **Indicatori nel multiview, dal plugin MultiMonitor.** Per ogni riquadro VU (Program di OBS: mix della traccia 1; uscite e canvas: la fonte in onda; fonti: il loro misuratore) e segnale (NESSUN SEGNALE, ERRORE, FERMO, MANCANTE, controllato due volte al secondo). Nuovi riquadri Stato del sistema (frame rate, rendering, frame in ritardo e saltati, CPU, memoria, GPU, frame persi delle uscite, con soglie sugli ultimi 5 secondi) e Orologio. Le scene custom si possono mettere nel multiview, nelle loro proporzioni. Sempre in primo piano nel menu del multiview, salvato con le mappature. GPU dal registro I/O su macOS e dai contatori di prestazioni (pdh) su Windows.
- **Multiview configurabile, dal plugin MultiMonitor.** Oltre alla disposizione Automatica, disposizioni proprie su griglia (fino a 12×12), scelte dal menu del multiview e salvate con la collezione. Editor con anteprima vera del multiview nelle sue proporzioni: riquadri trascinabili e ridimensionabili, valori esatti, Disponi, Svuota; ogni modifica subito nel multiview, Annulla ripristina. Riquadri: uscite e canvas in onda e prossimo, Program e Preview di OBS, qualsiasi scena o fonte (solo osservata, una sola immagine condivisa per fonte); per ognuno nome, tally e risoluzione. Tally di una fonte rosso se in onda ovunque (Program o uscite), verde se nell'anteprima di OBS. Le collezioni esistenti restano valide: la sezione si salva solo quando ci sono disposizioni.
- **Multiview con canvas e Program di OBS.** Un canvas è un solo riquadro con l'immagine intera nelle sue proporzioni (32:9 per due 16:9 affiancati), i confini tra gli schermi e i loro nomi, e i test pattern nella parte del loro schermo, invece di un riquadro per uscita. Con la colonna PGM il primo riquadro è il Program di OBS, rosso, con accanto la scena che va in onda al prossimo TAKE (modalità Studio o Preview). Disposizione in righe di altezza uguale e larghezza secondo le proporzioni reali, il più grande possibile.
- **Editor delle scene custom più preciso.** Le dimensioni seguono la risoluzione reale della sorgente: proporzioni mantenute nel ridimensionamento (Maiusc per liberarle), scala mostrata («Sorgente 1920 × 1080 px · scala 33%», arancione se ingrandita), parte del rettangolo davvero coperta dall'immagine, pulsanti **1:1** e **Adatta alla sorgente**; un livello nuovo entra alla sua dimensione reale. **Ritaglio** per livello in pixel della sorgente, come in OBS, dai campi o trascinando un lato con Cmd/Ctrl, senza cambiare scala; si salva solo se impostato, le scene esistenti restano valide. Snap su bordi **e centri** di canvas, singole uscite e altri livelli, e alla stessa larghezza o altezza, con linee guida; Alt per muovere liberi. Lati trascinabili e menu **Allinea** (bordi e centro del canvas o di un'uscita).
- **Colonna Program.** Il Program di OBS diventa una colonna della matrice, attivabile dal pulsante Opzioni (spenta all'inizio, salvata con le mappature). Accetta solo scene di OBS. In Diretta un clic manda in onda subito; in Preview prepara, e un solo TAKE manda in onda insieme uscite e Program. Funziona con OBS normale e in modalità Studio, dove la preparazione è anche l'anteprima di OBS e i cambi fatti in OBS vengono seguiti. Nella matrice la colonna si chiama PGM. In modalità Studio OBS rifiuta una nuova transizione mentre ne sta facendo una, ma segnava comunque la scena come in onda: EasyMatrix legge ora ciò che l'uscita di OBS mostra davvero, e una scena cliccata durante la transizione resta in attesa (arancione) e va in onda appena finisce. I preset salvano e richiamano anche la scena del Program. Il TAKE avvia prima le uscite, così un video condiviso con il Program entra in cue e parte nello stesso istante sul LED wall e in streaming.
- **Una sola durata per i TAKE: quella di OBS.** Il TAKE di EasyMatrix usa la durata delle transizioni di OBS, e il campo Durata del pannello la cambia anche in OBS; se la cambi in OBS, il pannello si aggiorna. Un TAKE e una transizione del Program partiti insieme finiscono insieme. Senza OBS (laboratorio, app) resta la durata dello show.
- Le fonti in onda sulle uscite sono sempre attive: l'opzione per spegnerlo e il pulsante Opzioni sono stati tolti.
- I video della scena in arrivo entrano con la transizione invece di comparire alla fine: all'inizio del TAKE sono messi in pausa sul primo fotogramma («cue») e ripartono quando il TAKE finisce. I video già in onda nella scena in uscita, o già in riproduzione, continuano senza interruzioni.
- Laboratorio: senza il frontend di OBS le scene della tela principale sono ingressi, come in OBS. Prove facoltative con Flying Layers installato (`EASY_MATRIX_TEST_FLYING`) e con un video vero (`EASY_MATRIX_TEST_VIDEO`), anche attraverso il motore di EasyMatrix.
- Niente più tremolio alla fine di un TAKE tra scene di dimensioni diverse (standard ↔ custom su un canvas), con qualsiasi transizione e con Flying Layers. libobs, quando chiude una transizione, sposta la nuova scena senza ricalcolarne la posizione fino al fotogramma successivo: EasyMatrix chiude ora i TAKE sul thread grafico, all'inizio del fotogramma, prima che libobs ricalcoli le posizioni.
- Su un canvas in Preview/TAKE una scena standard 16:9 è di nuovo centrata sul canvas: lo schermo di sinistra non restava più vuoto e l'immagine non salta più all'inizio e alla fine del TAKE verso una scena custom. libobs riporta per una transizione la dimensione delle sue sorgenti anche quando le se ne dà una propria: EasyMatrix usa ora quella data.
- In un TAKE la fonte in arrivo diventa attiva solo a transizione finita, quella in uscita resta attiva fino alla fine: i video della nuova scena partono quando è in onda da sola, anche con transizioni lunghe come Flying Layers.
- Pannello: Canvas e Scene custom sono due pulsanti separati; il pulsante **i** è solo informazioni. La donazione facoltativa passa a Buy Me a Coffee (buymeacoffee.com/yearnorth).
- Su un canvas condiviso, in un TAKE tra una scena custom e una scena standard, la scena standard non si sposta più a sinistra durante la transizione e non salta al centro alla fine: la transizione ha la dimensione del canvas e mette ogni lato dove sta a riposo, con qualsiasi transizione, Flying Layers compresa. Con l'adattamento «riempi» il salto durante il TAKE resta, perché OBS non ha un equivalente; a riposo è corretto.
- **Le fonti in onda sulle uscite sono attive, come in Program.** Prima erano solo visibili, come nei proiettori di OBS, e un video con «Riavvia la riproduzione quando la fonte diventa attiva» (il default di OBS) restava fermo. Ora parte. Multiview, anteprime e nero non rendono attivo nulla.
- **Scene custom a livelli.** Scene grandi quanto un canvas (per esempio 3840×1080), più grandi della tela di OBS: ogni livello è una scena o una fonte di OBS che esiste già, in un rettangolo del canvas, con adattamento e ordine. Si compongono in un editor a trascinamento con le uscite come guide, «Occupa» un'uscita o tutto il canvas, e duplicazione. Sono ingressi della matrice come gli altri, anche con preset e TAKE; si salvano con lo show. Sono scene private di OBS: niente carico finché non sono in onda, nessun effetto su streaming e registrazione. Spostare un livello non ricrea il suo elemento di scena, quindi un video non riparte.
- **Canvas con editor visivo.** Più uscite mostrano un'unica immagine (LED wall, proiettori affiancati): si dispongono trascinandole, con aggancio ai bordi, frecce, valori esatti e disposizioni pronte (affiancate, impilate, griglia). La sorgente riempie il canvas intero (adatta, riempi, stira) e ogni uscita ne mostra la sua parte, senza giunture tra le uscite. Nella matrice il canvas è una sola colonna: clic, nero, preset e TAKE valgono per tutte le sue uscite. Durante la modifica le uscite si identificano e i cambiamenti vanno subito in onda; Annulla ripristina. I canvas si salvano con le mappature (`mappings.json`), non nella collezione.
- **Test pattern e identificazione delle uscite**, per allineare gli schermi in sala. Per ogni uscita: barre colore (75%, con scala di grigi), griglia (bordi sul primo e ultimo pixel, centro, diagonali, cerchio, contorno dell'area attiva) o identificazione (numero, nome, schermo e risoluzione sopra l'immagine in onda, con un colore per uscita). Si comandano da un menu nel pannello, anche tutte insieme. La riga dell'uscita diventa arancione con lo stato «Test», il multiview li mostra, e non vengono mai salvati.
- Guida inglese: i nomi dei comandi sono quelli del pannello in inglese.
- **Inglese e italiano.** Il pannello, i dialoghi e i messaggi seguono la lingua scelta in OBS: italiano se OBS è in italiano, inglese per ogni altra lingua. I testi sono in `data/locale/en-US.ini` e `it-IT.ini`, nel formato dei file di lingua di OBS, e sono incorporati nel plugin: installazione e pacchetti non cambiano. Una nuova lingua è un nuovo file `.ini` con le stesse chiavi.
- I nomi salvati nelle collezioni non cambiano con la lingua: le configurazioni esistenti restano valide.
- Le impostazioni delle transizioni modificate in OBS (curva, effetti, motion blur, direzione…) arrivano subito alle uscite in Preview/TAKE, anche durante un TAKE e senza riattivare la modalità. Vale per ogni transizione configurabile, Flying Layers compresa. Anche i valori riportati al predefinito vengono seguiti.
- Rinominare in OBS la transizione scelta la lascia scelta, con il nuovo nome; l'elenco nel pannello si aggiorna quando si aggiungono, tolgono o rinominano transizioni.

## 1.0.1 — 21 novembre 2026

Il nome si scrive **EasyMatrix**, unito, ed EasyMatrix diventa un prodotto **YearNorth**. Nessuna modifica al funzionamento.

- Nome unito ovunque si vede: pannello in OBS, finestra Informazioni, titoli di proiettori e multiview, proprietà della DLL, bundle Mac, messaggi nel log, guide.
- Informazioni: marchio Y→N↑, «by YearNorth» con il collegamento a yearnorth.com, «© 2026 YearNorth · Giordano Fiacchini».
- Proprietà della DLL: CompanyName YearNorth; bundle Mac con il copyright.
- I pacchetti si chiamano `EasyMatrix-1.0.1-…zip`.
- Restano invariati, per non perdere nulla nell'aggiornamento: `easy-matrix.dll` e `easy-matrix.plugin`, la cartella `plugins/easy-matrix`, le configurazioni salvate nelle collezioni e in `plugin_config/easy-matrix`, la posizione del pannello in OBS. Gli show dell'app sperimentale salvati con il vecchio nome restano leggibili.

## 1.0.0 — pacchetto Windows ARM64, 20 novembre 2026

Stesso codice del plugin 1.0.0; nuovo pacchetto `Easy-Matrix-1.0.0-Windows-arm64.zip` per OBS 33.0.1 ARM64 nativo su Windows. I pacchetti macOS arm64 e Windows x64 già pubblicati restano invariati; lo ZIP dei sorgenti 1.0.0 è rigenerato e contiene anche la build ARM64.

- Build incrociata ARM64 dal Mac (`cmake/windows-arm64-clang-cl.cmake`, `scripts/bootstrap-windows-cross.sh arm64`) contro OBS 33.0.1 `Windows-arm64` e Qt 6.11.1 arm64 di obs-deps 2026-07-15.
- `check-windows-dll.sh` verifica anche l'architettura arm64 e la versione nelle proprietà della DLL, e segnala ogni controllo fallito invece di fermarsi al primo.
- Link con `/Brepro` e percorsi dei sorgenti resi relativi (`-ffile-prefix-map`): ricompilare, anche dai sorgenti estratti in un'altra cartella, dà una DLL identica byte per byte.
- `package-release.py --packages` genera solo i pacchetti indicati e mantiene nel manifesto quelli già pubblicati.
- Guide e compatibilità: quale pacchetto usare su Windows ARM (OBS ARM64 nativo o OBS x64 in emulazione).
- Collaudato dall'autore in OBS 33.0.1 ARM64 nativo su Windows 11 ARM in macchina virtuale.

## 1.0.0 — 18 novembre 2026

Prima release preparata per la distribuzione del plugin OBS, con pacchetti macOS arm64 e Windows x64, sorgenti corrispondenti e checksum SHA-256.

- Allineati i testi Informazioni e le guide al modello di vendita della distribuzione ufficiale: licenza GPL invariata, donazioni facoltative separate dall'acquisto, nessuna attivazione online. Rimossa l'indicazione commerciale «è gratuito»; prezzo e servizi restano nell'offerta del sito. Questa revisione precede la pubblicazione della 1.0.0.

- Guide italiana e inglese: installazione, aggiornamento, OBS portable, uso, recupero e rimozione.
- Windows: installazione nel nuovo formato OBS 33; versione e autore nelle proprietà della DLL.
- Le route e i preset su nero restano neri al ricaricamento. Selezionare una sorgente permette di uscire dal nero anche per le configurazioni precedenti.
- Le modifiche vengono registrate immediatamente per conservare configurazioni incompatibili anche quando OBS salva prima del timer differito.
- Caricare un'altra collezione annulla i timer di salvataggio e transizione della precedente.
- Le modifiche di mappatura non marcano come modificata la collezione OBS.
- Lettura più rigorosa di versioni e contenitori JSON; recupero delle mappature senza cancellare lo stato già caricato.
- Errori di recupero visibili anche all'avvio; errori di scrittura segnalati nel pannello.
- Dopo disconnessioni ripetute, il timer di riapertura verifica di appartenere all'ultimo ritorno dello schermo.
- Il controllo ritardato della superficie video non può usare un controller già distrutto.
- Gli snapshot video invariati vengono riutilizzati; i riferimenti deboli a scene distrutte vengono eliminati durante l'aggiornamento.
- Il cambio collezione elimina anche le uscite aggiunte dall'app sperimentale.
- Build del plugin indipendente dalla presenza locale dell'app sperimentale; packaging ripetibile senza SDK o librerie di sviluppo.
- Test di regressione, stress deterministico dei dati e della geometria, analisi statica e laboratorio con misura di CPU, memoria, FPS e tempo di rendering. Test di importazione resi indipendenti dalle collezioni personali.

Copertura e limiti del collaudo: rapporto di rilascio 1.0 (interno).

## 0.9.x

Versioni di sviluppo: instradamento indipendente, Preview/TAKE, multiview, mappature, etichette, gestione dei display e dialogo Informazioni. La 0.9.3 correggeva il posizionamento fullscreen su Windows. La 0.9.6 introduceva l'app autonoma sperimentale, esclusa dai pacchetti del plugin 1.0.
