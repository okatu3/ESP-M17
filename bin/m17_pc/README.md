# m17_pc ビルド済み（Windows 64 ビット）

`m17_pc` のソース（このリポジトリの `m17_pc/`）からビルドした実行ファイルです。フォルダーごとコピーして使えます。
使い方は [m17_pc/README.md](../../m17_pc/README.md) を見てください。

| ファイル | 中身 |
|---|---|
| `m17_pc.exe` | 画面付きのアプリ |
| `m17_cli.exe` | 画面なし（試験・スクリプト用） |
| `m17_test.exe` | M17 のパケットと符号の検査 |
| `hosts\M17Hosts.txt` | リフレクターの一覧 |
| `LICENSE-codec2.txt` | Codec 2（LGPL-2.1）の使用許諾 |

## ビルドの情報
* ソース：`main` のコミット 58c6b9d（2026-12-04）
* Codec 2 v1.2.0（静的リンク）
* コンパイラ：MinGW-w64 GCC 13（x86_64-w64-mingw32）、CMake ＋ Ninja、Release、`-static`
* 使う DLL は Windows に最初からあるもの（KERNEL32・USER32・GDI32・COMCTL32・SHELL32・WINMM・WS2_32・msvcrt）だけです。

Codec 2 は LGPL-2.1 です。このアプリのソースは `m17_pc/` にすべてあり、別の版の Codec 2 と組み合わせて
ビルドし直せます（手順は `m17_pc/README.md` の「ビルド」）。
