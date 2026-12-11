// Level-load chunk bake tests: opacity, one atlas page per chunk per level, no
// synthetic floor or sea, determinism under instance permutation, the mip
// pyramid, and the FFI layout. Pure data: nothing here starts the game or
// reaches RenderWare.
use std::mem::{align_of, size_of};
use std::ptr;
use std::slice;

use lodgen::types::{
    LodChunkInstance, LodChunkJobDesc, LodChunkOutputView, LodChunkStage, LodMaterialDesc,
    LodMeshInput, LodStatus, LodTextureDesc, LodTri, LodVec3, LOD_ALPHA_ADD, LOD_ALPHA_BLEND,
    LOD_ALPHA_CUTOUT, LOD_ALPHA_OPAQUE, LOD_CHUNK_ALPHA_CLASSES, LOD_FLOOR_MAT, LOD_LIT_OFF,
    LOD_LIT_ON, LOD_SEA_MAT,
};
use lodgen::worker::LodContext;
use lodgen::{
    lodgen_build_chunk_sync, lodgen_context_create, lodgen_context_destroy,
    lodgen_free_chunk_output, lodgen_register_texture, lodgen_submit_model_snapshot,
    LodChunkOutputHandle,
};

// ---------------------------------------------------------------------------
// The FFI layout, kept as literal numbers on purpose: a change on either side of
// the boundary fails here instead of at the driver.
// ---------------------------------------------------------------------------

#[test]
fn chunk_ffi_layout_matches_the_c_header() {
    assert_eq!(size_of::<LodVec3>(), 12);

    assert_eq!(size_of::<LodChunkInstance>(), 64);
    assert_eq!(align_of::<LodChunkInstance>(), 8);
    assert_eq!(std::mem::offset_of!(LodChunkInstance, model_id), 0);
    assert_eq!(std::mem::offset_of!(LodChunkInstance, right), 4);
    assert_eq!(std::mem::offset_of!(LodChunkInstance, forward), 16);
    assert_eq!(std::mem::offset_of!(LodChunkInstance, up), 28);
    assert_eq!(std::mem::offset_of!(LodChunkInstance, pos), 40);
    assert_eq!(std::mem::offset_of!(LodChunkInstance, clip), 52);
    assert_eq!(std::mem::offset_of!(LodChunkInstance, pad), 53);
    assert_eq!(std::mem::offset_of!(LodChunkInstance, mesh), 56);

    assert_eq!(size_of::<LodChunkJobDesc>(), 56);
    assert_eq!(std::mem::offset_of!(LodChunkJobDesc, level), 4);
    assert_eq!(std::mem::offset_of!(LodChunkJobDesc, atlas_size), 8);
    assert_eq!(std::mem::offset_of!(LodChunkJobDesc, textured), 12);
    assert_eq!(std::mem::offset_of!(LodChunkJobDesc, pad0), 13);
    assert_eq!(std::mem::offset_of!(LodChunkJobDesc, origin), 16);
    assert_eq!(std::mem::offset_of!(LodChunkJobDesc, size), 28);
    assert_eq!(std::mem::offset_of!(LodChunkJobDesc, cell_size), 32);
    assert_eq!(std::mem::offset_of!(LodChunkJobDesc, inset), 36);
    assert_eq!(std::mem::offset_of!(LodChunkJobDesc, instances), 40);
    assert_eq!(std::mem::offset_of!(LodChunkJobDesc, num_instances), 48);

    assert_eq!(size_of::<LodChunkOutputView>(), 368);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, origin), 8);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, size), 20);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, total_vertices), 24);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, dropped_triangles), 36);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, stage), 40);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, atlas_base_size), 44);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, atlas_mip_count), 48);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, atlas_rgba_mips), 56);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, atlas_bytes), 64);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, vertex_bytes), 72);
    assert_eq!(std::mem::offset_of!(LodChunkOutputView, parts), 80);
}

// ---------------------------------------------------------------------------
// Synthetic geometry
// ---------------------------------------------------------------------------

struct SyntheticMesh {
    bmin: LodVec3,
    bmax: LodVec3,
    pos: Vec<LodVec3>,
    nrm: Vec<LodVec3>,
    col: Vec<u8>,
    uv: Vec<f32>,
    tri: Vec<LodTri>,
    mats: Vec<LodMaterialDesc>,
}

