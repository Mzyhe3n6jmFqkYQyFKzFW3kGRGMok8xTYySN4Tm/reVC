use std::collections::{BTreeMap, VecDeque};
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use std::sync::{Arc, Condvar, Mutex, RwLock};
use std::thread::{self, JoinHandle};

use crate::atlas::TextureEntry;
use crate::cache::{compute_level_hash, compute_source_hash, read_cache_file, write_cache_file};
use crate::cluster::cluster_model;
use crate::merge::{
    merge_chunk, merge_tile, ChunkBuildOutput, ChunkMergeParams, ResolvedChunkItem,
    ResolvedItemSource, ResolvedTileItem, TileBuildOutput, TileMergeParams, WaterMaskGrid,
};
use crate::silhouette::{silhouette_to_mesh, ColSilhouette};
use crate::types::{
    LodChunkInstance, LodMemoryStats, LodTileInstance, LodVec3, MeshData, DEFAULT_LEVEL_DETAIL,
    LOD_LEVELS,
};

#[derive(Clone, Debug)]
pub struct QueuedTileJob {
    pub generation: u32,
    pub level: i32,
    pub bx: i32,
    pub by: i32,
    pub priority: u8,
    pub textured: bool,
    pub emit_floor: bool,
    pub atlas_size: u32,
    pub block_size: f32,
    pub cell_size: f32,
    pub peel_radius: f32,
    pub inset: f32,
    pub camera: LodVec3,
    pub ambient: LodVec3,
    pub instances: Vec<LodTileInstance>,
}

#[derive(Clone, Debug)]
pub struct QueuedChunkInstance {
    pub instance: LodChunkInstance,
    /// Inline source geometry for this instance, when the driver passed one.
    /// `None` means the model's snapshot in the context is used.
    pub mesh: Option<Arc<MeshData>>,
}

/// One chunk bake: a square region of the map at one level, built from model
/// geometry only. Every mesh is owned by the time the job exists (an inline
/// `*const LodMeshInput` is unpacked when the job is), so the job could be queued;
/// the bake is exposed synchronously because it is a level-load sweep whose
/// result never changes afterwards.
#[derive(Clone, Debug)]
pub struct QueuedChunkJob {
    pub generation: u32,
    pub level: i32,
    pub textured: bool,
    pub atlas_size: u32,
    pub origin: LodVec3,
    pub size: f32,
    pub cell_size: f32,
    pub inset: f32,
    pub instances: Vec<QueuedChunkInstance>,
}

struct SharedStore {
    cache_dir: Option<PathBuf>,
    water_mask: Option<WaterMaskGrid>,
    silhouettes: BTreeMap<u32, Arc<ColSilhouette>>,
    silhouette_meshes: BTreeMap<u32, Arc<MeshData>>,
    textures: BTreeMap<u32, Arc<TextureEntry>>,
    // A `.lod` cache file stores a material's texture name, not the runtime
    // texture id, so a proxy restored from disk resolves its textures here.
    texture_id_by_name: BTreeMap<String, u32>,
    // The source geometry of every model that has been snapshotted. A snapshot
    // is a main-thread copy of a model that is resident right now; it is not
    // clustered here, because the map has far more of those than one frame
    // should cluster and most of them are only ever wanted at the coarsest
    // level. `proxy_for` clusters a level on the worker that first needs it.
    sources: BTreeMap<u32, Arc<SourceEntry>>,
    proxies: [BTreeMap<u32, Arc<MeshData>>; LOD_LEVELS],
    // Models whose proxy turned out to be a billboard: their tiles use the boot
    // silhouette instead, so the far field never shows a tree as two crossed
    // cards.
    cards: std::collections::BTreeSet<u32>,
}

/// One model's source geometry, with everything needed to cluster it later.
struct SourceEntry {
    name: String,
    mesh: Arc<MeshData>,
    source_hash: u64,
    details: [f32; LOD_LEVELS],
}

