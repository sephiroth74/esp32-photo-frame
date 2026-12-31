# Comportamento della cornice

Descrive cosa mostra il display, cosa fanno i pulsanti e cosa succede quando qualcosa va storto. Le immagini sono prodotte dallo stesso codice che girerà sulla board (`photoframe screens`), a grandezza reale per il pannello da 7,3".

**A che punto siamo:** schermate, gesti, tempi e reazione agli errori sono scritti in `core/src/app/flow.cpp` e provati in `core/tests/test_flow.cpp`. Il riconoscimento degli errori sulla board (SD, rete, Drive, batteria) arriva con il firmware, gli errori sul telefono con l'interfaccia web.

## Regole

1. **Un refresh dura circa 30 secondi e consuma batteria.** Si ridisegna solo se cambia qualcosa di utile.
2. **Chi preme riceve sempre una risposta.** Se il display non cambia, risponde il LED.
3. **Gli errori compaiono dove li hai causati.** Se sbagli qualcosa dal telefono, il messaggio è sul telefono.
4. **Se la foto può restare, resta.** La schermata Problema compare solo se non c'è nulla da mostrare, o se hai premuto NEXT e aspetti una risposta.
5. **Ogni problema dice come risolverlo.** Il codice breve serve solo per chiedere aiuto.

## Pulsanti e LED

| Pulsante | Funzione |
|---|---|
| **NEXT** | L'unico programmabile. Conta quanto resta premuto |
| **RST** | Riavvia la scheda e ridisegna. Non cancella nulla |

