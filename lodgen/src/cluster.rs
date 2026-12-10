use std::collections::BTreeMap;
use crate::types::{cluster_key, LodTri, LodVec3, MeshData};

#[derive(Copy, Clone, Debug, Default)]
pub struct ClusterAccum {
    pub pos_sum: LodVec3,
    pub nrm_sum: LodVec3,
    pub r: u32,
    pub g: u32,
    pub b: u32,
    pub a: u32,
    pub u: f32,
    pub v: f32,
    pub count: u32,
}

#[derive(Clone, Debug, Default)]
pub struct PartBuild {
    // Deterministic ordered map: never iterated over, only queried by u64 ClusterKey.
    // All output vertices are emitted in exact `clusters` insertion order.
    pub lookup: BTreeMap<u64, u32>,
    pub clusters: Vec<ClusterAccum>,
    pub triangles: Vec<LodTri>,
}

impl PartBuild {
    pub fn clear(&mut self) {
        self.lookup.clear();
        self.clusters.clear();
        self.triangles.clear();
    }
}

/// Deterministic equivalent of `ClusterModel` in `LodGen.cpp`.
/// Clusters a single model's source mesh in model space at `detail`.
pub fn cluster_model(src: &MeshData, detail: f32) -> MeshData {
    let mut out = MeshData {
        bmin: src.bmin,
        bmax: src.bmax,
        avg_prelit: src.avg_prelit,
        pos: Vec::new(),
        nrm: Vec::new(),
        col: Vec::new(),
        uv: Vec::new(),
        tri: Vec::new(),
        materials: src.materials.clone(),
    };

    if src.pos.is_empty() || src.tri.is_empty() {
        return out;
    }

    let size = src.bmax.sub(src.bmin);
    let diagonal = size.magnitude();
    if diagonal < 0.01 || !diagonal.is_finite() {
        return out;
    }

    let clamped_detail = detail.clamp(0.05, 3.0);
    let cell_size = diagonal / (32.0 * clamped_detail);
    if cell_size < 0.01 {
        return out;
    }
    let inv_cell = 1.0 / cell_size;

    let nv = src.pos.len();
    let has_nrm = src.nrm.len() == nv;
    let has_col = src.col.len() == nv * 4;
    let has_uv = src.uv.len() == nv * 2;

    let mut lookup: BTreeMap<u64, u32> = BTreeMap::new();
    let mut clusters: Vec<ClusterAccum> = Vec::with_capacity(nv / 2 + 16);
    let mut uv_source: Vec<u32> = Vec::with_capacity(nv / 2 + 16);
    let mut triangles: Vec<LodTri> = Vec::with_capacity(src.tri.len());

    for tri in &src.tri {
        let mat = tri.mat as u32;
        let mut ids = [0u32; 3];
        let mut valid = true;

        for c in 0..3 {
            let vi = tri.v[c] as usize;
            if vi >= nv {
                valid = false;
                break;
            }
            let p = src.pos[vi];
            if !p.x.is_finite() || !p.y.is_finite() || !p.z.is_finite() {
                valid = false;
                break;
            }
            let cx = (((p.x - src.bmin.x) * inv_cell).floor() as i32).clamp(0, 1023);
            let cy = (((p.y - src.bmin.y) * inv_cell).floor() as i32).clamp(0, 1023);
            let cz = (((p.z - src.bmin.z) * inv_cell).floor() as i32).clamp(0, 1023);

            let key = cluster_key(cx, cy, cz, mat);
            let id = if let Some(&existing) = lookup.get(&key) {
                existing
            } else {
                let new_id = clusters.len() as u32;
                if new_id >= 0xFFFF {
                    valid = false;
                    break;
                }
                clusters.push(ClusterAccum::default());
                uv_source.push(u32::MAX);
                lookup.insert(key, new_id);
                new_id
            };
            ids[c] = id;

            let cluster = &mut clusters[id as usize];
            cluster.count += 1;
            cluster.pos_sum = cluster.pos_sum.add(p);
            if has_nrm {
                cluster.nrm_sum = cluster.nrm_sum.add(src.nrm[vi]);
            }
            if has_col {
                cluster.r += src.col[vi * 4] as u32;
                cluster.g += src.col[vi * 4 + 1] as u32;
                cluster.b += src.col[vi * 4 + 2] as u32;
                cluster.a += src.col[vi * 4 + 3] as u32;
            } else {
                cluster.r += 255;
                cluster.g += 255;
                cluster.b += 255;
                cluster.a += 255;
            }
            if uv_source[id as usize] == u32::MAX {
                uv_source[id as usize] = vi as u32;
            }
        }

        if !valid {
            continue;
        }
        if ids[0] == ids[1] || ids[1] == ids[2] || ids[0] == ids[2] {
            continue;
        }
        // Reject collinear / zero-area triangles in source space.
        let p0 = src.pos[tri.v[0] as usize];
        let p1 = src.pos[tri.v[1] as usize];
        let p2 = src.pos[tri.v[2] as usize];
        let e1 = p1.sub(p0);
        let e2 = p2.sub(p0);
        let cross = LodVec3::new(
            e1.y * e2.z - e1.z * e2.y,
            e1.z * e2.x - e1.x * e2.z,
            e1.x * e2.y - e1.y * e2.x,
        );
        if cross.magnitude() <= 1e-6 {
            continue;
        }

        triangles.push(LodTri {
            v: [ids[0] as u16, ids[1] as u16, ids[2] as u16],
            mat: mat as u16,
        });
    }

    if clusters.is_empty()
        || triangles.is_empty()
        || clusters.len() > 0xFFFF
        || src.materials.len() > 0xFFFF
    {
        return out;
    }

    let num_clusters = clusters.len();
    out.pos.reserve(num_clusters);
    if has_nrm {
        out.nrm.reserve(num_clusters);
    }
    out.col.reserve(num_clusters * 4);
    if has_uv {
        out.uv.reserve(num_clusters * 2);
    }

    let mut bmin = LodVec3::new(f32::MAX, f32::MAX, f32::MAX);
    let mut bmax = LodVec3::new(f32::MIN, f32::MIN, f32::MIN);

    for (v_idx, cluster) in clusters.iter().enumerate() {
        let inv = if cluster.count > 0 {
            1.0 / (cluster.count as f32)
        } else {
            0.0
        };
        let p = cluster.pos_sum.scale(inv);
        bmin = bmin.min(p);
        bmax = bmax.max(p);
        out.pos.push(p);

        if has_nrm {
            let n = cluster.nrm_sum.scale(inv);
            let len = n.magnitude();
            let norm = if len > 1e-4 {
                n.scale(1.0 / len)
            } else {
                LodVec3::new(0.0, 0.0, 0.0)
            };
            out.nrm.push(norm);
        }

        let cnt = cluster.count.max(1);
        out.col.push((cluster.r / cnt) as u8);
        out.col.push((cluster.g / cnt) as u8);
        out.col.push((cluster.b / cnt) as u8);
        out.col.push((cluster.a / cnt) as u8);

        if has_uv {
            let s = uv_source[v_idx] as usize;
            if s < nv {
                out.uv.push(src.uv[s * 2]);
                out.uv.push(src.uv[s * 2 + 1]);
            } else {
                out.uv.push(0.0);
                out.uv.push(0.0);
            }
        }
    }

    out.bmin = bmin;
    out.bmax = bmax;
    out.tri = triangles;
    out
}
