use std::sync::Arc;
use crate::atlas::{build_atlas_with_mips, AtlasPlan, BuiltAtlas, TextureEntry};
use crate::cluster::{ClusterAccum, PartBuild};
use crate::types::{
    clamp_byte, cluster_key, LodChunkStage, LodTileInstance, LodTri, LodVec3, MeshData,
    LOD_ALPHA_CLASSES, LOD_ALPHA_OPAQUE, LOD_LIT_CLASSES, LOD_LIT_OFF, MAX_TILE_VERTICES, NO_WATER,
};

#[derive(Clone, Debug, Default)]
pub struct WaterMaskGrid {
    pub cells: Vec<i8>,
    pub width: i32,
    pub height: i32,
    pub x0: i32,
    pub y0: i32,
    pub cell_size: f32,
    pub x_offset: f32,
    pub start_x: f32,
    pub start_y: f32,
    pub default_sea_z: f32,
}

impl WaterMaskGrid {
    /// Returns true if `(world_x, world_y)` is marked as land (`NO_WATER == -128`).
    /// When no water mask is registered (`cells.is_empty()`), defaults to land (`true`).
    pub fn is_land_at(&self, world_x: f32, world_y: f32) -> bool {
        if self.cells.is_empty() || self.width <= 0 || self.height <= 0 || self.cell_size <= 0.0 {
            return true;
        }
        let cx = ((world_x + self.x_offset - self.start_x) / self.cell_size).floor() as i32;
        let cy = ((world_y - self.start_y) / self.cell_size).floor() as i32;
        let mx = cx - self.x0;
        let my = cy - self.y0;
        if mx < 0 || mx >= self.width || my < 0 || my >= self.height {
            return false; // outside the raster is open sea
        }
        let idx = (mx as usize) * (self.height as usize) + (my as usize);
        self.cells.get(idx).copied().unwrap_or(0) == NO_WATER
    }
}

#[derive(Clone, Debug)]
pub enum ResolvedItemSource {
    DffMesh(Arc<MeshData>),
    ColSilhouette(Arc<MeshData>),
}

#[derive(Clone, Debug)]
pub struct ResolvedTileItem {
    pub instance: LodTileInstance,
    pub source: ResolvedItemSource,
}

impl ResolvedTileItem {
    pub fn mesh(&self) -> &MeshData {
        match &self.source {
            ResolvedItemSource::DffMesh(m) => m,
            ResolvedItemSource::ColSilhouette(m) => m,
        }
    }

    pub fn is_dff(&self) -> bool {
        matches!(self.source, ResolvedItemSource::DffMesh(_))
    }
}

#[derive(Clone, Debug, Default)]
pub struct OutPart {
    pub bmin: LodVec3,
    pub bmax: LodVec3,
    pub pos: Vec<LodVec3>,
    pub nrm: Vec<LodVec3>,
    pub col: Vec<u8>,
    pub uv: Vec<f32>,
    pub tri: Vec<LodTri>,
}

#[derive(Clone, Debug, Default)]
pub struct TileBuildOutput {
    pub generation: u32,
    pub level: i32,
    pub bx: i32,
    pub by: i32,
    pub camera: LodVec3,
    pub total_vertices: u32,
    pub total_triangles: u32,
    pub used_mesh_count: u32,
    pub used_silhouette_count: u32,
    pub stage: LodChunkStage,
    pub floor_only: bool,
    pub atlas: Option<BuiltAtlas>,
    pub parts: [[OutPart; LOD_LIT_CLASSES]; LOD_ALPHA_CLASSES],
}

pub struct TileMergeParams<'a> {
    pub generation: u32,
    pub level: i32,
    pub bx: i32,
    pub by: i32,
    pub block_size: f32,
    pub cell_size: f32,
    pub peel_radius: f32,
    pub inset: f32,
    pub camera: LodVec3,
    pub ambient: LodVec3,
    pub textured: bool,
    pub atlas_size: u32,
    pub emit_floor: bool,
    pub items: &'a [ResolvedTileItem],
    pub ordered_textures: &'a [Arc<TextureEntry>],
    pub water_mask: Option<&'a WaterMaskGrid>,
}