impl Default for SharedStore {
    fn default() -> Self {
        Self {
            cache_dir: None,
            water_mask: None,
            silhouettes: BTreeMap::new(),
            silhouette_meshes: BTreeMap::new(),
            textures: BTreeMap::new(),
            texture_id_by_name: BTreeMap::new(),
            sources: BTreeMap::new(),
            proxies: [
                BTreeMap::new(),
                BTreeMap::new(),
                BTreeMap::new(),
                BTreeMap::new(),
            ],
            cards: std::collections::BTreeSet::new(),
        }
    }
}

struct JobQueue {
    stop: bool,
    jobs: VecDeque<QueuedTileJob>,
}

pub struct LodContext {
    generation: AtomicU32,
    stopped: AtomicBool,
    store: Arc<RwLock<SharedStore>>,
    queue: Arc<(Mutex<JobQueue>, Condvar)>,
    completed: Arc<Mutex<VecDeque<Box<TileBuildOutput>>>>,
    workers: Vec<JoinHandle<()>>,
}

impl LodContext {
    pub fn new(num_threads: u32, cache_dir: Option<PathBuf>) -> Self {
        let count = if num_threads == 0 {
            let hw = thread::available_parallelism()
                .map(|n| n.get() as u32)
                .unwrap_or(2);
            hw.saturating_sub(2).clamp(1, 4)
        } else {
            num_threads.clamp(1, 8)
        };

        let store = Arc::new(RwLock::new(SharedStore {
            cache_dir,
            ..SharedStore::default()
        }));
        let queue = Arc::new((
            Mutex::new(JobQueue {
                stop: false,
                jobs: VecDeque::new(),
            }),
            Condvar::new(),
        ));
        let completed = Arc::new(Mutex::new(VecDeque::new()));
        let generation = AtomicU32::new(1);

        let mut workers = Vec::with_capacity(count as usize);
        for idx in 0..count {
            let q_clone = Arc::clone(&queue);
            let s_clone = Arc::clone(&store);
            let c_clone = Arc::clone(&completed);
            let handle = thread::Builder::new()
                .name(format!("lodgen-worker-{}", idx))
                .spawn(move || {
                    Self::worker_loop(q_clone, s_clone, c_clone);
                })
                .expect("failed to spawn lodgen worker thread");
            workers.push(handle);
        }

        Self {
            generation,
            stopped: AtomicBool::new(false),
            store,
            queue,
            completed,
            workers,
        }
    }

    fn worker_loop(
        queue: Arc<(Mutex<JobQueue>, Condvar)>,
        store: Arc<RwLock<SharedStore>>,
        completed: Arc<Mutex<VecDeque<Box<TileBuildOutput>>>>,
    ) {
        let (lock, cv) = &*queue;
        loop {
            let job = {
                let mut q = match lock.lock() {
                    Ok(g) => g,
                    Err(p) => p.into_inner(),
                };
                while !q.stop && q.jobs.is_empty() {
                    q = match cv.wait(q) {
                        Ok(g) => g,
                        Err(p) => p.into_inner(),
                    };
                }
                if q.stop && q.jobs.is_empty() {
                    return;
                }
                // Pick the highest priority job (lowest priority number first).
                let mut best_idx = 0usize;
                let mut best_prio = u8::MAX;
                for (i, j) in q.jobs.iter().enumerate() {
                    if j.priority < best_prio {
                        best_prio = j.priority;
                        best_idx = i;
                    }
                }
                q.jobs.remove(best_idx).unwrap()
            };

            let out = Self::execute_tile_job(&store, &job);
            if let Ok(mut done) = completed.lock() {
                done.push_back(Box::new(out));
            }
        }
    }

