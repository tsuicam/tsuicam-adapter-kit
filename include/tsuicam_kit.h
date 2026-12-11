/**
 * @file tsuicam_kit.h
 * @brief tsuicam adapter kit（TAK）の C API。
 *
 * ゲームの中のアダプターが使う DLL（TsuicamKit.dll）。
 *   - tsuicam アプリからカメラの位置を OSC/UDP（127.0.0.1）で受け取る
 *   - それをゲームの座標系に変える
 *   - ゲームの映像を Spout2 で OBS に送る（OpenGL、Direct3D 11、Direct3D 12）
 *
 * スレッド: tak_init と tak_get_camera はどのスレッドから呼んでもよい。
 * tak_send_frame_gl は、GL コンテキストが有効なゲームの描画スレッドで呼ぶ。
 */
#ifndef TSUICAM_KIT_H
#define TSUICAM_KIT_H

#ifdef _WIN32
#define TAK_API __declspec(dllexport)
#else
#define TAK_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** @brief カメラの位置を受け取る UDP ポートの初期値。 */
#define TAK_DEFAULT_PORT 39570

/** @brief tak_get_camera が返す位置と向きの座標系。 */
enum {
    /** SteamVR / OpenXR の部屋の空間。右手系、Y が上、メートル、カメラは -Z を見る（Minecraft + Visor）。 */
    TAK_SPACE_OPENVR = 0,
    /** Unity の空間。左手系、Y が上、メートル、カメラは +Z を見る。 */
    TAK_SPACE_UNITY = 1
};

/** @brief Spout の送信名。どのゲームでも同じ。 */
#define TAK_SENDER_NAME "tsuicam"

/**
 * @brief カメラの位置の受信を始める。
 * @param game_name ゲームの名前（Spout の送信名はいつも TAK_SENDER_NAME）。
 * @param port 受信する UDP ポート。0 なら TAK_DEFAULT_PORT。
 * @param space 返す座標系（TAK_SPACE_OPENVR か TAK_SPACE_UNITY）。
 * @return 成功で 1、失敗（ポートが使われているなど）で 0。
 */
TAK_API int tak_init(const char* game_name, int port, int space);

/**
 * @brief 最新のカメラの位置を受け取る。
 * @param out float 8つ: px, py, pz, qx, qy, qz, qw, 縦の画角（度）。
 * @return 1秒以内に届いていれば 1。届いていなければ 0（out はそのまま）。
 */
TAK_API int tak_get_camera(float* out);

/**
 * @brief GL_TEXTURE_2D（GL の描画どおり、原点は左下）を Spout へ送る。
 *
 * 出力はいつも 1920x1080、最大 60fps。縦横比は保ち、余りは帯になる。
 * @return 送ったら 1、fps の制限で飛ばしたら 0、エラーならマイナス。
 */
TAK_API int tak_send_frame_gl(unsigned int texture, int width, int height);

/**
 * @brief tak_send_frame_gl と同じ。ただし映像の縦横比がテクスチャと違うエンジン向け
 * （正方形のテクスチャに 16:9 の映像が入っている、など）。
 *
 * テクスチャ全体を content_aspect（幅 / 高さ）に引き伸ばしてから、はめ込む。
 */
TAK_API int tak_send_frame_gl_aspect(unsigned int texture, int width, int height, float content_aspect);

/**
 * @name Direct3D 11（Unity など D3D11 のエンジン）
 * texture は ID3D11Texture2D*（Unity なら RenderTexture.GetNativeTexturePtr()）。そのままの大きさで、最大 60fps で送る。
 * tak_send_frame_d3d11 は、デバイスの immediate context を持つスレッドで呼ぶ。
 * 描画スレッドがあるエンジン（Unity）は、tak_set_frame_d3d11 を一度呼び、毎フレーム tak_render_event_func の
 * 関数を発行する（Unity なら GL.IssuePluginEvent）。そうすると送信が描画スレッドで行われる。
 * @{
 */
TAK_API int tak_send_frame_d3d11(void* texture);
TAK_API void tak_set_frame_d3d11(void* texture);
TAK_API void* tak_render_event_func(void);
/** @} */

/**
 * @brief Direct3D 12 のテクスチャを送る。出力の決まりは D3D11 と同じ。
 *
 * そのテクスチャへのフレームの処理を発行したあとで呼ぶ。
 * @param command_queue ゲームの ID3D12CommandQueue（direct キュー）。
 * @param texture ID3D12Resource*（2D）。
 * @param state 呼ぶときにテクスチャがある D3D12_RESOURCE_STATES（呼んだあとも同じ状態のまま）。
 */
TAK_API int tak_send_frame_d3d12(void* command_queue, void* texture, int state);

/**
 * @name 設定
 * アダプターは tak_init のあとに初期値を入れる。tsuicam アプリは
 * OSC /Tsuicam/Set ,s<f|i|T|F>（名前、値）でいつでも変えられる。オン・オフは 0 がオフ、それ以外がオン。
 *   flipVertical, flipHorizontal         出力映像の上下・左右反転（両方で 180 度回転）
 *   offsetX, offsetY, offsetZ             カメラの位置の補正（メートル、SteamVR の部屋の空間）
 *   yawOffset, pitchOffset, rollOffset    カメラの向きの補正（度。順に Y, X, Z 軸まわり）
 * 補正: pos' = R * pos + offset、rot' = R * rot、R = yaw * pitch * roll。
 * tak_set は、名前を知っていれば 1、知らなければ 0 を返す。
 * @{
 */
TAK_API int tak_set(const char* id, float value);
TAK_API float tak_get(const char* id);
/** @} */

/** @brief 受信を止め、Spout の送信をやめる（映像を送っていたなら GL スレッドで呼ぶ）。 */
TAK_API void tak_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif
