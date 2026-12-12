# m17_pc 配布パッケージ（Windows 64 ビット）

| ファイル | 中身 |
|---|---|
| [m17_pc_win64_20261212.zip](https://github.com/okatu3/ESP-M17/raw/main/release/m17_pc/m17_pc_win64_20261212.zip) | アプリ一式（展開して `m17_pc.exe` を起動。説明書 PDF も同梱） |
| [m17_pc_manual_ja.pdf](https://github.com/okatu3/ESP-M17/raw/main/release/m17_pc/m17_pc_manual_ja.pdf) | 取扱説明書（日本語、A4 10 ページ。2026-12-05 版。その後の変更は ZIP の「はじめにお読みください.txt」） |

* 2026-12-12 版：ソース 38c7ed3、Codec 2 v1.2.0（LGPL-2.1、静的リンク。ソース https://github.com/drowe67/codec2 タグ 1.2.0）
  * 新しい画面、スピーカーの選択、PTT ポートの一覧（IC-705 は CI-V のポートに印）、音の機器を名前で記憶、こわれたフレームの消音
* m17_pc は GPL-2.0。ソースはこのリポジトリの `m17_pc/`。

SHA-256
```
51e383cad0e6b067b9faa0556b3928187d8fcdded5b73162790e82cea034eeb0  m17_pc_win64_20261212.zip
7e92590e11d631b6bc7d9e3798045a7b55928191dc02eb55e8a15e2bb8264a45  m17_pc.exe
e35a8d84a509fe20a9e634b404d646922d62b264b89db07fa3341021ea8c4491  m17_cli.exe
ad817d4cd03ef17b66a6b11ee788603b430b60482ba6ad5d4887e3e6c424bdf5  m17_test.exe
9c535b03ad231a9751a2c5c62ea11db44bb3e18027a7c1ad52bf47622bb798c5  eq/705STANDARD.txt
```

M17（4値FSK・Codec 2）での送信は、ご自身の無線局の免許の範囲で。無保証です。
