use std::ptr;
use std::slice;

use lodgen::types::{
    LodChunkStage, LodColBox, LodColSilhouetteDesc, LodMaterialDesc, LodMeshInput, LodStatus,
    LodTextureDesc, LodTileInstance, LodTileJobDesc, LodTileOutputView, LodTri, LodVec3,
    LOD_ALPHA_CUTOUT, LOD_ALPHA_OPAQUE, LOD_LIT_OFF, LOD_LIT_ON,
};
use lodgen::worker::LodContext;
use lodgen::{
    lodgen_build_tile_sync, lodgen_context_create, lodgen_context_destroy, lodgen_free_tile_output,
    lodgen_register_silhouette, lodgen_register_texture, lodgen_submit_model_snapshot,
    LodTileOutputHandle,
};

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

/// Builds a multi-material building mesh with `nx * ny * nz` grid subdivisions
/// so it survives clustering at all LOD detail levels.
fn make_subdivided_building(
    size_x: f32,
    size_y: f32,
    size_z: f32,
    steps: usize,
    mats: Vec<LodMaterialDesc>,
    include_zero_area: bool,
) -> SyntheticMesh {
    let half_x = size_x * 0.5;
    let half_y = size_y * 0.5;
    let bmin = LodVec3::new(-half_x, -half_y, 0.0);
    let bmax = LodVec3::new(half_x, half_y, size_z);

    let mut pos = Vec::new();
    let mut nrm = Vec::new();
    let mut col = Vec::new();
    let mut uv = Vec::new();
    let mut tri = Vec::new();
    let nm = mats.len().max(1);

    // Emit a roof grid and 4 wall grids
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

            let base = pos.len() as u16;
            let corners = [
                (LodVec3::new(x0, y0, size_z), [tx0, ty0]),
                (LodVec3::new(x1, y0, size_z), [tx1, ty0]),
                (LodVec3::new(x1, y1, size_z), [tx1, ty1]),
                (LodVec3::new(x0, y1, size_z), [tx0, ty1]),
            ];
            for (p, uvc) in corners {
                pos.push(p);
                nrm.push(LodVec3::new(0.0, 0.0, 1.0));
                col.extend_from_slice(&[220, 210, 200, 255]);
                uv.extend_from_slice(&uvc);
            }
            let mat_id = ((ix + iy) % nm) as u16;
            tri.push(LodTri {
                v: [base, base + 1, base + 2],
                mat: mat_id,
            });
            tri.push(LodTri {
                v: [base, base + 2, base + 3],
                mat: mat_id,
            });
        }
    }

    // Front wall (-Y) and Back wall (+Y)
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

            let base = pos.len() as u16;
            let corners = [
                (LodVec3::new(x0, bmin.y, z0), [tx0, tz0]),
                (LodVec3::new(x1, bmin.y, z0), [tx1, tz0]),
                (LodVec3::new(x1, bmin.y, z1), [tx1, tz1]),
                (LodVec3::new(x0, bmin.y, z1), [tx0, tz1]),
            ];
            for (p, uvc) in corners {
                pos.push(p);
                nrm.push(LodVec3::new(0.0, -1.0, 0.0));
                col.extend_from_slice(&[200, 195, 190, 255]);
                uv.extend_from_slice(&uvc);
            }
            let mat_id = ((ix + iz) % nm) as u16;
            tri.push(LodTri {
                v: [base, base + 1, base + 2],
                mat: mat_id,
            });
            tri.push(LodTri {
                v: [base, base + 2, base + 3],
                mat: mat_id,
            });
        }
    }

    // Back wall (+Y)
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

            let base = pos.len() as u16;
            let corners = [
                (LodVec3::new(x0, bmax.y, z0), [tx0, tz0]),
                (LodVec3::new(x1, bmax.y, z0), [tx1, tz0]),
                (LodVec3::new(x1, bmax.y, z1), [tx1, tz1]),
                (LodVec3::new(x0, bmax.y, z1), [tx0, tz1]),
            ];
            for (p, uvc) in corners {
                pos.push(p);
                nrm.push(LodVec3::new(0.0, 1.0, 0.0));
                col.extend_from_slice(&[200, 195, 190, 255]);
                uv.extend_from_slice(&uvc);
            }
            let mat_id = ((ix + iz) % nm) as u16;
            tri.push(LodTri {
                v: [base, base + 1, base + 2],
                mat: mat_id,
            });
            tri.push(LodTri {
                v: [base, base + 2, base + 3],
                mat: mat_id,
            });
        }
    }

    if include_zero_area {
        // Add degenerate zero-area triangles (collapsed vertices & collinear points)
        let deg_base = pos.len() as u16;
        pos.push(LodVec3::new(0.0, 0.0, 5.0));
        pos.push(LodVec3::new(0.0, 0.0, 5.0));
        pos.push(LodVec3::new(1.0, 1.0, 5.0));
        pos.push(LodVec3::new(2.0, 2.0, 5.0));
        for _ in 0..4 {
            nrm.push(LodVec3::new(0.0, 0.0, 1.0));
            col.extend_from_slice(&[255, 0, 0, 255]);
            uv.extend_from_slice(&[0.5, 0.5]);
        }
        tri.push(LodTri {
            v: [deg_base, deg_base + 1, deg_base + 2],
            mat: 0,
        });
        tri.push(LodTri {
            v: [deg_base, deg_base + 2, deg_base + 3],
            mat: 0,
        });
    }

    SyntheticMesh {
        bmin,
        bmax,
        pos,
        nrm,
        col,
        uv,
        tri,
        mats,
    }
}

