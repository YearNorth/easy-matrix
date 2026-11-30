# EasyMatrix 2.1 — guida utente

Plugin video per OBS Studio. EasyMatrix by YearNorth. Versione 2.1.1, GPL-2.0-or-later.

EasyMatrix è **gratuito e open source**: lo scarichi dalle [release su GitHub](https://github.com/YearNorth/easy-matrix/releases/latest), lo usi, lo modifichi e lo ridistribuisci secondo la GPL. Funziona anche offline, senza account e senza attivazione; questo non rende offline le sorgenti OBS che richiedono la rete. Se ti è utile puoi sostenerne lo sviluppo con un pagamento facoltativo dalla [pagina di EasyMatrix](https://yearnorth.com/it/easymatrix) o con [Buy Me a Coffee](https://buymeacoffee.com/yearnorth).

## Prima di installare

Usa OBS **33.0.1** e il pacchetto della sua architettura: macOS **Apple Silicon / arm64**, Windows **x64** oppure Windows **ARM64**. Conta l'architettura di OBS, non quella del computer: vedi [Windows su ARM](#windows-su-arm). OBS eseguito tramite Rosetta richiede un altro binario, non disponibile. Le versioni differenti di OBS non sono garantite: il pannello segnala una versione diversa da quella verificata. Consulta anche `COMPATIBILITY.md`.

Conserva una copia della collezione da **Collezione scene → Esporta** e di `plugin_config/easy-matrix/mappings.json` nella cartella delle impostazioni OBS. Chiudi OBS prima di installare o sostituire il plugin.

## Installazione Mac

1. Estrai `EasyMatrix-2.1.1-macOS-arm64.zip`.
2. In Finder apri **Vai → Vai alla cartella…** e inserisci `~/Library/Application Support/obs-studio/plugins/`.
3. Crea `plugins` se manca e copia al suo interno `easy-matrix.plugin`, sostituendo la vecchia copia dopo averla conservata altrove.
4. Riavvia OBS e apri **Pannelli / Docks → EasyMatrix**. Il pulsante **i** mostra la versione.

Il pacchetto standard ha firma ad hoc e **non è notarizzato da Apple**. Se macOS ne impedisce il caricamento, verifica l'origine del download e il checksum, poi usa **Impostazioni di Sistema → Privacy e sicurezza → Apri comunque**, se disponibile. Per autorizzare esplicitamente solo questa copia, con OBS chiuso:

```sh
xattr -dr com.apple.quarantine "$HOME/Library/Application Support/obs-studio/plugins/easy-matrix.plugin"
```

Questo rimuove la quarantena dal solo plugin e consente l'esecuzione di questo codice non notarizzato. Non richiede `sudo`. Non disattivare Gatekeeper a livello di sistema. Una nuova estrazione può applicare nuovamente la quarantena.

## Installazione Windows

1. Estrai `EasyMatrix-2.1.1-Windows-x64.zip`, oppure `EasyMatrix-2.1.1-Windows-arm64.zip` per OBS ARM64 nativo.
2. Apri `%ProgramData%\obs-studio\plugins\` da Esplora file, creando le cartelle mancanti.
3. Copia la cartella `easy-matrix` al suo interno. Il risultato deve essere `%ProgramData%\obs-studio\plugins\easy-matrix\easy-matrix.dll`. La sottocartella `data` è accanto alla DLL.
4. Se aggiorni una vecchia versione installata in `C:\Program Files\obs-studio\obs-plugins\64bit\`, sposta **solo** `easy-matrix.dll` fuori da quella cartella, conservandola come backup. Rimuovi anche un'eventuale vecchia copia in `plugins\easy-matrix\bin\64bit\`. Possono servire permessi amministrativi.
5. Riavvia OBS e apri **Pannelli / Docks → EasyMatrix**.

Per **OBS portable** copia invece `easy-matrix` in `<cartella OBS>\plugins\`, ottenendo `plugins\easy-matrix\easy-matrix.dll`. OBS portable ignora i plugin di ProgramData.

La DLL non ha firma Authenticode. Non copiare DLL Qt o libobs da Internet o dalla cartella di sviluppo: usa quelle fornite da OBS. La nuova struttura segue la [documentazione OBS 33](https://obsproject.com/kb/legacy-plugin-developer-info).

### Windows su ARM

Su un PC Windows ARM scegli il pacchetto in base a come gira OBS:

- **OBS ARM64 nativo** (pacchetto `OBS-Studio-33.0.1-Windows-arm64.zip` di OBS): usa `EasyMatrix-2.1.1-Windows-arm64.zip`.
- **OBS x64 in emulazione** (per esempio installato con l'installer `.exe`, disponibile solo per x64): usa `EasyMatrix-2.1.1-Windows-x64.zip`.

Per verificarlo, con OBS aperto: **Gestione attività → Dettagli**, clic destro sull'intestazione delle colonne → **Seleziona colonne → Architettura**; la riga `obs64.exe` indica **ARM64** o **x64**. La DLL sbagliata non viene caricata e il pannello EasyMatrix non compare. I percorsi di installazione sono gli stessi per entrambi i pacchetti. La DLL ARM64 è stata collaudata in OBS 33.0.1 ARM64 nativo su Windows 11 ARM in macchina virtuale: vedi `COMPATIBILITY.md`.

## Instradamento

Le righe sono gli ingressi, le colonne le uscite. Un clic sceglie l'ingresso per quella uscita; non modifica il Program principale. **Follow Program** segue invece ciò che OBS manda in Program, transizioni comprese.

Apri **Uscite** e premi il tasto play dell'uscita. Il pulsante **+** aggiunge una finestra video; l'ingranaggio ne modifica etichetta e mappatura. **Esc** nella finestra del proiettore ferma quella uscita. Per sicurezza, caricare una collezione o riavviare OBS non riapre i proiettori.

**Schermi di regia.** Dal pulsante **Opzioni**, sezione **Schermi di regia**, spunta gli schermi della regia: quello con OBS (indicato con «qui c'è OBS») e quello del multiview. Spariscono dalla matrice, dall'elenco delle uscite, dal multiview automatico e dagli elenchi dell'editor dei canvas e delle disposizioni, e non mostrano mai un'uscita: se ce n'è una accesa, prima di nasconderlo EasyMatrix chiede se fermarla. Restano disponibili per il multiview a schermo intero. Rotte e preset salvati per quello schermo non cambiano: togliendo la spunta torna tutto com'era. La scelta non è automatica, perché la finestra di OBS può spostarsi su un altro schermo; è una scelta di questo computer, salvata con le mappature. Le disposizioni del multiview fatte a mano restano come sono.

Rosso indica un'uscita in onda (con il segnale di avviso se è in errore), arancione qualcosa in attesa o un avviso, grigio un'uscita ferma. Una finestra minimizzata è indicata come **Nascosta**. L'elenco mostra la sorgente attuale e la freccia verso quella preparata.

## Preview, TAKE e preset

In **Diretta** ogni clic va subito in onda, con la transizione scelta (con un Taglio, all'istante). In **Preview** i clic preparano le uscite: **TAKE**, nella riga in fondo al pannello, le manda in onda con la transizione scelta. Nella tendina della transizione **Follow Program** usa la transizione scelta in OBS, anche quando cambia; oppure scegli una transizione di OBS solo per EasyMatrix, indipendente da quella del Program. La **durata** è una sola: quella delle transizioni di OBS, che si cambia in OBS. Così un TAKE e una transizione del Program partiti insieme finiscono insieme. Stinger e taglio hanno una durata propria. **Scarta** annulla la preparazione. Scorciatoia TAKE: **⌘ Invio** su Mac, **Ctrl Invio** su Windows, con il pannello attivo.

**Colonna Program.** Dal pulsante **Opzioni** si attiva la colonna **Program**: è il Program di OBS, cioè ciò che va in streaming e in registrazione, come una colonna in più della matrice, prima delle uscite. Accetta solo scene di OBS. In Diretta un clic manda subito la scena in Program, con la transizione di OBS (nella matrice la colonna si chiama **PGM**). In modalità Studio OBS non accetta una nuova transizione mentre ne sta facendo una: la scena cliccata in quel momento resta in arancione e va in onda appena la transizione finisce; cliccare la scena in onda annulla l'attesa. In Preview la prepara: un solo **TAKE** manda in onda insieme uscite e Program, e con la durata comune le transizioni finiscono insieme. Con OBS in modalità Studio la scena preparata va anche nell'anteprima di OBS; da quel momento, se cambi l'anteprima in OBS, EasyMatrix la segue, e se mandi in onda da OBS la preparazione si azzera. L'anteprima che OBS ha già per conto suo non viene mai presa come preparazione. I preset salvano anche la scena del Program e la richiamano con le uscite. Per avere lo stesso video sul LED wall e in streaming, sincronizzato e con un solo audio, usa la **stessa fonte** nella scena custom e nella scena 16:9 di OBS: è un solo lettore, che non riparte passando dall'una all'altra. La colonna è spenta all'inizio, perché comanda lo streaming, e l'impostazione si salva con le mappature.

Salva e richiama i preset dalla scheda **Preset**, in elenco o griglia. Con Preview attivo si salva ciò che è preparato; con Diretta si salva ciò che è assegnato. **Carica in Preview** permette di preparare e modificare un preset senza mandarlo subito in onda. Un preset è una fotografia completa degli instradamenti: le uscite che non vi compaiono vanno a nero. La mappatura non cambia con i preset.

Il multiview si apre dal pulsante dedicato, in finestra o fullscreen su uno schermo libero. Mostra Program e, in modalità Preview, Preview delle uscite, con la Preview a sinistra. Un **canvas** è un riquadro solo, con l'immagine intera nelle sue proporzioni reali (per esempio 32:9), i confini tra gli schermi segnati e il nome di ciascuno; i test pattern compaiono nella parte del loro schermo. Con la colonna PGM accesa, il primo riquadro è il **Program di OBS**, bordo rosso, cioè ciò che va in streaming; accanto, in modalità Studio o in Preview, la scena che va in onda al prossimo TAKE. I riquadri si dispongono in righe, alti uguali e larghi secondo le loro proporzioni, il più grandi possibile.

**Disposizioni del multiview.** Quella descritta sopra è la disposizione **Automatica**, che si aggiorna da sola quando aggiungi uscite o canvas. Dal menu del multiview, sezione **Disposizione**, scegli un'altra disposizione o **Modifica le disposizioni…**. Nell'editor premi **Nuovo** (vuota, oppure «Come l'automatica» per partire da quella), dai un nome, poi spunta a sinistra cosa mostrare: ogni uscita o canvas **in onda** e **prossimo** come riquadri separati, il **Program** e la **Preview di OBS**, le **scene custom**, qualsiasi **scena** o **fonte** di OBS (solo osservata, mai mandata in onda), lo **Stato del sistema** e l'**Orologio**. L'anteprima è il multiview vero, nelle sue proporzioni: trascina i riquadri sulla griglia o il loro angolo per ingrandirli, oppure scrivi colonna, riga, larghezza e altezza; le frecce spostano, con Maiusc ridimensionano. Per ogni riquadro scegli se mostrare **nome**, **tally**, **risoluzione**, **VU** e **segnale**. **Disponi** rimette in ordine (Program di OBS grande, ogni uscita con il suo prossimo accanto, canvas larghi). Il tally di una scena o fonte è rosso quando è in onda in qualsiasi posto, Program di OBS o un'uscita, verde quando è nell'anteprima di OBS. Un riquadro «prossimo» in Diretta lo dice invece di restare nero.

- **VU**: due barre sul lato destro, verde, giallo oltre −20 dBFS e rosso oltre −9 (le soglie del mixer di OBS), con picco tenuto. Per il Program di OBS è il mix della traccia 1; per un'uscita o un canvas, la fonte che c'è in onda; per una fonte, il suo misuratore di OBS. Senza audio le barre restano vuote.
- **Segnale**: un led verde o rosso in alto a sinistra; quando la fonte non ha immagine il riquadro si scurisce con *NESSUN SEGNALE* (una cattura o un NDI che non manda più fotogrammi), *ERRORE* o *FERMO* (un media in errore, finito o fermato), *MANCANTE* (fonte eliminata). Per un'uscita vale per la fonte in onda. Controllato due volte al secondo.
- **Stato del sistema**: frame rate reale e previsto, tempo di rendering, frame in ritardo e saltati, CPU e memoria di OBS, GPU e frame persi di ogni uscita attiva (streaming, registrazione, replay, virtual camera), ognuno con un pallino verde, arancio o rosso giudicato sugli ultimi 5 secondi. La GPU dove il sistema non la dice è «n/d».
- **Orologio**: l'ora di questo computer in grande, con la data.

Nel menu del multiview, **Sempre in primo piano** tiene il multiview sopra ogni finestra, OBS compreso; è una scelta di questo computer, salvata con le mappature, e il multiview si riapre dove era.

**Riquadri leggeri.** Scene, fonti e scene custom nel multiview sono disegnate una sola volta, in un'immagine ridotta, condivisa da tutti i riquadri, le finestre e l'anteprima dell'editor che le mostrano. Nel menu del multiview si scelgono la **frequenza** (piena, metà, un terzo, un quarto di quella di OBS: frazioni, così l'aggiornamento è regolare) e la **risoluzione** massima (270p, 360p, 540p, 720p, piena); di partenza metà e 540p, scelte di questo computer salvate con le mappature. La Preview di OBS si aggiorna sempre a ogni fotogramma; uscite, canvas e Program di OBS sono disegnati come sono, a piena frequenza. Ogni modifica è subito nel multiview; **Annulla** rimette tutto com'era. Le disposizioni si salvano con la collezione di scene; una fonte eliminata lascia il suo riquadro con la scritta «mancante». Vengono dal plugin MultiMonitor, che resta disponibile a parte per chi non usa EasyMatrix. Un multiview fullscreen occupa il proprio schermo: ferma la relativa uscita prima di aprirlo lì.

## Mappatura e display

Gli schermi si dispongono tutti in un posto: l'**editor dei canvas**. Nella sua lista, dopo i canvas, ci sono le **uscite singole**: per ognuna si sceglie **adatta**, **riempi**, **stira** o **1:1** e l'**area attiva**, dai campi o disegnandola col mouse (per un'uscita di un canvas, tenendo premuto Cmd, o Ctrl su Windows). L'area attiva è la parte dei pixel dell'uscita che mostra l'immagine, come un processore LED che riceve 1920 × 1080 ma usa i pannelli solo su una parte: il resto resta nero. Vale anche per ogni uscita di un canvas, in pixel di quell'uscita: la sua parte di immagine va lì, senza cambiare cosa mostra. Per comporre o ritagliare le sorgenti si usa una **scena custom**, con il ritaglio dei livelli. Nell'ingranaggio dell'uscita restano nome, dimensioni della finestra, riapertura dello schermo e il pulsante **Disponi nel canvas…**, che apre l'editor su quell'uscita; un ritaglio della sorgente impostato con una versione precedente resta finché è spuntato. Le modifiche sono immediate; **Annulla** ripristina i valori precedenti. La risoluzione fisica dello schermo si imposta nel sistema operativo.

**Test pattern.** Il pulsante dei test pattern, accanto a quello del multiview, serve ad allineare gli schermi in sala. Per ogni uscita scegli **Barre colore**, **Griglia** o **Identificazione**; **Identifica tutte le uscite** e **Togli tutti i test pattern** agiscono su tutte le uscite insieme. Barre e griglia sostituiscono l'immagine e occupano tutta l'uscita, qualunque sia la mappatura: la griglia ha linee bianche sul primo e sull'ultimo pixel, la croce centrale, le diagonali e un cerchio, e contorna in arancione l'area attiva. L'identificazione resta sopra l'immagine in onda, con numero, nome, schermo e risoluzione dell'uscita e un bordo di un colore diverso per ogni uscita. Con un test pattern acceso la riga dell'uscita è arancione e dice **Test**, e anche il multiview lo mostra. I test pattern non vengono mai salvati: OBS parte sempre senza.

**Canvas.** Un canvas fa mostrare a più uscite un'unica immagine: un LED wall comandato da due uscite, proiettori affiancati, schermi impilati. Il pulsante **Canvas**, accanto a quello dei test pattern, apre l'editor: premi **Nuovo**, dai un nome, spunta le uscite e disponile trascinandole. Si agganciano ai bordi delle altre; le frecce le spostano di 1 pixel, con Maiusc di 10. **Affiancate**, **Impilate** e **Griglia** le dispongono in un clic, e i campi X, Y, larghezza e altezza danno la posizione esatta. Ogni uscita parte con la sua risoluzione reale; per un processore LED che riceve una dimensione diversa, cambia larghezza e altezza. L'adattamento dice come la sorgente riempie il canvas intero. Durante la modifica le uscite del canvas mostrano l'identificazione e ogni cambiamento va subito in onda; **Annulla** ripristina tutto.

Nella matrice il canvas è una sola colonna, con il suo nome: un clic, il nero, un preset o un TAKE valgono per tutte le sue uscite, che mostrano sempre la sorgente della prima. Un preset salvato prima del canvas viene richiamato con la sorgente della prima uscita. Nelle impostazioni di un'uscita del canvas, adattamento, area e ritaglio restano da parte finché l'uscita ne fa parte. I canvas descrivono l'impianto: si salvano con le mappature in `plugin_config/easy-matrix/mappings.json`, non nella collezione di scene.

**Scene custom.** In OBS ogni scena ha la dimensione della tela; un canvas di due uscite 1920×1080 affiancate è invece 3840×1080. Una scena custom ha la dimensione del suo canvas ed è fatta di livelli: ognuno è una scena o una fonte di OBS che esiste già (slide, camera, logo, un fondale animato), in un rettangolo del canvas. Il pulsante **Scene custom**, accanto a quello dei canvas, apre l'editor: premi **Nuovo**, scegli il canvas, poi **Aggiungi livello**. Un livello nuovo entra alla sua dimensione reale al centro del canvas, o adattato al canvas se è più grande. Trascina i livelli per spostarli, l'angolo bianco per ridimensionarli, i quadratini sui lati per allungare un lato. Bordi **e centri** si agganciano al canvas, a ogni uscita tratteggiata e agli altri livelli, anche alla stessa larghezza o altezza di un altro; una linea azzurra dice a cosa. **Alt** (Opzione su Mac) lascia il livello libero.

Le dimensioni seguono la sorgente: EasyMatrix conosce la sua risoluzione, anche di un video fermo (la legge un istante da una copia privata e muta del file), e sotto i campi dice per esempio «Sorgente 1920 × 1080 px · scala 33%» (in arancione oltre il 100%, cioè ingrandita). Con **Proporzioni** acceso, il default, ridimensionare o scrivere una larghezza porta con sé l'altezza giusta; **Maiusc** durante il trascinamento fa il contrario. Nel rettangolo è colorata solo la parte dove l'immagine arriva davvero: con «Adatta» si vedono le bande. **1:1** mette un pixel della sorgente per pixel del canvas; **Adatta alla sorgente** stringe il rettangolo sull'immagine, togliendo le bande senza spostarla; **Allinea** porta il livello ai bordi o al centro del canvas o di un'uscita.

**Ritaglio**: i pixel tolti alla sorgente su ogni lato, come il Ritaglia di OBS, con gli stessi numeri. Si scrivono nei campi oppure si trascina un lato tenendo **Cmd** (Ctrl su Windows): l'immagine non cambia scala, il rettangolo si accorcia di ciò che viene tolto, e intanto si vede in trasparenza la sorgente intera. **Occupa** mette un livello esattamente su un'uscita o su tutto il canvas; l'adattamento dice come il contenuto riempie il suo rettangolo. Il livello più in alto nell'elenco è davanti agli altri. **Duplica** crea una variante da modificare.

Le scene custom sono i primi ingressi della matrice, indicati come «Scena custom»: si mandano al canvas con un clic, un preset o un TAKE. Un fondale 3840×1080 su un canvas 3840×1080 è disegnato alla sua risoluzione piena. Se la scena è in onda, l'editor lo avvisa: ogni modifica si vede subito. Le scene custom si salvano con lo show, nella collezione di scene; se una fonte viene eliminata da OBS, il suo livello resta nell'elenco come «mancante» e torna quando la fonte ricompare. L'audio delle fonti dentro una scena custom si sente solo se sono già nel mix di OBS.

**Fonti attive e video.** Per OBS una fonte in Program è *attiva*, una mostrata altrove (anteprima, proiettori) è solo *visibile*; con le impostazioni di default una fonte multimediale parte solo quando diventa attiva. EasyMatrix rende attive, come in Program, le fonti in onda sulle uscite avviate: i video partono, e ripartono da capo quando tornano in onda se hanno «Riavvia la riproduzione quando la fonte diventa attiva». In un TAKE i video della scena in arrivo entrano fermi sul primo fotogramma e partono a transizione finita, mentre quelli della scena in uscita continuano fino alla fine. Una stessa fonte usata sulle uscite e nel Program è un solo lettore: non riparte quando passa dall'una all'altro e si ferma solo quando non è più in onda da nessuna parte. Anche le luci tally e i plugin che leggono lo stato attivo considerano in onda ciò che mostrano le uscite. Il multiview, le anteprime di Preview e il nero non rendono attivo nulla.

Scollegare uno schermo ferma l'uscita. **Riapri quando lo schermo torna**, disattivato inizialmente, permette una riapertura dopo l'assestamento. Fermare l'uscita annulla l'attesa. Con display identici o adattatori senza seriale verifica sempre l'associazione dopo un riavvio o un cambio di cablaggio. L'uscita offline si rimuove dalle sue impostazioni e viene eliminata anche dai preset.

## Salvataggi, recupero e problemi

Route e preset sono nella collezione OBS. Etichette, crop, area attiva e riapertura sono in `plugin_config/easy-matrix/mappings.json`, separati dalla collezione. Le configurazioni non leggibili restano conservate nella collezione; dopo una modifica l'originale resta sotto `easy-matrix-preserved`. Un file di mappature non valido viene copiato con suffisso `.non-letto` prima di permetterne il nuovo salvataggio. Se la copia fallisce, il file non viene sovrascritto. I messaggi compaiono nel pannello e nel log OBS.

Se il pannello manca, controlla architettura, versione OBS, percorso, copie duplicate e quarantena Mac; OBS in modalità provvisoria non carica plugin di terze parti. Se un'uscita è nera, verifica sorgente presente, assegnazione, avvio, modalità Preview e crop/area attiva. Apri **Aiuto → File di log → Visualizza log corrente** e cerca `EasyMatrix`. Per segnalare un problema allega versione plugin/OBS, sistema, architettura, GPU, collegamento dei display, passaggi per riprodurlo e log, eliminando prima eventuali dati riservati.

Solo video; niente routing audio, warping, edge blending o garanzia di sincronismo tra uscite. Verifica carico GPU e rendering lag nelle statistiche OBS con le sorgenti e i monitor che userai realmente.

## Rimozione

Chiudi OBS. Su Mac elimina solo `easy-matrix.plugin`; su Windows solo la cartella `easy-matrix` installata. Mappature e dati della collezione restano disponibili per una reinstallazione. Per tornare a una versione precedente ripristina anche i backup di configurazione fatti prima dell'aggiornamento.
