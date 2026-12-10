use std::fs::{self, File};
use std::io::{Read, Write};
use std::path::Path;
use crate::types::{LodTri, LodVec3, MaterialEntry, MeshData, LOD_ALPHA_CLASSES, LOD_ALPHA_OPAQUE};

pub const LOD_CACHE_MAGIC: u32 = 0x4C4F4432; // "LOD2"
pub const LOD_GENERATOR_VERSION: u32 = 5;

#[inline]
pub fn fnv1a_bytes(data: &[u8], mut h: u64) -> u64 {
    for &b in data {
        h ^= b as u64;
        h = h.wrapping_mul(1099511628211);
    }
    h
}

#[inline]
pub fn fnv1a_f32(f: f32, h: u64) -> u64 {
    fnv1a_bytes(&f.to_le_bytes(), h)
}

pub fn compute_source_hash(mesh: &MeshData) -> u64 {
    let mut h: u64 = 1469598103934665603;
    h = fnv1a_bytes(b"revc-lod", h);
    let nv = mesh.pos.len() as u32;
    let nt = mesh.tri.len() as u32;
    h = fnv1a_bytes(&nv.to_le_bytes(), h);
    h = fnv1a_bytes(&nt.to_le_bytes(), h);
    for p in &mesh.pos {
        h = fnv1a_f32(p.x, h);
        h = fnv1a_f32(p.y, h);
        h = fnv1a_f32(p.z, h);
    }
    for mat in &mesh.materials {
        h = fnv1a_bytes(&mat.colour_rgba, h);
        h = fnv1a_bytes(mat.tex_name.as_bytes(), h);
    }
    for tri in &mesh.tri {
        h = fnv1a_bytes(&tri.v[0].to_le_bytes(), h);
        h = fnv1a_bytes(&tri.v[1].to_le_bytes(), h);
        h = fnv1a_bytes(&tri.v[2].to_le_bytes(), h);
        h = fnv1a_bytes(&tri.mat.to_le_bytes(), h);
    }
    h = fnv1a_f32(mesh.bmin.x, h);
    h = fnv1a_f32(mesh.bmin.y, h);
    h = fnv1a_f32(mesh.bmin.z, h);
    h = fnv1a_f32(mesh.bmax.x, h);
    h = fnv1a_f32(mesh.bmax.y, h);
    h = fnv1a_f32(mesh.bmax.z, h);
    h = fnv1a_bytes(&LOD_GENERATOR_VERSION.to_le_bytes(), h);
    h
}

pub fn compute_level_hash(source_hash: u64, detail: f32) -> u32 {
    let h = fnv1a_f32(detail, source_hash);
    (h ^ (h >> 32)) as u32
}

