# M17 conformance suite / M17 適合試験

ESP-M17 checked against the M17 Project's reference test vectors,
[m17-conformance](https://github.com/M17-Project/m17-conformance) (spec 2.2.0, suite `v0.1.0`, see `SUITE_VERSION`).
The vectors were written from the spec text alone; libm17, OpenRTX, MMDVMHost, pyM17, m17rt and go-m17 are tested with the same set.

M17 プロジェクトの公式テストベクトル（仕様 2.2.0、986 件）で、ESP-M17 の符号化・復号が仕様どおりかを確かめます。

```sh
tests/conformance/run.sh                    # all vectors / 全部
tests/conformance/run.sh -layer 1,2 -v      # m17harness flags pass through / 絞り込み
```

Needs Go 1.24+, gcc and git (Linux, macOS or WSL). The suite is cloned once into `tests/conformance/.cache/`.

- `adapter/` — the bridge between the harness and our C code (cgo). It compiles `m17_modem/core/m17_rf.c`,
  `m17_modem/core/m17_modem.c` and `m17_pc/m17.c` as they are and only calls them; where ESP-M17 has no function
  for a step it answers `unsupported` instead of doing the step itself.
  `tx_decode` goes through the real receiver: symbols → `m17_mod` → `m17_demod` → `m17_rf_decode_*`.
  `baseband_decode` feeds the vector's 48 kHz baseband (Hz × 3 → int16) to `m17_demod`.
- `baseline.json` — the vectors that pass today. `run.sh` exits 1 if one of them fails (a regression) and lists new passes;
  after a fix, copy `.cache/passing.json` over it.

## Result / 結果 (main f6bb62c, 2026-12-10)

|  | pass | fail | skip | info |
|---|---|---|---|---|
| layer 1 building blocks | 556 | 13 | 42 | 8 |
| layer 2 frames | 80 | 0 | 83 | 0 |
| layer 3 whole transmissions | 6 | 4 | 11 | 0 |
| layer 4 decoder robustness | 34 | 0 | 23 | 3 |
| layer 5 baseband | 27 | 8 | 88 | 0 |
| total | 703 | 25 | 247 | 11 |

The coding chain (CRC, Golay, convolutional code, Viterbi, P1/P2, interleaver, randomizer, symbols), LSF and stream
frames encode and decode exactly; clean 48 kHz baseband, frequency offset, deviation error, inverted polarity and noise decode.

Failing:
- callsign input (13): no refusal of invalid callsigns (empty, too long, bad characters, `#` rules), `@all` in lowercase.
- late entry (3): the LSF rebuilt from the LICH lives in `m17_pc/m17_engine.c`, not in the core, so the core cannot do it.
- clock error ±2000 ppm (2): frames decoded with errors are delivered instead of dropped ("nothing delivered may be wrong").
- BERT (7): not implemented.

Skipped: packet mode (on PR #4, not in main yet), BERT, P3, data type specifier, 24 kHz baseband (the modem runs at 48 kHz only),
`baseband_encode`.