impl SyntheticMesh {
    fn as_input(&self) -> LodMeshInput {
        LodMeshInput {
            bmin: self.bmin,
            bmax: self.bmax,
            avg_prelit: LodVec3::new(0.6, 0.6, 0.6),
            positions: self.pos.as_ptr(),
            normals: self.nrm.as_ptr(),
            colours_rgba: self.col.as_ptr(),
            uvs: self.uv.as_ptr(),
            triangles: self.tri.as_ptr(),
            materials: self.mats.as_ptr(),
            num_vertices: self.pos.len() as u32,
            num_triangles: self.tri.len() as u32,
            num_materials: self.mats.len() as u32,
        }
    }
}

/// A subdivided box (roof grid, two wall grids) whose faces cycle through `mats`,
/// so every alpha class the material list names really appears in the geometry.
fn make_building(
    size_x: f32,
    size_y: f32,
    size_z: f32,
    steps: usize,
    mats: &[LodMaterialDesc],
) -> SyntheticMesh {
    let half_x = size_x * 0.5;
    let half_y = size_y * 0.5;
    let bmin = LodVec3::new(-half_x, -half_y, 0.0);
    let bmax = LodVec3::new(half_x, half_y, size_z);
    let nm = mats.len();

    let mut mesh = SyntheticMesh {
        bmin,
        bmax,
        pos: Vec::new(),
        nrm: Vec::new(),
        col: Vec::new(),
        uv: Vec::new(),
        tri: Vec::new(),
        mats: mats.to_vec(),
    };

    let quad = |mesh: &mut SyntheticMesh,
                    corners: [(LodVec3, [f32; 2]); 4],
                    nrm: LodVec3,
                    mat_id: usize| {
        let base = mesh.pos.len() as u16;
        for (p, uvc) in corners {
            mesh.pos.push(p);
            mesh.nrm.push(nrm);
            mesh.col.extend_from_slice(&[220, 210, 200, 255]);
            mesh.uv.extend_from_slice(&uvc);
        }
        mesh.tri.push(LodTri {
            v: [base, base + 1, base + 2],
            mat: mat_id as u16,
        });
        mesh.tri.push(LodTri {
            v: [base, base + 2, base + 3],
            mat: mat_id as u16,
        });
    };

    for iy in 0..steps {
        let ty0 = iy as f32 / steps as f32;
        let ty1 = (iy + 1) as f32 / steps as f32;
        let y0 = bmin.y + ty0 * size_y;
        let y1 = bmin.y + ty1 * size_y;
        for ix in 0..steps {
            let tx0 = ix as f32 / steps as f32;
            let tx1 = (ix + 1) as f32 / steps as f32;
            let x0 = bmin.x + tx0 * size_x;
            let x1 = bmin.x + tx1 * size_x;
            quad(
                &mut mesh,
                [
                    (LodVec3::new(x0, y0, size_z), [tx0, ty0]),
                    (LodVec3::new(x1, y0, size_z), [tx1, ty0]),
                    (LodVec3::new(x1, y1, size_z), [tx1, ty1]),
                    (LodVec3::new(x0, y1, size_z), [tx0, ty1]),
                ],
                LodVec3::new(0.0, 0.0, 1.0),
                (ix + iy) % nm,
            );
        }
    }

    for iz in 0..steps {
        let tz0 = iz as f32 / steps as f32;
        let tz1 = (iz + 1) as f32 / steps as f32;
        let z0 = tz0 * size_z;
        let z1 = tz1 * size_z;
        for ix in 0..steps {
            let tx0 = ix as f32 / steps as f32;
            let tx1 = (ix + 1) as f32 / steps as f32;
            let x0 = bmin.x + tx0 * size_x;
            let x1 = bmin.x + tx1 * size_x;
            quad(
                &mut mesh,
                [
                    (LodVec3::new(x0, bmin.y, z0), [tx0, tz0]),
                    (LodVec3::new(x1, bmin.y, z0), [tx1, tz0]),
                    (LodVec3::new(x1, bmin.y, z1), [tx1, tz1]),
                    (LodVec3::new(x0, bmin.y, z1), [tx0, tz1]),
                ],
                LodVec3::new(0.0, -1.0, 0.0),
                (ix + iz + 1) % nm,
            );
            quad(
                &mut mesh,
                [
                    (LodVec3::new(x0, bmax.y, z0), [tx0, tz0]),
                    (LodVec3::new(x1, bmax.y, z0), [tx1, tz0]),
                    (LodVec3::new(x1, bmax.y, z1), [tx1, tz1]),
                    (LodVec3::new(x0, bmax.y, z1), [tx0, tz1]),
                ],
                LodVec3::new(0.0, 1.0, 0.0),
                (ix + iz + 2) % nm,
            );
        }
    }

    mesh
}

