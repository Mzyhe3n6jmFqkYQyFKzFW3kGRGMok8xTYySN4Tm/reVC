// Phase 1 offline parity tests: the `LOD2` cache format, the atlas mip
// pyramid, collision-silhouette expansion and merge determinism. These are
// pure-data checks; nothing here starts the game or reaches RenderWare.

use std::fs;
use std::path::PathBuf;
use std::ptr;
use std::slice;
use std::sync::Arc;

use lodgen::atlas::{build_atlas_with_mips, AtlasPlan, TextureEntry};
use lodgen::cache::{
    cache_file_name, decode_cache_blob, encode_cache_blob, read_cache_file, write_cache_file,
    LOD_CACHE_MAGIC, LOD_GENERATOR_VERSION,
};
use lodgen::silhouette::{silhouette_to_mesh, surface_type_rgb, ColSilhouette, ColSphere};
use lodgen::types::{
    clamp_byte, LodColBox, LodColSilhouetteDesc, LodColTri, LodMaterialDesc, LodStatus,
    LodTextureDesc, LodTileInstance, LodTileJobDesc, LodTileOutputView, LodTri, LodVec3,
    MaterialEntry, MeshData, LOD_ALPHA_CUTOUT, LOD_ALPHA_OPAQUE, LOD_LIT_OFF, LOD_LIT_ON,
};
use lodgen::worker::LodContext;
use lodgen::{
    lodgen_build_tile_sync, lodgen_context_create, lodgen_context_destroy, lodgen_free_tile_output,
    lodgen_register_silhouette, lodgen_register_texture, lodgen_submit_model_snapshot,
    LodTileOutputHandle,
};

// ---------------------------------------------------------------------------
// Shared fixtures
// ---------------------------------------------------------------------------

fn sample_mesh() -> MeshData {
    MeshData {
        bmin: LodVec3::new(-1.0, -2.0, 0.0),
        bmax: LodVec3::new(3.0, 4.0, 5.0),
        avg_prelit: LodVec3::new(0.25, 0.5, 0.75),
        pos: vec![
            LodVec3::new(-1.0, -2.0, 0.0),
            LodVec3::new(3.0, -2.0, 0.0),
            LodVec3::new(3.0, 4.0, 5.0),
            LodVec3::new(-1.0, 4.0, 5.0),
        ],
        nrm: vec![
            LodVec3::new(0.0, 0.0, 1.0),
            LodVec3::new(0.0, 0.0, 1.0),
            LodVec3::new(0.0, 1.0, 0.0),
            LodVec3::new(-1.0, 0.0, 0.0),
        ],
        col: vec![
            10, 20, 30, 255, 40, 50, 60, 200, 70, 80, 90, 255, 100, 110, 120, 128,
        ],
        uv: vec![0.0, 0.0, 1.0, 0.0, 1.0, 1.0, 0.0, 1.0],
        tri: vec![
            LodTri {
                v: [0, 1, 2],
                mat: 0,
            },
            LodTri {
                v: [0, 2, 3],
                mat: 1,
            },
        ],
        materials: vec![
            MaterialEntry {
                alpha_class: LOD_ALPHA_OPAQUE as u8,
                lit: LOD_LIT_ON as u8,
                has_alpha: 0,
                colour_rgba: [10, 20, 30, 255],
                avg_rgb: [1, 2, 3],
                texture_id: 77,
                tex_name: "brickwall".into(),
            },
            MaterialEntry {
                alpha_class: LOD_ALPHA_CUTOUT as u8,
                lit: LOD_LIT_OFF as u8,
                has_alpha: 1,
                colour_rgba: [40, 50, 60, 128],
                avg_rgb: [4, 5, 6],
                texture_id: 0,
                tex_name: "palm_leaf".into(),
            },
        ],
    }
}

fn push_u32(buf: &mut Vec<u8>, v: u32) {
    buf.extend_from_slice(&v.to_le_bytes());
}

fn push_f32(buf: &mut Vec<u8>, v: f32) {
    buf.extend_from_slice(&v.to_le_bytes());
}

/// The `LOD2` v5 layout, written out independently of the writer: 8 u32 header
/// fields, the three bounds vectors, then per material `cls/lit/len/colour[4]/
/// avg[3]/hasAlpha/name[len]`, then one record per vertex (position, optional
/// normal, colour, optional uv), then four u16 per triangle.
fn hand_laid_out_blob(mesh: &MeshData, level: i32, hash: u32) -> Vec<u8> {
    let nv = mesh.pos.len() as u32;
    let nt = mesh.tri.len() as u32;
    let nm = mesh.materials.len() as u32;
    let flags = ((!mesh.nrm.is_empty()) as u32) | (((!mesh.uv.is_empty()) as u32) << 1);

    let mut b = Vec::new();
    push_u32(&mut b, LOD_CACHE_MAGIC);
    push_u32(&mut b, LOD_GENERATOR_VERSION);
    push_u32(&mut b, hash);
    push_u32(&mut b, level as u32);
    push_u32(&mut b, flags);
    push_u32(&mut b, nv);
    push_u32(&mut b, nt);
    push_u32(&mut b, nm);

    for v in [mesh.bmin, mesh.bmax, mesh.avg_prelit] {
        push_f32(&mut b, v.x);
        push_f32(&mut b, v.y);
        push_f32(&mut b, v.z);
    }

    for mat in &mesh.materials {
        let name = mat.tex_name.as_bytes();
        let len = name.len().min(31);
        b.push(mat.alpha_class);
        b.push(mat.lit);
        b.push(len as u8);
        b.extend_from_slice(&mat.colour_rgba);
        b.extend_from_slice(&mat.avg_rgb);
        b.push(mat.has_alpha);
        b.extend_from_slice(&name[..len]);
    }

    for v in 0..(nv as usize) {
        push_f32(&mut b, mesh.pos[v].x);
        push_f32(&mut b, mesh.pos[v].y);
        push_f32(&mut b, mesh.pos[v].z);
        if (flags & 1) != 0 {
            push_f32(&mut b, mesh.nrm[v].x);
            push_f32(&mut b, mesh.nrm[v].y);
            push_f32(&mut b, mesh.nrm[v].z);
        }
        b.extend_from_slice(&mesh.col[v * 4..v * 4 + 4]);
        if (flags & 2) != 0 {
            push_f32(&mut b, mesh.uv[v * 2]);
            push_f32(&mut b, mesh.uv[v * 2 + 1]);
        }
    }

    for t in &mesh.tri {
        b.extend_from_slice(&t.v[0].to_le_bytes());
        b.extend_from_slice(&t.v[1].to_le_bytes());
        b.extend_from_slice(&t.v[2].to_le_bytes());
        b.extend_from_slice(&t.mat.to_le_bytes());
    }
    b
}

