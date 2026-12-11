use std::os::raw::c_char;

pub const LOD_ALPHA_OPAQUE: usize = 0;
pub const LOD_ALPHA_CUTOUT: usize = 1;
pub const LOD_ALPHA_BLEND: usize = 2;
pub const LOD_ALPHA_ADD: usize = 3;
pub const LOD_ALPHA_CLASSES: usize = 4;

pub const LOD_LIT_OFF: usize = 0;
pub const LOD_LIT_ON: usize = 1;
pub const LOD_LIT_CLASSES: usize = 2;

pub const LOD_LEVELS: usize = 4;
pub const MAX_TILE_VERTICES: usize = 32768;
pub const NO_WATER: i8 = -128;

/// The material index the synthetic grid geometry carries out of the merge: a
/// floor quad is not a building, and the renderer has to be able to draw one
/// without the other (the debug menu's layer switches, and the readback that
/// names a sheet of ground). The install turns this into a second, untextured
/// material of its own.
pub const LOD_FLOOR_MAT: u16 = 0xFFFD;
/// The same for a sea quad. Nothing emits one today - the sea is the engine's
/// one water surface - but the install and the switches understand it, so a
/// surface added later cannot quietly piggyback on the buildings.
pub const LOD_SEA_MAT: u16 = 0xFFFE;

#[repr(i32)]
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub enum LodStatus {
    Ok = 0,
    InvalidArg = -1,
    OutOfMemory = -2,
    EmptyGeometry = -3,
    CacheMiss = -4,
    QueueEmpty = -5,
    Panic = -99,
}

#[repr(u8)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub enum LodChunkStage {
    #[default]
    Empty = 0,
    Apron = 1,
    Silhouette = 2,
    Merged = 3,
}

#[repr(C)]
#[derive(Copy, Clone, Debug, Default, PartialEq)]
pub struct LodVec3 {
    pub x: f32,
    pub y: f32,
    pub z: f32,
}

impl LodVec3 {
    #[inline]
    pub const fn new(x: f32, y: f32, z: f32) -> Self {
        Self { x, y, z }
    }

    #[inline]
    pub fn add(self, o: Self) -> Self {
        Self::new(self.x + o.x, self.y + o.y, self.z + o.z)
    }

    #[inline]
    pub fn sub(self, o: Self) -> Self {
        Self::new(self.x - o.x, self.y - o.y, self.z - o.z)
    }

    #[inline]
    pub fn scale(self, s: f32) -> Self {
        Self::new(self.x * s, self.y * s, self.z * s)
    }

    #[inline]
    pub fn magnitude(self) -> f32 {
        (self.x * self.x + self.y * self.y + self.z * self.z).sqrt()
    }

    #[inline]
    pub fn min(self, o: Self) -> Self {
        Self::new(self.x.min(o.x), self.y.min(o.y), self.z.min(o.z))
    }

    #[inline]
    pub fn max(self, o: Self) -> Self {
        Self::new(self.x.max(o.x), self.y.max(o.y), self.z.max(o.z))
    }
}

#[repr(C)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct LodTri {
    pub v: [u16; 3],
    pub mat: u16,
}

#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct LodMaterialDesc {
    pub alpha_class: u8,
    pub lit: u8,
    pub has_alpha: u8,
    pub pad0: u8,
    pub colour_rgba: [u8; 4],
    pub avg_rgb: [u8; 3],
    pub pad1: u8,
    pub texture_id: u32,
    pub tex_name: [c_char; 32],
}

impl Default for LodMaterialDesc {
    fn default() -> Self {
        Self {
            alpha_class: LOD_ALPHA_OPAQUE as u8,
            lit: LOD_LIT_OFF as u8,
            has_alpha: 0,
            pad0: 0,
            colour_rgba: [255, 255, 255, 255],
            avg_rgb: [255, 255, 255],
            pad1: 0,
            texture_id: 0,
            tex_name: [0; 32],
        }
    }
}

