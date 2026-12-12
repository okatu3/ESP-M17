# M17 for FM radios and PCs (Codec 2 + 4-FSK)

An open implementation of **M17** digital voice — Codec 2 for the voice and the M17 4-FSK air interface —
with no patented vocoder (no AMBE) and no vendor parts.

FM 無線機と PC で使う、**M17**（オープンな規格のデジタル音声。声は **Codec 2**、電波は 4 値 FSK）の実装です。
特許のある方式（AMBE）や、他社の部品は使っていません。

## Download / ダウンロード

Windows 64-bit package (with Japanese manual PDF): [release/m17_pc/](release/m17_pc/README.md)
— [m17_pc_win64_20261212.zip](https://github.com/okatu3/ESP-M17/raw/main/release/m17_pc/m17_pc_win64_20261212.zip) ・ [m17_pc_manual_ja.pdf](https://github.com/okatu3/ESP-M17/raw/main/release/m17_pc/m17_pc_manual_ja.pdf)

## Parts / 部品

| Folder | What it is | Manual |
|---|---|---|
| `m17_pc/` | Windows M17 station: **reflector** client (UDP 17000), **radio** mode (sound-card 4-FSK modem), **relay** (radio ⇔ reflector). Windows の M17 局 | [m17_pc/README.md](m17_pc/README.md) |
| `m17_modem/core/` | M17 air side (LSF / stream frames, FEC) and the 4-FSK modem, shared by m17_pc and the ESP32. 電波側の共通部品 | [m17_modem/README.md](m17_modem/README.md) |
| `m17_modem/esp32/` | **ESP32-A1S (ES8388)** modem: plugs into an FM radio's 9600 bps DATA port. FM 無線機のデータ端子につなぐモデム | same |
| `m17_modem/pc/` | Air-side checks and loop-back test (`m17_rf_test`) | same |
| `taikou-test1-1/` | Two IC-705s into dummy loads: measures the TX audio path, builds the TX equalizer | [taikou-test1-1/README.md](taikou-test1-1/README.md) |
| `docs/m17/` | Wiring of the radio DATA port. 配線図 | — |

Transmit paths: today an FM radio driven through its DATA port (ESP32-A1S or the PC sound card).
A direct SDR path (PlutoSDR) is planned.
送信経路は、今は FM 無線機のデータ端子経由（ESP32-A1S または PC のサウンドカード）。PlutoSDR 直接の経路も予定しています。

Work notes, wiring and test status (Japanese): [M17.md](M17.md)

## Build / ビルド

```
m17_pc\build.bat               → build_m17_pc\m17_pc.exe (GUI), m17_cli.exe, m17_test.exe
m17_modem\pc\build.bat         → build_m17_modem_pc\m17_rf_test.exe
m17_modem\esp32                → ESP-IDF 5.1.6 (idf_env.bat, then idf.py build)
taikou-test1-1\build.bat       → build_taikou\taikou-test1-1.exe, taikou-gui.exe
```

Codec 2 is **not bundled**. Build https://github.com/drowe67/codec2 (tag `1.2.0`) in
`%USERPROFILE%\tools\codec2\build_w64`; the PC tools use w64devkit in `%USERPROFILE%\tools\w64devkit`.

## Operating / 運用について

* Transmit only within your amateur licence, and tune into a dummy load.
  電波を出すのは、M17（4 値 FSK）の送信が自局の免許の範囲に入ってから。調整はダミーロードで。
* Relaying reflector traffic over the air may need permission under your licence. Do not leave it unattended.
  リフレクターの通話を自局の電波で送る中継は、免許・運用条件を確かめてから。無人で動かさない。

## License / ライセンス

This repository: GPL-2.0 ([LICENSE](LICENSE)). Codec 2 (linked, not included): LGPL-2.1 — see
[LICENSE-NOTICE.txt](LICENSE-NOTICE.txt).