/// A scratch directory under the platform temp dir, unique per test.
fn scratch_dir(tag: &str) -> PathBuf {
    let nanos = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_nanos())
        .unwrap_or(0);
    let dir = std::env::temp_dir().join(format!(
        "lodgen-{}-{}-{}",
        tag,
        std::process::id(),
        nanos
    ));
    let _ = fs::remove_dir_all(&dir);
    dir
}

// ---------------------------------------------------------------------------
// 1. Cache: format, round trip, refusals
// ---------------------------------------------------------------------------

#[test]
fn cache_layout_matches_write_cache_and_round_trips_byte_identically() {
    let mesh = sample_mesh();
    let level = 2;
    let hash = 0xDEAD_BEEFu32;

    let encoded = encode_cache_blob(&mesh, level, hash);
    let expected = hand_laid_out_blob(&mesh, level, hash);
    assert_eq!(
        encoded, expected,
        "encoded LOD2 v5 blob differs from the hand-written WriteCache layout"
    );

    // Header sanity: magic, version, level and counts sit where WriteCache puts them.
    assert_eq!(
        u32::from_le_bytes(encoded[0..4].try_into().unwrap()),
        LOD_CACHE_MAGIC
    );
    assert_eq!(
        u32::from_le_bytes(encoded[4..8].try_into().unwrap()),
        LOD_GENERATOR_VERSION
    );
    assert_eq!(LOD_GENERATOR_VERSION, 5);
    assert_eq!(u32::from_le_bytes(encoded[8..12].try_into().unwrap()), hash);
    assert_eq!(i32::from_le_bytes(encoded[12..16].try_into().unwrap()), level);
    assert_eq!(u32::from_le_bytes(encoded[16..20].try_into().unwrap()), 3); // nrm + uv
    assert_eq!(
        u32::from_le_bytes(encoded[20..24].try_into().unwrap()),
        mesh.pos.len() as u32
    );

    let decoded = decode_cache_blob(&encoded, level, hash).expect("valid blob accepted");
    assert_eq!(decoded.pos, mesh.pos);
    assert_eq!(decoded.nrm, mesh.nrm);
    assert_eq!(decoded.col, mesh.col);
    assert_eq!(decoded.uv, mesh.uv);
    assert_eq!(decoded.tri, mesh.tri);
    assert_eq!(decoded.bmin, mesh.bmin);
    assert_eq!(decoded.bmax, mesh.bmax);
    assert_eq!(decoded.avg_prelit, mesh.avg_prelit);
    assert_eq!(decoded.materials.len(), 2);
    assert_eq!(decoded.materials[0].tex_name, "brickwall");
    assert_eq!(decoded.materials[1].tex_name, "palm_leaf");
    assert_eq!(decoded.materials[1].alpha_class, LOD_ALPHA_CUTOUT as u8);
    assert_eq!(decoded.materials[1].lit, LOD_LIT_OFF as u8);
    assert_eq!(decoded.materials[1].has_alpha, 1);
    assert_eq!(decoded.materials[1].colour_rgba, [40, 50, 60, 128]);
    // The layout carries the texture name, not the runtime id.
    assert_eq!(decoded.materials[0].texture_id, 0);

    // Re-encoding what was read has to produce the same bytes.
    let reencoded = encode_cache_blob(&decoded, level, hash);
    assert_eq!(reencoded, encoded, "cache round trip is not byte identical");
}

#[test]
fn cache_file_round_trip_uses_write_cache_naming() {
    let dir = scratch_dir("cache-file");
    let mesh = sample_mesh();
    let hash = 0x0BAD_F00Du32;
    let level = 1;

    assert_eq!(
        cache_file_name("hotel_vc", level, hash),
        format!("hotel_vc-l{}-{:08x}.lod", level + 1, hash)
    );

    assert!(write_cache_file(&dir, "hotel_vc", level, hash, &mesh));
    let path = dir.join(cache_file_name("hotel_vc", level, hash));
    assert!(path.is_file(), "cache file was not written where CachePath puts it");

    let on_disk = fs::read(&path).unwrap();
    assert_eq!(on_disk, encode_cache_blob(&mesh, level, hash));

    let read_back = read_cache_file(&dir, "hotel_vc", level, hash).expect("cache hit");
    assert_eq!(
        encode_cache_blob(&read_back, level, hash),
        encode_cache_blob(&mesh, level, hash)
    );

    let _ = fs::remove_dir_all(&dir);
}