/// Checks whether a 2D point `(px, py)` lies inside or on the edge of triangle `(a, b, c)`.
fn point_in_tri_2d(px: f32, py: f32, a: LodVec3, b: LodVec3, c: LodVec3) -> bool {
    let e0 = (px - b.x) * (a.y - b.y) - (a.x - b.x) * (py - b.y);
    let e1 = (px - c.x) * (b.y - c.y) - (b.x - c.x) * (py - c.y);
    let e2 = (px - a.x) * (c.y - a.y) - (c.x - a.x) * (py - a.y);
    let eps = -1e-3;
    (e0 >= eps && e1 >= eps && e2 >= eps) || (e0 <= -eps && e1 <= -eps && e2 <= -eps)
}

/// Asserts that every point on a 16x16 grid over `[x0..x1, y0..y1]` is covered by at least
/// one emitted triangle in the tile output ("no hole in the coverage").
unsafe fn assert_tile_2d_coverage(view: &LodTileOutputView, x0: f32, y0: f32, block_size: f32) {
    let mut tris_2d: Vec<(LodVec3, LodVec3, LodVec3)> = Vec::new();
    for cls in 0..4 {
        for lit in 0..2 {
            let pv = &view.parts[cls][lit];
            if pv.num_vertices == 0 || pv.num_triangles == 0 {
                continue;
            }
            let pos = unsafe { slice::from_raw_parts(pv.positions, pv.num_vertices as usize) };
            let tris = unsafe { slice::from_raw_parts(pv.triangles, pv.num_triangles as usize) };
            for t in tris {
                let a = pos[t.v[0] as usize];
                let b = pos[t.v[1] as usize];
                let c = pos[t.v[2] as usize];
                tris_2d.push((a, b, c));
            }
        }
    }

    assert!(
        !tris_2d.is_empty(),
        "tile ({}, {}) L{} emitted 0 triangles",
        view.bx,
        view.by,
        view.level + 1
    );

    const SAMPLES: usize = 16;
    for iy in 0..SAMPLES {
        let py = y0 + (iy as f32 + 0.5) * (block_size / SAMPLES as f32);
        for ix in 0..SAMPLES {
            let px = x0 + (ix as f32 + 0.5) * (block_size / SAMPLES as f32);
            let covered = tris_2d
                .iter()
                .any(|&(a, b, c)| point_in_tri_2d(px, py, a, b, c));
            assert!(
                covered,
                "Hole detected in tile ({}, {}) L{} at world ({:.1}, {:.1})",
                view.bx,
                view.by,
                view.level + 1,
                px,
                py
            );
        }
    }
}

