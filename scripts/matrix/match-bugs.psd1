# Settings to try against the bugs seen in the first match (docs/SPIKE.md, 2026-12-04).
# Each config is one run of the route with these extra flags. Run with scripts\run-matrix.ps1.
# Readback modes (from the SDK symbols): disabled/none, fast, some, full.
@{
    Route   = 'scripts\routes\match.txt'
    Configs = @(
        @{ Name = 'base'; Bug = 'reference'; Extra = @() }

        # Black or green/black pads, gloves, helmets, faces: textures the game renders on the GPU
        # and reads back on the CPU.
        @{ Name = 'resolve-full'; Bug = 'equipment'; Extra = @('--gpu.xenos.readback_resolve=full') }
        @{ Name = 'resolve-fast'; Bug = 'equipment'; Extra = @('--gpu.xenos.readback_resolve=fast') }
        @{ Name = 'memexport'; Bug = 'equipment'; Extra = @('--gpu.xenos.readback_memexport=true') }
        @{ Name = 'resolve-full-memexport'; Bug = 'equipment'
            Extra = @('--gpu.xenos.readback_resolve=full', '--gpu.xenos.readback_memexport=true') }
        # Resolves go straight from host render targets to shared memory when possible; turning
        # that off takes the slower, older route.
        @{ Name = 'no-direct-resolve'; Bug = 'equipment'; Extra = @('--gpu.xenos.direct_host_resolve=false') }
        @{ Name = 'snorm16-full-range'; Bug = 'equipment'; Extra = @('--gpu.xenos.snorm16_render_target_full_range=true') }

        # Players flash and vanish for a moment.
        @{ Name = 'occlusion'; Bug = 'flashing'; Extra = @('--gpu.xenos.occlusion_query_enable=true') }
        @{ Name = 'fuzzy-alpha'; Bug = 'flashing'; Extra = @('--gpu.d3d12.use_fuzzy_alpha_epsilon=true') }
        @{ Name = 'rt-memory'; Bug = 'flashing'; Extra = @('--gpu.xenos.texture_cache_memory_limit_render_to_texture=1024') }
    )
}
