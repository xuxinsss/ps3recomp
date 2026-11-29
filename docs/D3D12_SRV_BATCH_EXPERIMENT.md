# Opt-in legacy D3D12 SRV batching

`PS3_RSX_SRV_COPY_BATCH` is disabled by default. `1` stages all sixteen views
and copies the complete draw table. `2` also preserves the existing per-slot
null-view reuse, copying only changed destinations. The existing
`RSX_D3D12_NULL_SRV_CACHE_DISABLE` disables that reuse in mode 2 as well.

The source cache is invalidated for every render batch, including offscreen
renders. Only guest textures pinned by `vp_tex.used` and null views may reuse
sources. Transient render targets use per-unit scratch descriptors; a hash
collision within one draw also uses scratch instead of overwriting a selected
source. Real writes invalidate the destination's remembered null view. All
texture validation, resource transitions, draw work and shader/PSO keys remain
on their original paths. Failure to allocate the CPU-only heap falls back to
the original writes.

Run `python tools/test_d3d12_srv_batch.py` for the independent table oracle and
three broken-cache negative controls. On Windows it additionally compares
exact WARP GPU readback for direct, complete-table and sparse-destination copies,
including null-to-real-to-null transitions, swizzles, same-draw collisions and
cross-generation resource replacement. The test uses an installed C compiler;
`CC` can select clang-cl or a POSIX C compiler as appropriate.

The mechanism was extracted from the forest experiment archived at
`ac33784aedaaae00724fd2e02a4714d53c2e18c9`; no whole-table reuse, SPURS lookahead,
LS double buffering or PSO lookup experiment was imported. This is an
experimental opt-in, not a claim of a general performance improvement. Current
game measurements and scene qualification live in the separate port/lab topic.
