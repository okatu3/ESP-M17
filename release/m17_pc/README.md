# m17_pc 配布パッケージ（Windows 64 ビット）

| ファイル | 中身 |
|---|---|
| [m17_pc_win64_20261221.zip](https://github.com/okatu3/ESP-M17/raw/main/release/m17_pc/m17_pc_win64_20261221.zip) | アプリ一式（展開して `m17_pc.exe` を起動。説明書 PDF も同梱） |
| [m17_pc_manual_ja.pdf](https://github.com/okatu3/ESP-M17/raw/main/release/m17_pc/m17_pc_manual_ja.pdf) | 取扱説明書（日本語、A4 11 ページ。2026-12-21 版） |

* 2026-12-21 版：ソース caa34df、Codec 2 v1.2.0、Codec2-mod / Codec2-mod-neural（LGPL-2.1、静的リンク。ソース https://github.com/M17-Project/Codec2-mod 、https://github.com/M17-Project/Codec2-mod-neural ）、FARGAN（Opus、BSD-3-Clause）
  * ニューラル受信音声（FARGAN、オン／オフ・通話中に切替可）、免許の照合を削除、説明書を 2026-12-21 版に
* 2026-12-12 版：ソース 38c7ed3、Codec 2 v1.2.0（LGPL-2.1、静的リンク。ソース https://github.com/drowe67/codec2 タグ 1.2.0）
  * 新しい画面、スピーカーの選択、PTT ポートの一覧（IC-705 は CI-V のポートに印）、音の機器を名前で記憶、こわれたフレームの消音
* m17_pc は GPL-2.0。ソースはこのリポジトリの `m17_pc/`。

SHA-256（2026-12-21 版）
```
d248eed96c5f743e82ed2ae4ea94f956e0213077232a284027a53f2320b453fd  m17_pc_win64_20261221.zip
b1f1de4d9e040e3ace8c32e825397fd0f71f30d1cec723ada15794322d7281de  m17_pc.exe
a0fbffed18596438a7f0b1dd1b3127e19fa15627b6e42ff3e2c953cfe0a298c3  m17_cli.exe
4b1fed1bb93be5020dc109ce9ccd9acec3eea199c891cdbfc466628c8e8553ce  m17_test.exe
9c535b03ad231a9751a2c5c62ea11db44bb3e18027a7c1ad52bf47622bb798c5  eq/705STANDARD.txt
```

M17（4値FSK・Codec 2）での送信は、ご自身の無線局の免許の範囲で。無保証です。