fn solid_rgba(color: [u8; 4], side: u32) -> Vec<u8> {
    let mut pixels = Vec::with_capacity((side * side * 4) as usize);
    for _ in 0..(side * side) {
        pixels.extend_from_slice(&color);
    }
    pixels
}

/// Material indices inside `materials()`, so a triangle's class can be read off
/// the material index in the output.
const MAT_BLEND: usize = 2;
const MAT_ADD: usize = 3;

/// One texture per alpha class, each a signature colour, so which class a
/// triangle came from can be read off the material index in the output.
const MAT_TEX_COLOURS: [[u8; 4]; 4] = [
    [220, 40, 40, 255],  // opaque brick red
    [40, 180, 60, 255],  // foliage cutout green
    [50, 90, 210, 255],  // blended glass blue
    [230, 40, 230, 255], // additive magenta
];

fn materials() -> Vec<LodMaterialDesc> {
    vec![
        LodMaterialDesc {
            alpha_class: LOD_ALPHA_OPAQUE as u8,
            lit: LOD_LIT_ON as u8,
            has_alpha: 0,
            texture_id: 10,
            avg_rgb: [220, 40, 40],
            ..Default::default()
        },
        LodMaterialDesc {
            alpha_class: LOD_ALPHA_CUTOUT as u8,
            lit: LOD_LIT_ON as u8,
            has_alpha: 1,
            texture_id: 11,
            avg_rgb: [40, 180, 60],
            ..Default::default()
        },
        LodMaterialDesc {
            alpha_class: LOD_ALPHA_BLEND as u8,
            lit: LOD_LIT_OFF as u8,
            has_alpha: 1,
            texture_id: 12,
            avg_rgb: [50, 90, 210],
            ..Default::default()
        },
        LodMaterialDesc {
            alpha_class: LOD_ALPHA_ADD as u8,
            lit: LOD_LIT_OFF as u8,
            has_alpha: 1,
            texture_id: 13,
            avg_rgb: [230, 40, 230],
            ..Default::default()
        },
    ]
}

fn register_textures(ctx: *mut LodContext) {
    for (idx, color) in MAT_TEX_COLOURS.iter().enumerate() {
        let pixels = solid_rgba(*color, 16);
        let desc = LodTextureDesc {
            width: 16,
            height: 16,
            has_alpha: if idx >= 1 { 1 } else { 0 },
            avg_rgb: [color[0], color[1], color[2]],
            rgba_pixels: pixels.as_ptr(),
            name: [0; 32],
        };
        assert_eq!(
            unsafe { lodgen_register_texture(ctx, 10 + idx as u32, &desc) },
            LodStatus::Ok
        );
    }
}

/// 64 instances spread over a 1000 m chunk at a spacing no two of them share,
/// each far enough inside the chunk that its own geometry stays inside it. All of
/// them point at `input`, which outlives the job.
fn spread_instances(input: &LodMeshInput) -> Vec<LodChunkInstance> {
    let mut instances = Vec::new();
    for iy in 0..8 {
        for ix in 0..8 {
            instances.push(LodChunkInstance {
                model_id: 1,
                pos: LodVec3::new(
                    -440.0 + ix as f32 * 115.0 + 17.0,
                    -440.0 + iy as f32 * 115.0 + 41.0,
                    0.0,
                ),
                mesh: input,
                ..Default::default()
            });
        }
    }
    instances
}

// ---------------------------------------------------------------------------
// Output snapshots, compared as bytes
// ---------------------------------------------------------------------------

#[derive(PartialEq, Eq, Debug)]
struct PartBytes {
    positions: Vec<u8>,
    normals: Vec<u8>,
    colours: Vec<u8>,
    uvs: Vec<u8>,
    triangles: Vec<u8>,
}

#[derive(Debug)]
struct Snapshot {
    stage: u8,
    used_mesh_count: u32,
    total_vertices: u32,
    total_triangles: u32,
    dropped_triangles: u32,
    atlas_base_size: u32,
    atlas_mip_count: u32,
    atlas_bytes: usize,
    vertex_bytes: usize,
    atlas: Vec<u8>,
    parts: Vec<Vec<PartBytes>>,
}