    fn execute_tile_job(store: &Arc<RwLock<SharedStore>>, job: &QueuedTileJob) -> TileBuildOutput {
        let level_idx = (job.level as usize).min(LOD_LEVELS - 1);
        let mut resolved_items = Vec::with_capacity(job.instances.len());
        let mut ordered_textures = Vec::new();
        let water_mask_clone;

        // Clustering happens here, on the worker that is building the tile, and
        // only for the models this tile actually places at this level. A tile
        // of the coarsest level therefore clusters a model once at 0.2 detail
        // and never pays for the finer levels nobody asked for.
        let mut needed: Vec<u32> = Vec::new();
        {
            let guard = match store.read() {
                Ok(g) => g,
                Err(p) => p.into_inner(),
            };
            for inst in &job.instances {
                if guard.proxies[level_idx].contains_key(&inst.model_id)
                    || !guard.sources.contains_key(&inst.model_id)
                    || needed.contains(&inst.model_id)
                {
                    continue;
                }
                needed.push(inst.model_id);
            }
        }
        for model_id in needed {
            Self::proxy_for(store, model_id, level_idx);
        }

        {
            let guard = match store.read() {
                Ok(g) => g,
                Err(p) => p.into_inner(),
            };
            water_mask_clone = guard.water_mask.clone();

            for inst in &job.instances {
                let proxy = guard.proxies[level_idx].get(&inst.model_id);
                let cards = guard.cards.contains(&inst.model_id);
                if let Some(proxy) = proxy.filter(|_| !cards) {
                    if job.textured {
                        for mat in &proxy.materials {
                            if mat.texture_id != 0 {
                                if let Some(tex) = guard.textures.get(&mat.texture_id) {
                                    ordered_textures.push(Arc::clone(tex));
                                }
                            }
                        }
                    }
                    resolved_items.push(ResolvedTileItem {
                        instance: *inst,
                        source: ResolvedItemSource::DffMesh(Arc::clone(proxy)),
                    });
                } else if let Some(sil_mesh) = guard.silhouette_meshes.get(&inst.model_id) {
                    resolved_items.push(ResolvedTileItem {
                        instance: *inst,
                        source: ResolvedItemSource::ColSilhouette(Arc::clone(sil_mesh)),
                    });
                }
            }
        }

        let params = TileMergeParams {
            generation: job.generation,
            level: job.level,
            bx: job.bx,
            by: job.by,
            block_size: job.block_size,
            cell_size: job.cell_size,
            peel_radius: job.peel_radius,
            inset: job.inset,
            camera: job.camera,
            ambient: job.ambient,
            textured: job.textured,
            atlas_size: job.atlas_size,
            emit_floor: job.emit_floor,
            items: &resolved_items,
            ordered_textures: &ordered_textures,
            water_mask: water_mask_clone.as_ref(),
        };

        merge_tile(&params)
    }

    pub fn build_tile_sync(&self, job: &QueuedTileJob) -> TileBuildOutput {
        Self::execute_tile_job(&self.store, job)
    }

