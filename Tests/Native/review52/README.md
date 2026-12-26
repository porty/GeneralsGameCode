# Batch 52 review probes (Fable)

Review-only scripts for `6f562adad..f565407fb` (cross-platform LAN joins). Not part of the port, not
registered with ctest; paths inside point at the reviewer's scratch tree (`build/f52-rel`, `build/f52-runs`)
and need adjusting before reuse.

- `f52_lan.py`, `f52_scn.py`: lan_test.py with a packet dump at exit and the review scenarios
  (`stale`, `late`, `start`, `echo`, `dupdeny`, `unknown`, `leak`, `leakjoin`, `winlobby`, `mod`).
  `scn.sh GAME SCENARIO [ENGINE]` runs one in its own namespaces.
- `live.sh`: the `windows` scenario against the VC6 build under Wine (`build/docker`).
- `mutants.py`, `slink.py`, `mutrun.sh`: the mutant table, the object-first relink, the sweep.
- `inicrc.py`, `big.py`: the INI CRC of an install with the merged and the original Generals `readLine`.
- `rephdr.py`, `filecrc.c`: replay header CRCs; the engine's CRC of files and words.
- `pexref.py`, `pever.py`: string cross references in a PE file (the Steam `Game.dat` version and CRC routine).
- `joins.py`: join messages, markers and system chat of a packet dump.