fn f32_bytes(values: &[f32]) -> Vec<u8> {
    let mut out = Vec::with_capacity(values.len() * 4);
    for v in values {
        out.extend_from_slice(&v.to_bits().to_ne_bytes());
    }
    out
}

unsafe fn snapshot(view: &LodChunkOutputView) -> Snapshot {
    let mut parts = Vec::new();
    for cls in 0..LOD_CHUNK_ALPHA_CLASSES {
        let mut row = Vec::new();
        for lit in 0..2 {
            let pv = &view.parts[cls][lit];
            let nv = pv.num_vertices as usize;
            let nt = pv.num_triangles as usize;
            let (positions, normals, colours, uvs) = if nv == 0 {
                (Vec::new(), Vec::new(), Vec::new(), Vec::new())
            } else {
                let pos = unsafe { slice::from_raw_parts(pv.positions, nv) };
                let nrm = unsafe { slice::from_raw_parts(pv.normals, nv) };
                let col = unsafe { slice::from_raw_parts(pv.colours_rgba, nv * 4) };
                let uv = unsafe { slice::from_raw_parts(pv.uvs, nv * 2) };
                (
                    pos.iter()
                        .flat_map(|p| f32_bytes(&[p.x, p.y, p.z]))
                        .collect(),
                    nrm.iter()
                        .flat_map(|p| f32_bytes(&[p.x, p.y, p.z]))
                        .collect(),
                    col.to_vec(),
                    f32_bytes(uv),
                )
            };
            let tri = if nt == 0 {
                Vec::new()
            } else {
                let tris = unsafe { slice::from_raw_parts(pv.triangles, nt) };
                tris.iter()
                    .flat_map(|t| {
                        let mut b = Vec::with_capacity(8);
                        for v in t.v {
                            b.extend_from_slice(&v.to_ne_bytes());
                        }
                        b.extend_from_slice(&t.mat.to_ne_bytes());
                        b
                    })
                    .collect()
            };
            row.push(PartBytes {
                positions,
                normals,
                colours,
                uvs,
                triangles: tri,
            });
        }
        parts.push(row);
    }

    let atlas = if view.atlas_bytes == 0 || view.atlas_rgba_mips.is_null() {
        Vec::new()
    } else {
        unsafe { slice::from_raw_parts(view.atlas_rgba_mips, view.atlas_bytes) }.to_vec()
    };

    Snapshot {
        stage: view.stage,
        used_mesh_count: view.used_mesh_count,
        total_vertices: view.total_vertices,
        total_triangles: view.total_triangles,
        dropped_triangles: view.dropped_triangles,
        atlas_base_size: view.atlas_base_size,
        atlas_mip_count: view.atlas_mip_count,
        atlas_bytes: view.atlas_bytes,
        vertex_bytes: view.vertex_bytes,
        atlas,
        parts,
    }
}

