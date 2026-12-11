package io.github.tsuicam.kit;

import com.sun.jna.Library;
import com.sun.jna.Native;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

/**
 * TsuicamKit.dll（tsuicam adapter kit）を JNA で Java から呼ぶための薄いラッパー。
 * include/tsuicam_kit.h と1対1で対応する。JNA は Minecraft に入っているので、jar を足す必要はない。
 */
public interface TsuicamKit extends Library {
    int DEFAULT_PORT = 39570;
    int SPACE_OPENVR = 0;
    int SPACE_UNITY = 1;

    int tak_init(String gameName, int port, int space);

    /** out = float[8]: px, py, pz, qx, qy, qz, qw, 縦の画角（度）。新しければ 1 を返す。 */
    int tak_get_camera(float[] out);

    /** GL スレッドでだけ呼ぶ。送ったら 1、fps の制限で飛ばしたら 0、エラーならマイナス。 */
    int tak_send_frame_gl(int texture, int width, int height);

    /** tak_send_frame_gl と同じ。ただし先に映像を contentAspect（幅 / 高さ）に引き伸ばす。 */
    int tak_send_frame_gl_aspect(int texture, int width, int height, float contentAspect);

    /** 設定（tsuicam_kit.h を参照）: flipVertical, flipHorizontal, offsetX/Y/Z, yawOffset/pitchOffset/rollOffset。 */
    int tak_set(String id, float value);

    float tak_get(String id);

    void tak_shutdown();

    /**
     * クラスパスのリソース（例: "/natives/TsuicamKit.dll"）から DLL を dir にコピーして読み込む。
     */
    static TsuicamKit load(String resource, Path dir) throws IOException {
        Path dll = dir.resolve("TsuicamKit.dll");
        try (InputStream in = TsuicamKit.class.getResourceAsStream(resource)) {
            if (in == null) throw new IOException("Missing resource " + resource);
            Files.createDirectories(dir);
            try {
                Files.copy(in, dll, StandardCopyOption.REPLACE_EXISTING);
            } catch (IOException e) {
                // 別に動いているゲームが使用中。今あるコピーをそのまま使う
                if (!Files.exists(dll)) throw e;
            }
        }
        return Native.load(dll.toAbsolutePath().toString(), TsuicamKit.class);
    }
}