/// Writes a clustered `MeshData` to disk in the exact `LOD2` v5 binary layout
/// read and written by `WriteCache` / `ReadCache` in `src/renderer/LodGen.cpp`.
pub fn write_cache_file(
    cache_dir: &Path,
    model_name: &str,
    level: i32,
    hash: u32,
    mesh: &MeshData,
) -> bool {
    if fs::create_dir_all(cache_dir).is_err() {
        return false;
    }
    let filename = format!("{}-l{}-{:08x}.lod", model_name, level + 1, hash);
    let path = cache_dir.join(filename);
    let mut file = match File::create(&path) {
        Ok(f) => f,
        Err(_) => return false,
    };

    let nv = mesh.pos.len() as u32;
    let nt = mesh.tri.len() as u32;
    let nm = mesh.materials.len() as u32;
    let flags: u32 =
        (if mesh.nrm.is_empty() { 0 } else { 1 }) | (if mesh.uv.is_empty() { 0 } else { 2 });

    let mut buf = Vec::with_capacity(64 + (nv as usize) * 36 + (nt as usize) * 8);
    buf.extend_from_slice(&LOD_CACHE_MAGIC.to_le_bytes());
    buf.extend_from_slice(&LOD_GENERATOR_VERSION.to_le_bytes());
    buf.extend_from_slice(&hash.to_le_bytes());
    buf.extend_from_slice(&level.to_le_bytes());
    buf.extend_from_slice(&flags.to_le_bytes());
    buf.extend_from_slice(&nv.to_le_bytes());
    buf.extend_from_slice(&nt.to_le_bytes());
    buf.extend_from_slice(&nm.to_le_bytes());

    for v in [mesh.bmin, mesh.bmax, mesh.avg_prelit] {
        buf.extend_from_slice(&v.x.to_le_bytes());
        buf.extend_from_slice(&v.y.to_le_bytes());
        buf.extend_from_slice(&v.z.to_le_bytes());
    }

    for mat in &mesh.materials {
        let name_bytes = mat.tex_name.as_bytes();
        let len = name_bytes.len().min(31) as u8;
        buf.push(mat.alpha_class);
        buf.push(mat.lit);
        buf.push(len);
        buf.extend_from_slice(&mat.colour_rgba);
        buf.extend_from_slice(&mat.avg_rgb);
        buf.push(mat.has_alpha);
        buf.extend_from_slice(&name_bytes[..len as usize]);
    }

    for v in 0..(nv as usize) {
        buf.extend_from_slice(&mesh.pos[v].x.to_le_bytes());
        buf.extend_from_slice(&mesh.pos[v].y.to_le_bytes());
        buf.extend_from_slice(&mesh.pos[v].z.to_le_bytes());
        if (flags & 1) != 0 {
            buf.extend_from_slice(&mesh.nrm[v].x.to_le_bytes());
            buf.extend_from_slice(&mesh.nrm[v].y.to_le_bytes());
            buf.extend_from_slice(&mesh.nrm[v].z.to_le_bytes());
        }
        buf.extend_from_slice(&mesh.col[v * 4..v * 4 + 4]);
        if (flags & 2) != 0 {
            buf.extend_from_slice(&mesh.uv[v * 2].to_le_bytes());
            buf.extend_from_slice(&mesh.uv[v * 2 + 1].to_le_bytes());
        }
    }

    for t in &mesh.tri {
        buf.extend_from_slice(&t.v[0].to_le_bytes());
        buf.extend_from_slice(&t.v[1].to_le_bytes());
        buf.extend_from_slice(&t.v[2].to_le_bytes());
        buf.extend_from_slice(&t.mat.to_le_bytes());
    }

    if file.write_all(&buf).is_err() {
        let _ = fs::remove_file(&path);
        return false;
    }
    true
}