/// Bytes of a whole mip pyramid: `size`, `size / 2`, ..., down to 1x1.
fn mip_bytes(size: u32) -> usize {
    let mut side = size as usize;
    let mut total = 0usize;
    loop {
        total += side * side * 4;
        if side == 1 {
            return total;
        }
        side /= 2;
    }
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

#[test]
fn chunk_bake_is_opaque_with_one_atlas_page_and_no_floor_or_sea() {
    let mut ctx: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(2, ptr::null(), &mut ctx) },
        LodStatus::Ok
    );
    register_textures(ctx);

    let mats = materials();
    let building = make_building(70.0, 60.0, 45.0, 5, &mats);
    let input = building.as_input();
    let instances = spread_instances(&input);
    let raw_triangles = (building.tri.len() * instances.len()) as u32;

    // The four levels: merge cell and atlas page.
    let levels: [(i32, f32, i32); 4] = [
        (0, 1.5, 512),
        (1, 4.0, 256),
        (2, 8.0, 128),
        (3, 32.0, 64),
    ];

    for (level, cell_size, atlas_size) in levels {
        let make_job = |instances: &[LodChunkInstance]| LodChunkJobDesc {
            generation: 1,
            level,
            atlas_size,
            textured: 1,
            pad0: [0; 3],
            origin: LodVec3::new(-500.0, -500.0, 0.0),
            size: 1000.0,
            cell_size,
            inset: 0.99,
            instances: instances.as_ptr(),
            num_instances: instances.len() as u32,
        };

        let job = make_job(&instances);
        let mut handle: *mut LodChunkOutputHandle = ptr::null_mut();
        let mut view = LodChunkOutputView::default();
        assert_eq!(
            unsafe { lodgen_build_chunk_sync(ctx, &job, &mut handle, &mut view) },
            LodStatus::Ok
        );

        assert_eq!(view.stage, LodChunkStage::Merged as u8, "L{} stage", level + 1);
        assert_eq!(view.origin.x, -500.0);
        assert_eq!(view.origin.y, -500.0);
        assert_eq!(view.size, 1000.0);
        assert_eq!(view.used_mesh_count as usize, instances.len());
        assert!(view.total_triangles > 0, "L{} emitted nothing", level + 1);
        assert!(view.vertex_bytes > 0, "L{} reported no vertex bytes", level + 1);

        // One atlas page, mip pyramid down to 1x1, sized by the level.
        assert_eq!(
            view.atlas_base_size, atlas_size as u32,
            "L{} atlas page",
            level + 1
        );
        assert_eq!(
            view.atlas_mip_count,
            (atlas_size as u32).trailing_zeros() + 1,
            "L{} mip count",
            level + 1
        );
        assert!(!view.atlas_rgba_mips.is_null());
        assert_eq!(
            view.atlas_bytes,
            mip_bytes(atlas_size as u32),
            "L{} atlas is one page",
            level + 1
        );

        // A chunk presents no blended or additive part at all, and the additive
        // geometry of the source is gone rather than reclassified.
        assert_eq!(LOD_CHUNK_ALPHA_CLASSES, 2);
        assert!(
            view.dropped_triangles > 0,
            "L{} kept no record of the additive geometry it refused",
            level + 1
        );

        let mut triangles = 0u32;
        let mut blend_triangles = 0u32;
        let mut additive_triangles = 0u32;
        let mut bmin = LodVec3::new(f32::MAX, f32::MAX, f32::MAX);
        let mut bmax = LodVec3::new(f32::MIN, f32::MIN, f32::MIN);
        for cls in 0..LOD_CHUNK_ALPHA_CLASSES {
            for lit in 0..2 {
                let pv = &view.parts[cls][lit];
                if pv.num_triangles == 0 {
                    continue;
                }
                // The only classes a chunk can carry are opaque and foliage cutout.
                assert!(
                    cls == LOD_CHUNK_ALPHA_CLASSES - 2 || cls == LOD_CHUNK_ALPHA_CLASSES - 1,
                    "L{} emitted alpha class {}",
                    level + 1,
                    cls
                );
                bmin = bmin.min(pv.bmin);
                bmax = bmax.max(pv.bmax);
                let tris =
                    unsafe { slice::from_raw_parts(pv.triangles, pv.num_triangles as usize) };
                for t in tris {
                    // No synthetic floor, no sea: every triangle is a model
                    // surface and carries one of the model's own materials.
                    assert!(
                        t.mat != LOD_FLOOR_MAT && t.mat != LOD_SEA_MAT,
                        "L{} emitted a synthetic floor/sea triangle",
                        level + 1
                    );
                    assert!(
                        (t.mat as usize) < mats.len(),
                        "L{} triangle material {} is not a model material",
                        level + 1,
                        t.mat
                    );
                    if t.mat as usize == MAT_BLEND {
                        blend_triangles += 1;
                    }
                    if t.mat as usize == MAT_ADD {
                        additive_triangles += 1;
                    }
                }
                triangles += pv.num_triangles;
                assert!(
                    !pv.positions.is_null() && !pv.normals.is_null() && !pv.uvs.is_null(),
                    "L{} part {} has no attributes",
                    level + 1,
                    cls
                );
            }
        }
        assert_eq!(triangles, view.total_triangles);
        assert!(
            triangles <= raw_triangles,
            "L{} emitted more triangles ({}) than the models contain ({})",
            level + 1,
            triangles,
            raw_triangles
        );

        // Blended surfaces are folded into the opaque part (they are the glass
        // that must not read as a hole), additive ones are dropped whole.
        assert!(
            blend_triangles > 0,
            "L{} lost the blended surfaces instead of drawing them opaque",
            level + 1
        );
        assert_eq!(
            additive_triangles, 0,
            "L{} emitted additive geometry",
            level + 1
        );

        // Nothing synthetic around the models: every emitted vertex is inside the
        // chunk square, and the chamber is not padded out to its bounds.
        assert!(
            bmin.x >= -500.0 && bmax.x <= 500.0 && bmin.y >= -500.0 && bmax.y <= 500.0,
            "L{} geometry escaped the chunk: {:?} {:?}",
            level + 1,
            bmin,
            bmax
        );
        // The instances reach at most -440 + 7 * 115 + 17 = 382 m plus half the
        // building, so a chunk-wide apron would show up here immediately.
        assert!(
            bmax.x < 440.0 && bmax.y < 460.0,
            "L{} geometry was stretched out to the chunk bounds: {:?}",
            level + 1,
            bmax
        );

        let first = unsafe { snapshot(&view) };
        unsafe {
            lodgen_free_chunk_output(handle);
        }

        // Byte-identical for two instance orders: the bake is a function of the
        // set of instances, not of the order the driver listed them in.
        let mut reversed = instances.clone();
        reversed.reverse();
        let job_reversed = make_job(&reversed);
        let mut handle_reversed: *mut LodChunkOutputHandle = ptr::null_mut();
        let mut view_reversed = LodChunkOutputView::default();
        assert_eq!(
            unsafe {
                lodgen_build_chunk_sync(ctx, &job_reversed, &mut handle_reversed, &mut view_reversed)
            },
            LodStatus::Ok
        );
        let second = unsafe { snapshot(&view_reversed) };
        unsafe {
            lodgen_free_chunk_output(handle_reversed);
        }

        assert_eq!(first.stage, second.stage, "L{} stage differs by order", level + 1);
        assert_eq!(first.total_vertices, second.total_vertices);
        assert_eq!(first.total_triangles, second.total_triangles);
        assert_eq!(first.dropped_triangles, second.dropped_triangles);
        assert_eq!(first.vertex_bytes, second.vertex_bytes);
        assert_eq!(first.atlas_base_size, second.atlas_base_size);
        assert_eq!(first.atlas_mip_count, second.atlas_mip_count);
        assert_eq!(first.atlas_bytes, second.atlas_bytes);
        assert_eq!(
            first.atlas, second.atlas,
            "L{} atlas differs by instance order",
            level + 1
        );
        for (row_a, row_b) in first.parts.iter().zip(second.parts.iter()) {
            for (a, b) in row_a.iter().zip(row_b.iter()) {
                assert_eq!(a, b, "L{} geometry differs by instance order", level + 1);
            }
        }
    }

    unsafe {
        lodgen_context_destroy(ctx);
    }
}

