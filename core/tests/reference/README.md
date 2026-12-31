# Dati di riferimento

I file `.bin` e `.rgb` in `core/tests/data` vengono dal codice Rust della versione precedente. I test controllano che il motore C++ dia lo stesso risultato: bit per bit per il dithering, con al massimo un livello di differenza per il ridimensionamento.

Sono già nel repo: rigenerarli serve solo se cambia l'immagine di prova. Il codice Rust sta nel branch `main`, quindi va estratto in una cartella temporanea:

```bash
git worktree add /tmp/photoframe-main main
cd core/tests/reference
CARGO_TARGET_DIR=/tmp/photoframe-reference cargo run --release
git worktree remove /tmp/photoframe-main
```

`default-v1.pfr1` è l'immagine predefinita del vecchio firmware: serve a controllare che i file della versione 1 si aprano ancora.