#[test]
fn test_1_every_material_reachable_from_atlas_and_zero_area_filtered() {
    let mut ctx: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(2, ptr::null(), &mut ctx) },
        LodStatus::Ok
    );

    // Register 3 distinct 16x16 textures with signature RGB colours.
    let tex_colours: [(u32, [u8; 4]); 3] = [
        (10, [220, 40, 40, 255]),   // Brick red
        (20, [40, 180, 60, 255]),   // Palm green (cutout)
        (30, [50, 90, 210, 255]),   // Glass blue
    ];
    for (tid, rgba) in tex_colours {
        let mut pixels = Vec::with_capacity(16 * 16 * 4);
        for _ in 0..(16 * 16) {
            pixels.extend_from_slice(&rgba);
        }
        let desc = LodTextureDesc {
            width: 16,
            height: 16,
            has_alpha: if tid == 20 { 1 } else { 0 },
            avg_rgb: [rgba[0], rgba[1], rgba[2]],
            rgba_pixels: pixels.as_ptr(),
            name: [0; 32],
        };
        assert_eq!(
            unsafe { lodgen_register_texture(ctx, tid, &desc) },
            LodStatus::Ok
        );
    }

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
            texture_id: 20,
            avg_rgb: [40, 180, 60],
            ..Default::default()
        },
        LodMaterialDesc {
            alpha_class: LOD_ALPHA_OPAQUE as u8,
            lit: LOD_LIT_OFF as u8,
            has_alpha: 0,
            texture_id: 30,
            avg_rgb: [50, 90, 210],
            ..Default::default()
        },
    ];

    // Building with zero-area degenerate triangles mixed in.
    let building = make_subdivided_building(40.0, 30.0, 50.0, 6, mats, true);
    let details = [1.0f32, 0.6, 0.35, 0.2];
    assert_eq!(
        unsafe {
            lodgen_submit_model_snapshot(
                ctx,
                100,
                b"hotel_vc\0".as_ptr() as *const _,
                &building.as_input(),
                details.as_ptr(),
            )
        },
        LodStatus::Ok
    );

    let inst = LodTileInstance {
        model_id: 100,
        pos: LodVec3::new(125.0, 125.0, 0.0),
        ..Default::default()
    };
    let job = LodTileJobDesc {
        generation: 1,
        level: 0, // L1
        bx: 0,
        by: 0,
        priority: 0,
        textured: 1,
        emit_floor: 1,
        pad0: 0,
        atlas_size: 128,
        block_size: 250.0,
        cell_size: 1.5,
        peel_radius: 0.0,
        inset: 0.99,
        camera: LodVec3::new(-1000.0, -1000.0, 315.0),
        ambient: LodVec3::new(0.3, 0.3, 0.3),
        instances: &inst,
        num_instances: 1,
    };

    let mut handle: *mut LodTileOutputHandle = ptr::null_mut();
    let mut view = LodTileOutputView::default();
    assert_eq!(
        unsafe { lodgen_build_tile_sync(ctx, &job, &mut handle, &mut view) },
        LodStatus::Ok
    );

    assert_eq!(view.stage, LodChunkStage::Merged as u8);
    assert_eq!(view.atlas_base_size, 128);
    assert_eq!(view.atlas_mip_count, 8); // 128 -> 64 -> 32 -> 16 -> 8 -> 4 -> 2 -> 1
    assert!(!view.atlas_rgba_mips.is_null());

    let atlas_slice =
        unsafe { slice::from_raw_parts(view.atlas_rgba_mips, view.atlas_total_bytes) };

    // Verify that all 3 material signature colours appear in the baked chart atlas
    // and are reachable by the emitted vertex UVs!
    let mut seen_red = false;
    let mut seen_green = false;
    let mut seen_blue = false;

    for cls in 0..4 {
        for lit in 0..2 {
            let pv = &view.parts[cls][lit];
            if pv.num_vertices == 0 {
                continue;
            }
            let uvs = unsafe { slice::from_raw_parts(pv.uvs, (pv.num_vertices * 2) as usize) };
            let tris = unsafe { slice::from_raw_parts(pv.triangles, pv.num_triangles as usize) };
            let pos = unsafe { slice::from_raw_parts(pv.positions, pv.num_vertices as usize) };

            // Ensure no zero-area triangle survived into the output.
            for t in tris {
                let p0 = pos[t.v[0] as usize];
                let p1 = pos[t.v[1] as usize];
                let p2 = pos[t.v[2] as usize];
                let e1 = p1.sub(p0);
                let e2 = p2.sub(p0);
                let cross = LodVec3::new(
                    e1.y * e2.z - e1.z * e2.y,
                    e1.z * e2.x - e1.x * e2.z,
                    e1.x * e2.y - e1.y * e2.x,
                );
                assert!(cross.magnitude() > 1e-5, "Zero-area triangle survived!");
            }

            for v in 0..(pv.num_vertices as usize) {
                let u = uvs[v * 2];
                let tv = uvs[v * 2 + 1];
                assert!(
                    (0.0..=1.0).contains(&u) && (0.0..=1.0).contains(&tv),
                    "UV out of range: ({}, {})",
                    u,
                    tv
                );
                let px = ((u * 128.0).floor() as usize).min(127);
                let py = ((tv * 128.0).floor() as usize).min(127);
                let off = (py * 128 + px) * 4;
                let (r, g, b) = (atlas_slice[off], atlas_slice[off + 1], atlas_slice[off + 2]);
                if r == 220 && g == 40 && b == 40 {
                    seen_red = true;
                }
                if r == 40 && g == 180 && b == 60 {
                    seen_green = true;
                }
                if r == 50 && g == 90 && b == 210 {
                    seen_blue = true;
                }
            }
        }
    }

    assert!(seen_red, "Material 0 (brick red) not reached via vertex UVs in atlas");
    assert!(seen_green, "Material 1 (palm green cutout) not reached via vertex UVs in atlas");
    assert!(seen_blue, "Material 2 (glass blue) not reached via vertex UVs in atlas");

    unsafe {
        lodgen_free_tile_output(handle);
        lodgen_context_destroy(ctx);
    }
}