    /// Bakes one chunk of one level from the models' own geometry.
    ///
    /// Instances resolve to their clustered proxy in the context unless the job
    /// carries the mesh itself, and nothing is invented: no floor, no apron, no
    /// sea, no silhouette box. A model that has no geometry at all simply
    /// contributes nothing. The two ways a mesh can arrive - inline in the
    /// instance, or as the snapshot the context already holds - bake the same
    /// output, which is what lets the driver choose either.
    pub fn build_chunk_sync(&self, job: &QueuedChunkJob) -> ChunkBuildOutput {
        let level_idx = (job.level.max(0) as usize).min(LOD_LEVELS - 1);
        let detail = DEFAULT_LEVEL_DETAIL[level_idx];

        // Inline meshes are clustered outside any lock: the bake is the caller's
        // own geometry and the store has nothing to do with it. Instances that
        // share one mesh (a district model placed over and over) share one
        // cluster as well: the mesh is the same pointer, so the work is done once.
        let mut inline: Vec<Option<Arc<MeshData>>> = Vec::with_capacity(job.instances.len());
        let mut clustered_by_source: std::collections::BTreeMap<usize, Option<Arc<MeshData>>> =
            std::collections::BTreeMap::new();
        for item in &job.instances {
            inline.push(match &item.mesh {
                Some(src) => clustered_by_source
                    .entry(std::sync::Arc::as_ptr(src) as usize)
                    .or_insert_with(|| {
                        let clustered = cluster_model(src, detail);
                        if clustered.tri.is_empty() {
                            None
                        } else {
                            Some(Arc::new(clustered))
                        }
                    })
                    .clone(),
                None => None,
            });
        }

        let mut needed: Vec<u32> = Vec::new();
        {
            let guard = match self.store.read() {
                Ok(g) => g,
                Err(p) => p.into_inner(),
            };
            for (idx, item) in job.instances.iter().enumerate() {
                let id = item.instance.model_id;
                if inline[idx].is_some()
                    || guard.proxies[level_idx].contains_key(&id)
                    || !guard.sources.contains_key(&id)
                    || needed.contains(&id)
                {
                    continue;
                }
                needed.push(id);
            }
        }
        for model_id in needed {
            Self::proxy_for(&self.store, model_id, level_idx);
        }

        let mut items: Vec<ResolvedChunkItem> = Vec::with_capacity(job.instances.len());
        let mut ordered_textures: Vec<Arc<TextureEntry>> = Vec::new();
        let mut seen_textures: std::collections::BTreeSet<u32> = std::collections::BTreeSet::new();
        {
            let guard = match self.store.read() {
                Ok(g) => g,
                Err(p) => p.into_inner(),
            };
            for (idx, item) in job.instances.iter().enumerate() {
                let mesh = match &inline[idx] {
                    Some(mesh) => Arc::clone(mesh),
                    // A chunk draw is a model's own geometry however it arrived:
                    // the inline mesh and the registered snapshot have to bake the
                    // same thing. Foliage that clustered down to crossed cards
                    // keeps them here instead of being dropped, because a cutout
                    // card is a legal chunk class and a missing tree is a hole in
                    // the forest; the tile path's card rule is about a stand-in
                    // being read at 600 m, which a whole-map bake does not do.
                    None => match guard.proxies[level_idx].get(&item.instance.model_id) {
                        Some(mesh) => Arc::clone(mesh),
                        None => continue,
                    },
                };
                if job.textured {
                    for mat in &mesh.materials {
                        if mat.texture_id != 0
                            && seen_textures.insert(mat.texture_id)
                            && let Some(tex) = guard.textures.get(&mat.texture_id)
                        {
                            ordered_textures.push(Arc::clone(tex));
                        }
                    }
                }
                items.push(ResolvedChunkItem {
                    instance: item.instance,
                    mesh,
                });
            }
        }

        merge_chunk(&ChunkMergeParams {
            generation: job.generation,
            level: job.level,
            origin: job.origin,
            size: job.size,
            cell_size: job.cell_size,
            inset: job.inset,
            textured: job.textured,
            atlas_size: job.atlas_size,
            items: &items,
            ordered_textures: &ordered_textures,
        })
    }

    pub fn submit_tile_job(&self, job: QueuedTileJob) {
        let (lock, cv) = &*self.queue;
        if let Ok(mut q) = lock.lock() {
            q.jobs.push_back(job);
            cv.notify_one();
        }
    }

    pub fn poll_tile_result(&self) -> Option<Box<TileBuildOutput>> {
        let cur_gen = self.generation.load(Ordering::Acquire);
        let mut done = self.completed.lock().ok()?;
        while let Some(res) = done.pop_front() {
            if res.generation == cur_gen || res.generation == 0 {
                return Some(res);
            }
        }
        None
    }

    pub fn invalidate(&self) {
        self.generation.fetch_add(1, Ordering::AcqRel);
        if let Ok(mut q) = self.queue.0.lock() {
            q.jobs.clear();
        }
        if let Ok(mut done) = self.completed.lock() {
            done.clear();
        }
        if let Ok(mut guard) = self.store.write() {
            for p in &mut guard.proxies {
                p.clear();
            }
            // The source snapshots go too: they are copies of models that were
            // resident when they were taken, and the chain re-snapshots what it
            // needs. Keeping them would hold the level's geometry for a mode the
            // chain is no longer drawing.
            guard.sources.clear();
        }
    }

