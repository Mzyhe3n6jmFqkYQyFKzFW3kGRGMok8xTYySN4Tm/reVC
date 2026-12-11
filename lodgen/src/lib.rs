pub mod atlas;
pub mod cache;
pub mod cluster;
pub mod merge;
pub mod silhouette;
pub mod types;
pub mod worker;

use std::ffi::CStr;
use std::os::raw::c_char;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::path::PathBuf;
use std::slice;

use crate::atlas::TextureEntry;
use crate::cluster::cluster_model;
use crate::merge::{ChunkBuildOutput, TileBuildOutput, WaterMaskGrid};
use crate::silhouette::{ColSilhouette, ColSphere};
use crate::types::{
    LodChunkInstance, LodChunkJobDesc, LodChunkOutputView, LodColSilhouetteDesc, LodMaterialDesc,
    LodMemoryStats, LodMeshInput, LodPartView, LodStatus, LodTextureDesc, LodTileJobDesc,
    LodTileOutputView, LodWaterMaskDesc, MaterialEntry, MeshData, LOD_ALPHA_CLASSES,
    LOD_CHUNK_ALPHA_CLASSES, LOD_LEVELS, LOD_LIT_CLASSES,
};
use crate::worker::{LodContext, QueuedChunkInstance, QueuedChunkJob, QueuedTileJob};

pub struct LodMeshOutputHandle {
    pub mesh: MeshData,
}

pub struct LodTileOutputHandle {
    pub output: Box<TileBuildOutput>,
}

pub struct LodChunkOutputHandle {
    pub output: Box<ChunkBuildOutput>,
}

fn c_char_slice_to_string(bytes: &[c_char]) -> String {
    let u8_slice: &[u8] =
        unsafe { slice::from_raw_parts(bytes.as_ptr() as *const u8, bytes.len()) };
    let len = u8_slice.iter().position(|&b| b == 0).unwrap_or(u8_slice.len());
    String::from_utf8_lossy(&u8_slice[..len]).into_owned()
}

unsafe fn unpack_mesh_input(input: &LodMeshInput) -> Option<MeshData> {
    let nv = input.num_vertices as usize;
    let nt = input.num_triangles as usize;
    let nm = input.num_materials as usize;
    if nv == 0 || nt == 0 || input.positions.is_null() || input.triangles.is_null() {
        return None;
    }

    let pos = unsafe { slice::from_raw_parts(input.positions, nv).to_vec() };
    let nrm = if !input.normals.is_null() {
        unsafe { slice::from_raw_parts(input.normals, nv).to_vec() }
    } else {
        Vec::new()
    };
    let col = if !input.colours_rgba.is_null() {
        unsafe { slice::from_raw_parts(input.colours_rgba, nv * 4).to_vec() }
    } else {
        vec![255u8; nv * 4]
    };
    let uv = if !input.uvs.is_null() {
        unsafe { slice::from_raw_parts(input.uvs, nv * 2).to_vec() }
    } else {
        Vec::new()
    };
    let tri = unsafe { slice::from_raw_parts(input.triangles, nt).to_vec() };

    let mut materials = Vec::with_capacity(nm.max(1));
    if nm > 0 && !input.materials.is_null() {
        let raw_mats: &[LodMaterialDesc] = unsafe { slice::from_raw_parts(input.materials, nm) };
        for rm in raw_mats {
            materials.push(MaterialEntry {
                alpha_class: rm.alpha_class,
                lit: rm.lit,
                has_alpha: rm.has_alpha,
                colour_rgba: rm.colour_rgba,
                avg_rgb: rm.avg_rgb,
                texture_id: rm.texture_id,
                tex_name: c_char_slice_to_string(&rm.tex_name),
            });
        }
    } else {
        materials.push(MaterialEntry::default());
    }

    Some(MeshData {
        bmin: input.bmin,
        bmax: input.bmax,
        avg_prelit: input.avg_prelit,
        pos,
        nrm,
        col,
        uv,
        tri,
        materials,
    })
}