#[test]
fn test_2_district_size_678x300m_model_crossing_tiles_has_no_holes_or_stretching() {
    let mut ctx: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(2, ptr::null(), &mut ctx) },
        LodStatus::Ok
    );

    // A 678 x 300 m district terrain/airport model placed at (350, 160, 0),
    // reaching across tiles bx in 0..=2 (0..750 m) and by in 0..=1 (0..500 m).
    let mats = vec![LodMaterialDesc::default()];
    let district = make_subdivided_building(678.0, 300.0, 12.0, 24, mats, false);
    let details = [1.0f32, 0.6, 0.35, 0.2];
    assert_eq!(
        unsafe {
            lodgen_submit_model_snapshot(
                ctx,
                200,
                b"airport_district\0".as_ptr() as *const _,
                &district.as_input(),
                details.as_ptr(),
            )
        },
        LodStatus::Ok
    );

    let inst = LodTileInstance {
        model_id: 200,
        pos: LodVec3::new(350.0, 160.0, 0.0),
        clip: 1, // crosses tile boundaries
        ..Default::default()
    };

    let mut total_district_tris = 0u32;
    for by in 0..=1 {
        for bx in 0..=2 {
            let job = LodTileJobDesc {
                generation: 1,
                level: 3, // L4 (32m cell + floor)
                bx,
                by,
                priority: 0,
                textured: 0,
                emit_floor: 1,
                pad0: 0,
                atlas_size: 0,
                block_size: 250.0,
                cell_size: 32.0,
                peel_radius: 0.0,
                inset: 0.99,
                camera: LodVec3::new(-2000.0, -2000.0, 315.0),
                ambient: LodVec3::new(0.25, 0.25, 0.25),
                instances: &inst,
                num_instances: 1,
            };

            let mut handle: *mut LodTileOutputHandle = ptr::null_mut();
            let mut view = LodTileOutputView::default();
            assert_eq!(
                unsafe { lodgen_build_tile_sync(ctx, &job, &mut handle, &mut view) },
                LodStatus::Ok
            );

            // 1. Every tile covered by the district model must have building triangles
            //    (not floor_only) and zero holes in 2D coverage.
            assert_eq!(view.floor_only, 0, "Tile ({}, {}) resolved to floor_only!", bx, by);
            unsafe {
                assert_tile_2d_coverage(
                    &view,
                    (bx as f32) * 250.0,
                    (by as f32) * 250.0,
                    250.0,
                );
            }

            // 2. Verify that clipped district geometry stays bounded inside this tile's
            //    neighbourhood and never stretches across the map.
            let pv = &view.parts[LOD_ALPHA_OPAQUE][LOD_LIT_OFF];
            let tile_min_x = (bx as f32) * 250.0 - 40.0;
            let tile_max_x = ((bx + 1) as f32) * 250.0 + 40.0;
            let tile_min_y = (by as f32) * 250.0 - 40.0;
            let tile_max_y = ((by + 1) as f32) * 250.0 + 40.0;
            assert!(
                pv.bmin.x >= tile_min_x && pv.bmax.x <= tile_max_x,
                "Tile ({}, {}) X bounds [{}, {}] stretched outside [{}, {}]",
                bx,
                by,
                pv.bmin.x,
                pv.bmax.x,
                tile_min_x,
                tile_max_x
            );
            assert!(
                pv.bmin.y >= tile_min_y && pv.bmax.y <= tile_max_y,
                "Tile ({}, {}) Y bounds [{}, {}] stretched outside [{}, {}]",
                bx,
                by,
                pv.bmin.y,
                pv.bmax.y,
                tile_min_y,
                tile_max_y
            );

            total_district_tris += view.total_triangles;
            unsafe {
                lodgen_free_tile_output(handle);
            }
        }
    }
    assert!(total_district_tris >= 24);

    unsafe {
        lodgen_context_destroy(ctx);
    }
}

