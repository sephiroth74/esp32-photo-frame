# Reference data

The `.bin` and `.rgb` files in `core/tests/data` come from the Rust code of the previous version. The tests check that the C++ engine gives the same result: bit for bit for dithering, with a difference of at most one level for resizing.

They are already in the repo: they only need to be generated again if the test picture changes. The Rust code lives on the `main` branch, so extract it to a temporary folder:

```bash
git worktree add /tmp/photoframe-main main
cd core/tests/reference
CARGO_TARGET_DIR=/tmp/photoframe-reference cargo run --release
git worktree remove /tmp/photoframe-main
```

The photos in `core/tests/data/jpeg` come from [`jpeg.py`](jpeg.py), together with the pixels that libjpeg reads in them. Those in `core/tests/data/png` come from [`png.py`](png.py), which also prints the CRC32 of their pixels for `test_png.cpp`.

`default-v1.pfr1` is the default image of the old firmware: it checks that version 1 files still open.
