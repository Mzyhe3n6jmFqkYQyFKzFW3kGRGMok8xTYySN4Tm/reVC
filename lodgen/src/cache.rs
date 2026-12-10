use std::fs::{self, File};
use std::io::{Read, Write};
use std::path::{Path, PathBuf};

use crate::types::{
    LodStatus, LodTri, LodVec3, MaterialEntry, MeshData, LOD_ALPHA_CLASSES, LOD_ALPHA_OPAQUE,
};

pub const LOD_CACHE_MAGIC: u32 = 0x4C4F4432; // "LOD2"
pub const LOD_GENERATOR_VERSION: u32 = 5;

// Header: magic, version, hash, level, flags, numVertices, numTriangles,
// numMaterials, then bmin[3], bmax[3], avgPrelit[3].
const HEADER_U32_FIELDS: usize = 8;
const HEADER_F32_FIELDS: usize = 9;
const HEADER_BYTES: usize = HEADER_U32_FIELDS * 4 + HEADER_F32_FIELDS * 4;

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

/// The identity of a model's source geometry, its materials and the generator
/// version. Not the C++ `CollectSource` hash: that one folds in per-atomic
/// `RpGeometry` flags and per-atomic counts that no longer exist once the mesh
/// has been packed into a single `LodMeshInput`. The hash is therefore Rust's
/// own, self-consistent between the writer and the reader; a file written by
/// the C++ path will not match it, and is regenerated rather than migrated.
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

/// `CachePath` in `LodGen.cpp`: `<model>-l<level + 1>-<hash:08x>.lod`.
pub fn cache_file_name(model_name: &str, level: i32, hash: u32) -> String {
    format!("{}-l{}-{:08x}.lod", model_name, level + 1, hash)
}

fn cache_file_path(cache_dir: &Path, model_name: &str, level: i32, hash: u32) -> PathBuf {
    cache_dir.join(cache_file_name(model_name, level, hash))
}

/// A complete `LOD2` v5 blob, little endian, in exactly the field order and
/// sizes `WriteCache` uses.
pub fn encode_cache_blob(mesh: &MeshData, level: i32, hash: u32) -> Vec<u8> {
    let nv = mesh.pos.len() as u32;
    let has_nrm = mesh.nrm.len() == mesh.pos.len();
    let has_uv = mesh.uv.len() == mesh.pos.len() * 2;
    let has_col = mesh.col.len() >= mesh.pos.len() * 4;
    let nt = mesh.tri.len() as u32;
    let nm = mesh.materials.len() as u32;
    let flags: u32 = (if has_nrm { 1 } else { 0 }) | (if has_uv { 2 } else { 0 });

    let record_size = 12 + if has_nrm { 12 } else { 0 } + 4 + if has_uv { 8 } else { 0 };
    let mut buf = Vec::with_capacity(
        HEADER_BYTES
            + mesh.materials.len() * 43
            + (nv as usize) * record_size
            + (nt as usize) * 8,
    );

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
        if has_nrm {
            buf.extend_from_slice(&mesh.nrm[v].x.to_le_bytes());
            buf.extend_from_slice(&mesh.nrm[v].y.to_le_bytes());
            buf.extend_from_slice(&mesh.nrm[v].z.to_le_bytes());
        }
        if has_col {
            buf.extend_from_slice(&mesh.col[v * 4..v * 4 + 4]);
        } else {
            buf.extend_from_slice(&[255, 255, 255, 255]);
        }
        if has_uv {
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

    buf
}

struct Cursor<'a> {
    data: &'a [u8],
    pos: usize,
}

impl<'a> Cursor<'a> {
    fn new(data: &'a [u8]) -> Self {
        Self { data, pos: 0 }
    }

