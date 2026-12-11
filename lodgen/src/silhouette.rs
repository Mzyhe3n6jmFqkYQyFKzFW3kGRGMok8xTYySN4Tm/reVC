use crate::types::{
    clamp_byte, LodColBox, LodColTri, LodTri, LodVec3, MaterialEntry, MeshData, LOD_ALPHA_OPAQUE,
    LOD_LIT_ON,
};

/// One `CColSphere`, in model space. The C++ descriptor in
/// `src/renderer/LodGenRust.h` has no sphere array yet, so `spheres` arrives
/// empty across the FFI today; the expander supports them so Phase 2 can fill
/// the array without touching this module again.
#[derive(Copy, Clone, Debug, Default)]
pub struct ColSphere {
    pub center: LodVec3,
    pub radius: f32,
    pub surface: u8,
    pub piece: u8,
}

#[derive(Clone, Debug, Default)]
pub struct ColSilhouette {
    pub bmin: LodVec3,
    pub bmax: LodVec3,
    pub boxes: Vec<LodColBox>,
    pub spheres: Vec<ColSphere>,
    pub col_vertices: Vec<LodVec3>,
    pub col_triangles: Vec<LodColTri>,
}

impl ColSilhouette {
    pub fn byte_size(&self) -> usize {
        std::mem::size_of::<Self>()
            + self.boxes.len() * std::mem::size_of::<LodColBox>()
            + self.spheres.len() * std::mem::size_of::<ColSphere>()
            + self.col_vertices.len() * std::mem::size_of::<LodVec3>()
            + self.col_triangles.len() * std::mem::size_of::<LodColTri>()
    }
}

