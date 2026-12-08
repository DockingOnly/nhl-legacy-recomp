# M2 fonts: the existing port draws random garbage glyphs on some launches (a texture-cache or
# upload race, by its issue tracker). 50 cold launches to the PLAY menu on the defaults, about
# 90 minutes. -Background keeps the PC usable (frontbuffer shots; don't mix them with window shots
# in one check):
#   .\scripts\run-matrix.ps1 -Matrix scripts\matrix\fonts.psd1 -Background
#   python scripts\font-check.py captures\<stamp>-matrix-fonts.md
@{
    Route   = 'scripts\routes\fonts.txt'
    Configs = @(
        @{ Name = 'launch'; Bug = 'fonts'; Repeat = 50; Extra = @() }
    )
}
