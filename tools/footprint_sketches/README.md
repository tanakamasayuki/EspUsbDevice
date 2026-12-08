# Footprint measurement sketches

> 日本語版: [README.ja.md](README.ja.md)

These sketches are fixed probes used by `tools/footprint_matrix.py`. They are not
user-facing examples. Keep them small and stable: changing a probe changes the
measurement baseline for every library version.

`Base` measures the cost of starting a device with no Function. Each other probe
registers one Function so its Flash and static RAM delta can be compared with
`Base`. The linker removes library code that is never reached, so every probe must
create the Function and start the device. The probes use only API that exists
since v3.0.0, so every v3 release builds them.
