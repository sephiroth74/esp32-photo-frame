//! Scrive i dati di riferimento usati da core/tests, con il codice Rust originale.
use image::{imageops, Rgb, RgbImage};
use photoframe_lib::{apply_dithering, ColorMode, DitheringMethod};
use std::fs;

/// Immagine di prova fatta solo con numeri interi. Dev'essere identica a test_picture() in tests/test_util.h.
fn test_picture(w: u32, h: u32) -> RgbImage {
    RgbImage::from_fn(w, h, |x, y| {
        if y < h / 2 {
            Rgb([
                (x * 255 / (w - 1)) as u8,
                (y * 510 / (h - 1)).min(255) as u8,
                ((w - 1 - x) * 255 / (w - 1)) as u8,
            ])
        } else if x < w / 2 {
            let v = (x * 510 / (w - 1)).min(255) as u8;
            Rgb([v, v, v])
        } else {
            let v = ((x * 7 + y * 13) ^ (x * y / 16)) & 255;
            Rgb([v as u8, (255 - v) as u8, ((v * 3) & 255) as u8])
        }
    })
}

fn ink(p: &Rgb<u8>) -> u8 {
    match p.0 {
        [0, 0, 0] => 0,
        [255, 255, 255] => 1,
        [255, 255, 0] => 2,
        [255, 0, 0] => 3,
        [0, 0, 255] => 5,
        [0, 255, 0] => 6,
        other => panic!("unexpected colour {other:?}"),
    }
}

fn pack(img: &RgbImage) -> Vec<u8> {
    let inks: Vec<u8> = img.pixels().map(ink).collect();
    inks.chunks(2).map(|c| (c[0] << 4) | c[1]).collect()
}

fn main() {
    let out = concat!(env!("CARGO_MANIFEST_DIR"), "/../data");
    fs::create_dir_all(out).unwrap();
    let picture = test_picture(160, 96);
    for (name, method) in [
        ("floyd-steinberg", DitheringMethod::FloydSteinberg),
        ("atkinson", DitheringMethod::Atkinson),
        ("stucki", DitheringMethod::Stucki),
        ("jarvis", DitheringMethod::JarvisJudiceNinke),
    ] {
        for (suffix, mode) in [("6c", ColorMode::SixColors), ("bw", ColorMode::BlackAndWhite)] {
            for strength in [100u32, 70] {
                let img = apply_dithering(&picture, method, mode, strength as f32 / 100.0).unwrap();
                fs::write(format!("{out}/{name}_{suffix}_{strength}.bin"), pack(&img)).unwrap();
            }
        }
    }
    // Come smart_crop.rs: ritaglio al centro, poi Lanczos3 (in piccolo e in grande).
    for (sw, sh, dw, dh) in [(500u32, 300u32, 160u32, 120u32), (100, 90, 160, 96)] {
        let src = test_picture(sw, sh);
        let (cw, ch) = if sw as f64 / sh as f64 > dw as f64 / dh as f64 {
            (((sh as f64) * dw as f64 / dh as f64) as u32, sh)
        } else {
            (sw, ((sw as f64) * dh as f64 / dw as f64) as u32)
        };
        let crop = imageops::crop_imm(&src, (sw - cw) / 2, (sh - ch) / 2, cw, ch).to_image();
        let img = imageops::resize(&crop, dw, dh, imageops::FilterType::Lanczos3);
        fs::write(format!("{out}/lanczos_{sw}x{sh}_{dw}x{dh}.rgb"), img.into_raw()).unwrap();
    }
    println!("ok: {out}");
}
