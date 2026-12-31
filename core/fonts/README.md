# Font del display

Il font si sceglie in compilazione. Nel firmware entra solo quello scelto, già convertito per il pannello: circa 25 KB per il 7,3" e 80 KB per il 7,09".

| Nome | Carattere | Licenza |
|---|---|---|
| `ubuntu` (predefinito) | Senza grazie, morbido | UFL 1.0 |
| `atkinson` | Senza grazie, pensato per chi vede poco. Le note piccole si leggono meglio | OFL 1.1 |
| `lora` | Con le grazie, più classico | OFL 1.1 |

## Provarne uno sul computer

```bash
cmake -S cli -B build -DPF_FONT=lora && cmake --build build
build/photoframe screens --output schermate
```

## Aggiungere il proprio

Crea una cartella qui dentro, oppure passa a `PF_FONT` il percorso assoluto di una cartella qualsiasi:

- `regular.ttf` (o `.otf`) per i testi
- `bold.ttf` per titoli e codice. Se manca si usa `regular`, in semigrassetto se il font è variabile
- il file della licenza, se la cartella resta nel repo

La conversione adatta le dimensioni: un font più largo di Ubuntu viene ridotto quanto basta perché le schermate restino impaginate allo stesso modo. La compilazione si ferma se mancano caratteri usati nei testi.

Serve Pillow nel Python che compila: `python3 -m pip install pillow`.
