# Title memory budget (runtime.title_memory_mb). The SDK default, 480 MB, makes a thread fail to
# start about a second in and the game hangs; 0 (no cap) works. A real 360 has 512 MB in total,
# so 512 is the honest cap if it boots. Judge each run by the title screen and by the log
# ("over the title memory budget", "Thread creation failed").
@{
    Route   = 'scripts\routes\boot-to-title.txt'
    Configs = @(
        @{ Name = 'uncapped'; Bug = 'memory'; TitleMemoryMb = 0; Extra = @() }
        @{ Name = 'cap-512'; Bug = 'memory'; TitleMemoryMb = 512; Extra = @() }
        @{ Name = 'cap-480-small-shim-heap'; Bug = 'memory'; TitleMemoryMb = 480; Extra = @('--runtime.heap_size_mb=64') }
    )
}