fn fill_tile_output_view(out: &TileBuildOutput) -> LodTileOutputView {
    let mut view = LodTileOutputView {
        generation: out.generation,
        level: out.level,
        bx: out.bx,
        by: out.by,
        camera: out.camera,
        total_vertices: out.total_vertices,
        total_triangles: out.total_triangles,
        used_mesh_count: out.used_mesh_count,
        used_silhouette_count: out.used_silhouette_count,
        stage: out.stage as u8,
        floor_only: if out.floor_only { 1 } else { 0 },
        pad: [0; 2],
        atlas_base_size: 0,
        atlas_mip_count: 0,
        atlas_rgba_mips: std::ptr::null(),
        atlas_total_bytes: 0,
        parts: [[LodPartView::default(); LOD_LIT_CLASSES]; LOD_ALPHA_CLASSES],
    };

    if let Some(ref atlas) = out.atlas {
        view.atlas_base_size = atlas.base_size;
        view.atlas_mip_count = atlas.mip_count;
        view.atlas_rgba_mips = atlas.rgba_mips.as_ptr();
        view.atlas_total_bytes = atlas.rgba_mips.len();
    }

    for cls in 0..LOD_ALPHA_CLASSES {
        for lit in 0..LOD_LIT_CLASSES {
            let p = &out.parts[cls][lit];
            if p.pos.is_empty() || p.tri.is_empty() {
                continue;
            }
            view.parts[cls][lit] = LodPartView {
                bmin: p.bmin,
                bmax: p.bmax,
                positions: p.pos.as_ptr(),
                normals: if p.nrm.is_empty() {
                    std::ptr::null()
                } else {
                    p.nrm.as_ptr()
                },
                colours_rgba: if p.col.is_empty() {
                    std::ptr::null()
                } else {
                    p.col.as_ptr()
                },
                uvs: if p.uv.is_empty() {
                    std::ptr::null()
                } else {
                    p.uv.as_ptr()
                },
                triangles: p.tri.as_ptr(),
                num_vertices: p.pos.len() as u32,
                num_triangles: p.tri.len() as u32,
            };
        }
    }

    view
}

unsafe fn unpack_tile_job(job: &LodTileJobDesc) -> QueuedTileJob {
    let instances = if job.num_instances > 0 && !job.instances.is_null() {
        unsafe { slice::from_raw_parts(job.instances, job.num_instances as usize).to_vec() }
    } else {
        Vec::new()
    };

    QueuedTileJob {
        generation: job.generation,
        level: job.level,
        bx: job.bx,
        by: job.by,
        priority: job.priority,
        textured: job.textured != 0,
        emit_floor: job.emit_floor != 0,
        atlas_size: job.atlas_size.max(0) as u32,
        block_size: if job.block_size > 0.0 {
            job.block_size
        } else {
            250.0
        },
        cell_size: if job.cell_size > 0.0 {
            job.cell_size
        } else {
            4.0
        },
        peel_radius: job.peel_radius,
        inset: job.inset,
        camera: job.camera,
        ambient: job.ambient,
        instances,
    }
}

fn fill_chunk_output_view(out: &ChunkBuildOutput) -> LodChunkOutputView {
    let mut view = LodChunkOutputView {
        generation: out.generation,
        level: out.level,
        origin: out.origin,
        size: out.size,
        total_vertices: out.total_vertices,
        total_triangles: out.total_triangles,
        used_mesh_count: out.used_mesh_count,
        dropped_triangles: out.dropped_triangles,
        stage: out.stage as u8,
        pad: [0; 3],
        atlas_base_size: 0,
        atlas_mip_count: 0,
        atlas_rgba_mips: std::ptr::null(),
        atlas_bytes: out.atlas_bytes(),
        vertex_bytes: out.vertex_bytes(),
        parts: [[LodPartView::default(); LOD_LIT_CLASSES]; LOD_CHUNK_ALPHA_CLASSES],
    };

    if let Some(ref atlas) = out.atlas {
        view.atlas_base_size = atlas.base_size;
        view.atlas_mip_count = atlas.mip_count;
        view.atlas_rgba_mips = atlas.rgba_mips.as_ptr();
    }

    for cls in 0..LOD_CHUNK_ALPHA_CLASSES {
        for lit in 0..LOD_LIT_CLASSES {
            let p = &out.parts[cls][lit];
            if p.pos.is_empty() || p.tri.is_empty() {
                continue;
            }
            view.parts[cls][lit] = LodPartView {
                bmin: p.bmin,
                bmax: p.bmax,
                positions: p.pos.as_ptr(),
                normals: if p.nrm.is_empty() {
                    std::ptr::null()
                } else {
                    p.nrm.as_ptr()
                },
                colours_rgba: if p.col.is_empty() {
                    std::ptr::null()
                } else {
                    p.col.as_ptr()
                },
                uvs: if p.uv.is_empty() {
                    std::ptr::null()
                } else {
                    p.uv.as_ptr()
                },
                triangles: p.tri.as_ptr(),
                num_vertices: p.pos.len() as u32,
                num_triangles: p.tri.len() as u32,
            };
        }
    }

    view
}

