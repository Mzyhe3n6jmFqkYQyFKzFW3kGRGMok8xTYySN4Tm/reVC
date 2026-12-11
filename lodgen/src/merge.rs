use std::sync::Arc;
use crate::atlas::{build_atlas_with_mips, AtlasPlan, BuiltAtlas, TextureEntry};
use crate::cluster::{ClusterAccum, PartBuild};
use crate::types::{
    clamp_byte, cluster_key, LodChunkInstance, LodChunkStage, LodTileInstance, LodTri, LodVec3,
    MaterialEntry, MeshData, LOD_ALPHA_ADD, LOD_ALPHA_BLEND, LOD_ALPHA_CLASSES, LOD_ALPHA_CUTOUT,
    LOD_ALPHA_OPAQUE, LOD_CHUNK_ALPHA_CLASSES, LOD_FLOOR_MAT, LOD_LIT_CLASSES, LOD_LIT_OFF,
    MAX_CHUNK_PART_VERTICES, MAX_TILE_VERTICES, NO_WATER,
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
    /// Returns true if `(world_x, world_y)` is covered by land: either the mask
    /// says `NO_WATER` there, or the point is outside the mask altogether.
    ///
    /// Outside is land on purpose. The raster is built from the game's own
    /// coast data, so it knows every coastline inside it; a point beyond it has
    /// no coast information at all, and leaving such a tile without a floor is
    /// exactly the magenta hole this floor exists to close (maps from mods
    /// extend past the vanilla raster). The sea outside the raster is covered by
    /// `CWaterLevel` to its own draw distance, so an apron under it is not
    /// visible there either.
    ///
    /// When no mask is registered at all (`cells.is_empty()`), everything is
    /// land: a chain with no coast information still has to cover the map.
    pub fn is_land_at(&self, world_x: f32, world_y: f32) -> bool {
        if self.cells.is_empty() || self.width <= 0 || self.height <= 0 || self.cell_size <= 0.0 {
            return true;
        }
        let cx = ((world_x + self.x_offset - self.start_x) / self.cell_size).floor() as i32;
        let cy = ((world_y - self.start_y) / self.cell_size).floor() as i32;
        let mx = cx - self.x0;
        let my = cy - self.y0;
        if mx < 0 || mx >= self.width || my < 0 || my >= self.height {
            return true;
        }
        let idx = (mx as usize) * (self.height as usize) + (my as usize);
        self.cells.get(idx).copied().unwrap_or(0) == NO_WATER
    }

    /// Whether the raster has anything to say about a tile at all. A tile clear
    /// of it has no coast to clip to, and its own "outside reads as land" answer
    /// is not information about the ground there.
    pub fn covers_tile(&self, origin: LodVec3, block_size: f32) -> bool {
        if self.cells.is_empty() || self.width <= 0 || self.height <= 0 || self.cell_size <= 0.0 {
            return true; // no raster at all: every tile is its business
        }
        let x0 = self.start_x + (self.x0 as f32) * self.cell_size - self.x_offset;
        let x1 = x0 + (self.width as f32) * self.cell_size;
        let y0 = self.start_y + (self.y0 as f32) * self.cell_size;
        let y1 = y0 + (self.height as f32) * self.cell_size;
        origin.x < x1 && origin.x + block_size > x0 && origin.y < y1 && origin.y + block_size > y0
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

/// Which alpha class a merged triangle is allowed to land in.
///
/// The tile path keeps whatever the driver classified, because a tile is drawn
/// in every band and blended glass is still glass at 600 m. A chunk is the far
/// field's one merged model, and a blended surface there is a surface the depth
/// buffer cannot resolve: it is drawn opaque instead, with its own texture, so a
/// window reads as a window rather than as a hole through the building. Additive
/// geometry is not a surface at all - it is light - so the chunk path leaves it
/// in its own class and the bake drops it, counting what it refused.
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub enum AlphaPolicy {
    Keep,
    OpaqueAndCutout,
}

#[inline]
fn alpha_class_for(mat: &MaterialEntry, policy: AlphaPolicy) -> usize {
    let declared = mat.alpha_class as usize;
    match policy {
        AlphaPolicy::Keep => declared.min(LOD_ALPHA_CLASSES - 1),
        AlphaPolicy::OpaqueAndCutout => match declared {
            LOD_ALPHA_CUTOUT => LOD_ALPHA_CUTOUT,
            LOD_ALPHA_ADD => LOD_ALPHA_ADD,
            _ => LOD_ALPHA_OPAQUE,
        },
    }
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
    alpha: AlphaPolicy,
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

        let cls = alpha_class_for(mat, alpha);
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

/// Appends the two triangles of an upward-facing quad, both ways round.
///
/// A floor is a horizontal plane, and which way a plane is wound is a property
/// of the backend, not of the floor: a quad wound counter-clockwise seen from
/// above is front-facing in GL, whose viewport has y up, and back-facing in
/// D3D9, whose viewport has y down and whose CULLBACK therefore culls the same
/// winding on screen. Emitting one winding means the ground exists on one
/// backend and is culled on the other, which is what the air view showed: a
/// hole over geometry the resolver had built. Two extra triangles per quad is
/// the whole cost of not having to know which backend is running.
fn push_upward_quad(part: &mut OutPart, base: u16, mat: u16) {
    part.tri.push(LodTri {
        v: [base, base + 1, base + 2],
        mat,
    });
    part.tri.push(LodTri {
        v: [base, base + 2, base + 3],
        mat,
    });
    part.tri.push(LodTri {
        v: [base, base + 2, base + 1],
        mat,
    });
    part.tri.push(LodTri {
        v: [base, base + 3, base + 2],
        mat,
    });
}

/// Emits a coast-clipped land floor over the 8x8 sub-cells of the tile so that
/// gaps between clustered buildings never show the below-horizon background, while
/// ocean sub-cells remain free of artificial brown slabs.
/// The land/water raster and the floor are laid out on the same 8x8 division of
/// a 250 m tile, so a sub-cell is one entry of the floor and one sample of the
/// mask.
const FLOOR_SUB: usize = 8;

/// How far below a tile's median land bottom a model's own bottom may be before
/// it stops counting as ground for the sub-cell it stands in. A street, a wharf
/// and a beach through one tile vary by a few metres; anything tens of metres
/// down is a seabed, a sunk stand-in or a cable, not the surface the tile is
/// covering.
const FLOOR_BELOW_GROUND: f32 = 20.0;

/// How far above the engine's own water level the chain draws the sea and the
/// shore floor. The engine's water is drawn after the chain and keeps its depth,
/// so a chain surface under that level is never the surface you see: the water's
/// own depth decides, and at a shallow angle its colour is the sky it reflects -
/// a field of horizon colour where the sea is. Above it, the chain's sea is the
/// sea, which is what these quads exist for.
const SEA_ABOVE_WATER: f32 = 0.10;

/// What the land models of one tile say about the ground: the lowest point of a
/// land model in each sub-cell, their average colour, and how many contributed.
#[derive(Clone, Debug, Default)]
struct LandFloor {
    low: [[Option<f32>; FLOOR_SUB]; FLOOR_SUB],
    tone: LodVec3,
    models: usize,
}

fn land_floor_of(items: &[&ResolvedTileItem], origin: LodVec3, block_size: f32) -> LandFloor {
    let step = block_size / (FLOOR_SUB as f32);
    let mut floor = LandFloor {
        low: [[None; FLOOR_SUB]; FLOOR_SUB],
        tone: LodVec3::new(0.0, 0.0, 0.0),
        models: 0,
    };

    for item in items {
        if item.instance.water != 0 {
            continue;
        }
        let mesh = item.mesh();
        let inst = &item.instance;
        for p in &mesh.pos {
            let w = LodVec3::new(
                inst.pos.x + inst.right.x * p.x + inst.forward.x * p.y + inst.up.x * p.z,
                inst.pos.y + inst.right.y * p.x + inst.forward.y * p.y + inst.up.y * p.z,
                inst.pos.z + inst.right.z * p.x + inst.forward.z * p.y + inst.up.z * p.z,
            );
            if !w.x.is_finite() || !w.y.is_finite() || !w.z.is_finite() {
                continue;
            }
            let ix = ((w.x - origin.x) / step).floor();
            let iy = ((w.y - origin.y) / step).floor();
            if ix < 0.0 || iy < 0.0 || ix >= FLOOR_SUB as f32 || iy >= FLOOR_SUB as f32 {
                continue;
            }
            let (ix, iy) = (ix as usize, iy as usize);
            let slot = &mut floor.low[iy][ix];
            *slot = Some(match *slot {
                Some(z) if z < w.z => z,
                _ => w.z,
            });
        }
        if let Some(mat) = mesh.materials.first() {
            floor.tone.x += (mat.avg_rgb[0] as f32) / 255.0;
            floor.tone.y += (mat.avg_rgb[1] as f32) / 255.0;
            floor.tone.z += (mat.avg_rgb[2] as f32) / 255.0;
            floor.models += 1;
        }
    }
    floor
}

/// Emits a coast-clipped land floor over the 8x8 sub-cells of the tile so that
/// gaps between clustered buildings never show the below-horizon background, while
/// ocean sub-cells remain free of artificial brown slabs.

fn emit_coast_clipped_floor(
    res: &mut TileBuildOutput,
    origin: LodVec3,
    block_size: f32,
    water_mask: Option<&WaterMaskGrid>,
    land_floor: &LandFloor,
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

    // The tone is the land models' colour when the tile has any: the seabed's
    // green is not the colour of the street it lies under, and it is what made
    // the coast read as a lime fringe. A tile whose visible geometry is all
    // water keeps the average it computed above.
    if land_floor.models > 0 && land_floor.tone.magnitude() > 0.0 {
        tone = land_floor.tone.scale(1.0 / (land_floor.models as f32));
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

    // The floor of a sub-cell is the lowest point of a land model standing in
    // it - a street, a wharf, a building's footprint. Only a land sub-cell with
    // no land model in it at all falls back to the tile's own minimum: that is
    // the case a chunk of scattered buildings leaves behind, and leaving it
    // without a floor is what opened the ground up, so it keeps the old answer.
    // A sub-cell with no land model of its own takes the tile's median land
    // bottom, never the tile minimum: that minimum is a seabed and a floor 300 m
    // under the street is a hole with extra steps.
    let mut bottoms: Vec<f32> = Vec::new();
    for iy in 0..FLOOR_SUB {
        for ix in 0..FLOOR_SUB {
            if let Some(z) = land_floor.low[iy][ix] {
                bottoms.push(z);
            }
        }
    }
    let fallback = if bottoms.is_empty() {
        low
    } else {
        bottoms.sort_by(|a, b| a.partial_cmp(b).unwrap_or(std::cmp::Ordering::Equal));
        bottoms[bottoms.len() / 2]
    };
    // The floor of a land sub-cell is never below the sea this tile draws: a
    // floor under the water is not a floor, it is a hole with a lid. The sea
    // quads above it then read as a table you can see under at a shallow angle,
    // which is a plate of background across the shore.
    let sea_floor = water_mask.map(|m| m.default_sea_z + SEA_ABOVE_WATER);
    let mut height = [[fallback; FLOOR_SUB]; FLOOR_SUB];
    for iy in 0..FLOOR_SUB {
        for ix in 0..FLOOR_SUB {
            if let Some(z) = land_floor.low[iy][ix] {
                // A model whose bottom is far below the tile's own median land
                // bottom is not standing on this ground: a seabed, a district
                // slab whose stand-in was sunk by its estimated bounds, a cable.
                // Its bottom cannot be the floor here, because a floor that far
                // down is not a floor at all - at a shallow angle it leaves the
                // band it should cover empty, and the background shows through.
                height[iy][ix] = if z < fallback - FLOOR_BELOW_GROUND {
                    fallback
                } else {
                    z
                };
            }
        }
    }
    // Every sub-cell, including the ones that fell back to the tile median: the
    // sea this tile draws is the lowest thing a floor may be.
    if let Some(sea) = sea_floor {
        for iy in 0..FLOOR_SUB {
            for ix in 0..FLOOR_SUB {
                if height[iy][ix] < sea {
                    height[iy][ix] = sea;
                }
            }
        }
    }

    // The lowest surface the tile draws: its own floor at the sea it draws, so
    // every step above it can be closed down to one plane and neighbouring
    // tiles meet instead of leaving a slot between them.
    let skirt_z = sea_floor.unwrap_or_else(|| {
        height.iter().flatten().copied().fold(f32::MAX, f32::min)
    }) - 0.05;

    let r = clamp_byte(tone.x * 255.0);
    let g = clamp_byte(tone.y * 255.0);
    let b = clamp_byte(tone.z * 255.0);

    // Subdivide the 250 m tile into an 8x8 grid (31.25 m sub-cells) and test each
    // sub-cell centre against the water mask, then greedily merge adjacent land cells
    // along X within each row and down the rows that repeat it exactly.
    let step = block_size / (FLOOR_SUB as f32);
    let mut land = [[true; FLOOR_SUB]; FLOOR_SUB];

    if let Some(mask) = water_mask {
        for iy in 0..FLOOR_SUB {
            let wy = origin.y + (iy as f32 + 0.5) * step;
            for ix in 0..FLOOR_SUB {
                let wx = origin.x + (ix as f32 + 0.5) * step;
                land[iy][ix] = mask.is_land_at(wx, wy);
            }
        }
    }
    // A tile clear of the raster with nothing placed in it is open sea: the
    // raster stops at the map's edge, its "outside reads as land" answer is not
    // information about the ground there, and the sea beyond it is exactly where
    // the engine's own water gives out. Such a tile gets the sea over its whole
    // cell instead of an apron of ground painted over open water.
    let empty_of_ground = land_floor.models == 0
        && land_floor.low.iter().all(|row| row.iter().all(|c| c.is_none()));
    let blind = match water_mask {
        Some(mask) => !mask.covers_tile(origin, block_size),
        None => false,
    };
    if empty_of_ground && blind {
        for row in land.iter_mut() {
            for cell in row.iter_mut() {
                *cell = false;
            }
        }
    }

    // One quad per land sub-cell. A greedy merge over the whole 8x8 mask used
    // to turn a district into two or three quads at the *lowest* height of the
    // cells they covered, which is a flat plane cutting through the buildings
    // that stand higher, and one atlas chart stretched across all of it - a
    // sheet of picture over the city. Per cell, the height is the height of the
    // ground under that cell, so the floor follows the streets, and the tone is
    // the tone of that cell's own models.
    let part = &mut res.parts[LOD_ALPHA_OPAQUE][LOD_LIT_OFF];
    if part.pos.is_empty() {
        part.bmin = LodVec3::new(f32::MAX, f32::MAX, f32::MAX);
        part.bmax = LodVec3::new(f32::MIN, f32::MIN, f32::MIN);
    }

    // A texel of the atlas that is a flat tone, not a picture of anything: a
    // floor has no texture of its own, and sampling an arbitrary chart of the
    // atlas stretched the ground into one stretched photograph per cell.
    let flat_uv = [0.004f32, 0.004f32];

    for iy in 0..FLOOR_SUB {
        for ix in 0..FLOOR_SUB {
            if !land[iy][ix] {
                continue;
            }
            if part.pos.len() + 4 > 0xFFFF {
                break;
            }

            let x0 = origin.x + (ix as f32) * step;
            let x1 = x0 + step;
            let y0 = origin.y + (iy as f32) * step;
            let y1 = y0 + step;
            let z = height[iy][ix] - 0.05;
            let base = part.pos.len() as u16;
            let corners = [
                (LodVec3::new(x0, y0, z), flat_uv),
                (LodVec3::new(x1, y0, z), flat_uv),
                (LodVec3::new(x1, y1, z), flat_uv),
                (LodVec3::new(x0, y1, z), flat_uv),
            ];
            for (p, uv) in corners {
                part.bmin = part.bmin.min(p);
                part.bmax = part.bmax.max(p);
                part.pos.push(p);
                part.nrm.push(LodVec3::new(0.0, 0.0, 1.0));
                part.col.extend_from_slice(&[r, g, b, 255]);
                part.uv.extend_from_slice(&uv);
            }
            push_upward_quad(part, base, LOD_FLOOR_MAT);
            res.total_vertices += 4;
            res.total_triangles += 2;

            // Its sides, down to the lowest surface the tile draws, so a step
            // between two cells is a wall and not a way through to the sky.
            if z > skirt_z {
                for (ia, ib) in [(0usize, 1usize), (1, 2), (2, 3), (3, 0)] {
                    let top_a = part.pos[base as usize + ia];
                    let top_b = part.pos[base as usize + ib];
                    let side = part.pos.len() as u16;
                    for p in [
                        LodVec3::new(top_a.x, top_a.y, skirt_z),
                        LodVec3::new(top_b.x, top_b.y, skirt_z),
                        LodVec3::new(top_b.x, top_b.y, z),
                        LodVec3::new(top_a.x, top_a.y, z),
                    ] {
                        part.bmin = part.bmin.min(p);
                        part.bmax = part.bmax.max(p);
                        part.pos.push(p);
                        part.nrm.push(LodVec3::new(0.0, 0.0, 1.0));
                        part.col.extend_from_slice(&[r, g, b, 255]);
                        part.uv.extend_from_slice(&flat_uv);
                    }
                    // Both windings: which way a step faces depends on which
                    // side of it the camera is on.
                    part.tri.push(LodTri { v: [side, side + 1, side + 2], mat: LOD_FLOOR_MAT });
                    part.tri.push(LodTri { v: [side, side + 2, side + 3], mat: LOD_FLOOR_MAT });
                    part.tri.push(LodTri { v: [side, side + 2, side + 1], mat: LOD_FLOOR_MAT });
                    part.tri.push(LodTri { v: [side, side + 3, side + 2], mat: LOD_FLOOR_MAT });
                    res.total_vertices += 4;
                    res.total_triangles += 4;
                }
            }
        }
    }

    // No sea quads: the sea is the engine's, drawn from the one water mask by
    // CWaterLevel at 2400-4000 m. A second surface laid on top of it is a second
    // answer to "where is the sea", and the only thing it can do is fight the
    // first one for depth or paint a sheet of flat tone across the water. A
    // tile that is water and nothing else gets no floor and no sea, and the
    // engine's water covers it.

    // A tile that placed something and still has no surface at all - every
    // instance was dropped as degenerate, or the whole tile is water with no
    // land sub-cell to clip to - gets one flat quad over the whole chunk, which
    // is what the C++ reference draws for the same tile. An empty chunk of the
    // map is the void showing through, and "no chunk is an empty apron" is the
    // invariant this whole floor exists for.
    if res.total_triangles == 0 {
        let mut z = 0.0f32;
        for iy in 0..FLOOR_SUB {
            for ix in 0..FLOOR_SUB {
                let cell = height[iy][ix] - 0.05;
                if cell < z {
                    z = cell;
                }
            }
        }
        let base = part.pos.len() as u16;
        let corners = [
            (LodVec3::new(origin.x, origin.y, z), [0.0, 0.0]),
            (LodVec3::new(origin.x + block_size, origin.y, z), [1.0, 0.0]),
            (
                LodVec3::new(origin.x + block_size, origin.y + block_size, z),
                [1.0, 1.0],
            ),
            (LodVec3::new(origin.x, origin.y + block_size, z), [0.0, 1.0]),
        ];
        for (p, uv) in corners {
            part.bmin = part.bmin.min(p);
            part.bmax = part.bmax.max(p);
            part.pos.push(p);
            part.nrm.push(LodVec3::new(0.0, 0.0, 1.0));
            part.col.extend_from_slice(&[r, g, b, 255]);
            part.uv.extend_from_slice(&uv);
        }
        push_upward_quad(part, base, LOD_FLOOR_MAT);
        res.total_vertices += 4;
        res.total_triangles += 2;
    }

}

/// A model whose stand-in is a billboard: a handful of large upright quads. The
/// far field must not show a tree as a cross of two flat cards, so such a model
/// is drawn from its boot silhouette - a box, which is volume - instead of from
/// its DFF proxy.
pub fn looks_like_cards(mesh: &MeshData) -> bool {
    if mesh.tri.is_empty() || mesh.tri.len() > 24 {
        return false;
    }
    let mut upright = 0.0f32;
    let mut total = 0.0f32;
    for tri in &mesh.tri {
        let (a, b, c) = (tri.v[0] as usize, tri.v[1] as usize, tri.v[2] as usize);
        if a >= mesh.pos.len() || b >= mesh.pos.len() || c >= mesh.pos.len() {
            continue;
        }
        let e1 = mesh.pos[b].sub(mesh.pos[a]);
        let e2 = mesh.pos[c].sub(mesh.pos[a]);
        let cross = LodVec3::new(
            e1.y * e2.z - e1.z * e2.y,
            e1.z * e2.x - e1.x * e2.z,
            e1.x * e2.y - e1.y * e2.x,
        );
        let len = cross.magnitude();
        let area = len * 0.5;
        total += area;
        if len > 1e-6 && (cross.z / len).abs() < 0.3 && area > 2.0 {
            upright += area;
        }
    }
    total > 0.0 && upright / total > 0.6
}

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
                AlphaPolicy::Keep,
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
        let land_floor = land_floor_of(&ordered_items, origin, params.block_size);
        emit_coast_clipped_floor(&mut res, origin, params.block_size, params.water_mask,
                                 &land_floor);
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

// ---------------------------------------------------------------------------
// Chunk bake
//
// A chunk is baked once at level load from the models' own geometry. Everything
// the tile path does to keep the far field from showing a hole - the coast-
// clipped land floor, its skirt walls, the whole-chunk apron, a sea quad - is
// absent here on purpose: the ground a chunk shows is the map's own ground
// models, and the sea is the engine's one water surface. Nothing synthetic is
// emitted, so a chunk cannot paint a sheet of flat tone over the map.
// ---------------------------------------------------------------------------

/// One instance of a chunk bake with the geometry it will be built from.
#[derive(Clone, Debug)]
pub struct ResolvedChunkItem {
    pub instance: LodChunkInstance,
    pub mesh: Arc<MeshData>,
}

#[derive(Clone, Debug, Default)]
pub struct ChunkBuildOutput {
    pub generation: u32,
    pub level: i32,
    pub origin: LodVec3,
    pub size: f32,
    pub total_vertices: u32,
    pub total_triangles: u32,
    /// Instances that contributed geometry to the bake.
    pub used_mesh_count: u32,
    /// Additive triangles the bake refused. Additive geometry is light, not a
    /// surface, so the far field's one merged model does not carry it.
    pub dropped_triangles: u32,
    pub stage: LodChunkStage,
    pub atlas: Option<BuiltAtlas>,
    pub parts: [[OutPart; LOD_LIT_CLASSES]; LOD_CHUNK_ALPHA_CLASSES],
}

impl ChunkBuildOutput {
    /// Geometry bytes of every emitted part: what this chunk costs the driver in
    /// vertex and index buffers.
    pub fn vertex_bytes(&self) -> usize {
        let mut bytes = 0usize;
        for cls in 0..LOD_CHUNK_ALPHA_CLASSES {
            for lit in 0..LOD_LIT_CLASSES {
                let p = &self.parts[cls][lit];
                bytes += p.pos.len() * std::mem::size_of::<LodVec3>()
                    + p.nrm.len() * std::mem::size_of::<LodVec3>()
                    + p.col.len()
                    + p.uv.len() * std::mem::size_of::<f32>()
                    + p.tri.len() * std::mem::size_of::<LodTri>();
            }
        }
        bytes
    }

    /// Bytes of the whole atlas page, mip pyramid included.
    pub fn atlas_bytes(&self) -> usize {
        self.atlas.as_ref().map_or(0, |a| a.rgba_mips.len())
    }
}

pub struct ChunkMergeParams<'a> {
    pub generation: u32,
    pub level: i32,
    pub origin: LodVec3,
    pub size: f32,
    pub cell_size: f32,
    pub inset: f32,
    pub textured: bool,
    pub atlas_size: u32,
    pub items: &'a [ResolvedChunkItem],
    pub ordered_textures: &'a [Arc<TextureEntry>],
}

impl LodChunkInstance {
    /// The transform-only view the surface merger works on.
    fn placement(&self) -> LodTileInstance {
        LodTileInstance {
            model_id: self.model_id,
            right: self.right,
            forward: self.forward,
            up: self.up,
            pos: self.pos,
            clip: self.clip,
            water: 0,
            pad: [0; 2],
        }
    }
}

/// Instance order is normalised before anything is merged, so the vertex and
/// triangle order of every part is a function of the set of instances, not of
/// the order the caller happened to produce. Mesh sizes are the last tie-break,
/// which keeps two instances at the same transform but with different geometry
/// from depending on input order.
fn chunk_instance_sort_key(item: &ResolvedChunkItem) -> (u32, u8, [u32; 12], usize, usize) {
    let inst = &item.instance;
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
        item.mesh.pos.len(),
        item.mesh.tri.len(),
    )
}

fn max_part_vertices(parts: &[[PartBuild; LOD_LIT_CLASSES]; LOD_ALPHA_CLASSES]) -> usize {
    let mut max = 0usize;
    for cls in 0..LOD_ALPHA_CLASSES {
        for lit in 0..LOD_LIT_CLASSES {
            max = max.max(parts[cls][lit].clusters.len());
        }
    }
    max
}

pub fn merge_chunk(params: &ChunkMergeParams<'_>) -> ChunkBuildOutput {
    let mut res = ChunkBuildOutput {
        generation: params.generation,
        level: params.level,
        origin: params.origin,
        size: params.size,
        ..ChunkBuildOutput::default()
    };

    // Exactly one atlas page for the chunk at this level, planned from the
    // chunk's own textures in ascending id order, so two bakes of the same
    // building set lay the same charts out whichever instance came first.
    let plan = if params.textured && params.atlas_size >= 64 {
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

    let mut ordered_items: Vec<&ResolvedChunkItem> = params.items.iter().collect();
    ordered_items.sort_by_key(|item| chunk_instance_sort_key(item));

    for item in &ordered_items {
        if !item.mesh.tri.is_empty() && !item.mesh.pos.is_empty() {
            res.used_mesh_count += 1;
        }
    }

    let mut parts: [[PartBuild; LOD_LIT_CLASSES]; LOD_ALPHA_CLASSES] = Default::default();
    let mut cell = params.cell_size.max(0.1);

    for attempt in 0..4 {
        for cls in 0..LOD_ALPHA_CLASSES {
            for lit in 0..LOD_LIT_CLASSES {
                parts[cls][lit].clear();
            }
        }

        for item in &ordered_items {
            let mesh = item.mesh.as_ref();
            if mesh.tri.is_empty() || mesh.pos.is_empty() {
                continue;
            }
            // No camera and no peel radius: the bake is the same whichever
            // direction the player faces. Clipping still has to happen here,
            // because it is what keeps a district model that spans several
            // chunks from being drawn more than once over the same ground.
            merge_surfaces_into_parts(
                &mut parts,
                plan.as_ref(),
                &item.instance.placement(),
                mesh,
                params.origin,
                params.size,
                cell,
                0.0,
                params.inset,
                LodVec3::default(),
                is_textured,
                AlphaPolicy::OpaqueAndCutout,
            );
        }

        if max_part_vertices(&parts) <= MAX_CHUNK_PART_VERTICES || attempt == 3 {
            break;
        }
        cell *= 2.0;
    }

    // Only the opaque and foliage-cutout classes leave a chunk. Class 2 (blend)
    // is empty by construction - `AlphaPolicy::OpaqueAndCutout` sends every
    // blended surface to opaque, because a blended surface in the far field is a
    // window that reads as a hole. Class 3 (additive) is light, not a surface,
    // so it is counted and dropped instead of being drawn as a plate of flat
    // colour over the map.
    for cls in 0..LOD_ALPHA_CLASSES {
        for lit in 0..LOD_LIT_CLASSES {
            if cls < LOD_CHUNK_ALPHA_CLASSES {
                let emitted = emit_part(&parts[cls][lit]);
                res.total_vertices += emitted.pos.len() as u32;
                res.total_triangles += emitted.tri.len() as u32;
                res.parts[cls][lit] = emitted;
            } else {
                debug_assert!(
                    cls != LOD_ALPHA_BLEND || parts[cls][lit].triangles.is_empty(),
                    "a blended triangle survived the chunk's alpha policy"
                );
                res.dropped_triangles += parts[cls][lit].triangles.len() as u32;
            }
        }
    }

    // A chunk is built from model geometry or not at all: there is no apron
    // stage and no silhouette stage, because a collision box is not a LOD.
    res.stage = if res.total_triangles == 0 {
        LodChunkStage::Empty
    } else {
        LodChunkStage::Merged
    };

    if let Some(ref ap) = plan {
        res.atlas = build_atlas_with_mips(ap);
    }

    res
}