#[test]
fn test_3_inset_shrinks_about_each_object_centre_not_tile_centre() {
    let mut ctx: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(1, ptr::null(), &mut ctx) },
        LodStatus::Ok
    );

    // 20x20x40 m building placed near the far corner of tile (0, 0) at (220, 220, 0).
    // Model-space bounds are [-10..10, -10..10, 0..40], so world object centre is (220, 220, 20).
    let mats = vec![LodMaterialDesc::default()];
    let tower = make_subdivided_building(20.0, 20.0, 40.0, 4, mats, false);
    let details = [3.0f32, 3.0, 3.0, 3.0];
    assert_eq!(
        unsafe {
            lodgen_submit_model_snapshot(
                ctx,
                300,
                b"corner_tower\0".as_ptr() as *const _,
                &tower.as_input(),
                details.as_ptr(),
            )
        },
        LodStatus::Ok
    );

    let inst = LodTileInstance {
        model_id: 300,
        pos: LodVec3::new(220.0, 220.0, 0.0),
        ..Default::default()
    };

    let build_with_inset = |inset: f32| -> (LodVec3, LodVec3) {
        let job = LodTileJobDesc {
            generation: 1,
            level: 0,
            bx: 0,
            by: 0,
            priority: 0,
            textured: 0,
            emit_floor: 0,
            pad0: 0,
            atlas_size: 0,
            block_size: 250.0,
            cell_size: 0.5,
            peel_radius: 0.0,
            inset,
            camera: LodVec3::new(-1000.0, -1000.0, 0.0),
            ambient: LodVec3::default(),
            instances: &inst,
            num_instances: 1,
        };
        let mut handle: *mut LodTileOutputHandle = ptr::null_mut();
        let mut view = LodTileOutputView::default();
        assert_eq!(
            unsafe { lodgen_build_tile_sync(ctx, &job, &mut handle, &mut view) },
            LodStatus::Ok
        );
        let pv = &view.parts[LOD_ALPHA_OPAQUE][LOD_LIT_OFF];
        let bounds = (pv.bmin, pv.bmax);
        unsafe {
            lodgen_free_tile_output(handle);
        }
        bounds
    };

    let (bmin_full, bmax_full) = build_with_inset(1.0);
    let (bmin_shrunk, bmax_shrunk) = build_with_inset(0.90);

    let centre_full = bmin_full.add(bmax_full).scale(0.5);
    let centre_shrunk = bmin_shrunk.add(bmax_shrunk).scale(0.5);

    // 1. The object's world centre (~220, 220, 20) must NOT drift toward the tile centre (125, 125)!
    assert!(
        (centre_full.x - centre_shrunk.x).abs() < 0.05
            && (centre_full.y - centre_shrunk.y).abs() < 0.05
            && (centre_full.z - centre_shrunk.z).abs() < 0.05,
        "Object centre shifted from {:?} to {:?} under inset shrink!",
        centre_full,
        centre_shrunk
    );

    // 2. The shrunk bounding box must sit strictly inside the unshrunk bounding box on all axes.
    assert!(bmin_shrunk.x > bmin_full.x && bmax_shrunk.x < bmax_full.x);
    assert!(bmin_shrunk.y > bmin_full.y && bmax_shrunk.y < bmax_full.y);
    assert!(bmin_shrunk.z > bmin_full.z && bmax_shrunk.z < bmax_full.z);

    unsafe {
        lodgen_context_destroy(ctx);
    }
}