/// The fixed Vice City `eSurfaceType` palette (`src/core/SurfaceTable.h`).
/// A surface type always maps to the same tone, so two tiles that share a
/// surface read as the same material and the A/B comparison has no per-model
/// noise to explain. Values are muted prelit albedo, not textures.
pub fn surface_type_rgb(surface: u8) -> [u8; 3] {
    match surface {
        1 => [62, 64, 68],       // SURFACE_TARMAC
        2 => [56, 86, 48],       // SURFACE_GRASS
        3 => [84, 72, 56],       // SURFACE_GRAVEL
        4 => [88, 74, 58],       // SURFACE_MUD_DRY
        5 => [112, 110, 106],    // SURFACE_PAVEMENT
        6 | 10 => [70, 74, 80],  // SURFACE_CAR / CAR_PANEL
        7 => [96, 120, 132],     // SURFACE_GLASS
        8 => [104, 100, 96],     // SURFACE_TRANSPARENT_CLOTH
        12 | 15 => [92, 96, 100], // SCAFFOLD_POLE / GIRDER
        16 => [88, 92, 94],      // SURFACE_METAL_CHAIN_FENCE
        17 => [120, 116, 110],   // SURFACE_PED
        18 | 33 => [146, 134, 102], // SURFACE_SAND / SAND_BEACH
        19 => [38, 72, 96],      // SURFACE_WATER
        20..=22 => [98, 76, 52], // WOOD_CRATES / WOOD_BENCH / WOOD_SOLID
        23 => [48, 48, 50],      // SURFACE_RUBBER
        24 => [110, 112, 108],   // SURFACE_PLASTIC
        25 => [46, 78, 42],      // SURFACE_HEDGE
        26 => [92, 88, 82],      // SURFACE_STEEP_CLIFF
        27 => [96, 72, 64],      // SURFACE_CONTAINER
        30 => [124, 104, 78],    // SURFACE_CARDBOARDBOX
        31 | 32 => [100, 100, 96], // TRANSPARENT_STONE / METAL_GATE
        34 => [124, 120, 112],   // SURFACE_CONCRETE_BEACH
        _ => [96, 92, 86],       // SURFACE_DEFAULT and everything else
    }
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

const SPHERE_SEGMENTS: usize = 8;

/// A collision box wider than this is the ground a model covers, not a wall: it
/// is drawn as a slab this tall at its own base. A district model 678 m across
/// otherwise stands in front of the whole skyline.
const DISTRICT_SPAN: f32 = 200.0;
const DISTRICT_SLAB: f32 = 1.5;

fn shaded_rgb(surface: u8, shade: f32) -> [u8; 3] {
    let rgb = surface_type_rgb(surface);
    [
        clamp_byte(rgb[0] as f32 * shade),
        clamp_byte(rgb[1] as f32 * shade),
        clamp_byte(rgb[2] as f32 * shade),
    ]
}

/// Expands a registered `ColSilhouette` into a `MeshData` in model space so the
/// standard tile surface merger can cluster, shrink, clip, and shade it exactly
/// like a DFF proxy. Boxes, spheres and collision triangles all contribute, so
/// an instance always has geometry even when only its outer bounds survived.
pub fn silhouette_to_mesh(sil: &ColSilhouette) -> MeshData {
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

    // 1. Explicit CColBox primitives.
    for cbox in &sil.boxes {
        append_box_to_mesh(&mut mesh, cbox.bmin, cbox.bmax, cbox.surface);
    }

    // 2. CColSpheres, as eight-sided prisms: a box would overstate a bush or a
    //    lamp post by its full diameter at every corner.
    for sphere in &sil.spheres {
        if sphere.radius > 0.0 && sphere.radius.is_finite() {
            append_sphere_to_mesh(
                &mut mesh,
                sphere.center,
                sphere.radius,
                sphere.surface,
            );
        }
    }

    // 3. CColTriangles (terrain, roads, beaches and the compound parts of a
    //    model), with the surface type of each triangle carrying the colour.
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
        let [r, g, b] = shaded_rgb(ctri.surface, shade);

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

    // 4. Fallback: only the outer AABB survived collision eviction, so make it
    //    a box rather than dropping the instance entirely.
    if mesh.tri.is_empty() {
        let diag = sil.bmax.sub(sil.bmin).magnitude();
        if diag >= 0.05 && diag.is_finite() {
            append_box_to_mesh(&mut mesh, sil.bmin, sil.bmax, 0);
        }
    }

    mesh
}

fn append_box_to_mesh(mesh: &mut MeshData, bmin: LodVec3, bmax: LodVec3, surface: u8) {
    if mesh.pos.len() + 24 > 0xFFFF {
        return;
    }
    // A model as wide as a district is not a building: its collision box is the
    // ground it covers (an island, the airport tarmac, a golf course). Drawn
    // whole, that box is a wall across the view that hides everything behind it
    // - the downtown skyline disappeared behind one. It is flattened to a slab
    // at its own base instead, which covers the ground it stands for and leaves
    // the sky behind it.
    let mut top = bmax.z;
    let span_x = bmax.x - bmin.x;
    let span_y = bmax.y - bmin.y;
    if span_x > DISTRICT_SPAN || span_y > DISTRICT_SPAN {
        top = bmin.z + DISTRICT_SLAB;
    }
    let bmax = LodVec3::new(bmax.x, bmax.y, top);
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
        let [r, g, b] = shaded_rgb(surface, FACE_SHADE[f_idx]);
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

fn append_sphere_to_mesh(mesh: &mut MeshData, center: LodVec3, radius: f32, surface: u8) {
    // 8 sides * 4 verts + 8 top + 8 bottom.
    if mesh.pos.len() + SPHERE_SEGMENTS * 6 > 0xFFFF {
        return;
    }
    let mut bottom = [LodVec3::default(); SPHERE_SEGMENTS];
    let mut top = [LodVec3::default(); SPHERE_SEGMENTS];
    for k in 0..SPHERE_SEGMENTS {
        let angle = (k as f32) * (std::f32::consts::TAU / SPHERE_SEGMENTS as f32);
        let dx = angle.cos() * radius;
        let dy = angle.sin() * radius;
        bottom[k] = LodVec3::new(center.x + dx, center.y + dy, center.z - radius);
        top[k] = LodVec3::new(center.x + dx, center.y + dy, center.z + radius);
    }

    // Sides.
    let [r, g, b] = shaded_rgb(surface, 0.95);
    for k in 0..SPHERE_SEGMENTS {
        let n = (k + 1) % SPHERE_SEGMENTS;
        let mid = LodVec3::new(
            (bottom[k].x + bottom[n].x) * 0.5 - center.x,
            (bottom[k].y + bottom[n].y) * 0.5 - center.y,
            0.0,
        );
        let len = mid.magnitude();
        let nrm = if len > 1e-6 {
            mid.scale(1.0 / len)
        } else {
            LodVec3::new(0.0, 0.0, 1.0)
        };
        let base = mesh.pos.len() as u16;
        for &p in &[bottom[k], bottom[n], top[n], top[k]] {
            mesh.pos.push(p);
            mesh.nrm.push(nrm);
            mesh.col.extend_from_slice(&[r, g, b, 255]);
            mesh.uv.extend_from_slice(&[0.0, 0.0]);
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

    // Caps: a fan around the first ring vertex, top facing +Z, bottom -Z.
    for (ring, normal, shade, flip) in [
        (&top, LodVec3::new(0.0, 0.0, 1.0), 1.06f32, false),
        (&bottom, LodVec3::new(0.0, 0.0, -1.0), 0.86f32, true),
    ] {
        let [r, g, b] = shaded_rgb(surface, shade);
        let base = mesh.pos.len() as u16;
        for &p in ring.iter() {
            mesh.pos.push(p);
            mesh.nrm.push(normal);
            mesh.col.extend_from_slice(&[r, g, b, 255]);
            mesh.uv.extend_from_slice(&[0.0, 0.0]);
        }
        for k in 1..(SPHERE_SEGMENTS - 1) {
            let k = k as u16;
            let (a, b_idx) = if flip {
                (base + k + 1, base + k)
            } else {
                (base + k, base + k + 1)
            };
            mesh.tri.push(LodTri {
                v: [base, a, b_idx],
                mat: 0,
            });
        }
    }
}
