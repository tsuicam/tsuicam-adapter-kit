# 通信の決まり

tsuicam アプリからゲーム側のアダプターへ、カメラの位置を OSC で送ります。受信と座標変換は TsuicamKit.dll が行います。

- UDP `127.0.0.1:39570`（同じ PC の中だけ）
- OSC 1.0。1 つのパケットに 1 つのメッセージを入れます（`#bundle` は未対応）

## `/Tsuicam/Cam` カメラの位置（アプリ → アダプター、毎秒 60 回）

型: `,ffffffffh`

| 順番 | 型 | 内容 |
|---|---|---|
| 1〜3 | float32 | 位置 x, y, z（メートル） |
| 4〜7 | float32 | 回転 qx, qy, qz, qw |
| 8 | float32 | 縦の画角（度） |
| 9 | int64 | 送信側の時刻（マイクロ秒）。受信側は使っていません。省略できます |

座標は SteamVR の standing 空間です（右手系、Y が上、カメラは -Z を向く）。

## `/Tsuicam/Set` 設定の変更

型: `,sf` / `,si` / `,sT` / `,sF`（設定の名前、値）。オン・オフの設定は 0 がオフ、それ以外がオンです。
TsuicamKit.dll が受け付けます。tsuicam アプリの 1.0.0 は、このメッセージを送りません。

| 名前 | 内容 |
|---|---|
| `flipVertical`, `flipHorizontal` | 出力映像の上下・左右反転 |
| `offsetX`, `offsetY`, `offsetZ` | カメラ位置の補正（メートル） |
| `yawOffset`, `pitchOffset`, `rollOffset` | カメラの向きの補正（度。順に Y, X, Z 軸まわり） |

## 受信が途切れたとき

最後の受信から 1 秒を過ぎると、`tak_get_camera` は 0 を返します。

## 映像（アダプター → アプリ・OBS）

映像は OSC ではなく Spout2 で送ります。送信名はどのゲームでも `tsuicam` です。