#[test]
fn chunk_with_a_single_instance_still_produces_geometry() {
    let mut ctx: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(1, ptr::null(), &mut ctx) },
        LodStatus::Ok
    );
    register_textures(ctx);

    let mats = materials();
    let building = make_building(40.0, 30.0, 60.0, 5, &mats);
    let input = building.as_input();
    let inst = LodChunkInstance {
        model_id: 7,
        pos: LodVec3::new(120.0, 260.0, 0.0),
        mesh: &input,
        ..Default::default()
    };
    let job = LodChunkJobDesc {
        generation: 1,
        level: 0,
        atlas_size: 128,
        textured: 1,
        pad0: [0; 3],
        origin: LodVec3::new(0.0, 0.0, 0.0),
        size: 1000.0,
        cell_size: 1.5,
        inset: 0.99,
        instances: &inst,
        num_instances: 1,
    };

    let mut handle: *mut LodChunkOutputHandle = ptr::null_mut();
    let mut view = LodChunkOutputView::default();
    assert_eq!(
        unsafe { lodgen_build_chunk_sync(ctx, &job, &mut handle, &mut view) },
        LodStatus::Ok
    );

    assert_eq!(view.stage, LodChunkStage::Merged as u8);
    assert_eq!(view.used_mesh_count, 1);
    assert!(view.total_triangles > 0);
    assert!(view.total_vertices > 0);
    assert!(view.vertex_bytes > 0);
    assert_eq!(view.atlas_base_size, 128);
    assert_eq!(view.atlas_mip_count, 8);

    let mut bmin = LodVec3::new(f32::MAX, f32::MAX, f32::MAX);
    let mut bmax = LodVec3::new(f32::MIN, f32::MIN, f32::MIN);
    let mut triangles = 0u32;
    for cls in 0..LOD_CHUNK_ALPHA_CLASSES {
        for lit in 0..2 {
            let part = &view.parts[cls][lit];
            if part.num_vertices == 0 {
                continue;
            }
            bmin = bmin.min(part.bmin);
            bmax = bmax.max(part.bmax);
            triangles += part.num_triangles;
        }
    }
    assert!(triangles > 0);

    // The geometry sits where the instance put it and nothing else was emitted
    // around it: one building must not arrive with a chunk of ground.
    assert!(
        bmin.x > 120.0 - 21.0 && bmax.x < 120.0 + 21.0,
        "{:?} {:?}",
        bmin,
        bmax
    );
    assert!(
        bmin.y > 260.0 - 16.0 && bmax.y < 260.0 + 16.0,
        "{:?} {:?}",
        bmin,
        bmax
    );
    assert!(bmin.z > -1.0 && bmax.z < 61.0, "{:?} {:?}", bmin, bmax);

    unsafe {
        lodgen_free_chunk_output(handle);
        lodgen_context_destroy(ctx);
    }
}

