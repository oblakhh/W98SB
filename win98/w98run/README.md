# win98/w98run/

`W98RUN.EXE` is the test runner inside the Windows 98 test VM. `WIN.INI`'s
`run=` line of the VM's `golden.img` starts it. It reads `C:\SB\RUN.TXT`,
runs one job per line, logs every step to `C:\SB\RES\RUN.LOG`, then
shuts Windows down so that QEMU exits and the host reads `C:\SB\RES`
back. Without a `RUN.TXT` it does nothing (interactive use).

| `RUN.TXT` line | Meaning |
| --- | --- |
| `& command line` | start it and go on (the helper) |
| `N command line` | start it, wait up to N seconds for it to end or for `C:\SB\RES\DONE` to appear (deleted before each job), then end it |
| `# ...` | a comment |

| File | What |
| --- | --- |
| `w98run.c` | the runner (MinGW, no C run-time, no window) |

`make` builds `build/win98/W98RUN.EXE`. `tools/qemu/w98vm.py` copies it
into every run ([docs/testing.md](../../docs/testing.md) "Runs in the
test VM").