#[test]
fn cache_refuses_corrupt_truncated_stale_and_wrong_hash_files() {
    let mesh = sample_mesh();
    let level = 3;
    let hash = 0x1122_3344u32;
    let blob = encode_cache_blob(&mesh, level, hash);
    assert!(decode_cache_blob(&blob, level, hash).is_ok());

    let expect_miss = |data: &[u8], lvl: i32, h: u32| {
        assert_eq!(
            decode_cache_blob(data, lvl, h).unwrap_err(),
            LodStatus::CacheMiss
        );
    };

    // Truncation, in the header and in the last triangle.
    expect_miss(&blob[..40], level, hash);
    expect_miss(&blob[..blob.len() - 1], level, hash);

    // Extra bytes are not one of ours.
    let mut extra = blob.clone();
    extra.push(0);
    expect_miss(&extra, level, hash);

    // Wrong magic.
    let mut bad_magic = blob.clone();
    bad_magic[0..4].copy_from_slice(&0u32.to_le_bytes());
    expect_miss(&bad_magic, level, hash);

    // Stale generator version.
    let mut stale = blob.clone();
    stale[4..8].copy_from_slice(&(LOD_GENERATOR_VERSION - 1).to_le_bytes());
    expect_miss(&stale, level, hash);

    // Wrong hash and wrong level for the same bytes.
    expect_miss(&blob, level, hash ^ 1);
    expect_miss(&blob, level + 1, hash);
    assert!(decode_cache_blob(&blob, level, hash).is_ok());

    // An out-of-range triangle index.
    let mut bad_index = blob.clone();
    let tri_start = blob.len() - 8;
    bad_index[tri_start..tri_start + 2].copy_from_slice(&0xFFFFu16.to_le_bytes());
    expect_miss(&bad_index, level, hash);

    // A material name length that WriteCache would never emit.
    let mut bad_name = blob.clone();
    bad_name[68 + 2] = 40;
    expect_miss(&bad_name, level, hash);

    // A rejected file is neither deleted nor rewritten: the caller decides.
    let dir = scratch_dir("cache-refuse");
    assert!(write_cache_file(&dir, "palm_hotel", level, hash, &mesh));
    let path = dir.join(cache_file_name("palm_hotel", level, hash));
    let truncated = &blob[..blob.len() - 5];
    fs::write(&path, truncated).unwrap();
    assert_eq!(
        read_cache_file(&dir, "palm_hotel", level, hash).unwrap_err(),
        LodStatus::CacheMiss
    );
    assert!(path.is_file(), "a refused cache file must not be deleted");
    assert_eq!(fs::read(&path).unwrap(), truncated);
    let _ = fs::remove_dir_all(&dir);
}

// ---------------------------------------------------------------------------
// 2. Atlas: base page, mip pyramid
// ---------------------------------------------------------------------------

fn solid_texture(id: u32, rgba: [u8; 4], name: &str) -> Arc<TextureEntry> {
    let mut pixels = Vec::with_capacity(16 * 16 * 4);
    for _ in 0..(16 * 16) {
        pixels.extend_from_slice(&rgba);
    }
    Arc::new(TextureEntry {
        id,
        width: 16,
        height: 16,
        has_alpha: false,
        avg_rgb: [rgba[0], rgba[1], rgba[2]],
        rgba: pixels,
        name: name.to_string(),
    })
}

fn mip_sizes(base: u32) -> Vec<u32> {
    let mut sizes = Vec::new();
    let mut s = base;
    loop {
        sizes.push(s);
        if s == 1 {
            break;
        }
        s = (s / 2).max(1);
    }
    sizes
}

fn rgb_average(mip: &[u8]) -> f32 {
    let mut sum = 0u64;
    let mut n = 0u64;
    for px in mip.chunks_exact(4) {
        sum += px[0] as u64 + px[1] as u64 + px[2] as u64;
        n += 3;
    }
    sum as f32 / n as f32
}

#[test]
fn atlas_mip_pyramid_halves_to_one_and_keeps_the_base_average() {
    let textures = [
        solid_texture(11, [220, 40, 40, 255], "brickwall"),
        solid_texture(22, [40, 180, 60, 255], "palm_leaf"),
    ];
    let plan = AtlasPlan::plan(128, &textures);
    assert_eq!(plan.size, 128);
    assert_eq!(plan.grid, 2);
    assert_eq!(plan.chart, 64);
    assert_eq!(plan.textures.len(), 2);

    let built = build_atlas_with_mips(&plan).expect("atlas built");
    assert_eq!(built.base_size, 128);

    let sizes = mip_sizes(128);
    assert_eq!(sizes, vec![128, 64, 32, 16, 8, 4, 2, 1]);
    assert_eq!(built.mip_count as usize, sizes.len());

    let expected_bytes: usize = sizes.iter().map(|s| (*s as usize) * (*s as usize) * 4).sum();
    assert_eq!(built.rgba_mips.len(), expected_bytes);

    let base_avg = rgb_average(&built.rgba_mips[..128 * 128 * 4]);

    let mut offset = 0usize;
    for (level, size) in sizes.iter().enumerate() {
        let size = *size as usize;
        let bytes = size * size * 4;
        let mip = &built.rgba_mips[offset..offset + bytes];

        assert_eq!(mip.len(), bytes, "mip {} has the wrong size", level);

        // No level may be an all-white page: white is the one fill that reads
        // as "nothing here" against the horizon.
        let all_white = mip
            .chunks_exact(4)
            .all(|px| px[0] == 255 && px[1] == 255 && px[2] == 255 && px[3] == 255);
        assert!(!all_white, "mip level {} is an all-white page", level);

        // A box filter is an average, so every level keeps level 0's mean.
        let avg = rgb_average(mip);
        assert!(
            (avg - base_avg).abs() <= 2.0,
            "mip level {}: average {} drifted from base {}",
            level,
            avg,
            base_avg
        );

        offset += bytes;
    }
    assert_eq!(offset, built.rgba_mips.len());

    // Unused charts are neutral grey, never white. The plan uses charts 0 and
    // 1 of a 2x2 grid, so chart 3 (bottom right quarter) stays untouched.
    let unused = &built.rgba_mips[(100 * 128 + 100) * 4..(100 * 128 + 100) * 4 + 4];
    assert_eq!(unused, &[128, 128, 128, 255]);

    // Both source textures are present in the base page.
    let base = &built.rgba_mips[..128 * 128 * 4];
    let has = |rgb: [u8; 3]| {
        base.chunks_exact(4)
            .any(|px| px[0] == rgb[0] && px[1] == rgb[1] && px[2] == rgb[2])
    };
    assert!(has([220, 40, 40]), "chart 0 missing its texture");
    assert!(has([40, 180, 60]), "chart 1 missing its texture");
}

