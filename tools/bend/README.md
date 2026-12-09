# Bend trial: the paint-mixing core

Bend (https://bend-lang.com, Bend 2.0.40 when this was written) cannot run on the FM-1: its C
output carries a pthread/mmap heap runtime, and there is no bare-metal target. What it can do
here is spec and prove small pure kernels on the host, before the C is written or changed.

These two files are that trial's output, kept as a reference for `gm_composite`'s slow path in
`firmware/src/geomode.c`:

- `mix.bend` models the pot mixing: each shape adds its amount (saturating at 8) into the
  red/yellow/blue pots of every sub-pixel it covers. `plain` folds shapes per sub-pixel,
  `fast` sweeps sub-pixels per shape (the C walks the cover mask's set bits instead; same
  additions, different traversal). `main` checks the two agree on 200 generated shape lists
  x 3 channels. A broken copy (`mix_neg.bend` in the trial, not kept) fails 200/200, so the
  check has teeth.
- `sat8.bend` proves the saturation law the mixing rests on: capped addition associates, so
  traversal order cannot matter through the cap. `bend sat8.bend --verdict` rechecks it with
  the proven kernel.

Run them with a Bend 2 install (`curl -fsSL https://bend-lang.com/install.sh | sh`):

```
bend tools/bend/mix.bend            # 0 failures over 200 seeds x 3 channels
bend tools/bend/sat8.bend --check-only
bend tools/bend/sat8.bend --verdict
```

What this does not prove: the shipped C. The set-bit walk, the palette tables and the
scope/word/ticker overlays are outside the model, and the Nat law needs a Nat/U32 bridge
that Base does not ship. The C side of the link stays where it was: the regress goldens and
the strict emulator bench. If `gm_composite`'s mixing is ever restructured for speed, extend
`mix.bend` first (the remaining step is a fold-interchange proof over shapes x sub-pixels),
then port and re-run those two gates.