/// Unpacks a chunk job, keeping one copy of an inline mesh that several
/// instances share: a district model placed fifty times across a chunk is
/// unpacked and clustered once, not fifty times.
unsafe fn unpack_chunk_job(job: &LodChunkJobDesc) -> QueuedChunkJob {
    let mut instances: Vec<QueuedChunkInstance> = Vec::new();
    let mut shared: std::collections::BTreeMap<usize, Option<std::sync::Arc<MeshData>>> =
        std::collections::BTreeMap::new();

    if job.num_instances > 0 && !job.instances.is_null() {
        let raw: &[LodChunkInstance] =
            unsafe { slice::from_raw_parts(job.instances, job.num_instances as usize) };
        instances.reserve(raw.len());
        for item in raw {
            let mesh = if item.mesh.is_null() {
                None
            } else {
                let key = item.mesh as usize;
                let entry = shared.entry(key).or_insert_with(|| {
                    unsafe { unpack_mesh_input(&*item.mesh) }.map(std::sync::Arc::new)
                });
                entry.clone()
            };
            instances.push(QueuedChunkInstance {
                instance: *item,
                mesh,
            });
        }
    }

    QueuedChunkJob {
        generation: job.generation,
        level: job.level,
        textured: job.textured != 0,
        atlas_size: job.atlas_size.max(0) as u32,
        origin: job.origin,
        size: if job.size > 0.0 { job.size } else { 1000.0 },
        cell_size: if job.cell_size > 0.0 {
            job.cell_size
        } else {
            4.0
        },
        inset: job.inset,
        instances,
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_context_create(
    num_threads: u32,
    cache_dir_utf8: *const c_char,
    out_ctx: *mut *mut LodContext,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if out_ctx.is_null() {
            return LodStatus::InvalidArg;
        }
        let cache_dir = if !cache_dir_utf8.is_null() {
            let cstr = unsafe { CStr::from_ptr(cache_dir_utf8) };
            let s = cstr.to_string_lossy();
            if s.is_empty() {
                None
            } else {
                Some(PathBuf::from(s.into_owned()))
            }
        } else {
            None
        };
        let ctx = Box::new(LodContext::new(num_threads, cache_dir));
        unsafe {
            *out_ctx = Box::into_raw(ctx);
        }
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_context_destroy(ctx: *mut LodContext) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !ctx.is_null() {
            unsafe {
                drop(Box::from_raw(ctx));
            }
        }
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_invalidate(ctx: *mut LodContext) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        ctx_ref.invalidate();
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_set_water_mask(
    ctx: *mut LodContext,
    mask: *const LodWaterMaskDesc,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() || mask.is_null() {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        let desc = unsafe { &*mask };
        let cells = if !desc.cells.is_null() && desc.width > 0 && desc.height > 0 {
            let count = (desc.width as usize) * (desc.height as usize);
            unsafe { slice::from_raw_parts(desc.cells, count).to_vec() }
        } else {
            Vec::new()
        };
        ctx_ref.set_water_mask(WaterMaskGrid {
            cells,
            width: desc.width,
            height: desc.height,
            x0: desc.x0,
            y0: desc.y0,
            cell_size: desc.cell_size,
            x_offset: desc.x_offset,
            start_x: desc.start_x,
            start_y: desc.start_y,
            default_sea_z: desc.default_sea_z,
        });
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_register_silhouette(
    ctx: *mut LodContext,
    model_id: u32,
    desc: *const LodColSilhouetteDesc,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() || desc.is_null() {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        let d = unsafe { &*desc };
        let boxes = if d.num_boxes > 0 && !d.boxes.is_null() {
            unsafe { slice::from_raw_parts(d.boxes, d.num_boxes as usize).to_vec() }
        } else {
            Vec::new()
        };
        let spheres = if d.num_spheres > 0 && !d.spheres.is_null() {
            let raw = unsafe { slice::from_raw_parts(d.spheres, d.num_spheres as usize) };
            raw.iter()
                .map(|s| ColSphere {
                    center: s.center,
                    radius: s.radius,
                    surface: s.surface,
                    piece: 0,
                })
                .collect()
        } else {
            Vec::new()
        };
        let col_vertices = if d.num_col_vertices > 0 && !d.col_vertices.is_null() {
            unsafe { slice::from_raw_parts(d.col_vertices, d.num_col_vertices as usize).to_vec() }
        } else {
            Vec::new()
        };
        let col_triangles = if d.num_col_triangles > 0 && !d.col_triangles.is_null() {
            unsafe { slice::from_raw_parts(d.col_triangles, d.num_col_triangles as usize).to_vec() }
        } else {
            Vec::new()
        };
        ctx_ref.register_silhouette(
            model_id,
            ColSilhouette {
                bmin: d.bmin,
                bmax: d.bmax,
                boxes,
                spheres,
                col_vertices,
                col_triangles,
            },
        );
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_register_texture(
    ctx: *mut LodContext,
    texture_id: u32,
    desc: *const LodTextureDesc,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() || desc.is_null() || texture_id == 0 {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        let d = unsafe { &*desc };
        let rgba = if d.width > 0 && d.height > 0 && !d.rgba_pixels.is_null() {
            let count = (d.width as usize) * (d.height as usize) * 4;
            unsafe { slice::from_raw_parts(d.rgba_pixels, count).to_vec() }
        } else {
            Vec::new()
        };
        ctx_ref.register_texture(TextureEntry {
            id: texture_id,
            width: d.width,
            height: d.height,
            has_alpha: d.has_alpha != 0,
            avg_rgb: d.avg_rgb,
            rgba,
            name: c_char_slice_to_string(&d.name),
        });
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_submit_model_snapshot(
    ctx: *mut LodContext,
    model_id: u32,
    model_name_utf8: *const c_char,
    mesh: *const LodMeshInput,
    detail_per_level: *const f32,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() || mesh.is_null() {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        let input = unsafe { &*mesh };
        let unpacked = match unsafe { unpack_mesh_input(input) } {
            Some(m) => m,
            None => return LodStatus::EmptyGeometry,
        };
        let model_name = if !model_name_utf8.is_null() {
            unsafe { CStr::from_ptr(model_name_utf8).to_string_lossy().into_owned() }
        } else {
            format!("model_{}", model_id)
        };
        let details: [f32; LOD_LEVELS] = if !detail_per_level.is_null() {
            let s = unsafe { slice::from_raw_parts(detail_per_level, LOD_LEVELS) };
            [s[0], s[1], s[2], s[3]]
        } else {
            [1.0, 0.6, 0.35, 0.2]
        };
        ctx_ref.submit_model_snapshot(model_id, &model_name, &unpacked, details);
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_cluster_model_sync(
    src: *const LodMeshInput,
    detail: f32,
    out_handle: *mut *mut LodMeshOutputHandle,
    out_view: *mut LodPartView,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if src.is_null() || out_handle.is_null() || out_view.is_null() {
            return LodStatus::InvalidArg;
        }
        let input = unsafe { &*src };
        let unpacked = match unsafe { unpack_mesh_input(input) } {
            Some(m) => m,
            None => return LodStatus::EmptyGeometry,
        };
        let clustered = cluster_model(&unpacked, detail);
        if clustered.pos.is_empty() || clustered.tri.is_empty() {
            return LodStatus::EmptyGeometry;
        }
        let handle = Box::new(LodMeshOutputHandle { mesh: clustered });
        let m = &handle.mesh;
        let view = LodPartView {
            bmin: m.bmin,
            bmax: m.bmax,
            positions: m.pos.as_ptr(),
            normals: if m.nrm.is_empty() {
                std::ptr::null()
            } else {
                m.nrm.as_ptr()
            },
            colours_rgba: if m.col.is_empty() {
                std::ptr::null()
            } else {
                m.col.as_ptr()
            },
            uvs: if m.uv.is_empty() {
                std::ptr::null()
            } else {
                m.uv.as_ptr()
            },
            triangles: m.tri.as_ptr(),
            num_vertices: m.pos.len() as u32,
            num_triangles: m.tri.len() as u32,
        };
        unsafe {
            *out_view = view;
            *out_handle = Box::into_raw(handle);
        }
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_free_mesh_output(handle: *mut LodMeshOutputHandle) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !handle.is_null() {
            unsafe {
                drop(Box::from_raw(handle));
            }
        }
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_build_tile_sync(
    ctx: *mut LodContext,
    job: *const LodTileJobDesc,
    out_handle: *mut *mut LodTileOutputHandle,
    out_view: *mut LodTileOutputView,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() || job.is_null() || out_handle.is_null() || out_view.is_null() {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        let qjob = unsafe { unpack_tile_job(&*job) };
        let res = Box::new(ctx_ref.build_tile_sync(&qjob));
        let view = fill_tile_output_view(&res);
        let handle = Box::new(LodTileOutputHandle { output: res });
        unsafe {
            *out_view = view;
            *out_handle = Box::into_raw(handle);
        }
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_free_tile_output(handle: *mut LodTileOutputHandle) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !handle.is_null() {
            unsafe {
                drop(Box::from_raw(handle));
            }
        }
    }));
}

/// Bakes one chunk of one level from the models' own geometry, synchronously.
///
/// This is the level-load bake: no floor, no apron, no sea, no blended or
/// additive output, one atlas page, and an output that does not depend on
/// instance order.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_build_chunk_sync(
    ctx: *mut LodContext,
    job: *const LodChunkJobDesc,
    out_handle: *mut *mut LodChunkOutputHandle,
    out_view: *mut LodChunkOutputView,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() || job.is_null() || out_handle.is_null() || out_view.is_null() {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        let qjob = unsafe { unpack_chunk_job(&*job) };
        let res = Box::new(ctx_ref.build_chunk_sync(&qjob));
        let view = fill_chunk_output_view(&res);
        let handle = Box::new(LodChunkOutputHandle { output: res });
        unsafe {
            *out_view = view;
            *out_handle = Box::into_raw(handle);
        }
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_free_chunk_output(handle: *mut LodChunkOutputHandle) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !handle.is_null() {
            unsafe {
                drop(Box::from_raw(handle));
            }
        }
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_submit_tile_job(
    ctx: *mut LodContext,
    job: *const LodTileJobDesc,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() || job.is_null() {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        let qjob = unsafe { unpack_tile_job(&*job) };
        ctx_ref.submit_tile_job(qjob);
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_poll_tile_result(
    ctx: *mut LodContext,
    out_handle: *mut *mut LodTileOutputHandle,
    out_view: *mut LodTileOutputView,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() || out_handle.is_null() || out_view.is_null() {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        match ctx_ref.poll_tile_result() {
            Some(res) => {
                let view = fill_tile_output_view(&res);
                let handle = Box::new(LodTileOutputHandle { output: res });
                unsafe {
                    *out_view = view;
                    *out_handle = Box::into_raw(handle);
                }
                LodStatus::Ok
            }
            None => LodStatus::QueueEmpty,
        }
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_trim_caches(
    ctx: *mut LodContext,
    max_texture_bytes: usize,
    max_proxy_slice: u32,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        ctx_ref.trim_caches(max_texture_bytes, max_proxy_slice);
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn lodgen_get_memory_stats(
    ctx: *const LodContext,
    out_stats: *mut LodMemoryStats,
) -> LodStatus {
    catch_unwind(AssertUnwindSafe(|| {
        if ctx.is_null() || out_stats.is_null() {
            return LodStatus::InvalidArg;
        }
        let ctx_ref = unsafe { &*ctx };
        unsafe {
            *out_stats = ctx_ref.memory_stats();
        }
        LodStatus::Ok
    }))
    .unwrap_or(LodStatus::Panic)
}