// ---------------------------------------------------------------------------
// 3. Silhouette expansion
// ---------------------------------------------------------------------------

fn point_in_tri_2d(px: f32, py: f32, a: LodVec3, b: LodVec3, c: LodVec3) -> bool {
    let e0 = (px - b.x) * (a.y - b.y) - (a.x - b.x) * (py - b.y);
    let e1 = (px - c.x) * (b.y - c.y) - (b.x - c.x) * (py - c.y);
    let e2 = (px - a.x) * (c.y - a.y) - (c.x - a.x) * (py - a.y);
    let eps = -1e-3;
    (e0 >= eps && e1 >= eps && e2 >= eps) || (e0 <= -eps && e1 <= -eps && e2 <= -eps)
}

#[test]
fn silhouette_compound_column_covers_its_footprint_with_palette_colours() {
    // A compound column: a wide base box, a narrow shaft box, a sphere on top
    // and a collision-triangle ramp off the front. Exactly the mix a Vice City
    // building has after `CColStore` hands back a compound `CColModel`.
    let sil = ColSilhouette {
        bmin: LodVec3::new(-8.0, -20.0, 0.0),
        bmax: LodVec3::new(8.0, 8.0, 24.0),
        boxes: vec![
            LodColBox {
                bmin: LodVec3::new(-8.0, -8.0, 0.0),
                bmax: LodVec3::new(8.0, 8.0, 2.0),
                surface: 1, // SURFACE_TARMAC
                piece: 0,
                pad: [0; 2],
            },
            LodColBox {
                bmin: LodVec3::new(-2.0, -2.0, 2.0),
                bmax: LodVec3::new(2.0, 2.0, 18.0),
                surface: 5, // SURFACE_PAVEMENT
                piece: 0,
                pad: [0; 2],
            },
        ],
        spheres: vec![ColSphere {
            center: LodVec3::new(0.0, 0.0, 21.0),
            radius: 3.0,
            surface: 2, // SURFACE_GRASS
            piece: 0,
        }],
        col_vertices: vec![
            LodVec3::new(-4.0, -14.0, 0.0),
            LodVec3::new(4.0, -14.0, 0.0),
            LodVec3::new(0.0, -20.0, 2.0),
        ],
        col_triangles: vec![LodColTri {
            v: [0, 1, 2],
            surface: 33, // SURFACE_SAND_BEACH
            pad: 0,
        }],
    };

    let mesh = silhouette_to_mesh(&sil);
    assert!(!mesh.tri.is_empty(), "a compound silhouette emitted nothing");
    assert!(!mesh.pos.is_empty());
    assert_eq!(mesh.pos.len(), mesh.nrm.len());
    assert_eq!(mesh.pos.len() * 4, mesh.col.len());
    assert_eq!(mesh.materials.len(), 1);

    let nv = mesh.pos.len();
    for t in &mesh.tri {
        for v in t.v {
            assert!((v as usize) < nv, "silhouette emitted an out-of-range index");
        }
    }

    // 1. The footprint of the base box is covered by the expanded geometry.
    for iy in 0..8 {
        for ix in 0..8 {
            let px = -7.5 + ix as f32 * 2.0;
            let py = -7.5 + iy as f32 * 2.0;
            let covered = mesh.tri.iter().any(|t| {
                point_in_tri_2d(
                    px,
                    py,
                    mesh.pos[t.v[0] as usize],
                    mesh.pos[t.v[1] as usize],
                    mesh.pos[t.v[2] as usize],
                )
            });
            assert!(covered, "silhouette left a hole at ({}, {})", px, py);
        }
    }

    // 2. The palette colour is what the geometry is shaded with. A box's back
    //    face has shade 1.00, so its vertices carry the palette value exactly.
    let has_colour = |rgb: [u8; 3]| {
        mesh.col
            .chunks_exact(4)
            .any(|c| c[0] == rgb[0] && c[1] == rgb[1] && c[2] == rgb[2] && c[3] == 255)
    };
    assert!(
        has_colour(surface_type_rgb(1)),
        "base box lost its SURFACE_TARMAC palette colour"
    );
    assert!(
        has_colour(surface_type_rgb(5)),
        "shaft box lost its SURFACE_PAVEMENT palette colour"
    );

    // The ramp triangle's normal points away from +Z, so it is shaded 0.94.
    let ramp = surface_type_rgb(33);
    let ramp_shaded = [
        clamp_byte(ramp[0] as f32 * 0.94),
        clamp_byte(ramp[1] as f32 * 0.94),
        clamp_byte(ramp[2] as f32 * 0.94),
    ];
    assert!(
        has_colour(ramp_shaded),
        "collision triangle lost its SURFACE_SAND_BEACH palette colour"
    );

    // 3. The sphere contributes geometry above the shaft, up to its top.
    let sphere_top = mesh
        .pos
        .iter()
        .map(|p| p.z)
        .fold(f32::MIN, f32::max);
    assert!((sphere_top - 24.0).abs() < 1e-4, "sphere top is {}", sphere_top);
    let top_tris = mesh.tri.iter().filter(|t| {
        t.v.iter()
            .all(|v| (mesh.pos[*v as usize].z - 24.0).abs() < 1e-4)
    });
    assert!(top_tris.count() > 0, "sphere cap missing");

    // 4. A silhouette with only the outer bounds - the state after collision
    //    eviction - still contributes a box rather than nothing.
    let fallback = ColSilhouette {
        bmin: LodVec3::new(-3.0, -4.0, 0.0),
        bmax: LodVec3::new(3.0, 4.0, 12.0),
        ..ColSilhouette::default()
    };
    let fallback_mesh = silhouette_to_mesh(&fallback);
    assert_eq!(fallback_mesh.tri.len(), 12, "fallback box is not 6 quads");
    assert_eq!(fallback_mesh.pos.len(), 24);
}