| Tieni premuto NEXT per | LED | Quando lasci |
|---|---|---|
| meno di 3 s | lampo bianco | gesto **breve** |
| da 3 a 10 s | blu fisso | gesto **lungo** |
| da 10 a 20 s | rosso lampeggiante | non succede nulla: serve per annullare |
| 20 s | rosso fisso | si apre [Eliminare tutto?](#7-eliminare-tutto), senza aspettare che lasci |

Il LED risponde anche dopo il gesto:

| LED | Significato |
|---|---|
| blu che pulsa | Ci sto lavorando: il display cambia tra poco |
| lampo blu | Fatto: le istruzioni sul display valgono ancora |
| tre lampi rossi | Ho riprovato ma il problema c'è ancora, oppure adesso non posso |

**Reset completo:** elimina WiFi, accesso a Drive, impostazioni e foto nella memoria interna, poi torna a Benvenuto. La scheda SD non viene toccata. Parte solo dopo una conferma: 20 secondi per chiederlo, poi una seconda pressione di 3 secondi.

## Barra di stato

<img src="images/cornice/barra.png" width="480">

È in cima a tutte le schermate tranne Foto, che resta pulita e mostra solo le icone dei problemi.

| Elemento | Significato |
|---|---|
| Data e ora | Quando la schermata è stata disegnata. C'è scritto "Aggiornato" perché il display non si aggiorna da solo: su Problema dice da quando il problema è lì |
| WiFi | Da 1 a 3 tacche; quelle spente sono fili sottili. Con l'avviso rosso: WiFi di casa non trovato |
| Batteria | Livello e percentuale, in rosso sotto il 20%. Il fulmine indica il cavo USB collegato |
| Nuvola o scheda con avviso | Un altro problema in corso, diverso da quello già spiegato dalla schermata |

Un dato che non si conosce non compare:

- **Benvenuto:** c'è solo la batteria. Ora e WiFi si conoscono dopo la configurazione.
- **Problema:** prima di disegnarla la cornice si collega per qualche secondo al WiFi di casa, se è configurato, così ora e segnale sono veri.
- **Batteria ed Eliminare tutto?:** il WiFi compare solo se era già acceso. Accenderlo costerebbe energia o farebbe aspettare.
- **Batteria senza sensore, o sensore che non risponde:** nessuna icona.

## Lingua e font

Si scelgono in compilazione, così nel firmware entra solo quello che serve. La lingua può essere italiano o inglese. Per il font ce ne sono tre pronti e se ne possono aggiungere altri: vedi [core/fonts](../core/fonts/README.md).

Da sinistra: `ubuntu` (predefinito), `atkinson`, `lora`.

<img src="images/cornice/font.png" width="600">

## Come si passa da una schermata all'altra

```mermaid
flowchart TD
    Start([Primo avvio o reset completo]) --> W[1 Benvenuto]
    W -->|WiFi di casa impostato| C[3 Collegati]
    W -->|uso senza WiFi di casa| P[2 Foto]
    P -->|timer o NEXT breve| P
    P -->|NEXT 3 s| C
    C -->|NEXT, Fine o 10 min fermi| P
    P -->|non ci sono foto| N[4 Nessuna foto]
    N -->|arriva una foto| P
    P -->|niente da mostrare| E[5 Problema]
    E -->|risolto| P
    E -->|NEXT 3 s| C
    P -->|batteria esaurita| B[6 Batteria]
    B -->|ricaricata o cavo collegato| P
    P -->|NEXT 20 s| R[7 Eliminare tutto?]
    R -->|NEXT breve o 2 min fermi| P
    R -->|NEXT 3 s: elimina| W
```

Batteria esaurita e NEXT per 20 secondi valgono da qualunque schermata.

---

## 1 Benvenuto

<img src="images/cornice/1-benvenuto.png" width="240"> <img src="images/cornice/1-benvenuto-orizzontale.png" width="400">

**Quando compare:** al primo avvio e dopo il reset completo.

**A cosa serve:** il QR collega il telefono alla rete creata dalla cornice, poi la pagina di configurazione si apre da sola. Rete e password sono scritte per chi non riesce a inquadrare il codice. La password è casuale e resta uguale fino al reset.

| Gesto | Effetto |
|---|---|
| Breve o lungo | Riaccende la rete per altri 10 minuti. Il display non cambia, lampo blu |
| Da sola | A batteria spegne la rete dopo 10 minuti e dorme. La schermata resta e NEXT la riattiva |

| Se succede | Chi guarda vede | La cornice |
|---|---|---|
| La rete non compare sul telefono | "La rete non compare? Premi NEXT" | Si era addormentata: riaccende la rete |
| Il telefono è collegato ma la pagina non si apre | "Vai su 192.168.4.1" | Risponde anche a quell'indirizzo |
| Il telefono avvisa che la rete non ha internet | Il messaggio del telefono: va scelto di restare collegati | Niente: è normale |
| Password del WiFi di casa sbagliata | Errore **sul telefono**, che può riprovare | Resta su Benvenuto, non salva nulla |
| WiFi di casa troppo lontano, o solo a 5 GHz | Errore **sul telefono** con il motivo: la scheda usa solo i 2,4 GHz | Come sopra |
| Il telefono si scollega a metà | Benvenuto resta sul display | Salva solo alla fine: si ricomincia |
| La configurazione finisce mentre il display si sta ancora disegnando | Prima finisce Benvenuto, poi compare Collegati | Ricorda la richiesta e la esegue dopo |

## 2 Foto

<img src="images/cornice/2-foto.png" width="190"> <img src="images/cornice/2-foto-icone.png" width="190"> <img src="images/cornice/2-foto-icona-drive.png" width="190"> <img src="images/cornice/2-foto-icona-sd.png" width="190">

**Quando compare:** è lo stato normale. Nessuna scritta sulla foto.

**Icone nell'angolo:** compaiono solo se c'è da fare qualcosa, e spariscono alla prima foto disegnata dopo la soluzione.

| Icona | Significato | Quando appare |
|---|---|---|
| Batteria | Quasi scarica | Al cambio foto successivo |
| WiFi con avviso | WiFi di casa irraggiungibile | Dopo 3 tentativi di fila |
| Scheda con avviso | SD tolta o illeggibile, oppure nessuna foto si apre | Dopo 3 tentativi di fila |
| Nuvola con avviso | Google Drive non risponde, o va rifatto l'accesso | Dopo 3 tentativi; subito se va rifatto l'accesso |

| Gesto | Effetto |
|---|---|
| Breve | Foto successiva |
| Lungo | Apre Collegati |
| RST | Ridisegna la stessa foto |
| Da sola | Cambia foto ogni 4 ore, mai dalle 23 alle 7. Entrambi i valori si impostano |

| Se succede | Chi guarda vede | La cornice |
|---|---|---|
| Una foto è rovinata o in un formato non leggibile | La foto dopo | La salta e la segnala nella pagina Foto. Non la riprova finché il file non cambia |
| Una foto `.pfr1` è per un altro pannello | La foto dopo | Come sopra |
| Tutte le foto sono state eliminate | Nessuna foto | |
| La scheda SD è stata tolta o non si legge | La foto resta. Dopo 3 tentativi compare l'icona | Riprova al prossimo orario |
| Nessuna foto si apre | Come sopra | Prova al massimo 10 foto per risveglio, per non consumare la batteria |
| Uno di questi due casi, ma hai premuto NEXT | Problema `SD-01`, `SD-02` o `IMG-01`: chi preme vuole sapere perché | Riprova ogni ora |
| WiFi o Drive non rispondono | La foto resta. Dopo 3 tentativi compare l'icona | Usa le foto già scaricate; altrimenti riprova al prossimo orario |
| WiFi o Drive non rispondono, e hai premuto NEXT | Tre lampi rossi | Non è riuscita a caricarne una nuova |
| L'accesso a Drive è scaduto o revocato | La foto resta, con la nuvola | Non aspetta 3 tentativi: da solo non si risolve |
| Il download si interrompe | Nulla | Butta il file incompleto e riprova al prossimo orario |
| Premi NEXT durante il refresh | Il cambio parte appena finito | Ricorda una sola pressione, l'ultima |
| L'ora non è disponibile | Nulla | Cambia foto a intervalli regolari, senza pausa notturna, finché non la recupera |

La cornice tiene nella memoria interna una copia della foto corrente. Può quindi ridisegnarla dopo Collegati o dopo RST anche se SD e rete non ci sono più.

**Foto girata nel verso opposto alla cornice**, per esempio orizzontale su una cornice verticale. Da sinistra: ritagliata, intera, in coppia.

<img src="images/cornice/2-foto-verso-opposto.png" width="600">

Con una foto 4:3 sul pannello da 7,3" il ritaglio toglie circa il 55% dell'immagine, la coppia circa il 9%.

**Impostazioni che cambiano questa schermata**, tutte dal telefono o dalle app:

| Impostazione | Valore di partenza | Alternative |
|---|---|---|
| Foto girate nel verso opposto | in coppia; quella spaiata intera, con i bordi bianchi | sempre ritagliate, sempre intere |
| Ordine | casuale, senza ripetizioni finché non sono passate tutte | per nome del file |
| Cambio foto | ogni 4 ore | da scegliere |
| Pausa notturna | dalle 23 alle 7 | altri orari, oppure nessuna pausa |
| Icone dei problemi | accese | spente |
| Barra di stato sulla foto | spenta | accesa: data e ora, WiFi, batteria |
| Testo sulla foto | nessuno | data dello scatto, nome della foto |

Con barra di stato e testo accesi:

<img src="images/cornice/2-foto-barra-e-testo.png" width="190">

La barra occupa una striscia bianca in alto e copre quella parte della foto. L'ora è quella dell'ultimo disegno, non quella corrente: per questo dice "Aggiornato".

## 3 Collegati

<img src="images/cornice/3-collegati.png" width="240"> <img src="images/cornice/3-collegati-senza-wifi-di-casa.png" width="240"> <img src="images/cornice/3-collegati-orizzontale.png" width="400">

**Quando compare:** con NEXT per 3 secondi, e dopo aver impostato il WiFi.

**A cosa serve:** apre le impostazioni sul telefono. Il QR contiene l'indirizzo numerico e il codice, quindi funziona anche dove l'indirizzo scritto sotto non viene riconosciuto. Quell'indirizzo finisce con gli stessi due caratteri della rete (`photoframe-a7.local`), così due cornici nella stessa casa non si confondono. Il codice cambia ogni volta; un telefono già collegato non deve reinserirlo.

**Seconda versione:** se il WiFi di casa non si trova, la cornice crea la sua rete e lo dice. Permette di sistemare il WiFi senza reset. La stessa versione, senza quella frase, vale per chi usa la cornice senza WiFi di casa.

| Gesto | Effetto |
|---|---|
| Breve o lungo | Chiude e torna alla foto |
| "Fine" sul telefono | Come sopra |
| Da sola | Si chiude dopo 10 minuti senza attività sul telefono |

| Se succede | Chi guarda vede | La cornice |
|---|---|---|
| Il telefono è su un'altra rete, o usa i dati mobili | La pagina non si apre. Sul display c'è scritto su quale WiFi stare | |
| Il nome del WiFi ha emoji, altri alfabeti o è troppo lungo | "sul WiFi di casa" al posto del nome | |
| Codice sbagliato | Errore **sul telefono** | Dopo 5 errori blocca i tentativi per un minuto |
| Il WiFi cade e torna | Nulla, il telefono si ricollega | Riprova. Se l'indirizzo è lo stesso non ridisegna |
| Il WiFi cade e non torna | La seconda versione | Crea la sua rete |
| Il router assegna un altro indirizzo | Collegati ridisegnata con il nuovo codice | Il QR di prima non vale più |
| L'upload si interrompe | Errore **sul telefono**, che può riprovare | Butta il file incompleto |
| Memoria piena | Errore **sul telefono**, prima di iniziare l'upload | |
| Premi NEXT durante un upload | Tre lampi rossi | L'upload continua. Vale anche per i 20 secondi del reset |
| L'ora non è disponibile | "Attivo per 10 minuti" al posto dell'orario | |

## 4 Nessuna foto

<img src="images/cornice/4-nessuna-foto.png" width="240">

**Quando compare:** la sorgente funziona ma è vuota. Di solito dopo la configurazione, o se elimini tutte le foto.

**A cosa serve:** come Collegati, con le istruzioni per aggiungere foto. La riga sulla SD compare solo sulle schede con il lettore. Codice e QR restano validi finché la schermata è sul display.

| Gesto | Effetto |
|---|---|
| Breve o lungo | Cerca di nuovo le foto. Se non ce ne sono riapre il collegamento: lampo blu |
| Da sola | A batteria dorme dopo 10 minuti. Ricontrolla all'orario del cambio foto, senza ridisegnare |

| Se succede | Chi guarda vede | La cornice |
|---|---|---|
| Arriva la prima foto | La foto, appena finito l'upload | Resta raggiungibile, così puoi continuare a caricarne |
| Inquadri il QR quando la cornice dorme | "La pagina non si apre? Premi NEXT" | Si riaccende con lo stesso codice |
| Il router ha cambiato indirizzo | La schermata ridisegnata con il nuovo codice | |
| Il WiFi di casa non c'è | La versione con la rete della cornice | |
| Ci sono file, ma nessuno leggibile (per esempio solo HEIC) | Problema `IMG-01`, non questa schermata | |

## 5 Problema

<img src="images/cornice/5-problema-sd-01.png" width="190"> <img src="images/cornice/5-problema-sd-02.png" width="190"> <img src="images/cornice/5-problema-img-01.png" width="190"> <img src="images/cornice/5-problema-net-01.png" width="190">

<img src="images/cornice/5-problema-drv-01.png" width="190"> <img src="images/cornice/5-problema-drv-02.png" width="190"> <img src="images/cornice/5-problema-sys-01.png" width="190">

**Quando compare:** hai premuto NEXT e la sorgente non dà foto, oppure non c'è nessuna foto da tenere sul display. Nel primo caso, dopo un'ora torna la foto: chi ha premuto ha già letto il messaggio.

| Codice | Titolo | Causa | Rimedio scritto sul display |
|---|---|---|---|
| `SD-01` | Scheda SD non trovata | La sorgente è la SD e non è inserita | Inseriscila e premi NEXT |
| `SD-02` | La scheda SD non si legge | Formato non supportato o scheda guasta | Controllala al computer: serve il formato FAT32 |
| `IMG-01` | Non riesco ad aprire le foto | Ci sono file, nessuno leggibile | Servono file JPEG o PNG. Convertile con l'app |
| `NET-01` | WiFi di casa non raggiungibile | Serve Drive, nessuna foto già scaricata, WiFi assente | Controlla il router, poi premi NEXT |
| `DRV-01` | Google Drive va ricollegato | Accesso scaduto o revocato, nessuna foto già scaricata | Tieni premuto NEXT e ripeti l'accesso dal telefono |
| `DRV-02` | Google Drive non risponde | WiFi presente ma Drive no, nessuna foto già scaricata | Riproverò tra un'ora |
| `SYS-01` | Qualcosa non ha funzionato | Tre riavvii anomali di fila | Premi RST; se succede ancora annota il codice |

| Gesto | Effetto |
|---|---|
| Breve | Riprova subito |
| Lungo | Apre Collegati |
| Da sola | Riprova ogni ora. Se c'era una foto, dopo la prima ora torna quella, con l'icona nell'angolo |

| Se succede | Chi guarda vede | La cornice |
|---|---|---|
| Riprovi e il problema è risolto | La foto | |
| Riprovi e il problema è lo stesso | Tre lampi rossi, il display non cambia | Evita un refresh inutile |
| Riprovi e il problema è diverso | La nuova schermata | |
| Riprova da sola e il problema c'è ancora | La foto di prima con l'icona | Usa la copia nella memoria interna |
| Come sopra, ma non c'era nessuna foto | Nulla | Dorme un'altra ora |

## 6 Batteria

<img src="images/cornice/6-batteria.png" width="240">

**Quando compare:** la batteria non basta più per cambiare foto. Si disegna finché resta energia per un ultimo refresh.

| Gesto | Effetto |
|---|---|
| Breve o lungo | Ricontrolla la carica. Se è ancora scarica, tre lampi rossi |
| Da sola | Ricontrolla ogni 6 ore |

| Se succede | Chi guarda vede | La cornice |
|---|---|---|
| Colleghi il cavo e premi NEXT | La foto di prima | Resta sveglia e raggiungibile |
| Colleghi il cavo e non premi | Batteria, al massimo per 6 ore | Sulla ProS3-D il cavo da solo non può svegliarla |
| Si scarica mentre Collegati è aperta | Batteria al posto di Collegati | Spegne la rete e dorme |
| Tieni premuto NEXT per 20 s | Tre lampi rossi | Per il reset completo serve il cavo: manca l'energia per farlo fino in fondo |
| Si scarica del tutto | Batteria resta sul display anche senza corrente | |
| Il sensore di carica non risponde | La barra senza batteria | Considera la batteria carica. Lo segnala nella pagina Informazioni |

## 7 Eliminare tutto?

<img src="images/cornice/7-conferma-reset.png" width="240"> <img src="images/cornice/7-conferma-reset-orizzontale.png" width="400">

**Quando compare:** con NEXT per 20 secondi, da qualunque schermata.

**A cosa serve:** chiede conferma prima del reset completo ed elenca cosa va perso. Annullare è la scelta più facile, e anche quella che succede se nessuno risponde.

| Gesto | Effetto |
|---|---|
| Breve | Annulla e torna alla foto (a Benvenuto, se la cornice non è configurata) |
| Lungo | Elimina tutto e riparte da Benvenuto |
| Da sola | Annulla dopo 2 minuti |
| RST | Annulla |

| Se succede | Chi guarda vede | La cornice |
|---|---|---|
| Premi NEXT mentre la domanda si sta ancora disegnando | Nulla: la domanda resta | Ignora le pressioni iniziate prima che la domanda fosse completa |
| Il pulsante resta schiacciato per errore | La domanda, poi di nuovo la foto | Non elimina nulla: serve una seconda pressione |
| Tieni premuto oltre 10 s | La domanda resta | La pressione è annullata, come nelle altre schermate |
| Arrivano foto o comandi dal telefono | La domanda resta | Li esegue dopo la risposta |
| Manca corrente mentre elimina | Benvenuto al riavvio | Riprende e completa l'eliminazione |

---

## Guasti senza una schermata propria

| Se succede | Chi guarda vede | La cornice |
|---|---|---|
| Il display non risponde | Tre lampi rossi | Dorme un'ora e riprova. Via USB resta raggiungibile dal telefono |
| Si blocca o manca corrente durante il lavoro | Nulla, si riavvia e ridisegna | Al terzo riavvio di fila mostra `SYS-01`. Se non riesce nemmeno a disegnarla, un tentativo ogni ora |
| Il pulsante resta incastrato | Le foto continuano a cambiare | Ignora il pulsante finché non si libera, altrimenti si sveglierebbe di continuo |
| Impostazioni rovinate | Benvenuto | Riparte come nuova. Le foto restano |
| Corrente tolta durante un refresh | Un'immagine a metà, fino al riavvio | Ridisegna da capo |

## Con il cavo USB collegato

- Resta sveglia e raggiungibile, senza dover aprire Collegati.
- Se il WiFi di casa non c'è, riprova ogni 5 minuti.
- Il codice compare solo in Collegati: per un telefono nuovo serve NEXT per 3 secondi.
- Staccando il cavo torna a dormire, se nessuno la sta usando.

## Decisioni prese

- **Tutte le schermate sono state riviste e approvate.** Anche barra di stato e testi sulla foto sono impostazioni.
- **Font:** si sceglie in compilazione, come la lingua.
- **Foto:** approvata. Coppie, ordine e orari sono impostazioni, con i valori di partenza scritti nella scheda.
- **Benvenuto:** approvata così com'è. Una sola lingua, scelta in compilazione; rete `PhotoFrame-` seguita da due caratteri diversi per ogni cornice.
- **SD tolta mentre c'è una foto sul display:** la foto resta, con l'icona dopo 3 tentativi. Il problema compare solo se premi NEXT.
- **Reset completo:** chiede conferma sul display, con la possibilità di annullare.
- **Problema aperto premendo NEXT:** dopo un'ora torna la foto, con l'icona nell'angolo.
- **Barra di stato:** su tutte le schermate tranne Foto.
