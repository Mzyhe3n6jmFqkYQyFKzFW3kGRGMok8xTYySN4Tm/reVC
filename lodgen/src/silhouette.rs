use crate::types::{
    clamp_byte, LodColBox, LodColTri, LodTri, LodVec3, MaterialEntry, MeshData, LOD_ALPHA_OPAQUE,
    LOD_LIT_ON,
};

#[derive(Clone, Debug, Default)]
pub struct ColSilhouette {
    pub bmin: LodVec3,
    pub bmax: LodVec3,
    pub boxes: Vec<LodColBox>,
    pub col_vertices: Vec<LodVec3>,
    pub col_triangles: Vec<LodColTri>,
}

impl ColSilhouette {
    pub fn byte_size(&self) -> usize {
        std::mem::size_of::<Self>()
            + self.boxes.len() * std::mem::size_of::<LodColBox>()
            + self.col_vertices.len() * std::mem::size_of::<LodVec3>()
            + self.col_triangles.len() * std::mem::size_of::<LodColTri>()
    }
}

/// Maps Vice City `eSurfaceType` IDs (`src/core/SurfaceTable.h`) to a muted
/// prelit RGB tone so collision silhouettes read as roads, grass, sand, or
/// buildings before the DFF arrives.
pub fn surface_type_rgb(surface: u8, model_id: u32) -> [u8; 3] {
    // Small deterministic model-ID variation so adjacent buildings are distinguishable.
    let h = model_id.wrapping_mul(2654435761);
    let jitter = ((h >> 8) & 0x1F) as i32 - 16;
    let base: [i32; 3] = match surface {
        1 => [62, 64, 68],    // SURFACE_TARMAC (asphalt road)
        2 => [56, 86, 48],    // SURFACE_GRASS
        3 | 4 => [84, 72, 56], // SURFACE_GRAVEL / MUD_DRY
        5 => [112, 110, 106], // SURFACE_PAVEMENT
        18 | 33 => [146, 134, 102], // SURFACE_SAND / SAND_BEACH
        19 => [38, 72, 96],   // SURFACE_WATER
        20..=22 => [98, 76, 52], // WOOD
        25 => [46, 78, 42],   // SURFACE_HEDGE
        26 => [92, 88, 82],   // SURFACE_STEEP_CLIFF
        34 => [124, 120, 112], // SURFACE_CONCRETE_BEACH
        _ => [96, 92, 86],    // Default building concrete/masonry
    };
    [
        (base[0] + jitter / 2).clamp(24, 220) as u8,
        (base[1] + jitter / 2).clamp(24, 220) as u8,
        (base[2] + jitter / 2).clamp(24, 220) as u8,
    ]
}

const BOX_FACES: [[usize; 4]; 6] = [
    [0, 1, 3, 2], // -Z bottom
    [4, 6, 7, 5], // +Z top (roof)
    [0, 4, 5, 1], // -Y front
    [2, 3, 7, 6], // +Y back
    [0, 2, 6, 4], // -X left
    [1, 5, 7, 3], // +X right
];

const FACE_NORMALS: [LodVec3; 6] = [
    LodVec3::new(0.0, 0.0, -1.0),
    LodVec3::new(0.0, 0.0, 1.0),
    LodVec3::new(0.0, -1.0, 0.0),
    LodVec3::new(0.0, 1.0, 0.0),
    LodVec3::new(-1.0, 0.0, 0.0),
    LodVec3::new(1.0, 0.0, 0.0),
];

const FACE_SHADE: [f32; 6] = [0.86, 1.06, 0.94, 1.00, 0.90, 0.97];