#[inline]
fn vertex_colour(
    mesh: &MeshData,
    mat_idx: usize,
    has_col: bool,
    src_col: [u8; 4],
    textured: bool,
) -> [u8; 4] {
    let mat = &mesh.materials[mat_idx];
    let mut f = [0u8; 3];
    for i in 0..3 {
        let mut v = (mat.colour_rgba[i] as f32) / 255.0;
        if !textured {
            v *= (mat.avg_rgb[i] as f32) / 255.0;
        }
        f[i] = clamp_byte(v * 255.0);
    }
    let mut dst = [0u8; 4];
    for i in 0..3 {
        dst[i] = if has_col {
            ((src_col[i] as u32 * f[i] as u32) / 255) as u8
        } else {
            f[i]
        };
    }
    dst[3] = if has_col { src_col[3] } else { 255 };
    dst
}

#[allow(clippy::too_many_arguments)]
fn merge_surfaces_into_parts(
    parts: &mut [[PartBuild; LOD_LIT_CLASSES]; LOD_ALPHA_CLASSES],
    plan: Option<&AtlasPlan>,
    inst: &LodTileInstance,
    mesh: &MeshData,
    origin: LodVec3,
    block_size: f32,
    cell: f32,
    peel: f32,
    inset: f32,
    cam: LodVec3,
    textured: bool,
) {
    let nv = mesh.pos.len();
    let nt = mesh.tri.len();
    if nv == 0 || nt == 0 || mesh.materials.is_empty() {
        return;
    }

    let has_nrm = mesh.nrm.len() == nv;
    let has_col = mesh.col.len() == nv * 4;
    let has_uv = mesh.uv.len() == nv * 2;
    let inv_cell = 1.0 / cell.max(0.01);
    let peel2 = peel * peel;

    let right = inst.right;
    let forward = inst.forward;
    let up = inst.up;

    let shrink = if inset > 0.0 && inset <= 1.0 {
        inset
    } else {
        1.0
    };

    // Per-object shrink pivot: the world-space centre of this model's own bounding box.
    let pivot = if shrink < 1.0 {
        let mid = mesh.bmin.add(mesh.bmax).scale(0.5);
        LodVec3::new(
            inst.pos.x + right.x * mid.x + forward.x * mid.y + up.x * mid.z,
            inst.pos.y + right.y * mid.x + forward.y * mid.y + up.y * mid.z,
            inst.pos.z + right.z * mid.x + forward.z * mid.y + up.z * mid.z,
        )
    } else {
        LodVec3::default()
    };

    for tri in &mesh.tri {
        let mat_idx = tri.mat as usize;
        if mat_idx >= mesh.materials.len() {
            continue;
        }
        let mat = &mesh.materials[mat_idx];

        let mut world = [LodVec3::default(); 3];
        let mut atlas_uv = [[0.0f32; 2]; 3];
        let mut src_col = [[255u8; 4]; 3];
        let mut valid = true;

        for c in 0..3 {
            let vi = tri.v[c] as usize;
            if vi >= nv {
                valid = false;
                break;
            }
            let p = mesh.pos[vi];
            if !p.x.is_finite() || !p.y.is_finite() || !p.z.is_finite() {
                valid = false;
                break;
            }
            let mut w = LodVec3::new(
                inst.pos.x + right.x * p.x + forward.x * p.y + up.x * p.z,
                inst.pos.y + right.y * p.x + forward.y * p.y + up.y * p.z,
                inst.pos.z + right.z * p.x + forward.z * p.y + up.z * p.z,
            );
            if shrink < 1.0 {
                let d = w.sub(pivot);
                w = pivot.add(d.scale(shrink));
            }
            world[c] = w;

            if let Some(ap) = plan {
                if ap.chart > 0 && mat.texture_id != 0 {
                    let u = if has_uv { mesh.uv[vi * 2] } else { 0.0 };
                    let v = if has_uv { mesh.uv[vi * 2 + 1] } else { 0.0 };
                    let (cu, cv) = ap.chart_uv(mat.texture_id, u, v);
                    atlas_uv[c] = [cu, cv];
                }
            }

            if has_col {
                src_col[c] = [
                    mesh.col[vi * 4],
                    mesh.col[vi * 4 + 1],
                    mesh.col[vi * 4 + 2],
                    mesh.col[vi * 4 + 3],
                ];
            }
        }

        if !valid {
            continue;
        }

        // Reject degenerate/zero-area triangles in world space.
        let e1 = world[1].sub(world[0]);
        let e2 = world[2].sub(world[0]);
        let cross = LodVec3::new(
            e1.y * e2.z - e1.z * e2.y,
            e1.z * e2.x - e1.x * e2.z,
            e1.x * e2.y - e1.y * e2.x,
        );
        if cross.magnitude() <= 1e-6 {
            continue;
        }

        // Cross-tile district model clipping: partition triangles by centroid,
        // and clamp corner coordinates that reach outside the tile to [origin, origin + block_size]
        // so adjacent tiles share exact boundary edges without gaps or stretched triangles.
        if inst.clip != 0 {
            let mid = world[0].add(world[1]).add(world[2]).scale(1.0 / 3.0);
            if mid.x < origin.x
                || mid.x >= origin.x + block_size
                || mid.y < origin.y
                || mid.y >= origin.y + block_size
            {
                continue;
            }
            for w in &mut world {
                w.x = w.x.clamp(origin.x, origin.x + block_size);
                w.y = w.y.clamp(origin.y, origin.y + block_size);
            }
        }

        let cls = (mat.alpha_class as usize).min(LOD_ALPHA_CLASSES - 1);
        let lit = if mat.lit != 0 { 1 } else { 0 };
        let part = &mut parts[cls][lit];

        let mut ids = [0u32; 3];
        for c in 0..3 {
            let p = world[c];
            let dx = p.x - cam.x;
            let dy = p.y - cam.y;
            if peel > 0.0 && (dx * dx + dy * dy) < peel2 {
                valid = false;
                break;
            }

            let local = p.sub(origin);
            let cx = ((local.x * inv_cell).floor() as i32).clamp(0, 1023);
            let cy = ((local.y * inv_cell).floor() as i32).clamp(0, 1023);
            let cz = (((local.z + 64.0) * inv_cell).floor() as i32).clamp(0, 1023);

            let key = cluster_key(cx, cy, cz, mat_idx as u32);
            let id = if let Some(&existing) = part.lookup.get(&key) {
                existing
            } else {
                let new_id = part.clusters.len() as u32;
                if new_id >= 0xFFFF {
                    valid = false;
                    break;
                }
                part.clusters.push(ClusterAccum {
                    u: atlas_uv[c][0],
                    v: atlas_uv[c][1],
                    ..ClusterAccum::default()
                });
                part.lookup.insert(key, new_id);
                new_id
            };
            ids[c] = id;

            let cluster = &mut part.clusters[id as usize];
            cluster.count += 1;
            cluster.pos_sum = cluster.pos_sum.add(p);
            if has_nrm {
                let n = mesh.nrm[tri.v[c] as usize];
                let wn = LodVec3::new(
                    right.x * n.x + forward.x * n.y + up.x * n.z,
                    right.y * n.x + forward.y * n.y + up.y * n.z,
                    right.z * n.x + forward.z * n.y + up.z * n.z,
                );
                cluster.nrm_sum = cluster.nrm_sum.add(wn);
            }
            let col = vertex_colour(mesh, mat_idx, has_col, src_col[c], textured);
            cluster.r += col[0] as u32;
            cluster.g += col[1] as u32;
            cluster.b += col[2] as u32;
            cluster.a += col[3] as u32;
        }

        if !valid {
            continue;
        }
        if ids[0] == ids[1] || ids[1] == ids[2] || ids[0] == ids[2] {
            continue;
        }
        part.triangles.push(LodTri {
            v: [ids[0] as u16, ids[1] as u16, ids[2] as u16],
            mat: mat_idx as u16,
        });
    }
}