    pub fn set_water_mask(&self, mask: WaterMaskGrid) {
        if let Ok(mut guard) = self.store.write() {
            guard.water_mask = Some(mask);
        }
    }

    pub fn register_silhouette(&self, model_id: u32, sil: ColSilhouette) {
        let sil_mesh = Arc::new(silhouette_to_mesh(&sil));
        let sil_arc = Arc::new(sil);
        if let Ok(mut guard) = self.store.write() {
            guard.silhouettes.insert(model_id, sil_arc);
            guard.silhouette_meshes.insert(model_id, sil_mesh);
        }
    }

    pub fn register_texture(&self, tex: TextureEntry) {
        let id = tex.id;
        let name = tex.name.clone();
        let arc = Arc::new(tex);
        if let Ok(mut guard) = self.store.write() {
            if !name.is_empty() {
                guard.texture_id_by_name.insert(name, id);
            }
            guard.textures.insert(id, arc);
        }
    }

    /// The clustered proxy of one model at one level, clustered here on the
    /// calling worker the first time a tile of that level asks for it: the disk
    /// cache is consulted first, then the model's own geometry, and the result
    /// is both written back and kept for the next tile.
    fn proxy_for(
        store: &Arc<RwLock<SharedStore>>,
        model_id: u32,
        level: usize,
    ) -> Option<Arc<MeshData>> {
        {
            let guard = match store.read() {
                Ok(g) => g,
                Err(p) => p.into_inner(),
            };
            if let Some(proxy) = guard.proxies[level].get(&model_id) {
                return Some(Arc::clone(proxy));
            }
        }

        let (source, cache_dir) = {
            let guard = match store.read() {
                Ok(g) => g,
                Err(p) => p.into_inner(),
            };
            let source = Arc::clone(guard.sources.get(&model_id)?);
            (source, guard.cache_dir.clone())
        };
        let detail = source.details[level];
        let hash = compute_level_hash(source.source_hash, detail);

        // The cache is read before any clustering: a hit is the whole point of
        // it. A miss (missing, truncated, stale version or another hash) falls
        // through to a fresh cluster and a rewrite.
        let mut mesh = None;
        if let Some(ref dir) = cache_dir {
            if let Ok(mut cached) = read_cache_file(dir, &source.name, level as i32, hash) {
                if let Ok(guard) = store.read() {
                    for mat in &mut cached.materials {
                        if mat.texture_id == 0 && !mat.tex_name.is_empty() {
                            if let Some(&id) = guard.texture_id_by_name.get(&mat.tex_name) {
                                mat.texture_id = id;
                            }
                        }
                    }
                }
                mesh = Some(cached);
            }
        }
        let clustered = match mesh {
            Some(cached) => cached,
            None => {
                let fresh = cluster_model(&source.mesh, detail);
                if fresh.tri.is_empty() {
                    return None;
                }
                if let Some(ref dir) = cache_dir {
                    let _ = write_cache_file(dir, &source.name, level as i32, hash, &fresh);
                }
                fresh
            }
        };

        let arc = Arc::new(clustered);
        if let Ok(mut guard) = store.write() {
            if crate::merge::looks_like_cards(&arc) {
                guard.cards.insert(model_id);
            }
            guard.proxies[level].insert(model_id, Arc::clone(&arc));
        }
        Some(arc)
    }

    pub fn submit_model_snapshot(
        &self,
        model_id: u32,
        model_name: &str,
        src: &MeshData,
        details: [f32; LOD_LEVELS],
    ) {
        let entry = Arc::new(SourceEntry {
            name: model_name.to_string(),
            mesh: Arc::new(src.clone()),
            source_hash: compute_source_hash(src),
            details,
        });
        if let Ok(mut guard) = self.store.write() {
            guard.sources.insert(model_id, entry);
            // A model that was snapshotted again is a different version of
            // itself: whatever was clustered from the old copy is stale.
            for level in 0..LOD_LEVELS {
                guard.proxies[level].remove(&model_id);
            }
        }
    }