/// Expands a registered `ColSilhouette` into a `MeshData` in model space so the
/// standard tile surface merger can cluster, shrink, clip, and shade it identically
/// to a DFF proxy.
pub fn silhouette_to_mesh(sil: &ColSilhouette, model_id: u32) -> MeshData {
    let mut mesh = MeshData {
        bmin: sil.bmin,
        bmax: sil.bmax,
        avg_prelit: LodVec3::new(0.45, 0.45, 0.45),
        pos: Vec::new(),
        nrm: Vec::new(),
        col: Vec::new(),
        uv: Vec::new(),
        tri: Vec::new(),
        materials: vec![MaterialEntry {
            alpha_class: LOD_ALPHA_OPAQUE as u8,
            lit: LOD_LIT_ON as u8,
            has_alpha: 0,
            colour_rgba: [255, 255, 255, 255],
            avg_rgb: [255, 255, 255],
            texture_id: 0,
            tex_name: String::new(),
        }],
    };

    // 1. Emit explicit CColBoxes if present.
    for cbox in &sil.boxes {
        append_box_to_mesh(&mut mesh, cbox.bmin, cbox.bmax, cbox.surface, model_id);
    }

    // 2. Emit CColTriangles if present (crucial for terrain, roads, beaches, and compounds).
    for ctri in &sil.col_triangles {
        let i0 = ctri.v[0] as usize;
        let i1 = ctri.v[1] as usize;
        let i2 = ctri.v[2] as usize;
        if i0 >= sil.col_vertices.len()
            || i1 >= sil.col_vertices.len()
            || i2 >= sil.col_vertices.len()
        {
            continue;
        }
        if mesh.pos.len() + 3 > 0xFFFF {
            break;
        }
        let p0 = sil.col_vertices[i0];
        let p1 = sil.col_vertices[i1];
        let p2 = sil.col_vertices[i2];
        let e1 = p1.sub(p0);
        let e2 = p2.sub(p0);
        let cross = LodVec3::new(
            e1.y * e2.z - e1.z * e2.y,
            e1.z * e2.x - e1.x * e2.z,
            e1.x * e2.y - e1.y * e2.x,
        );
        let len = cross.magnitude();
        if len <= 1e-5 {
            continue;
        }
        let nrm = cross.scale(1.0 / len);
        let shade = if nrm.z > 0.5 { 1.04 } else { 0.94 };
        let rgb = surface_type_rgb(ctri.surface, model_id);
        let r = clamp_byte(rgb[0] as f32 * shade);
        let g = clamp_byte(rgb[1] as f32 * shade);
        let b = clamp_byte(rgb[2] as f32 * shade);

        let base = mesh.pos.len() as u16;
        for &p in &[p0, p1, p2] {
            mesh.pos.push(p);
            mesh.nrm.push(nrm);
            mesh.col.extend_from_slice(&[r, g, b, 255]);
            mesh.uv.extend_from_slice(&[0.0, 0.0]);
        }
        mesh.tri.push(LodTri {
            v: [base, base + 1, base + 2],
            mat: 0,
        });
    }

    // 3. Fallback: if both boxes and triangles were empty (e.g. only outer AABB existed),
    // emit a 6-face box from sil.bmin..sil.bmax.
    if mesh.tri.is_empty() {
        let diag = sil.bmax.sub(sil.bmin).magnitude();
        if diag >= 0.05 && diag.is_finite() {
            append_box_to_mesh(&mut mesh, sil.bmin, sil.bmax, 0, model_id);
        }
    }

    mesh
}

fn append_box_to_mesh(
    mesh: &mut MeshData,
    bmin: LodVec3,
    bmax: LodVec3,
    surface: u8,
    model_id: u32,
) {
    if mesh.pos.len() + 24 > 0xFFFF {
        return;
    }
    let rgb = surface_type_rgb(surface, model_id);
    let corners = [
        LodVec3::new(bmin.x, bmin.y, bmin.z),
        LodVec3::new(bmax.x, bmin.y, bmin.z),
        LodVec3::new(bmin.x, bmax.y, bmin.z),
        LodVec3::new(bmax.x, bmax.y, bmin.z),
        LodVec3::new(bmin.x, bmin.y, bmax.z),
        LodVec3::new(bmax.x, bmin.y, bmax.z),
        LodVec3::new(bmin.x, bmax.y, bmax.z),
        LodVec3::new(bmax.x, bmax.y, bmax.z),
    ];

    for (f_idx, face) in BOX_FACES.iter().enumerate() {
        let base = mesh.pos.len() as u16;
        let shade = FACE_SHADE[f_idx];
        let r = clamp_byte(rgb[0] as f32 * shade);
        let g = clamp_byte(rgb[1] as f32 * shade);
        let b = clamp_byte(rgb[2] as f32 * shade);
        let nrm = FACE_NORMALS[f_idx];

        for (c_idx, &k) in face.iter().enumerate() {
            mesh.pos.push(corners[k]);
            mesh.nrm.push(nrm);
            mesh.col.extend_from_slice(&[r, g, b, 255]);
            let u = if c_idx == 1 || c_idx == 2 { 1.0 } else { 0.0 };
            let v = if c_idx >= 2 { 1.0 } else { 0.0 };
            mesh.uv.extend_from_slice(&[u, v]);
        }

        mesh.tri.push(LodTri {
            v: [base, base + 1, base + 2],
            mat: 0,
        });
        mesh.tri.push(LodTri {
            v: [base, base + 2, base + 3],
            mat: 0,
        });
    }
}