#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct LodMeshInput {
    pub bmin: LodVec3,
    pub bmax: LodVec3,
    pub avg_prelit: LodVec3,
    pub positions: *const LodVec3,
    pub normals: *const LodVec3,
    pub colours_rgba: *const u8,
    pub uvs: *const f32,
    pub triangles: *const LodTri,
    pub materials: *const LodMaterialDesc,
    pub num_vertices: u32,
    pub num_triangles: u32,
    pub num_materials: u32,
}

#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct LodColBox {
    pub bmin: LodVec3,
    pub bmax: LodVec3,
    pub surface: u8,
    pub piece: u8,
    pub pad: [u8; 2],
}

#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct LodColTri {
    pub v: [u16; 3],
    pub surface: u8,
    pub pad: u8,
}

#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct LodColSphere {
    pub center: LodVec3,
    pub radius: f32,
    pub surface: u8,
    pub pad: [u8; 3],
}

#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct LodColSilhouetteDesc {
    pub bmin: LodVec3,
    pub bmax: LodVec3,
    pub boxes: *const LodColBox,
    pub num_boxes: u32,
    pub spheres: *const LodColSphere,
    pub num_spheres: u32,
    pub col_vertices: *const LodVec3,
    pub num_col_vertices: u32,
    pub col_triangles: *const LodColTri,
    pub num_col_triangles: u32,
}

#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct LodTextureDesc {
    pub width: u32,
    pub height: u32,
    pub has_alpha: u8,
    pub avg_rgb: [u8; 3],
    pub rgba_pixels: *const u8,
    pub name: [c_char; 32],
}

#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct LodWaterMaskDesc {
    pub cells: *const i8,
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

#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct LodTileInstance {
    pub model_id: u32,
    pub right: LodVec3,
    pub forward: LodVec3,
    pub up: LodVec3,
    pub pos: LodVec3,
    pub clip: u8,
    pub water: u8,
    pub pad: [u8; 2],
}

impl Default for LodTileInstance {
    fn default() -> Self {
        Self {
            model_id: 0,
            right: LodVec3::new(1.0, 0.0, 0.0),
            forward: LodVec3::new(0.0, 1.0, 0.0),
            up: LodVec3::new(0.0, 0.0, 1.0),
            pos: LodVec3::new(0.0, 0.0, 0.0),
            clip: 0,
            water: 0,
            pad: [0; 2],
        }
    }
}

#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct LodTileJobDesc {
    pub generation: u32,
    pub level: i32,
    pub bx: i32,
    pub by: i32,
    pub priority: u8,
    pub textured: u8,
    pub emit_floor: u8,
    pub pad0: u8,
    pub atlas_size: i32,
    pub block_size: f32,
    pub cell_size: f32,
    pub peel_radius: f32,
    pub inset: f32,
    pub camera: LodVec3,
    pub ambient: LodVec3,
    pub instances: *const LodTileInstance,
    pub num_instances: u32,
}

#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct LodPartView {
    pub bmin: LodVec3,
    pub bmax: LodVec3,
    pub positions: *const LodVec3,
    pub normals: *const LodVec3,
    pub colours_rgba: *const u8,
    pub uvs: *const f32,
    pub triangles: *const LodTri,
    pub num_vertices: u32,
    pub num_triangles: u32,
}

impl Default for LodPartView {
    fn default() -> Self {
        Self {
            bmin: LodVec3::new(0.0, 0.0, 0.0),
            bmax: LodVec3::new(0.0, 0.0, 0.0),
            positions: std::ptr::null(),
            normals: std::ptr::null(),
            colours_rgba: std::ptr::null(),
            uvs: std::ptr::null(),
            triangles: std::ptr::null(),
            num_vertices: 0,
            num_triangles: 0,
        }
    }
}

