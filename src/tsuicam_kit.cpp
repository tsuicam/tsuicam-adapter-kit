/**
 * @file tsuicam_kit.cpp
 * @brief tsuicam adapter kit の本体。API の説明は include/tsuicam_kit.h にある。
 */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "Spout.h"  // Spout2 のソースはこの DLL に組み込む
#include "tsuicam_kit.h"

namespace {

constexpr int kOutW = 1920, kOutH = 1080;
constexpr double kMaxFps = 60.0;
constexpr int64_t kFreshMs = 1000;

// ---- カメラの状態（OpenVR の空間で持つ） ----------------------------------------------------
std::mutex g_camLock;
float g_cam[8];
int64_t g_camAtMs = -1;
int g_space = TAK_SPACE_OPENVR;

// ---- 設定 ----------------------------------------------------------------------------------
enum { kFlipV, kFlipH, kOffX, kOffY, kOffZ, kYaw, kPitch, kRoll, kCount };
const char* const kIds[kCount] = {"flipVertical", "flipHorizontal", "offsetX", "offsetY", "offsetZ",
                                  "yawOffset", "pitchOffset", "rollOffset"};
std::atomic<float> g_set[kCount];

int IdOf(const char* id) {
    if (!id) return -1;
    for (int i = 0; i < kCount; i++)
        if (std::strcmp(id, kIds[i]) == 0) return i;
    return -1;
}

void QMul(const float a[4], const float b[4], float o[4]) {  // xyzw
    float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    float y = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    float z = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    o[0] = x; o[1] = y; o[2] = z; o[3] = w;
}

void QRotate(const float q[4], float v[3]) {
    float p[4] = {v[0], v[1], v[2], 0}, c[4] = {-q[0], -q[1], -q[2], q[3]}, t[4], r[4];
    QMul(q, p, t);
    QMul(t, c, r);
    v[0] = r[0]; v[1] = r[1]; v[2] = r[2];
}

// OpenVR の空間の位置と向き（c[0..6]）に、補正の設定をかける
void Calibrate(float c[8]) {
    const float d = 3.14159265f / 360.f;  // 1度あたりの半角（ラジアン）
    float yaw = g_set[kYaw] * d, pitch = g_set[kPitch] * d, roll = g_set[kRoll] * d;
    float qy[4] = {0, std::sin(yaw), 0, std::cos(yaw)};
    float qx[4] = {std::sin(pitch), 0, 0, std::cos(pitch)};
    float qz[4] = {0, 0, std::sin(roll), std::cos(roll)};
    float t[4], r[4], q[4];
    QMul(qy, qx, t);
    QMul(t, qz, r);
    QRotate(r, c);
    c[0] += g_set[kOffX];
    c[1] += g_set[kOffY];
    c[2] += g_set[kOffZ];
    QMul(r, c + 3, q);
    std::memcpy(c + 3, q, sizeof q);
}

std::string g_senderName = TAK_SENDER_NAME;
std::atomic<bool> g_running{false};
SOCKET g_sock = INVALID_SOCKET;
std::thread g_thread;

int64_t NowMs() { return (int64_t)GetTickCount64(); }

// ---- 最小限の OSC の読み取り -----------------------------------------------------------------------
struct Reader {
    const uint8_t* p;
    size_t n, pos = 0;
    bool str(std::string& out) {
        size_t end = pos;
        while (end < n && p[end] != 0) end++;
        if (end >= n) return false;
        out.assign((const char*)p + pos, end - pos);
        pos = (end + 4) & ~size_t(3);
        return pos <= n;
    }
    bool f32(float& out) {
        if (pos + 4 > n) return false;
        uint32_t v = (uint32_t)p[pos] << 24 | (uint32_t)p[pos + 1] << 16 | (uint32_t)p[pos + 2] << 8 | p[pos + 3];
        std::memcpy(&out, &v, 4);
        pos += 4;
        return true;
    }
    bool i32(int32_t& out) {
        float f;
        if (!f32(f)) return false;
        std::memcpy(&out, &f, 4);
        return true;
    }
};

void Store(const float v[8]) {
    for (int i = 0; i < 8; i++)
        if (!std::isfinite(v[i])) return;
    std::lock_guard<std::mutex> lock(g_camLock);
    std::memcpy(g_cam, v, sizeof g_cam);
    g_camAtMs = NowMs();
}

void Parse(const uint8_t* data, size_t len) {
    Reader r{data, len};
    std::string addr, tags;
    if (!r.str(addr)) return;

    if (!r.str(tags)) return;

    float v[8];
    if (addr == "/Tsuicam/Set" && tags.size() == 3 && tags[1] == 's') {
        std::string id;
        if (!r.str(id)) return;
        float f = 0;
        int32_t i = 0;
        switch (tags[2]) {
            case 'f': if (!r.f32(f)) return; break;
            case 'i': if (!r.i32(i)) return; f = (float)i; break;
            case 'T': f = 1; break;
            case 'F': f = 0; break;
            default: return;
        }
        tak_set(id.c_str(), f);
        return;
    }
    if (addr == "/Tsuicam/Cam" && tags.rfind(",ffffffff", 0) == 0) {
        // 最後の送信側の時刻（h）は使わない
        for (float& f : v)
            if (!r.f32(f)) return;
        Store(v);
    }
}

void ReceiveLoop() {
    uint8_t buf[2048];
    while (g_running) {
        int n = recv(g_sock, (char*)buf, sizeof buf, 0);
        if (n > 0) Parse(buf, (size_t)n);
    }
}

// ---- Spout への出力 ------------------------------------------------------------------------------
Spout* g_spout = nullptr;
bool g_glReady = false, g_glFailed = false;
GLuint g_outTex = 0, g_readFbo = 0, g_drawFbo = 0;
LARGE_INTEGER g_freq, g_lastSend;

bool InitGl() {
    g_spout = new Spout();
    if (!g_spout->LoadGLextensions() || !g_spout->IsBLITavailable()) return false;
    g_spout->SetSenderName(g_senderName.c_str());

    GLint prevTex = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
    glGenTextures(1, &g_outTex);
    glBindTexture(GL_TEXTURE_2D, g_outTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kOutW, kOutH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prevTex);

    glGenFramebuffersEXT(1, &g_readFbo);
    glGenFramebuffersEXT(1, &g_drawFbo);
    QueryPerformanceFrequency(&g_freq);
    g_lastSend.QuadPart = 0;
    return true;
}

}  // namespace