fn emit_part(part: &PartBuild) -> OutPart {
    let mut out = OutPart::default();
    if part.clusters.is_empty() || part.triangles.is_empty() {
        return out;
    }

    let n = part.clusters.len();
    out.pos.reserve(n);
    out.nrm.reserve(n);
    out.col.reserve(n * 4);
    out.uv.reserve(n * 2);
    out.bmin = LodVec3::new(f32::MAX, f32::MAX, f32::MAX);
    out.bmax = LodVec3::new(f32::MIN, f32::MIN, f32::MIN);

    for cluster in &part.clusters {
        let inv = if cluster.count > 0 {
            1.0 / (cluster.count as f32)
        } else {
            0.0
        };
        let p = cluster.pos_sum.scale(inv);
        out.bmin = out.bmin.min(p);
        out.bmax = out.bmax.max(p);
        out.pos.push(p);

        let nrm = cluster.nrm_sum.scale(inv);
        let len = nrm.magnitude();
        out.nrm.push(if len > 1e-4 {
            nrm.scale(1.0 / len)
        } else {
            LodVec3::new(0.0, 0.0, 0.0)
        });

        let cnt = cluster.count.max(1);
        out.col.push((cluster.r / cnt) as u8);
        out.col.push((cluster.g / cnt) as u8);
        out.col.push((cluster.b / cnt) as u8);
        out.col.push((cluster.a / cnt) as u8);

        out.uv.push(cluster.u);
        out.uv.push(cluster.v);
    }

    out.tri = part.triangles.clone();
    out
}

