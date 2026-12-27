# FreeSerf Open HD

Complete local HD texture pack (scale 2), all 1501 assets / 29 families.
Every non-tree source is exactly 4× its logical display size (8× native,
equivalent 1:1 at max 4× zoom), rendered via `display_width`/`display_height`
metadata. Trees (`map_object` 0-23) are preserved as full-resolution 1024x1024
sources with their existing display/offset metadata.

No proprietary `.PA` data is bundled. Audio is not bundled; empty sound/music
metadata stubs keep audio lookups silent.

Pack contents: 1501 assets across 29 families (26 image families + 3 technical mask families), no `.PA` files, no bundled audio.
Genuine HD provenance (see `HD-PROVENANCE.json`): prototype HD masters/cutouts, HD procedural generators, and normalized/formula HD serf sprites. Binary 4× fonts/technical masks (`font`, `font_shadow`, `map_mask_up/down`, `path_mask`) are binary-preserved NEAREST masks, not art upscales. Only 26 serf_direction cargo sprites (512-537) remain fallback `upscale_2x_lanczos`. Provenance tiers: {"fullres_tree_preserved": 24, "hd_master_resized": 47, "hd_prototype_fitted": 201, "hd_resource_fitted": 26, "hd_serf_normalized": 490, "procedural_hd": 20, "procedural_hd_generator": 442, "procedural_hd_shadow": 137, "upscale_2x_lanczos": 26, "upscale_2x_nearest_binary": 237}.

Engine/tools: HD cursor scaling enabled; open_hd build/finalize tools updated for 4× HD sources.

Launch (resize the window or use -f fullscreen for larger UI):

    ./build/src/FreeSerf -g ./open_hd -a

## Licence

Le pack d'assets HD Open HD est publié sous **Creative Commons CC0 1.0
Universal** (voir `../assets/LICENSE`).
