# Crashes in live play: 3 of 10 match-bugs runs (2026-12-05) crashed 3.5-4.5 minutes in, in
# different guest threads, two of them in the game's job/callback code (sub_826FD068,
# sub_827009C8). The SDK ignores guest thread affinities and priorities by default; code written
# for the 360 may rely on them. Four runs each, all with the equipment fix (readback_resolve=full).
@{
    Route   = 'scripts\routes\match.txt'
    Configs = @(
        @{ Name = 'defaults'; Bug = 'crash'; Repeat = 4; Extra = @('--gpu.xenos.readback_resolve=full') }
        @{ Name = 'affinity'; Bug = 'crash'; Repeat = 4
            Extra = @('--gpu.xenos.readback_resolve=full', '--runtime.ignore_thread_affinities=false') }
        @{ Name = 'affinity-priority'; Bug = 'crash'; Repeat = 4
            Extra = @('--gpu.xenos.readback_resolve=full', '--runtime.ignore_thread_affinities=false',
                '--runtime.ignore_thread_priorities=false') }
    )
}