fn total_part_vertices(parts: &[[PartBuild; LOD_LIT_CLASSES]; LOD_ALPHA_CLASSES]) -> usize {
    let mut total = 0usize;
    for cls in 0..LOD_ALPHA_CLASSES {
        for lit in 0..LOD_LIT_CLASSES {
            total += parts[cls][lit].clusters.len();
        }
    }
    total
}

/// Emits a coast-clipped land floor over the 8x8 sub-cells of the tile so that
/// gaps between clustered buildings never show the below-horizon background, while
/// ocean sub-cells remain free of artificial brown slabs.
fn emit_coast_clipped_floor(
    res: &mut TileBuildOutput,
    origin: LodVec3,
    block_size: f32,
    water_mask: Option<&WaterMaskGrid>,
) {
    let mut tone = LodVec3::new(0.0, 0.0, 0.0);
    let mut counted = 0usize;
    let mut low = f32::MAX;

    for cls in 0..LOD_ALPHA_CLASSES {
        for lit in 0..LOD_LIT_CLASSES {
            let part = &res.parts[cls][lit];
            for (v, p) in part.pos.iter().enumerate() {
                if p.z < low {
                    low = p.z;
                }
                tone.x += (part.col[v * 4] as f32) / 255.0;
                tone.y += (part.col[v * 4 + 1] as f32) / 255.0;
                tone.z += (part.col[v * 4 + 2] as f32) / 255.0;
                counted += 1;
            }
        }
    }

    if counted == 0 {
        tone = LodVec3::new(0.30, 0.27, 0.21);
        low = 0.0;
    } else {
        tone = tone.scale(1.0 / (counted as f32));
        if low > 30.0 {
            return; // purely elevated geometry in the air, no ground floor
        }
        low = low.max(-2.0);
    }

    let z = low - 0.05;
    let r = clamp_byte(tone.x * 255.0);
    let g = clamp_byte(tone.y * 255.0);
    let b = clamp_byte(tone.z * 255.0);

    // Subdivide the 250 m tile into an 8x8 grid (31.25 m sub-cells) and test each
    // sub-cell centre against the water mask, then greedily merge adjacent land cells
    // along X within each row.
    const SUB: usize = 8;
    let step = block_size / (SUB as f32);
    let mut land = [[true; SUB]; SUB];

    if let Some(mask) = water_mask {
        for iy in 0..SUB {
            let wy = origin.y + (iy as f32 + 0.5) * step;
            for ix in 0..SUB {
                let wx = origin.x + (ix as f32 + 0.5) * step;
                land[iy][ix] = mask.is_land_at(wx, wy);
            }
        }
    }

    // Greedy 2D meshing over the 8x8 land mask: merges full-land tiles into a single quad.
    let mut visited = [[false; SUB]; SUB];
    let part = &mut res.parts[LOD_ALPHA_OPAQUE][LOD_LIT_OFF];
    if part.pos.is_empty() {
        part.bmin = LodVec3::new(f32::MAX, f32::MAX, f32::MAX);
        part.bmax = LodVec3::new(f32::MIN, f32::MIN, f32::MIN);
    }

    for iy in 0..SUB {
        for ix in 0..SUB {
            if !land[iy][ix] || visited[iy][ix] {
                continue;
            }
            let mut w = 1usize;
            while ix + w < SUB && land[iy][ix + w] && !visited[iy][ix + w] {
                w += 1;
            }
            let mut h = 1usize;
            'row_loop: while iy + h < SUB {
                for kx in ix..(ix + w) {
                    if !land[iy + h][kx] || visited[iy + h][kx] {
                        break 'row_loop;
                    }
                }
                h += 1;
            }
            for dy in 0..h {
                for dx in 0..w {
                    visited[iy + dy][ix + dx] = true;
                }
            }

            if part.pos.len() + 4 > 0xFFFF {
                break;
            }

            let x0 = origin.x + (ix as f32) * step;
            let x1 = origin.x + ((ix + w) as f32) * step;
            let y0 = origin.y + (iy as f32) * step;
            let y1 = origin.y + ((iy + h) as f32) * step;

            let u0 = (ix as f32) / (SUB as f32);
            let u1 = ((ix + w) as f32) / (SUB as f32);
            let v0 = (iy as f32) / (SUB as f32);
            let v1 = ((iy + h) as f32) / (SUB as f32);

            let base = part.pos.len() as u16;
            let corners = [
                (LodVec3::new(x0, y0, z), [u0, v0]),
                (LodVec3::new(x1, y0, z), [u1, v0]),
                (LodVec3::new(x1, y1, z), [u1, v1]),
                (LodVec3::new(x0, y1, z), [u0, v1]),
            ];
            for (p, uv) in corners {
                part.bmin = part.bmin.min(p);
                part.bmax = part.bmax.max(p);
                part.pos.push(p);
                part.nrm.push(LodVec3::new(0.0, 0.0, 1.0));
                part.col.extend_from_slice(&[r, g, b, 255]);
                part.uv.extend_from_slice(&uv);
            }
            part.tri.push(LodTri {
                v: [base, base + 1, base + 2],
                mat: 0,
            });
            part.tri.push(LodTri {
                v: [base, base + 2, base + 3],
                mat: 0,
            });
            res.total_vertices += 4;
            res.total_triangles += 2;
        }
    }
}

