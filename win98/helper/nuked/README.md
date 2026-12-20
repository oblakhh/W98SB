Nuked-OPL3-fast 1.8-fast.3 by Tony Gies, a faster version of Nuked OPL3 by
Nuke.YKT, LGPL 2.1 or later (LICENSE), unmodified: from
github.com/tgies/Nuked-OPL3-fast at commit 044662e3 (2026-07-17, pull
request 1), fetched 2026-12-20.

    d7aef7dc41e358fdf7aec055985f072bec5dae94c2cd640dd64d421906623554  opl3.c
    535fe7b64cde5efae4519cdf3db0f5802e9449934d4f2ce22c677824d983c24d  opl3.h
    13b289c71911775cc312f63cb92eb39100c416b07626bf71248e312fdff5de8a  wf_rom.h
    cb1334c4c2ab4fe90476324d93668a9ead343b2d48a99a6855f2185d533e15bc  gen_logsin.py

`wf_rom.h` is the waveform table `gen_logsin.py` writes. The build needs
only the three C files.

The build sets `OPL_FIX_4OP_PITCH=1`, which turns on the pull request's
fix for the pitch of 4-operator voices (Nuked OPL3's commit ad4a9eb).
Two later changes of Nuked OPL3 are not in it: 765ec962 (4-operator
voices while the OPL3 mode bit is off) and 267ec689 (the order of the
left and right channel in the mixer).

Compiled into W98SBH.EXE (win98/helper), which is therefore distributed
under terms compatible with the LGPL: its source is this repository.