#[test]
fn chunk_atlas_mip_pyramid_halves_to_one_and_keeps_the_base_average() {
    let mut ctx: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(1, ptr::null(), &mut ctx) },
        LodStatus::Ok
    );
    register_textures(ctx);

    // Two materials only (opaque + cutout), so a 256 page has a 2x2 chart grid
    // with two charts no texture fills: they must come out neutral grey.
    let mats = vec![
        LodMaterialDesc {
            alpha_class: LOD_ALPHA_OPAQUE as u8,
            lit: LOD_LIT_ON as u8,
            has_alpha: 0,
            texture_id: 10,
            avg_rgb: [220, 40, 40],
            ..Default::default()
        },
        LodMaterialDesc {
            alpha_class: LOD_ALPHA_CUTOUT as u8,
            lit: LOD_LIT_ON as u8,
            has_alpha: 1,
            texture_id: 11,
            avg_rgb: [40, 180, 60],
            ..Default::default()
        },
    ];
    let building = make_building(20.0, 20.0, 30.0, 3, &mats);
    let input = building.as_input();
    let instances: Vec<LodChunkInstance> = (0..4)
        .map(|i| LodChunkInstance {
            model_id: 9,
            pos: LodVec3::new(100.0 + i as f32 * 120.0, 100.0, 0.0),
            mesh: &input,
            ..Default::default()
        })
        .collect();

    let job = LodChunkJobDesc {
        generation: 1,
        level: 1,
        atlas_size: 256,
        textured: 1,
        pad0: [0; 3],
        origin: LodVec3::new(0.0, 0.0, 0.0),
        size: 1000.0,
        cell_size: 4.0,
        inset: 0.99,
        instances: instances.as_ptr(),
        num_instances: instances.len() as u32,
    };

    let mut handle: *mut LodChunkOutputHandle = ptr::null_mut();
    let mut view = LodChunkOutputView::default();
    assert_eq!(
        unsafe { lodgen_build_chunk_sync(ctx, &job, &mut handle, &mut view) },
        LodStatus::Ok
    );

    assert_eq!(view.atlas_base_size, 256);
    assert_eq!(view.atlas_mip_count, 9); // 256 -> 128 -> ... -> 1
    assert_eq!(view.atlas_bytes, mip_bytes(256));

    let atlas = unsafe { slice::from_raw_parts(view.atlas_rgba_mips, view.atlas_bytes) };

    // The pyramid halves to 1 and is laid out contiguously, base first.
    let mut offset = 0usize;
    let mut side = 256usize;
    while side >= 1 {
        offset += side * side * 4;
        if side == 1 {
            break;
        }
        side /= 2;
    }
    assert_eq!(offset, view.atlas_bytes);

    let average = |mip: &[u8]| -> f32 {
        let mut sum = 0u64;
        for texel in mip.chunks_exact(4) {
            sum += texel[0] as u64 + texel[1] as u64 + texel[2] as u64;
        }
        sum as f32 / (mip.len() as f32 / 4.0 * 3.0)
    };
    let base_avg = average(&atlas[..256 * 256 * 4]);
    let last_avg = average(&atlas[atlas.len() - 4..]);
    // Integer box filtering loses up to one value per level, so "keeps the base
    // average" is a couple of levels of truncation, not bit equality.
    assert!(
        (base_avg - last_avg).abs() <= 3.0,
        "mip pyramid drifted: base {} vs 1x1 {}",
        base_avg,
        last_avg
    );

    // Unused charts are neutral grey, never white: the chart grid is 2x2 and only
    // two textures fill it, so the bottom-right chart is untouched.
    let chart = 128usize;
    let px = chart + chart / 2;
    let py = chart + chart / 2;
    let off = (py * 256 + px) * 4;
    assert_eq!(
        &atlas[off..off + 4],
        &[128, 128, 128, 255],
        "unused chart is not neutral grey"
    );
    let white = atlas[..256 * 256 * 4]
        .chunks_exact(4)
        .filter(|t| t[0] == 255 && t[1] == 255 && t[2] == 255)
        .count();
    assert_eq!(white, 0, "the atlas page contains white texels");

    unsafe {
        lodgen_free_chunk_output(handle);
        lodgen_context_destroy(ctx);
    }
}