/// A total, deterministic key over a placed instance: model first, then the bit
/// patterns of the placement matrix. Two builds of the same set of instances
/// normalise to the same order, so the merged vertex and triangle order does
/// not depend on how the caller happened to enumerate them.
fn instance_sort_key(inst: &LodTileInstance) -> (u32, u8, [u32; 12]) {
    (
        inst.model_id,
        inst.clip,
        [
            inst.pos.x.to_bits(),
            inst.pos.y.to_bits(),
            inst.pos.z.to_bits(),
            inst.right.x.to_bits(),
            inst.right.y.to_bits(),
            inst.right.z.to_bits(),
            inst.forward.x.to_bits(),
            inst.forward.y.to_bits(),
            inst.forward.z.to_bits(),
            inst.up.x.to_bits(),
            inst.up.y.to_bits(),
            inst.up.z.to_bits(),
        ],
    )
}

pub fn merge_tile(params: &TileMergeParams<'_>) -> TileBuildOutput {
    let mut res = TileBuildOutput {
        generation: params.generation,
        level: params.level,
        bx: params.bx,
        by: params.by,
        camera: params.camera,
        ..TileBuildOutput::default()
    };

    let origin = LodVec3::new(
        (params.bx as f32) * params.block_size,
        (params.by as f32) * params.block_size,
        0.0,
    );

    let plan = if params.textured && params.atlas_size >= 64 {
        // Charts are assigned by ascending texture id, never by the order the
        // instances happened to arrive in: two builds of the same set of
        // buildings must bake the same atlas whichever instance was listed
        // first.
        let mut textures: Vec<Arc<TextureEntry>> = params.ordered_textures.to_vec();
        textures.sort_by_key(|t| t.id);
        let p = AtlasPlan::plan(params.atlas_size, &textures);
        if p.chart > 0 {
            Some(p)
        } else {
            None
        }
    } else {
        None
    };
    let is_textured = plan.is_some();

    // Instance order is normalised before anything is merged, so the vertex and
    // triangle order of every part is a function of the set of instances, not
    // of the list order the caller produced. Duplicate instances compare equal
    // and are interchangeable.
    let mut ordered_items: Vec<&ResolvedTileItem> = params.items.iter().collect();
    ordered_items.sort_by_key(|item| instance_sort_key(&item.instance));

    let mut parts: [[PartBuild; LOD_LIT_CLASSES]; LOD_ALPHA_CLASSES] = Default::default();
    let mut cell = params.cell_size.max(0.1);

    for item in params.items {
        if item.is_dff() {
            res.used_mesh_count += 1;
        } else {
            res.used_silhouette_count += 1;
        }
    }

    // Up to 4 attempts, doubling `cell` if total vertices exceed MAX_TILE_VERTICES (32768).
    for attempt in 0..4 {
        for cls in 0..LOD_ALPHA_CLASSES {
            for lit in 0..LOD_LIT_CLASSES {
                parts[cls][lit].clear();
            }
        }

        for item in &ordered_items {
            let mesh = item.mesh();
            if mesh.tri.is_empty() || mesh.pos.is_empty() {
                continue;
            }
            merge_surfaces_into_parts(
                &mut parts,
                plan.as_ref(),
                &item.instance,
                mesh,
                origin,
                params.block_size,
                cell,
                params.peel_radius,
                params.inset,
                params.camera,
                is_textured,
            );
        }

        if total_part_vertices(&parts) <= MAX_TILE_VERTICES || attempt == 3 {
            break;
        }
        cell *= 2.0;
    }

    for cls in 0..LOD_ALPHA_CLASSES {
        for lit in 0..LOD_LIT_CLASSES {
            let emitted = emit_part(&parts[cls][lit]);
            res.total_vertices += emitted.pos.len() as u32;
            res.total_triangles += emitted.tri.len() as u32;
            res.parts[cls][lit] = emitted;
        }
    }

    let had_building_tris = res.total_triangles > 0;
    if params.emit_floor {
        emit_coast_clipped_floor(&mut res, origin, params.block_size, params.water_mask);
    }

    res.floor_only = !had_building_tris && res.total_triangles > 0;
    res.stage = if res.total_triangles == 0 {
        LodChunkStage::Empty
    } else if !had_building_tris {
        LodChunkStage::Apron
    } else if res.used_silhouette_count > 0 {
        LodChunkStage::Silhouette
    } else {
        LodChunkStage::Merged
    };

    if let Some(ref ap) = plan {
        res.atlas = build_atlas_with_mips(ap);
    }

    res
}
