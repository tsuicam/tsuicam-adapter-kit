# tsuicam-adapter-kit

ゲームを tsuicam のカメラに対応させるための部品（TAK）です。`TsuicamKit.dll` がカメラ位置の受信、座標変換、Spout2 での映像送信をまとめて行います。

| 場所 | 中身 |
|---|---|
| `include/tsuicam_kit.h` | C の API と説明 |
| `src/` | TsuicamKit.dll のソース（C++。OpenGL / Direct3D 11 / Direct3D 12） |
| `bindings/csharp/`, `bindings/java/` | C# 用、Java（JNA）用の呼び出しコード |
| `protocol/` | tsuicam アプリとの通信の決まり |
| `tools/send_test_camera.py` | tsuicam アプリの代わりに固定のカメラ位置を送るテスト用スクリプト（Python） |

## 使い方（アダプターを作る人へ）

[Releases](https://github.com/tsuicam/tsuicam-adapter-kit/releases) にある `tsuicam-adapter-kit-<バージョン>.zip` を使います。自分でビルドする必要はありません。

| zip の中 | 中身 |
|---|---|
| `bin/TsuicamKit.dll` | ゲームに入れる DLL（64ビット Windows） |
| `include/tsuicam_kit.h` | C の API と説明 |
| `bindings/` | C# 用、Java 用の呼び出しコード |
| `LICENSE`, `LICENSE-Spout2.txt` | ライセンス |

バージョンは「1.x」のように、1つ目の数字が同じものどうしなら使い続けられます。公式のアダプターは、ビルドのときにこの zip を自動で取ってきます。

## ビルド（Windows）

TAK そのものを作り直すときだけ必要です。Visual Studio Build Tools、CMake、Git を使います。Spout2 のソースはビルド時に GitHub から取得します。

```
cmake -S . -B build -A x64
cmake --build build --config Release
```

`build\Release\TsuicamKit.dll` ができます。

## ライセンス

MIT（`LICENSE`）。DLL に組み込まれる Spout2 は BSD 2-Clause です（`LICENSE-Spout2.txt`）。DLL を配布するときは両方を付けてください。
