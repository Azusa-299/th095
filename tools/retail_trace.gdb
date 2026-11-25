# Retail replay observation template for TH095 (JP 1.02a, th095.exe).
#
# Copy this file into a directory that holds th095.exe, th095.dat, thbgm.dat and
# th095.cfg, put exactly one replay in replay/th95_01.rpy (the replay browser
# lists th95_NN.rpy from disk and preselects the first entry), then run:
#
#   gdb -batch -x retail_trace.gdb
#
# Set $seed to the replay's header seed and $endTick to its input tick count.
# The log holds "TICK <index> <seed> <level+0x114> <px> <py> <cx> <cy> <charge>
# <cameraState> <bossX> <bossY> <level+0x10c>"; index N is the state *before*
# input tick N, so it lines up with port trace row N-1
# (tools/replay_diff.py does that shift).
#
# The replay browser is driven by writing the raw input word at 0x4BE21E:
# 0x22 = down + shoot picks the Replay entry on the title menu, 2 = shoot
# confirms the selected replay.

set pagination off
set print thread-events off
set auto-load off
set confirm off
file th095.exe
set logging file lv2-trace.log
set logging overwrite on
set logging redirect on
set logging enabled on
set $seed = 33000
set $endTick = 2132
set $tick = -1
break *0x447091
commands
  silent
  set *(unsigned short *)0x4be21e = 0x22
  disable 1
  continue
end
break *0x44e1c4 if *(int *)(*(char **)($ebp - 0x60) + 0xea8) != 0 && *(int *)(*(char **)(*(char **)($ebp - 0x60) + 0xea8) + 0x20) != 0
commands
  silent
  set *(unsigned short *)0x4be21e = 2
  disable 2
  continue
end
break *0x435130
commands
  silent
  printf "LOAD %s archive=%d\n", *(char **)($esp + 4), *(int *)0x4bded0
  continue
end
break *0x434830 if *(unsigned int *)$ecx == 1 && *(unsigned short *)(*(char **)($ecx + 32) + 4) == $seed
commands
  silent
  set $tick = *(int *)($ecx + 28)
  set $player = *(char **)0x4c4e70
  set $level = *(char **)0x4bdec8
  set $boss = *(char **)(*(char **)0x4bddc0 + 2534912)
  set $bx = 0.0
  set $by = 0.0
  if $boss != 0
    set $bx = *(float *)($boss + 10400)
    set $by = *(float *)($boss + 10404)
  end
  printf "TICK %d %u %d %.9g %.9g %.9g %.9g %.9g %d %.9g %.9g %.9g\n", $tick, *(unsigned short *)0x4be208, *(int *)($level + 0x114), *(float *)($player + 0x1e30), *(float *)($player + 0x1e34), *(float *)($player + 0x2a00), *(float *)($player + 0x2a04), *(float *)($player + 0x29bc), *(int *)($player + 0x1e3c), $bx, $by, *(float *)($level + 0x10c)
  if $tick >= $endTick - 1
    quit
  end
  continue
end
break *0x4306d0 if $tick >= 0
commands
  silent
  printf "COLLISION %d\n", $tick
  continue
end
break *0x432d10 if $tick >= 0
commands
  silent
  printf "SHUTTER %d\n", $tick
  continue
end
break *0x4339e8 if $tick >= 0
commands
  silent
  set $photo = *(char **)($esp + 8)
  printf "PHOTO %d %d base=%d count=%d nearby=%d distance=%.9g\n", $tick, *(int *)$photo, *(int *)($photo+4), *(int *)($photo+8), *(int *)($photo+12), *(float *)($photo+20)
  continue
end
run
