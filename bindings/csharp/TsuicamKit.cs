// TsuicamKit.dll（tsuicam adapter kit）を C# から呼ぶための薄いラッパー。include/tsuicam_kit.h と同じ並び
using System;
using System.Runtime.InteropServices;

namespace Tsuicam.Kit
{
    /// <summary>TsuicamKit.dll の関数。説明は include/tsuicam_kit.h にある。</summary>
    public static class TsuicamKit
    {
        const string Dll = "TsuicamKit";
        public const int DefaultPort = 39570;
        public const int SpaceOpenVR = 0;
        public const int SpaceUnity = 1;

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int tak_init([MarshalAs(UnmanagedType.LPStr)] string gameName, int port, int space);

        /// <summary>pose = float[8]: px, py, pz, qx, qy, qz, qw, 縦の画角（度）。新しければ 1 を返す。</summary>
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int tak_get_camera([Out] float[] pose);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int tak_send_frame_d3d11(IntPtr texture);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern void tak_set_frame_d3d11(IntPtr texture);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern IntPtr tak_render_event_func();

        /// <summary>設定（tsuicam_kit.h を参照）: flipVertical, flipHorizontal, offsetX/Y/Z, yawOffset/pitchOffset/rollOffset。</summary>
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int tak_set([MarshalAs(UnmanagedType.LPStr)] string id, float value);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern float tak_get([MarshalAs(UnmanagedType.LPStr)] string id);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern void tak_shutdown();

        [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern IntPtr LoadLibrary(string path);

        /// <summary>TsuicamKit.dll をフルパスで読み込む。上の DllImport がそれを使えるようになる。</summary>
        public static bool Load(string dllPath) => LoadLibrary(dllPath) != IntPtr.Zero;
    }
}