#[test]
fn test_4_ladder_coverage_and_silhouette_to_merged_transition() {
    let mut ctx: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(2, ptr::null(), &mut ctx) },
        LodStatus::Ok
    );

    // Register 4 buildings via boot-time collision silhouettes ONLY (no DFF loaded yet).
    for model_id in 401..=404 {
        let cbox = LodColBox {
            bmin: LodVec3::new(-15.0, -15.0, 0.0),
            bmax: LodVec3::new(15.0, 15.0, 35.0),
            surface: 0,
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
            unsafe { lodgen_register_silhouette(ctx, model_id, &sil) },
            LodStatus::Ok
        );
    }

    let instances = [
        LodTileInstance {
            model_id: 401,
            pos: LodVec3::new(60.0, 60.0, 0.0),
            ..Default::default()
        },
        LodTileInstance {
            model_id: 402,
            pos: LodVec3::new(180.0, 60.0, 0.0),
            ..Default::default()
        },
        LodTileInstance {
            model_id: 403,
            pos: LodVec3::new(60.0, 180.0, 0.0),
            ..Default::default()
        },
        LodTileInstance {
            model_id: 404,
            pos: LodVec3::new(180.0, 180.0, 0.0),
            ..Default::default()
        },
    ];

    let cell_sizes = [1.5f32, 4.0, 8.0, 32.0];

    // Phase A: Before DFFs stream in, building L4..L1 from silhouettes must produce
    // SILHOUETTE stage (never floor_only) and 100% 2D tile coverage at every level.
    for level in (0..4).rev() {
        let job = LodTileJobDesc {
            generation: 1,
            level,
            bx: 0,
            by: 0,
            priority: 0,
            textured: 0,
            emit_floor: 1,
            pad0: 0,
            atlas_size: 0,
            block_size: 250.0,
            cell_size: cell_sizes[level as usize],
            peel_radius: 0.0,
            inset: 0.99,
            camera: LodVec3::new(-1500.0, -1500.0, 315.0),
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
        assert_eq!(view.stage, LodChunkStage::Silhouette as u8);
        assert_eq!(view.used_silhouette_count, 4);
        assert_eq!(view.floor_only, 0);
        unsafe {
            assert_tile_2d_coverage(&view, 0.0, 0.0, 250.0);
            lodgen_free_tile_output(handle);
        }
    }

    // Phase B: Now stream in the DFF snapshots for 401..=404 and verify that
    // the tile upgrades to MERGED, and each finer level has >= triangles of the coarser level
    // while maintaining 100% 2D coverage.
    let mats = vec![LodMaterialDesc::default()];
    let dff = make_subdivided_building(30.0, 30.0, 35.0, 8, mats, false);
    let details = [1.0f32, 0.6, 0.35, 0.2];
    for model_id in 401..=404 {
        assert_eq!(
            unsafe {
                lodgen_submit_model_snapshot(
                    ctx,
                    model_id,
                    b"bldg\0".as_ptr() as *const _,
                    &dff.as_input(),
                    details.as_ptr(),
                )
            },
            LodStatus::Ok
        );
    }

    let mut tris_per_level = [0u32; 4];
    for level in (0..4).rev() {
        let job = LodTileJobDesc {
            generation: 1,
            level,
            bx: 0,
            by: 0,
            priority: 0,
            textured: 0,
            emit_floor: 1,
            pad0: 0,
            atlas_size: 0,
            block_size: 250.0,
            cell_size: cell_sizes[level as usize],
            peel_radius: 0.0,
            inset: 0.99,
            camera: LodVec3::new(-1500.0, -1500.0, 315.0),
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
        assert_eq!(view.stage, LodChunkStage::Merged as u8);
        assert_eq!(view.used_mesh_count, 4);
        assert_eq!(view.used_silhouette_count, 0);
        tris_per_level[level as usize] = view.total_triangles;

        unsafe {
            assert_tile_2d_coverage(&view, 0.0, 0.0, 250.0);
            lodgen_free_tile_output(handle);
        }
    }

    // Finer levels must keep at least as much geometric detail as coarser levels:
    // L1 >= L2 >= L3 >= L4.
    assert!(
        tris_per_level[0] >= tris_per_level[1]
            && tris_per_level[1] >= tris_per_level[2]
            && tris_per_level[2] >= tris_per_level[3],
        "Ladder detail monotonicity violated: {:?}",
        tris_per_level
    );

    unsafe {
        lodgen_context_destroy(ctx);
    }
}

#[test]
fn test_5_empty_chunk_and_determinism() {
    let mut ctx: *mut LodContext = ptr::null_mut();
    assert_eq!(
        unsafe { lodgen_context_create(2, ptr::null(), &mut ctx) },
        LodStatus::Ok
    );

    // Empty chunk with emit_floor = 0 -> LOD_STAGE_EMPTY (0 tris).
    let empty_job = LodTileJobDesc {
        generation: 1,
        level: 3,
        bx: 5,
        by: 5,
        priority: 0,
        textured: 0,
        emit_floor: 0,
        pad0: 0,
        atlas_size: 0,
        block_size: 250.0,
        cell_size: 32.0,
        peel_radius: 0.0,
        inset: 0.99,
        camera: LodVec3::default(),
        ambient: LodVec3::default(),
        instances: ptr::null(),
        num_instances: 0,
    };

    let mut handle: *mut LodTileOutputHandle = ptr::null_mut();
    let mut view = LodTileOutputView::default();
    assert_eq!(
        unsafe { lodgen_build_tile_sync(ctx, &empty_job, &mut handle, &mut view) },
        LodStatus::Ok
    );
    assert_eq!(view.stage, LodChunkStage::Empty as u8);
    assert_eq!(view.total_triangles, 0);
    unsafe {
        lodgen_free_tile_output(handle);
    }

    // Half-land, half-water coastal chunk at tile (0, 0) [0..250, 0..250]:
    // 8x8 water mask cells of 31.25 m starting at (0, 0) with x_offset = 0:
    // mx in 0..4 is land (NO_WATER = -128), mx in 4..8 is ocean (0).
    let mut mask_cells = vec![0i8; 8 * 8];
    for mx in 0..4 {
        for my in 0..8 {
            mask_cells[mx * 8 + my] = lodgen::types::NO_WATER;
        }
    }
    let mask_desc = lodgen::types::LodWaterMaskDesc {
        cells: mask_cells.as_ptr(),
        width: 8,
        height: 8,
        x0: 0,
        y0: 0,
        cell_size: 31.25,
        x_offset: 0.0,
        start_x: 0.0,
        start_y: 0.0,
        default_sea_z: 6.0,
    };
    assert_eq!(
        unsafe { lodgen::lodgen_set_water_mask(ctx, &mask_desc) },
        LodStatus::Ok
    );

    let coastal_job = LodTileJobDesc {
        generation: 1,
        level: 3,
        bx: 0,
        by: 0,
        priority: 0,
        textured: 0,
        emit_floor: 1,
        pad0: 0,
        atlas_size: 0,
        block_size: 250.0,
        cell_size: 32.0,
        peel_radius: 0.0,
        inset: 0.99,
        camera: LodVec3::default(),
        ambient: LodVec3::default(),
        instances: ptr::null(),
        num_instances: 0,
    };
    let mut handle_a: *mut LodTileOutputHandle = ptr::null_mut();
    let mut view_a = LodTileOutputView::default();
    assert_eq!(
        unsafe { lodgen_build_tile_sync(ctx, &coastal_job, &mut handle_a, &mut view_a) },
        LodStatus::Ok
    );
    // An empty tile on a coast is plain ground on its land half and open water
    // on its sea half. The land half carries the land floor, one quad per
    // sub-cell so the ground follows its own height; the sea half carries
    // nothing, because the sea is the engine's one water surface and the chain
    // has no second answer to it.
    let pv_a = &view_a.parts[LOD_ALPHA_OPAQUE][LOD_LIT_OFF];
    assert!(pv_a.num_triangles > 0);
    assert!((pv_a.bmin.x - 0.0).abs() < 1e-3);
    // The land half stops at x = 125: the 8x8 grid is 31.25 m a cell, so the
    // first four columns are land and the floor never reaches over the water.
    assert!((pv_a.bmax.x - 125.0).abs() < 1e-3);
    let pos = unsafe { slice::from_raw_parts(pv_a.positions, pv_a.num_vertices as usize) };
    for p in pos {
        assert!(p.x <= 125.0 + 1e-3);
    }

    // Run the exact same build a second time and assert bit-identical positions.
    let mut handle_b: *mut LodTileOutputHandle = ptr::null_mut();
    let mut view_b = LodTileOutputView::default();
    assert_eq!(
        unsafe { lodgen_build_tile_sync(ctx, &coastal_job, &mut handle_b, &mut view_b) },
        LodStatus::Ok
    );
    let pv_b = &view_b.parts[LOD_ALPHA_OPAQUE][LOD_LIT_OFF];
    let pos_a = unsafe { slice::from_raw_parts(pv_a.positions, pv_a.num_vertices as usize) };
    let pos_b = unsafe { slice::from_raw_parts(pv_b.positions, pv_b.num_vertices as usize) };
    assert_eq!(pos_a, pos_b);

    unsafe {
        lodgen_free_tile_output(handle_a);
        lodgen_free_tile_output(handle_b);
        lodgen_context_destroy(ctx);
    }
}