// ---------------------------------------------------------------------------
// 4. Merge determinism
// ---------------------------------------------------------------------------

fn tower_input() -> (Vec<LodVec3>, Vec<LodVec3>, Vec<u8>, Vec<f32>, Vec<LodTri>, Vec<LodMaterialDesc>) {
    let steps = 6usize;
    let size = 30.0f32;
    let mut pos = Vec::new();
    let mut nrm = Vec::new();
    let mut col = Vec::new();
    let mut uv = Vec::new();
    let mut tri = Vec::new();
    for iy in 0..steps {
        for ix in 0..steps {
            let x0 = -size * 0.5 + (ix as f32 / steps as f32) * size;
            let x1 = -size * 0.5 + ((ix + 1) as f32 / steps as f32) * size;
            let y0 = -size * 0.5 + (iy as f32 / steps as f32) * size;
            let y1 = -size * 0.5 + ((iy + 1) as f32 / steps as f32) * size;
            let base = pos.len() as u16;
            for (p, u, v) in [
                (LodVec3::new(x0, y0, 40.0), 0.0, 0.0),
                (LodVec3::new(x1, y0, 40.0), 1.0, 0.0),
                (LodVec3::new(x1, y1, 40.0), 1.0, 1.0),
                (LodVec3::new(x0, y1, 40.0), 0.0, 1.0),
            ] {
                pos.push(p);
                nrm.push(LodVec3::new(0.0, 0.0, 1.0));
                col.extend_from_slice(&[210, 200, 190, 255]);
                uv.extend_from_slice(&[u, v]);
            }
            tri.push(LodTri {
                v: [base, base + 1, base + 2],
                mat: 0,
            });
            tri.push(LodTri {
                v: [base, base + 2, base + 3],
                mat: 0,
            });
        }
    }
    let mats = vec![LodMaterialDesc {
        alpha_class: LOD_ALPHA_OPAQUE as u8,
        lit: LOD_LIT_ON as u8,
        has_alpha: 0,
        texture_id: 55,
        avg_rgb: [200, 200, 200],
        tex_name: {
            let mut n = [0i8; 32];
            for (slot, b) in n.iter_mut().zip(b"wall".iter()) {
                *slot = *b as i8;
            }
            n
        },
        ..Default::default()
    }];
    (pos, nrm, col, uv, tri, mats)
}

unsafe fn serialize_output(view: &LodTileOutputView) -> Vec<u8> {
    let mut out = Vec::new();
    out.extend_from_slice(&view.total_vertices.to_le_bytes());
    out.extend_from_slice(&view.total_triangles.to_le_bytes());
    out.extend_from_slice(&view.used_mesh_count.to_le_bytes());
    out.extend_from_slice(&view.used_silhouette_count.to_le_bytes());
    out.push(view.stage);
    out.push(view.floor_only);
    out.extend_from_slice(&view.atlas_base_size.to_le_bytes());
    out.extend_from_slice(&view.atlas_mip_count.to_le_bytes());
    if !view.atlas_rgba_mips.is_null() {
        out.extend_from_slice(unsafe {
            slice::from_raw_parts(view.atlas_rgba_mips, view.atlas_total_bytes)
        });
    }
    for cls in 0..4 {
        for lit in 0..2 {
            let p = &view.parts[cls][lit];
            out.extend_from_slice(&p.bmin.x.to_bits().to_le_bytes());
            out.extend_from_slice(&p.bmin.y.to_bits().to_le_bytes());
            out.extend_from_slice(&p.bmin.z.to_bits().to_le_bytes());
            out.extend_from_slice(&p.bmax.x.to_bits().to_le_bytes());
            out.extend_from_slice(&p.bmax.y.to_bits().to_le_bytes());
            out.extend_from_slice(&p.bmax.z.to_bits().to_le_bytes());
            out.extend_from_slice(&p.num_vertices.to_le_bytes());
            out.extend_from_slice(&p.num_triangles.to_le_bytes());
            if p.num_vertices > 0 {
                let n = p.num_vertices as usize;
                for v in unsafe { slice::from_raw_parts(p.positions, n) } {
                    for f in [v.x, v.y, v.z] {
                        out.extend_from_slice(&f.to_bits().to_le_bytes());
                    }
                }
                if !p.normals.is_null() {
                    for v in unsafe { slice::from_raw_parts(p.normals, n) } {
                        for f in [v.x, v.y, v.z] {
                            out.extend_from_slice(&f.to_bits().to_le_bytes());
                        }
                    }
                }
                if !p.colours_rgba.is_null() {
                    out.extend_from_slice(unsafe {
                        slice::from_raw_parts(p.colours_rgba, n * 4)
                    });
                }
                if !p.uvs.is_null() {
                    for f in unsafe { slice::from_raw_parts(p.uvs, n * 2) } {
                        out.extend_from_slice(&f.to_bits().to_le_bytes());
                    }
                }
                for t in unsafe {
                    slice::from_raw_parts(p.triangles, p.num_triangles as usize)
                } {
                    out.extend_from_slice(&t.v[0].to_le_bytes());
                    out.extend_from_slice(&t.v[1].to_le_bytes());
                    out.extend_from_slice(&t.v[2].to_le_bytes());
                    out.extend_from_slice(&t.mat.to_le_bytes());
                }
            }
        }
    }
    out
}

