# M1's done test: five full exhibition games in a row on the defaults (rtv, readback, free-list
# lock, no title memory cap) with no crash. About 40 minutes each; autoplay.ps1 stops a run at
# its first crash report.
@{
    Route   = 'scripts\routes\match-full.txt'
    Configs = @(
        @{ Name = 'defaults'; Bug = 'crash'; Repeat = 5; Extra = @() }
    )
}