#[test]
fn chunk_uses_the_registered_snapshot_when_no_mesh_is_handed_over() {
    let mut ctx: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(1, ptr::null(), &mut ctx) },
        LodStatus::Ok
    );
    register_textures(ctx);

    let mats = materials();
    let building = make_building(40.0, 30.0, 35.0, 4, &mats);
    let input = building.as_input();
    let details = [1.0f32, 0.6, 0.35, 0.2];
    assert_eq!(
        unsafe {
            lodgen_submit_model_snapshot(
                ctx,
                100,
                b"hotel_vc\0".as_ptr() as *const _,
                &input,
                details.as_ptr(),
            )
        },
        LodStatus::Ok
    );

    let make_job = |inst: &LodChunkInstance| LodChunkJobDesc {
        generation: 1,
        level: 0,
        atlas_size: 128,
        textured: 1,
        pad0: [0; 3],
        origin: LodVec3::new(0.0, 0.0, 0.0),
        size: 1000.0,
        cell_size: 1.5,
        inset: 0.99,
        instances: inst,
        num_instances: 1,
    };

    let inline_inst = LodChunkInstance {
        model_id: 100,
        pos: LodVec3::new(140.0, 180.0, 0.0),
        mesh: &input,
        ..Default::default()
    };
    let snapshot_inst = LodChunkInstance {
        mesh: ptr::null(),
        ..inline_inst
    };

    let build = |inst: &LodChunkInstance| unsafe {
        let mut handle: *mut LodChunkOutputHandle = ptr::null_mut();
        let mut view = LodChunkOutputView::default();
        assert_eq!(
            lodgen_build_chunk_sync(ctx, &make_job(inst), &mut handle, &mut view),
            LodStatus::Ok
        );
        let snapshot = snapshot(&view);
        lodgen_free_chunk_output(handle);
        snapshot
    };

    let inline = build(&inline_inst);
    assert!(inline.total_triangles > 0);
    assert_eq!(inline.used_mesh_count, 1);

    // No mesh in the instance: the model's registered snapshot is used instead,
    // clustered at the level's detail, and it bakes the same chunk.
    let from_snapshot = build(&snapshot_inst);
    assert!(from_snapshot.total_triangles > 0);
    assert_eq!(from_snapshot.used_mesh_count, 1);
    assert_eq!(from_snapshot.total_vertices, inline.total_vertices);
    assert_eq!(from_snapshot.total_triangles, inline.total_triangles);
    assert_eq!(from_snapshot.atlas, inline.atlas);
    for (row_a, row_b) in inline.parts.iter().zip(from_snapshot.parts.iter()) {
        for (a, b) in row_a.iter().zip(row_b.iter()) {
            assert_eq!(a, b, "the snapshot bake differs from the inline mesh bake");
        }
    }

    // A model the context knows nothing about is not invented as a collision box:
    // it contributes nothing and the chunk is empty.
    let unknown_inst = LodChunkInstance {
        model_id: 4242,
        pos: LodVec3::new(10.0, 10.0, 0.0),
        ..Default::default()
    };
    let mut handle: *mut LodChunkOutputHandle = ptr::null_mut();
    let mut view = LodChunkOutputView::default();
    assert_eq!(
        unsafe { lodgen_build_chunk_sync(ctx, &make_job(&unknown_inst), &mut handle, &mut view) },
        LodStatus::Ok
    );
    assert_eq!(view.stage, LodChunkStage::Empty as u8);
    assert_eq!(view.total_triangles, 0);
    assert_eq!(view.used_mesh_count, 0);
    assert_eq!(view.atlas_bytes, 0);
    unsafe {
        lodgen_free_chunk_output(handle);
        lodgen_context_destroy(ctx);
    }
}