unsafe fn build_snapshot(
    ctx: *mut LodContext,
    instances: &[LodTileInstance],
    textured: u8,
) -> Vec<u8> {
    let job = LodTileJobDesc {
        generation: 1,
        level: 0,
        bx: 0,
        by: 0,
        priority: 0,
        textured,
        emit_floor: 0,
        pad0: 0,
        atlas_size: 64,
        block_size: 250.0,
        cell_size: 1.5,
        peel_radius: 0.0,
        inset: 1.0,
        camera: LodVec3::new(-1000.0, -1000.0, 315.0),
        ambient: LodVec3::new(0.3, 0.3, 0.3),
        instances: instances.as_ptr(),
        num_instances: instances.len() as u32,
    };
    let mut handle: *mut LodTileOutputHandle = ptr::null_mut();
    let mut view = LodTileOutputView::default();
    assert_eq!(
        unsafe { lodgen_build_tile_sync(ctx, &job, &mut handle, &mut view) },
        LodStatus::Ok
    );
    let snapshot = unsafe { serialize_output(&view) };
    unsafe { lodgen_free_tile_output(handle) };
    snapshot
}

#[test]
fn merge_is_byte_identical_for_permuted_instance_orders() {
    let mut ctx: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(2, ptr::null(), &mut ctx) },
        LodStatus::Ok
    );

    // One chart-textured DFF model and one collision silhouette, so the atlas
    // and the palette are both part of the compared bytes.
    let (pos, nrm, col, uv, tri, mats) = tower_input();
    let input = lodgen::types::LodMeshInput {
        bmin: LodVec3::new(-15.0, -15.0, 0.0),
        bmax: LodVec3::new(15.0, 15.0, 40.0),
        avg_prelit: LodVec3::new(0.6, 0.6, 0.6),
        positions: pos.as_ptr(),
        normals: nrm.as_ptr(),
        colours_rgba: col.as_ptr(),
        uvs: uv.as_ptr(),
        triangles: tri.as_ptr(),
        materials: mats.as_ptr(),
        num_vertices: pos.len() as u32,
        num_triangles: tri.len() as u32,
        num_materials: mats.len() as u32,
    };
    assert_eq!(
        unsafe {
            lodgen_submit_model_snapshot(
                ctx,
                700,
                b"tabby_tower\0".as_ptr() as *const _,
                &input,
                [1.0f32, 0.6, 0.35, 0.2].as_ptr(),
            )
        },
        LodStatus::Ok
    );

    let mut pixels = Vec::with_capacity(16 * 16 * 4);
    for _ in 0..(16 * 16) {
        pixels.extend_from_slice(&[90, 140, 190, 255]);
    }
    let tex = LodTextureDesc {
        width: 16,
        height: 16,
        has_alpha: 0,
        avg_rgb: [90, 140, 190],
        rgba_pixels: pixels.as_ptr(),
        name: {
            let mut n = [0i8; 32];
            for (slot, b) in n.iter_mut().zip(b"wall".iter()) {
                *slot = *b as i8;
            }
            n
        },
    };
    assert_eq!(
        unsafe { lodgen_register_texture(ctx, 55, &tex) },
        LodStatus::Ok
    );

    // A second textured model with its own texture: permuting the instances
    // changes the order the worker first sees the two textures in, so this is
    // what makes the chart assignment part of the compared bytes.
    let mut roof_pixels = Vec::with_capacity(16 * 16 * 4);
    for _ in 0..(16 * 16) {
        roof_pixels.extend_from_slice(&[190, 90, 60, 255]);
    }
    let mut roof_name = [0i8; 32];
    for (slot, b) in roof_name.iter_mut().zip(b"roof".iter()) {
        *slot = *b as i8;
    }
    let roof_tex = LodTextureDesc {
        width: 16,
        height: 16,
        has_alpha: 0,
        avg_rgb: [190, 90, 60],
        rgba_pixels: roof_pixels.as_ptr(),
        name: roof_name,
    };
    assert_eq!(
        unsafe { lodgen_register_texture(ctx, 66, &roof_tex) },
        LodStatus::Ok
    );

    let mut roof_mats = mats.clone();
    roof_mats[0].texture_id = 66;
    roof_mats[0].tex_name = roof_name;
    let roof_input = lodgen::types::LodMeshInput {
        bmin: LodVec3::new(-15.0, -15.0, 0.0),
        bmax: LodVec3::new(15.0, 15.0, 40.0),
        avg_prelit: LodVec3::new(0.6, 0.6, 0.6),
        positions: pos.as_ptr(),
        normals: nrm.as_ptr(),
        colours_rgba: col.as_ptr(),
        uvs: uv.as_ptr(),
        triangles: tri.as_ptr(),
        materials: roof_mats.as_ptr(),
        num_vertices: pos.len() as u32,
        num_triangles: tri.len() as u32,
        num_materials: roof_mats.len() as u32,
    };
    assert_eq!(
        unsafe {
            lodgen_submit_model_snapshot(
                ctx,
                702,
                b"roof_tower\0".as_ptr() as *const _,
                &roof_input,
                [1.0f32, 0.6, 0.35, 0.2].as_ptr(),
            )
        },
        LodStatus::Ok
    );

    let cbox = LodColBox {
        bmin: LodVec3::new(-10.0, -10.0, 0.0),
        bmax: LodVec3::new(10.0, 10.0, 25.0),
        surface: 5,
        piece: 0,
        pad: [0; 2],
    };
    let sil = LodColSilhouetteDesc {
        bmin: cbox.bmin,
        bmax: cbox.bmax,
        boxes: &cbox,
        num_boxes: 1,
        spheres: ptr::null(),
        num_spheres: 0,
        col_vertices: ptr::null(),
        num_col_vertices: 0,
        col_triangles: ptr::null(),
        num_col_triangles: 0,
    };
    assert_eq!(
        unsafe { lodgen_register_silhouette(ctx, 701, &sil) },
        LodStatus::Ok
    );

    let a = LodTileInstance {
        model_id: 700,
        pos: LodVec3::new(40.0, 40.0, 0.0),
        ..Default::default()
    };
    let b = LodTileInstance {
        model_id: 701,
        pos: LodVec3::new(160.0, 60.0, 0.0),
        ..Default::default()
    };
    let c = LodTileInstance {
        model_id: 701,
        pos: LodVec3::new(60.0, 170.0, 2.5),
        ..Default::default()
    };
    let d = LodTileInstance {
        model_id: 702,
        pos: LodVec3::new(170.0, 170.0, 0.0),
        ..Default::default()
    };

    let first = unsafe { build_snapshot(ctx, &[a, b, c, d], 1) };
    let repeat = unsafe { build_snapshot(ctx, &[a, b, c, d], 1) };
    assert_eq!(first, repeat, "identical input produced different bytes");

    for order in [[c, a, d, b], [b, d, c, a], [d, c, b, a]] {
        let permuted = unsafe { build_snapshot(ctx, &order, 1) };
        assert_eq!(
            first, permuted,
            "a permuted instance list changed the merged output"
        );
    }

    // The atlas really was in the compared bytes, and both classes contributed.
    let mut view = LodTileOutputView::default();
    let mut handle: *mut LodTileOutputHandle = ptr::null_mut();
    let job = LodTileJobDesc {
        generation: 1,
        level: 0,
        bx: 0,
        by: 0,
        priority: 0,
        textured: 1,
        emit_floor: 0,
        pad0: 0,
        atlas_size: 64,
        block_size: 250.0,
        cell_size: 1.5,
        peel_radius: 0.0,
        inset: 1.0,
        camera: LodVec3::new(-1000.0, -1000.0, 315.0),
        ambient: LodVec3::new(0.3, 0.3, 0.3),
        instances: [a, b, c, d].as_ptr(),
        num_instances: 4,
    };
    assert_eq!(
        unsafe { lodgen_build_tile_sync(ctx, &job, &mut handle, &mut view) },
        LodStatus::Ok
    );
    assert_eq!(view.atlas_mip_count, 7); // 64 -> 32 -> 16 -> 8 -> 4 -> 2 -> 1
    assert_eq!(view.used_mesh_count, 2);
    assert_eq!(view.used_silhouette_count, 2);
    assert!(view.total_triangles > 0);
    unsafe {
        lodgen_free_tile_output(handle);
        lodgen_context_destroy(ctx);
    }
}

