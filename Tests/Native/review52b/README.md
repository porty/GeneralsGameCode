# Batch 52b review probes (Fable)

Review-only scripts for `f565407fb..e5d044635` (review fixes of the cross-platform LAN joins). Not part of the
port, not registered with ctest; `scn.sh` names the reviewer's scratch tree (`build/f52b-rel`, `build/f52b-runs`).

- `f52b_lan.py`, `f52b_scn.py`: lan_test.py with a packet dump at exit and the review scenarios (`stale`, `late`,
  `fill`, `echo`, `dupdeny`, `dupdeny_late` [accept=N dup=S dupfirst=S delay=S], `start` [join=late], `gstart`,
  `leak`, `natnat` [other=ENGINE]). `scn.sh GAME SCENARIO [KEY=VALUE...]` runs one (ENGINE, TAG, TMO, KEEP from
  the environment), also lan_test.py's own (`builds`, `windows exe=... host=...`).
- `rdiff.cpp`: the original Generals `INI::readLine` (9be5485a4^, verbatim loop) against the merged reader's line
  starts + `nativeINIRetailLineText` (the function's text is cut from NativeINIRetailCRC.cpp into `text_fn.inc`:
  `awk '/^Int nativeINIRetailLineText/,/^void nativeINIRetailBegin/'`, the last line dropped), on random files.
- `inicrc2.py INSTALL TRACE`: both INI CRCs after each file of an engine trace (`initrace: MERGED RETAIL name`,
  printed by a relinked engine: INI::load's end, `XferCRC::getCRC` of both), emulated from the install's bytes,
  loose files before archives. `big.py`, `slink.py` as in review52.
- `results/`: the check lines of each run; `builds-and-mutants.txt`: lan_test.py `builds` on the originals and on
  four mutants of NativeLANBuild.cpp (answer window +1 and +3, the deny's sender test off, its game address test off).