    pub fn trim_caches(&self, max_texture_bytes: usize, max_proxy_slice: u32) {
        if let Ok(mut guard) = self.store.write() {
            let mut total_tex_bytes: usize = guard
                .textures
                .values()
                .map(|t| t.pixel_bytes())
                .sum();

            if total_tex_bytes > max_texture_bytes {
                let ids: Vec<u32> = guard.textures.keys().copied().collect();
                for id in ids {
                    if total_tex_bytes <= max_texture_bytes {
                        break;
                    }
                    if let Some(entry) = guard.textures.get(&id) {
                        if Arc::strong_count(entry) == 1 && !entry.rgba.is_empty() {
                            let freed = entry.pixel_bytes();
                            let bare = TextureEntry {
                                id: entry.id,
                                width: 0,
                                height: 0,
                                has_alpha: entry.has_alpha,
                                avg_rgb: entry.avg_rgb,
                                rgba: Vec::new(),
                                name: entry.name.clone(),
                            };
                            guard.textures.insert(id, Arc::new(bare));
                            total_tex_bytes = total_tex_bytes.saturating_sub(freed);
                        }
                    }
                }
            }

            if max_proxy_slice > 0 {
                // Trim L1..L3 proxies in slices when idle; keep L4 proxies pinned.
                for level in 0..3 {
                    let keys: Vec<u32> = guard.proxies[level].keys().copied().collect();
                    for k in keys.into_iter().take(max_proxy_slice as usize) {
                        guard.proxies[level].remove(&k);
                    }
                }
            }
        }
    }

    pub fn memory_stats(&self) -> LodMemoryStats {
        let mut stats = LodMemoryStats::default();
        if let Ok(guard) = self.store.read() {
            stats.registered_silhouettes = guard.silhouettes.len() as u32;
            stats.silhouette_bytes = guard
                .silhouettes
                .values()
                .map(|s| s.byte_size())
                .sum::<usize>()
                + guard
                    .silhouette_meshes
                    .values()
                    .map(|m| m.byte_size())
                    .sum::<usize>();

            stats.registered_textures = guard.textures.len() as u32;
            stats.texture_pixel_bytes = guard.textures.values().map(|t| t.pixel_bytes()).sum();

            // The source snapshots are the crate's real working set: a proxy is
            // a smaller clustered copy of one, so both are reported together.
            stats.proxy_mesh_bytes += guard
                .sources
                .values()
                .map(|s| s.mesh.byte_size() + s.name.len())
                .sum::<usize>();
            for level in 0..LOD_LEVELS {
                stats.ready_proxies[level] = guard.proxies[level].len() as u32;
                stats.proxy_mesh_bytes += guard.proxies[level]
                    .values()
                    .map(|m| m.byte_size())
                    .sum::<usize>();
            }
        }
        if let Ok(q) = self.queue.0.lock() {
            stats.pending_jobs = q.jobs.len() as u32;
        }
        if let Ok(c) = self.completed.lock() {
            stats.completed_jobs = c.len() as u32;
        }
        if let Ok(guard) = self.store.read() {
            stats.card_models = guard.cards.len() as u32;
        }
        stats
    }

    pub fn shutdown(&mut self) {
        if self.stopped.swap(true, Ordering::AcqRel) {
            return;
        }
        {
            let (lock, cv) = &*self.queue;
            if let Ok(mut q) = lock.lock() {
                q.stop = true;
                q.jobs.clear();
                cv.notify_all();
            }
        }
        for handle in self.workers.drain(..) {
            let _ = handle.join();
        }
    }
}

impl Drop for LodContext {
    fn drop(&mut self) {
        self.shutdown();
    }
}