// ---------------------------------------------------------------------------
// 5. The cache is actually consulted on the snapshot path
// ---------------------------------------------------------------------------

#[test]
fn context_reuses_a_cached_proxy_instead_of_reclustering() {
    let dir = scratch_dir("cache-reuse");

    // A four-vertex stand-in with a footprint no real building has, written
    // under the hash the context will compute for this source mesh. If the
    // second context clusters instead of reading, the tile cannot match it.
    let fake = MeshData {
        bmin: LodVec3::new(200.0, 0.0, 0.0),
        bmax: LodVec3::new(240.0, 40.0, 0.0),
        avg_prelit: LodVec3::new(0.5, 0.5, 0.5),
        pos: vec![
            LodVec3::new(200.0, 0.0, 0.0),
            LodVec3::new(240.0, 0.0, 0.0),
            LodVec3::new(200.0, 40.0, 0.0),
        ],
        nrm: vec![
            LodVec3::new(0.0, 0.0, 1.0),
            LodVec3::new(0.0, 0.0, 1.0),
            LodVec3::new(0.0, 0.0, 1.0),
        ],
        col: vec![200, 100, 50, 255, 200, 100, 50, 255, 200, 100, 50, 255],
        uv: Vec::new(),
        tri: vec![LodTri {
            v: [0, 1, 2],
            mat: 0,
        }],
        materials: vec![MaterialEntry {
            alpha_class: LOD_ALPHA_OPAQUE as u8,
            lit: LOD_LIT_ON as u8,
            has_alpha: 0,
            colour_rgba: [200, 100, 50, 255],
            avg_rgb: [200, 100, 50],
            texture_id: 0,
            tex_name: String::new(),
        }],
    };

    let (pos, nrm, col, uv, tri, mats) = tower_input();
    let source_for_hash = MeshData {
        bmin: LodVec3::new(-15.0, -15.0, 0.0),
        bmax: LodVec3::new(15.0, 15.0, 40.0),
        avg_prelit: LodVec3::new(0.6, 0.6, 0.6),
        pos: pos.clone(),
        nrm: nrm.clone(),
        col: col.clone(),
        uv: uv.clone(),
        tri: tri.clone(),
        materials: mats
            .iter()
            .map(|m| MaterialEntry {
                alpha_class: m.alpha_class,
                lit: m.lit,
                has_alpha: m.has_alpha,
                colour_rgba: m.colour_rgba,
                avg_rgb: m.avg_rgb,
                texture_id: 0,
                tex_name: "wall".into(),
            })
            .collect(),
    };
    let cube = source_for_hash.clone();

    let input = lodgen::types::LodMeshInput {
        bmin: cube.bmin,
        bmax: cube.bmax,
        avg_prelit: cube.avg_prelit,
        positions: cube.pos.as_ptr(),
        normals: cube.nrm.as_ptr(),
        colours_rgba: cube.col.as_ptr(),
        uvs: cube.uv.as_ptr(),
        triangles: cube.tri.as_ptr(),
        materials: mats.as_ptr(),
        num_vertices: cube.pos.len() as u32,
        num_triangles: cube.tri.len() as u32,
        num_materials: mats.len() as u32,
    };

    let details = [3.0f32, 3.0, 3.0, 3.0];

    let inst = LodTileInstance {
        model_id: 900,
        pos: LodVec3::new(0.0, 0.0, 0.0),
        ..Default::default()
    };
    let level = 0i32;
    let job = LodTileJobDesc {
        generation: 1,
        level,
        bx: 0,
        by: 0,
        priority: 0,
        textured: 0,
        emit_floor: 0,
        pad0: 0,
        atlas_size: 0,
        block_size: 250.0,
        cell_size: 4.0,
        peel_radius: 0.0,
        inset: 1.0,
        camera: LodVec3::new(-1000.0, -1000.0, 0.0),
        ambient: LodVec3::new(0.3, 0.3, 0.3),
        instances: &inst,
        num_instances: 1,
    };

    // First context: the tile build clusters the model and writes the cache.
    // Clustering happens where the geometry is finally needed, not at snapshot
    // time, so the cache file appears with the first tile of that level.
    let mut writes: *mut LodContext = ptr::null_mut();
    let dir_c = std::ffi::CString::new(dir.to_string_lossy().as_bytes()).unwrap();
    assert_eq!(
        unsafe { lodgen_context_create(1, dir_c.as_ptr(), &mut writes) },
        LodStatus::Ok
    );
    assert_eq!(
        unsafe {
            lodgen_submit_model_snapshot(
                writes,
                900,
                b"cache_probe\0".as_ptr() as *const _,
                &input,
                details.as_ptr(),
            )
        },
        LodStatus::Ok
    );
    let mut first_handle: *mut LodTileOutputHandle = ptr::null_mut();
    let mut first_view = LodTileOutputView::default();
    assert_eq!(
        unsafe { lodgen_build_tile_sync(writes, &job, &mut first_handle, &mut first_view) },
        LodStatus::Ok
    );
    assert!(
        first_view.parts[LOD_ALPHA_OPAQUE][LOD_LIT_ON].num_triangles > 0,
        "the snapshot produced no geometry"
    );
    unsafe { lodgen_free_tile_output(first_handle) };
    unsafe { lodgen_context_destroy(writes) };

    let src_hash = lodgen::cache::compute_source_hash(&cube);
    let hash = lodgen::cache::compute_level_hash(src_hash, details[level as usize]);
    let path = dir.join(cache_file_name("cache_probe", level, hash));
    assert!(path.is_file(), "the tile build did not write a cache file");
    fs::write(&path, encode_cache_blob(&fake, level, hash)).unwrap();

    // Second context: the same source must resolve to the cached stand-in.
    let mut reads: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(1, dir_c.as_ptr(), &mut reads) },
        LodStatus::Ok
    );
    assert_eq!(
        unsafe {
            lodgen_submit_model_snapshot(
                reads,
                900,
                b"cache_probe\0".as_ptr() as *const _,
                &input,
                details.as_ptr(),
            )
        },
        LodStatus::Ok
    );

    let mut handle: *mut LodTileOutputHandle = ptr::null_mut();
    let mut view = LodTileOutputView::default();
    assert_eq!(
        unsafe { lodgen_build_tile_sync(reads, &job, &mut handle, &mut view) },
        LodStatus::Ok
    );
    let pv = &view.parts[LOD_ALPHA_OPAQUE][LOD_LIT_ON];
    assert!(pv.num_triangles > 0, "cached proxy produced no geometry");
    assert!(
        pv.bmin.x >= 195.0,
        "tile used freshly clustered geometry at x={}, not the cached proxy",
        pv.bmin.x
    );

    unsafe {
        lodgen_free_tile_output(handle);
        lodgen_context_destroy(reads);
    }
    let _ = fs::remove_dir_all(&dir);
}