    fn take(&mut self, n: usize) -> Option<&'a [u8]> {
        let end = self.pos.checked_add(n)?;
        let slice = self.data.get(self.pos..end)?;
        self.pos = end;
        Some(slice)
    }

    fn u32(&mut self) -> Option<u32> {
        Some(u32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }

    fn i32(&mut self) -> Option<i32> {
        Some(i32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }

    fn f32(&mut self) -> Option<f32> {
        Some(f32::from_bits(self.u32()?))
    }

    fn u8(&mut self) -> Option<u8> {
        Some(self.take(1)?[0])
    }

    fn u16(&mut self) -> Option<u16> {
        Some(u16::from_le_bytes(self.take(2)?.try_into().ok()?))
    }

    fn remaining(&self) -> usize {
        self.data.len().saturating_sub(self.pos)
    }
}

/// Parses a `LOD2` v5 blob. Every inconsistency - wrong magic, wrong version,
/// a hash or level that does not belong to the caller's request, truncation,
/// trailing bytes, or an out-of-range index - is `LOD_STATUS_CACHE_MISS`. A
/// file is either accepted whole or not at all; nothing is repaired, migrated
/// or deleted here.
pub fn decode_cache_blob(data: &[u8], level: i32, hash: u32) -> Result<MeshData, LodStatus> {
    if data.len() < HEADER_BYTES {
        return Err(LodStatus::CacheMiss);
    }

    let mut cur = Cursor::new(data);
    let magic = cur.u32().ok_or(LodStatus::CacheMiss)?;
    let version = cur.u32().ok_or(LodStatus::CacheMiss)?;
    let file_hash = cur.u32().ok_or(LodStatus::CacheMiss)?;
    let file_level = cur.i32().ok_or(LodStatus::CacheMiss)?;
    let flags = cur.u32().ok_or(LodStatus::CacheMiss)?;
    let nv = cur.u32().ok_or(LodStatus::CacheMiss)? as usize;
    let nt = cur.u32().ok_or(LodStatus::CacheMiss)? as usize;
    let nm = cur.u32().ok_or(LodStatus::CacheMiss)? as usize;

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
        return Err(LodStatus::CacheMiss);
    }

    let read_vec3 = |cur: &mut Cursor<'_>| -> Option<LodVec3> {
        Some(LodVec3::new(cur.f32()?, cur.f32()?, cur.f32()?))
    };
    let bmin = read_vec3(&mut cur).ok_or(LodStatus::CacheMiss)?;
    let bmax = read_vec3(&mut cur).ok_or(LodStatus::CacheMiss)?;
    let avg_prelit = read_vec3(&mut cur).ok_or(LodStatus::CacheMiss)?;

    let mut materials = Vec::with_capacity(nm);
    for _ in 0..nm {
        let cls = cur.u8().ok_or(LodStatus::CacheMiss)?;
        let lit = cur.u8().ok_or(LodStatus::CacheMiss)?;
        let len = cur.u8().ok_or(LodStatus::CacheMiss)? as usize;
        let colour_rgba: [u8; 4] = cur
            .take(4)
            .ok_or(LodStatus::CacheMiss)?
            .try_into()
            .map_err(|_| LodStatus::CacheMiss)?;
        let avg_rgb: [u8; 3] = cur
            .take(3)
            .ok_or(LodStatus::CacheMiss)?
            .try_into()
            .map_err(|_| LodStatus::CacheMiss)?;
        let has_alpha = cur.u8().ok_or(LodStatus::CacheMiss)?;
        // `WriteCache` caps the name at 31; a longer length is not our file.
        if len > 31 {
            return Err(LodStatus::CacheMiss);
        }
        let name_bytes = cur.take(len).ok_or(LodStatus::CacheMiss)?;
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
            tex_name: String::from_utf8_lossy(name_bytes).into_owned(),
        });
    }

    let has_nrm = (flags & 1) != 0;
    let has_uv = (flags & 2) != 0;
    let record_size: usize =
        12 + if has_nrm { 12 } else { 0 } + 4 + if has_uv { 8 } else { 0 };
    // Exact-size check, the equivalent of the C++ "a file that has extra bytes
    // is not one of ours" test, done before allocating anything.
    let expected = record_size
        .checked_mul(nv)
        .and_then(|v| v.checked_add(nt * 8))
        .ok_or(LodStatus::CacheMiss)?;
    if cur.remaining() != expected {
        return Err(LodStatus::CacheMiss);
    }

    let mut mesh = MeshData {
        bmin,
        bmax,
        avg_prelit,
        pos: Vec::with_capacity(nv),
        nrm: if has_nrm {
            Vec::with_capacity(nv)
        } else {
            Vec::new()
        },
        col: Vec::with_capacity(nv * 4),
        uv: if has_uv {
            Vec::with_capacity(nv * 2)
        } else {
            Vec::new()
        },
        tri: Vec::with_capacity(nt),
        materials,
    };

    for _ in 0..nv {
        mesh.pos.push(read_vec3(&mut cur).ok_or(LodStatus::CacheMiss)?);
        if has_nrm {
            mesh.nrm.push(read_vec3(&mut cur).ok_or(LodStatus::CacheMiss)?);
        }
        mesh.col
            .extend_from_slice(cur.take(4).ok_or(LodStatus::CacheMiss)?);
        if has_uv {
            mesh.uv.push(cur.f32().ok_or(LodStatus::CacheMiss)?);
            mesh.uv.push(cur.f32().ok_or(LodStatus::CacheMiss)?);
        }
    }

    for _ in 0..nt {
        let v0 = cur.u16().ok_or(LodStatus::CacheMiss)?;
        let v1 = cur.u16().ok_or(LodStatus::CacheMiss)?;
        let v2 = cur.u16().ok_or(LodStatus::CacheMiss)?;
        let mat = cur.u16().ok_or(LodStatus::CacheMiss)?;
        if (v0 as usize) >= nv || (v1 as usize) >= nv || (v2 as usize) >= nv || (mat as usize) >= nm
        {
            return Err(LodStatus::CacheMiss);
        }
        mesh.tri.push(LodTri {
            v: [v0, v1, v2],
            mat,
        });
    }

    if cur.remaining() != 0 {
        return Err(LodStatus::CacheMiss);
    }
    Ok(mesh)
}

/// Writes one model's clustered stand-in. Returns false only when the file
/// could not be created or written; a partially written file is removed.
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
    let path = cache_file_path(cache_dir, model_name, level, hash);
    let blob = encode_cache_blob(mesh, level, hash);
    let mut file = match File::create(&path) {
        Ok(f) => f,
        Err(_) => return false,
    };
    if file.write_all(&blob).is_err() {
        let _ = fs::remove_file(&path);
        return false;
    }
    true
}

/// Reads one model's clustered stand-in. A missing, unreadable, truncated,
/// stale or otherwise inconsistent file is `LOD_STATUS_CACHE_MISS`; the file
/// itself is left where it is, because regenerating it is the caller's choice.
pub fn read_cache_file(
    cache_dir: &Path,
    model_name: &str,
    level: i32,
    hash: u32,
) -> Result<MeshData, LodStatus> {
    let path = cache_file_path(cache_dir, model_name, level, hash);
    let mut file = File::open(&path).map_err(|_| LodStatus::CacheMiss)?;
    let mut data = Vec::new();
    file.read_to_end(&mut data)
        .map_err(|_| LodStatus::CacheMiss)?;
    decode_cache_blob(&data, level, hash)
}
