# The free-list lock (src\nhllegacy_hooks.cpp, --nhllegacy.freelist_lock, on by default) against
# the live-play crashes in sub_827009C8 and sub_826FD068 (2026-12-05). "stress" honours thread
# affinities and priorities, which crashed 3 of 4 short matches without the lock. The long route
# plays about 10 more minutes, and autoplay.ps1 stops a run at its first crash report.
# All with the equipment fix (readback_resolve=full).
@{
    Route   = 'scripts\routes\match-long.txt'
    Configs = @(
        @{ Name = 'stress-lock'; Bug = 'crash'; Repeat = 3
            Extra = @('--gpu.xenos.readback_resolve=full', '--runtime.ignore_thread_affinities=false',
                '--runtime.ignore_thread_priorities=false') }
        @{ Name = 'stress-nolock'; Bug = 'crash'; Repeat = 2
            Extra = @('--gpu.xenos.readback_resolve=full', '--runtime.ignore_thread_affinities=false',
                '--runtime.ignore_thread_priorities=false', '--nhllegacy.freelist_lock=false') }
        @{ Name = 'defaults-lock'; Bug = 'crash'; Repeat = 2; Extra = @('--gpu.xenos.readback_resolve=full') }
    )
}