const char* tak_sender_name() { return g_senderName.c_str(); }
bool tak_flip_v() { return g_set[kFlipV] != 0.f; }
bool tak_flip_h() { return g_set[kFlipH] != 0.f; }
void tak_shutdown_d3d11();  // tak_d3d11.cpp
void tak_shutdown_d3d12();  // tak_d3d12.cpp

extern "C" {

TAK_API int tak_init(const char* game_name, int port, int space) {
    if (g_running) return 1;
    g_space = space;

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 0;
    g_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_sock == INVALID_SOCKET) return 0;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)(port > 0 ? port : TAK_DEFAULT_PORT));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    DWORD timeoutMs = 200;  // スレッドが tak_shutdown に気づけるようにする
    setsockopt(g_sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeoutMs, sizeof timeoutMs);
    if (bind(g_sock, (sockaddr*)&addr, sizeof addr) != 0) {
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
        return 0;
    }
    g_running = true;
    g_thread = std::thread(ReceiveLoop);
    return 1;
}

TAK_API int tak_set(const char* id, float value) {
    int i = IdOf(id);
    if (i < 0 || !std::isfinite(value)) return 0;
    g_set[i] = value;
    return 1;
}

TAK_API float tak_get(const char* id) {
    int i = IdOf(id);
    return i < 0 ? 0.f : g_set[i].load();
}

TAK_API int tak_get_camera(float* out) {
    float c[8];
    {
        std::lock_guard<std::mutex> lock(g_camLock);
        if (g_camAtMs < 0 || NowMs() - g_camAtMs > kFreshMs) return 0;
        std::memcpy(c, g_cam, sizeof c);
    }
    Calibrate(c);
    if (g_space == TAK_SPACE_UNITY) {
        c[2] = -c[2];
        c[3] = -c[3];
        c[4] = -c[4];
    }
    std::memcpy(out, c, sizeof c);
    return 1;
}

