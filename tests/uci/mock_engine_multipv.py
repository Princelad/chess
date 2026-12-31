#!/usr/bin/env python3
"""Mock UCI engine emitting three canned MultiPV info lines."""
import sys

for line in sys.stdin:
    line = line.strip()
    if not line:
        continue
    if line == "uci":
        print("id name MockMultiPvEngine 1.0")
        print("uciok")
        sys.stdout.flush()
    elif line == "isready":
        print("readyok")
        sys.stdout.flush()
    elif line.startswith("go"):
        print("info depth 12 seldepth 15 multipv 1 score cp 35 nodes 1200 nps 60000 time 20 pv e2e4 e7e5 g1f3")
        print("info depth 12 seldepth 15 multipv 2 score cp -18 nodes 1200 nps 60000 time 20 pv d2d4 g8f6")
        print("info depth 10 seldepth 12 multipv 3 score mate -2 nodes 900 nps 45000 time 20 pv f1c4 g8f6")
        sys.stdout.flush()
        print("bestmove e2e4")
        sys.stdout.flush()
    elif line == "quit":
        break