pub fn read_cache_file(
    cache_dir: &Path,
    model_name: &str,
    level: i32,
    hash: u32,
) -> Option<MeshData> {
    let filename = format!("{}-l{}-{:08x}.lod", model_name, level + 1, hash);
    let path = cache_dir.join(filename);
    let mut file = File::open(&path).ok()?;
    let mut data = Vec::new();
    file.read_to_end(&mut data).ok()?;

    if data.len() < 68 {
        return None;
    }

    let mut pos = 0usize;
    let read_u32 = |pos: &mut usize| -> Option<u32> {
        if *pos + 4 > data.len() {
            return None;
        }
        let val = u32::from_le_bytes(data[*pos..*pos + 4].try_into().ok()?);
        *pos += 4;
        Some(val)
    };
    let read_f32 = |pos: &mut usize| -> Option<f32> {
        Some(f32::from_bits(read_u32(pos)?))
    };

    let magic = read_u32(&mut pos)?;
    let version = read_u32(&mut pos)?;
    let file_hash = read_u32(&mut pos)?;
    let file_level = read_u32(&mut pos)? as i32;
    let flags = read_u32(&mut pos)?;
    let nv = read_u32(&mut pos)? as usize;
    let nt = read_u32(&mut pos)? as usize;
    let nm = read_u32(&mut pos)? as usize;

    if magic != LOD_CACHE_MAGIC
        || version != LOD_GENERATOR_VERSION
        || file_hash != hash
        || file_level != level
        || nv == 0
        || nv > 300_000
        || nt == 0
        || nt > 400_000
        || nm > 256
    {
        return None;
    }

    let bmin = LodVec3::new(read_f32(&mut pos)?, read_f32(&mut pos)?, read_f32(&mut pos)?);
    let bmax = LodVec3::new(read_f32(&mut pos)?, read_f32(&mut pos)?, read_f32(&mut pos)?);
    let avg_prelit = LodVec3::new(read_f32(&mut pos)?, read_f32(&mut pos)?, read_f32(&mut pos)?);

    let mut materials = Vec::with_capacity(nm);
    for _ in 0..nm {
        if pos + 11 > data.len() {
            return None;
        }
        let cls = data[pos];
        let lit = data[pos + 1];
        let len = (data[pos + 2] as usize).min(31);
        let colour_rgba: [u8; 4] = data[pos + 3..pos + 7].try_into().ok()?;
        let avg_rgb: [u8; 3] = data[pos + 7..pos + 10].try_into().ok()?;
        let has_alpha = data[pos + 10];
        pos += 11;
        if pos + len > data.len() {
            return None;
        }
        let tex_name = String::from_utf8_lossy(&data[pos..pos + len]).into_owned();
        pos += len;

        materials.push(MaterialEntry {
            alpha_class: if (cls as usize) < LOD_ALPHA_CLASSES {
                cls
            } else {
                LOD_ALPHA_OPAQUE as u8
            },
            lit: if lit != 0 { 1 } else { 0 },
            has_alpha,
            colour_rgba,
            avg_rgb,
            texture_id: 0,
            tex_name,
        });
    }

    let record_size = 12 + if (flags & 1) != 0 { 12 } else { 0 } + 4 + if (flags & 2) != 0 { 8 } else { 0 };
    if pos + record_size * nv + nt * 8 != data.len() {
        return None;
    }

    let mut mesh = MeshData {
        bmin,
        bmax,
        avg_prelit,
        pos: Vec::with_capacity(nv),
        nrm: if (flags & 1) != 0 {
            Vec::with_capacity(nv)
        } else {
            Vec::new()
        },
        col: Vec::with_capacity(nv * 4),
        uv: if (flags & 2) != 0 {
            Vec::with_capacity(nv * 2)
        } else {
            Vec::new()
        },
        tri: Vec::with_capacity(nt),
        materials,
    };

    for _ in 0..nv {
        mesh.pos.push(LodVec3::new(
            read_f32(&mut pos)?,
            read_f32(&mut pos)?,
            read_f32(&mut pos)?,
        ));
        if (flags & 1) != 0 {
            mesh.nrm.push(LodVec3::new(
                read_f32(&mut pos)?,
                read_f32(&mut pos)?,
                read_f32(&mut pos)?,
            ));
        }
        mesh.col.extend_from_slice(&data[pos..pos + 4]);
        pos += 4;
        if (flags & 2) != 0 {
            mesh.uv.push(read_f32(&mut pos)?);
            mesh.uv.push(read_f32(&mut pos)?);
        }
    }

    for _ in 0..nt {
        let v0 = u16::from_le_bytes(data[pos..pos + 2].try_into().ok()?);
        let v1 = u16::from_le_bytes(data[pos + 2..pos + 4].try_into().ok()?);
        let v2 = u16::from_le_bytes(data[pos + 4..pos + 6].try_into().ok()?);
        let mat = u16::from_le_bytes(data[pos + 6..pos + 8].try_into().ok()?);
        pos += 8;
        if (v0 as usize) >= nv || (v1 as usize) >= nv || (v2 as usize) >= nv || (mat as usize) >= nm {
            return None;
        }
        mesh.tri.push(LodTri {
            v: [v0, v1, v2],
            mat,
        });
    }

    Some(mesh)
}
