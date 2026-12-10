use std::collections::BTreeMap;
use std::sync::Arc;

#[derive(Clone, Debug)]
pub struct TextureEntry {
    pub id: u32,
    pub width: u32,
    pub height: u32,
    pub has_alpha: bool,
    pub avg_rgb: [u8; 3],
    pub rgba: Vec<u8>,
    pub name: String,
}

impl TextureEntry {
    pub fn pixel_bytes(&self) -> usize {
        self.rgba.len()
    }
}

#[derive(Clone, Debug, Default)]
pub struct AtlasPlan {
    pub size: u32,
    pub grid: u32,
    pub chart: u32,
    pub textures: Vec<Arc<TextureEntry>>,
    pub index_by_tex_id: BTreeMap<u32, usize>,
}

impl AtlasPlan {
    /// Assigns one chart per distinct texture in deterministic first-seen order.
    pub fn plan(size: u32, ordered_textures: &[Arc<TextureEntry>]) -> Self {
        let mut plan = Self {
            size,
            grid: 0,
            chart: 0,
            textures: Vec::new(),
            index_by_tex_id: BTreeMap::new(),
        };

        if size < 64 {
            return plan;
        }

        for tex in ordered_textures {
            if tex.width == 0 || tex.height == 0 || tex.rgba.is_empty() {
                continue;
            }
            if plan.index_by_tex_id.contains_key(&tex.id) {
                continue;
            }
            let idx = plan.textures.len();
            plan.index_by_tex_id.insert(tex.id, idx);
            plan.textures.push(Arc::clone(tex));
        }

        let count = plan.textures.len();
        if count == 0 {
            return plan;
        }

        let mut grid = (count as f32).sqrt().ceil() as u32;
        let max_grid = (size / 8).max(1);
        if grid > max_grid {
            grid = max_grid;
        }
        if grid < 1 {
            grid = 1;
        }
        plan.grid = grid;
        plan.chart = size / grid;

        let max_charts = (grid * grid) as usize;
        if plan.textures.len() > max_charts {
            plan.textures.truncate(max_charts);
        }
        plan
    }

    /// Maps a repeating source UV `(u, v)` into the material's chart inside the atlas,
    /// with a 0.5-texel bilinear margin so neighbour charts never bleed.
    #[inline]
    pub fn chart_uv(&self, texture_id: u32, u: f32, v: f32) -> (f32, f32) {
        if self.chart == 0 || self.grid == 0 || self.size == 0 {
            return (0.0, 0.0);
        }
        let max_charts = (self.grid * self.grid) as usize;
        let mut id = self
            .index_by_tex_id
            .get(&texture_id)
            .copied()
            .unwrap_or(0);
        if id >= max_charts {
            id = 0;
        }
        let cx = (id as u32) % self.grid;
        let cy = (id as u32) / self.grid;

        let wrapped_u = u - u.floor();
        let wrapped_v = v - v.floor();
        let inset = 0.5f32;
        let span = (self.chart as f32) - 1.0;
        let out_u = ((cx * self.chart) as f32 + inset + wrapped_u * span) / (self.size as f32);
        let out_v = ((cy * self.chart) as f32 + inset + wrapped_v * span) / (self.size as f32);
        (out_u, out_v)
    }
}

#[derive(Clone, Debug, Default)]
pub struct BuiltAtlas {
    pub base_size: u32,
    pub mip_count: u32,
    pub rgba_mips: Vec<u8>,
}

/// Box-filters all chart textures into the base atlas image and builds the full
/// box-filtered mipmap pyramid down to 1x1.
pub fn build_atlas_with_mips(plan: &AtlasPlan) -> Option<BuiltAtlas> {
    if plan.textures.is_empty() || plan.chart == 0 || plan.size < 64 {
        return None;
    }

    let size = plan.size as usize;
    let chart = plan.chart as usize;
    let grid = plan.grid as usize;

    // Neutral building grey background (128, 128, 128, 255) for unused chart cells.
    let mut base = vec![128u8; size * size * 4];
    for i in (3..base.len()).step_by(4) {
        base[i] = 255;
    }

    for (id, tex) in plan.textures.iter().enumerate() {
        let tw = tex.width as usize;
        let th = tex.height as usize;
        if tw == 0 || th == 0 || tex.rgba.len() < tw * th * 4 {
            continue;
        }
        let cx = id % grid;
        let cy = id / grid;
        let block_x = (tw / chart).max(1);
        let block_y = (th / chart).max(1);

        for y in 0..chart {
            let y0 = y * th / chart;
            for x in 0..chart {
                let x0 = x * tw / chart;
                let mut r = 0u32;
                let mut g = 0u32;
                let mut b = 0u32;
                let mut a = 0u32;
                let mut n = 0u32;

                for sy in 0..block_y {
                    let py = (y0 + sy).min(th - 1);
                    for sx in 0..block_x {
                        let px = (x0 + sx).min(tw - 1);
                        let off = (py * tw + px) * 4;
                        r += tex.rgba[off] as u32;
                        g += tex.rgba[off + 1] as u32;
                        b += tex.rgba[off + 2] as u32;
                        a += tex.rgba[off + 3] as u32;
                        n += 1;
                    }
                }
                if n == 0 {
                    continue;
                }
                let dst_x = cx * chart + x;
                let dst_y = cy * chart + y;
                let dst_off = (dst_y * size + dst_x) * 4;
                base[dst_off] = (r / n) as u8;
                base[dst_off + 1] = (g / n) as u8;
                base[dst_off + 2] = (b / n) as u8;
                base[dst_off + 3] = (a / n) as u8;
            }
        }
    }

    // Compute total bytes for mip pyramid and generate box-filtered mip chain.
    let mut total_bytes = 0usize;
    let mut s = size;
    let mut mip_count = 0u32;
    while s >= 1 {
        total_bytes += s * s * 4;
        mip_count += 1;
        if s == 1 {
            break;
        }
        s = (s / 2).max(1);
    }

    let mut rgba_mips = Vec::with_capacity(total_bytes);
    rgba_mips.extend_from_slice(&base);

    let mut prev = base;
    let mut cur_size = size;
    while cur_size > 1 {
        let half = (cur_size / 2).max(1);
        let mut next = vec![0u8; half * half * 4];
        for y in 0..half {
            for x in 0..half {
                for c in 0..4 {
                    let mut sum = 0u32;
                    for dy in 0..2 {
                        let sy = (y * 2 + dy).min(cur_size - 1);
                        for dx in 0..2 {
                            let sx = (x * 2 + dx).min(cur_size - 1);
                            sum += prev[(sy * cur_size + sx) * 4 + c] as u32;
                        }
                    }
                    next[(y * half + x) * 4 + c] = (sum / 4) as u8;
                }
            }
        }
        rgba_mips.extend_from_slice(&next);
        prev = next;
        cur_size = half;
    }

    Some(BuiltAtlas {
        base_size: plan.size,
        mip_count,
        rgba_mips,
    })
}