TAK_API int tak_send_frame_gl(unsigned int texture, int width, int height) {
    return tak_send_frame_gl_aspect(texture, width, height, height > 0 ? (float)width / (float)height : 0.f);
}

TAK_API int tak_send_frame_gl_aspect(unsigned int texture, int width, int height, float content_aspect) {
    if (g_glFailed) return -1;
    if (texture == 0 || width <= 0 || height <= 0) return -2;
    if (!g_glReady) {
        if (!InitGl()) {
            g_glFailed = true;
            return -1;
        }
        g_glReady = true;
    }

    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    double since = double(now.QuadPart - g_lastSend.QuadPart) / double(g_freq.QuadPart);
    if (g_lastSend.QuadPart != 0 && since < 1.0 / kMaxFps - 0.001) return 0;
    g_lastSend = now;

    // 触る GL の状態を保存する（ゲームは自分の GL の状態を覚えている）
    GLint prevRead = 0, prevDraw = 0, prevTex = 0;
    GLfloat prevClear[4];
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING_EXT, &prevRead);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING_EXT, &prevDraw);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    if (scissor) glDisable(GL_SCISSOR_TEST);

    glBindFramebufferEXT(GL_READ_FRAMEBUFFER_EXT, g_readFbo);
    glFramebufferTexture2DEXT(GL_READ_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, texture, 0);
    glBindFramebufferEXT(GL_DRAW_FRAMEBUFFER_EXT, g_drawFbo);
    glFramebufferTexture2DEXT(GL_DRAW_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, g_outTex, 0);

    // 縦横比を保って 1920x1080 にはめ込む。Spout が上から下の行で受け取れるよう上下を反転する
    if (!(content_aspect > 0.f)) content_aspect = (float)width / (float)height;
    int dw = kOutW, dh = kOutH;
    if (content_aspect > (float)kOutW / kOutH) dh = (int)(kOutW / content_aspect + 0.5f);
    else dw = (int)(kOutH * content_aspect + 0.5f);
    int x0 = (kOutW - dw) / 2, y0 = (kOutH - dh) / 2;
    int sx0 = x0, sx1 = x0 + dw, sy0 = y0 + dh, sy1 = y0;
    if (g_set[kFlipH] != 0.f) std::swap(sx0, sx1);
    if (g_set[kFlipV] != 0.f) std::swap(sy0, sy1);
    if (dw != kOutW || dh != kOutH) {
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glBlitFramebufferEXT(0, 0, width, height, sx0, sy0, sx1, sy1, GL_COLOR_BUFFER_BIT, GL_LINEAR);

    bool ok = g_spout->SendTexture(g_outTex, GL_TEXTURE_2D, kOutW, kOutH, false, (GLuint)prevDraw);

    // 元に戻す
    glBindFramebufferEXT(GL_READ_FRAMEBUFFER_EXT, (GLuint)prevRead);
    glBindFramebufferEXT(GL_DRAW_FRAMEBUFFER_EXT, (GLuint)prevDraw);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prevTex);
    glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    return ok ? 1 : -3;
}

TAK_API void tak_shutdown(void) {
    tak_shutdown_d3d11();
    tak_shutdown_d3d12();
    if (g_running) {
        g_running = false;
        if (g_thread.joinable()) g_thread.join();
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
        WSACleanup();
    }
    if (g_spout) {
        g_spout->ReleaseSender();
        if (g_readFbo) glDeleteFramebuffersEXT(1, &g_readFbo);
        if (g_drawFbo) glDeleteFramebuffersEXT(1, &g_drawFbo);
        if (g_outTex) glDeleteTextures(1, &g_outTex);
        delete g_spout;
        g_spout = nullptr;
        g_readFbo = g_drawFbo = g_outTex = 0;
        g_glReady = false;
    }
}

}  // extern "C"