#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct LodTileOutputView {
    pub generation: u32,
    pub level: i32,
    pub bx: i32,
    pub by: i32,
    pub camera: LodVec3,
    pub total_vertices: u32,
    pub total_triangles: u32,
    pub used_mesh_count: u32,
    pub used_silhouette_count: u32,
    pub stage: u8,
    pub floor_only: u8,
    pub pad: [u8; 2],
    pub atlas_base_size: u32,
    pub atlas_mip_count: u32,
    pub atlas_rgba_mips: *const u8,
    pub atlas_total_bytes: usize,
    pub parts: [[LodPartView; LOD_LIT_CLASSES]; LOD_ALPHA_CLASSES],
}

impl Default for LodTileOutputView {
    fn default() -> Self {
        Self {
            generation: 0,
            level: 0,
            bx: 0,
            by: 0,
            camera: LodVec3::default(),
            total_vertices: 0,
            total_triangles: 0,
            used_mesh_count: 0,
            used_silhouette_count: 0,
            stage: LodChunkStage::Empty as u8,
            floor_only: 0,
            pad: [0; 2],
            atlas_base_size: 0,
            atlas_mip_count: 0,
            atlas_rgba_mips: std::ptr::null(),
            atlas_total_bytes: 0,
            parts: [[LodPartView::default(); LOD_LIT_CLASSES]; LOD_ALPHA_CLASSES],
        }
    }
}

#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct LodMemoryStats {
    pub silhouette_bytes: usize,
    pub texture_pixel_bytes: usize,
    pub proxy_mesh_bytes: usize,
    pub registered_silhouettes: u32,
    pub registered_textures: u32,
    pub ready_proxies: [u32; LOD_LEVELS],
    pub pending_jobs: u32,
    pub completed_jobs: u32,
    pub card_models: u32,
}

// Owned Rust representation of a mesh (either source snapshot or clustered stand-in).
#[derive(Clone, Debug, Default)]
pub struct MeshData {
    pub bmin: LodVec3,
    pub bmax: LodVec3,
    pub avg_prelit: LodVec3,
    pub pos: Vec<LodVec3>,
    pub nrm: Vec<LodVec3>,
    pub col: Vec<u8>, // 4 bytes (RGBA) per vertex
    pub uv: Vec<f32>, // 2 floats (u, v) per vertex
    pub tri: Vec<LodTri>,
    pub materials: Vec<MaterialEntry>,
}

impl MeshData {
    pub fn byte_size(&self) -> usize {
        self.pos.len() * std::mem::size_of::<LodVec3>()
            + self.nrm.len() * std::mem::size_of::<LodVec3>()
            + self.col.len()
            + self.uv.len() * std::mem::size_of::<f32>()
            + self.tri.len() * std::mem::size_of::<LodTri>()
            + self.materials.len() * std::mem::size_of::<MaterialEntry>()
    }
}

#[derive(Clone, Debug)]
pub struct MaterialEntry {
    pub alpha_class: u8,
    pub lit: u8,
    pub has_alpha: u8,
    pub colour_rgba: [u8; 4],
    pub avg_rgb: [u8; 3],
    pub texture_id: u32,
    pub tex_name: String,
}

impl Default for MaterialEntry {
    fn default() -> Self {
        Self {
            alpha_class: LOD_ALPHA_OPAQUE as u8,
            lit: LOD_LIT_OFF as u8,
            has_alpha: 0,
            colour_rgba: [255, 255, 255, 255],
            avg_rgb: [255, 255, 255],
            texture_id: 0,
            tex_name: String::new(),
        }
    }
}

#[inline]
pub fn clamp_byte(v: f32) -> u8 {
    let i = (v + 0.5) as i32;
    i.clamp(0, 255) as u8
}

#[inline]
pub fn cluster_key(x: i32, y: i32, z: i32, mat: u32) -> u64 {
    let kx = (x & 0x3FF) as u64;
    let ky = ((y & 0x3FF) as u64) << 10;
    let kz = ((z & 0x3FF) as u64) << 20;
    let km = ((mat & 0x3FFF) as u64) << 30;
    kx | ky | kz | km
}
