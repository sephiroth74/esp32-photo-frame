# Formato `.pfr1`

Un file `.pfr1` contiene una sola foto, già convertita per un pannello preciso: dimensioni, colori e ordine dei pixel sono quelli che il pannello si aspetta. La cornice lo copia sul display senza elaborarlo.

Esistono due versioni con la stessa estensione. **Si scrive solo la 2; la 1 si può ancora leggere.** Il codice di riferimento è in [`core/src/pfr.cpp`](../core/src/pfr.cpp), i test in [`core/tests/test_pfr.cpp`](../core/tests/test_pfr.cpp).

## Struttura

| Parte | Versione 2 | Versione 1 |
|---|---|---|
| Header | 32 byte | 21 byte |
| Pixel | 4 bit per pixel a colori, 1 bit in bianco e nero | 1 byte per pixel |
| CRC32 dei pixel | 4 byte | 4 byte |

Tutti i numeri sono little-endian. Dimensioni dei file:

| Pannello | Versione 2 | Versione 1 |
|---|---|---|
| 800x480, 6 colori | 192.036 byte | 384.025 byte |
| 1200x1600, 6 colori | 960.036 byte | mai usata |
| 800x480, bianco e nero | 48.036 byte | 384.025 byte |

## Header

I primi 17 byte sono uguali nelle due versioni.

| Posizione | Byte | Campo | Valori |
|---|---|---|---|
| 0 | 4 | Firma | `0x50465231`. Nel file si legge `31 52 46 50` |
| 4 | 1 | Versione | 1 o 2 |
| 5 | 2 | Lunghezza dell'header | 21 o 32, secondo la versione |
| 7 | 2 | Larghezza | in pixel, nell'ordine nativo del pannello |
| 9 | 2 | Altezza | come sopra |
| 11 | 1 | Rotazione | da 0 a 3, vedi sotto |
| 12 | 1 | Colori | 0 = bianco e nero, 1 = 6 colori |
| 13 | 4 | Lunghezza dei pixel | in byte |

**Versione 1:** al byte 17 c'è il CRC32 dei primi 17 byte, poi iniziano i pixel.

**Versione 2:**

| Posizione | Byte | Campo | Valori |
|---|---|---|---|
| 17 | 1 | Formato dei pixel | 0 = 1 bit, 1 = 4 bit. Deve corrispondere al campo Colori |
| 18 | 1 | Flag | riservato: si scrive 0, chi legge lo ignora |
| 19 | 9 | Riservati | come sopra |
| 28 | 4 | CRC32 dell'header | calcolato sui byte da 0 a 27 |

Esempio, un file 800x480 a 6 colori:

```
31 52 46 50  02  20 00  20 03  e0 01  00  01  00 ee 02 00  01  00  00 00 00 00 00 00 00 00 00  1a 5a 2b a3
firma        v2  32     800    480    rot col 192000       fmt flg riservati                   CRC32
```

## Rotazione

I pixel sono sempre nell'ordine di scansione del pannello, quindi per mostrare la foto non serve ruotare nulla. La rotazione dice come è girata la cornice per chi guarda, in quarti di giro e con la convenzione di `setRotation()` di Adafruit GFX. Serve per disegnare scritte e icone nel verso giusto e per l'anteprima sul computer.

## Pixel

Le righe vanno dall'alto in basso, i pixel da sinistra a destra. Ogni riga della versione 2 inizia con un byte nuovo.

- **6 colori, versione 2:** due pixel per byte, il primo nei 4 bit alti.
- **Bianco e nero, versione 2:** otto pixel per byte, il primo nel bit più alto. 1 = bianco.
- **Versione 1:** un pixel per byte, anche in bianco e nero.

| Colore | Versione 2 | Versione 1 |
|---|---|---|
| Nero | 0 | `0x00` |
| Bianco | 1 | `0xFF` |
| Giallo | 2 | `0xFC` |
| Rosso | 3 | `0xE0` |
| Blu | 5 | `0x03` |
| Verde | 6 | `0x1C` |

I codici della versione 2 sono quelli che i pannelli Spectra 6 ricevono così come sono. Gli altri valori non sono validi.

## CRC32

È quello comune di zlib, PNG e ZIP (in Python `zlib.crc32`). Il testo `123456789` dà `0xCBF43926`. Il CRC finale copre tutti i pixel, senza l'header.

## Controlli in lettura

Un file si rifiuta se:

- la firma, la versione o la lunghezza dell'header non sono quelle previste;
- uno dei due CRC non torna;
- la lunghezza dei pixel non corrisponde a dimensioni e colori;
- la rotazione è maggiore di 3 o un pixel ha un valore non valido;
- il file finisce prima del previsto;
- dimensioni o colori non sono quelli del pannello collegato. Questo controllo lo fa la cornice, non l'anteprima.

I byte in più dopo la fine si ignorano. L'header va controllato prima di usare le sue dimensioni per riservare memoria.

Per controllare un file dal computer:

```bash
photoframe validate foto.pfr1
photoframe preview foto.pfr1 --output foto.png
```
