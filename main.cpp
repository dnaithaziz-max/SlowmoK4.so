#include <mod/amlmod.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <dlfcn.h>
#include <string>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

MYMOD(net.custom.slowmohud, SlowMoHUD, 3.0, Custom)

// --- EASY CUSTOMIZATION ---
const float BTN_POS_X   = 0.72f;  // 0.0 = left edge, 1.0 = right edge
const float BTN_POS_Y   = 0.085f; // 0.0 = top edge, 1.0 = bottom edge
const float BTN_SIZE    = 0.095f; // Button size relative to screen height
const float SLOW_SPEED  = 0.35f;  // 0.35 = 35% speed (lower = slower)
const bool  CIRCLE_CROP = true;   // Crops out everything outside the white circle
// --------------------------

float* ms_fTimeScale = nullptr;
bool* m_UserPause = nullptr;
bool* m_CodePause = nullptr;

bool gSlowMo = false;
int gScreenW = 0;
int gScreenH = 0;
int gCooldown = 0;

bool gTriedLoad = false;
GLuint gTexOff = 0;
GLuint gTexOn = 0;
GLuint gProg = 0;
GLint gUniformTex = -1;
GLint gUniformTint = -1;
GLint gUniformCrop = -1;

GLuint LoadImageTexture(const char* path) {
    int w = 0, h = 0, comp = 0;
    unsigned char* data = stbi_load(path, &w, &h, &comp, 4);
    if (!data) return 0;

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    stbi_image_free(data);
    return tex;
}

void InitCustomIcon() {
    if (gTriedLoad) return;
    gTriedLoad = true;

    const char* dirs[] = {
        aml->GetConfigPath(),
        "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/configs/",
        "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/configs/"
    };

    for (const char* d : dirs) {
        if (!d) continue;
        std::string base(d);
        if (!base.empty() && base.back() != '/') base += '/';
        gTexOff = LoadImageTexture((base + "slowmo.png").c_str());
        if (gTexOff != 0) {
            gTexOn = LoadImageTexture((base + "slowmo_on.png").c_str());
            break;
        }
    }

    if (gTexOff == 0) return;

    const char* vsSrc =
        "attribute vec4 aPosUv;"
        "varying vec2 vUv;"
        "void main() { gl_Position = vec4(aPosUv.xy, 0.0, 1.0); vUv = aPosUv.zw; }";
    const char* fsSrc =
        "precision mediump float;"
        "varying vec2 vUv;"
        "uniform sampler2D uTex;"
        "uniform vec4 uTint;"
        "uniform float uCrop;"
        "void main() {"
        "  if (uCrop > 0.5 && distance(vUv, vec2(0.5, 0.5)) > 0.455) discard;"
        "  gl_FragColor = texture2D(uTex, vUv) * uTint;"
        "}";

    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vs, 1, &vsSrc, nullptr);
    glCompileShader(vs);

    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fs, 1, &fsSrc, nullptr);
    glCompileShader(fs);

    gProg = glCreateProgram();
    glAttachShader(gProg, vs);
    glAttachShader(gProg, fs);
    glBindAttribLocation(gProg, 0, "aPosUv");
    glLinkProgram(gProg);
    glDeleteShader(vs);
    glDeleteShader(fs);

    gUniformTex = glGetUniformLocation(gProg, "uTex");
    gUniformTint = glGetUniformLocation(gProg, "uTint");
    gUniformCrop = glGetUniformLocation(gProg, "uCrop");
}

void GetButtonBounds(float& left, float& top, float& right, float& bottom) {
    float size = gScreenH * BTN_SIZE;
    float cx = gScreenW * BTN_POS_X;
    float cy = gScreenH * BTN_POS_Y;
    left = cx - (size * 0.5f);
    right = cx + (size * 0.5f);
    top = cy - (size * 0.5f);
    bottom = cy + (size * 0.5f);
}

void DrawCustomIcon(float left, float top, float right, float bottom) {
    GLint prevFbo = 0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    GLint prevProg = 0; glGetIntegerv(GL_CURRENT_PROGRAM, &prevProg);
    GLint prevBuf = 0; glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevBuf);
    GLint prevActiveTex = 0; glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTex);
    glActiveTexture(GL_TEXTURE0);
    GLint prevTex = 0; glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
    GLint prevVp[4]; glGetIntegerv(GL_VIEWPORT, prevVp);

    GLboolean wasBlend = glIsEnabled(GL_BLEND);
    GLboolean wasDepth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean wasCull = glIsEnabled(GL_CULL_FACE);
    GLboolean wasScissor = glIsEnabled(GL_SCISSOR_TEST);
    GLint sRgb, dRgb, sA, dA;
    glGetIntegerv(GL_BLEND_SRC_RGB, &sRgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &dRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &sA);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &dA);
    GLint attr0 = 0;
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &attr0);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, gScreenW, gScreenH);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(gProg);
    GLuint activeTex = (gSlowMo && gTexOn != 0) ? gTexOn : gTexOff;
    glBindTexture(GL_TEXTURE_2D, activeTex);
    glUniform1i(gUniformTex, 0);
    glUniform1f(gUniformCrop, CIRCLE_CROP ? 1.0f : 0.0f);

    if (gSlowMo && gTexOn == 0) {
        glUniform4f(gUniformTint, 1.0f, 0.80f, 0.22f, 0.92f);
    } else {
        glUniform4f(gUniformTint, 1.0f, 1.0f, 1.0f, 0.88f);
    }

    float x0 = (left / gScreenW) * 2.0f - 1.0f;
    float x1 = (right / gScreenW) * 2.0f - 1.0f;
    float y0 = 1.0f - (top / gScreenH) * 2.0f;
    float y1 = 1.0f - (bottom / gScreenH) * 2.0f;

    float verts[16] = {
        x0, y0, 0.0f, 0.0f,
        x0, y1, 0.0f, 1.0f,
        x1, y0, 1.0f, 0.0f,
        x1, y1, 1.0f, 1.0f
    };

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float), verts);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    if (!attr0) glDisableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, prevBuf);
    glUseProgram(prevProg);
    glBindTexture(GL_TEXTURE_2D, prevTex);
    glActiveTexture(prevActiveTex);
    glViewport(prevVp[0], prevVp[1], prevVp[2], prevVp[3]);
    glBlendFuncSeparate(sRgb, dRgb, sA, dA);
    if (!wasBlend) glDisable(GL_BLEND);
    if (wasDepth) glEnable(GL_DEPTH_TEST);
    if (wasCull) glEnable(GL_CULL_FACE);
    if (wasScissor) glEnable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, prevFbo);
}

void DrawFallbackBadge(float left, float top, float right, float bottom) {
    GLint prevFbo = 0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    GLboolean wasScissor = glIsEnabled(GL_SCISSOR_TEST);
    GLint prevBox[4]; GLfloat prevColor[4];
    glGetIntegerv(GL_SCISSOR_BOX, prevBox);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevColor);
    glEnable(GL_SCISSOR_TEST);

    int x = (int)left, y = gScreenH - (int)bottom;
    int w = (int)(right - left), h = (int)(bottom - top);

    glScissor(x - 2, y - 2, w + 4, h + 4);
    if (gSlowMo) glClearColor(1.0f, 0.76f, 0.12f, 1.0f);
    else glClearColor(0.25f, 0.72f, 0.95f, 0.90f);
    glClear(GL_COLOR_BUFFER_BIT);

    glScissor(x, y, w, h);
    glClearColor(0.07f, 0.08f, 0.11f, 0.92f);
    glClear(GL_COLOR_BUFFER_BIT);

    glClearColor(prevColor[0], prevColor[1], prevColor[2], prevColor[3]);
    glScissor(prevBox[0], prevBox[1], prevBox[2], prevBox[3]);
    if (!wasScissor) glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, prevFbo);
}

void DrawHudButton() {
    if (gScreenW <= 0 || gScreenH <= 0) return;
    if ((m_UserPause && *m_UserPause) || (m_CodePause && *m_CodePause)) return;

    InitCustomIcon();

    float left, top, right, bottom;
    GetButtonBounds(left, top, right, bottom);

    if (gTexOff != 0 && gProg != 0) {
        DrawCustomIcon(left, top, right, bottom);
    } else {
        DrawFallbackBadge(left, top, right, bottom);
    }
}

DECL_HOOKv(AND_TouchEvent, int type, int num, int x, int y) {
    bool paused = (m_UserPause && *m_UserPause) || (m_CodePause && *m_CodePause);
    if (gScreenW > 0 && gScreenH > 0 && !paused) {
        float left, top, right, bottom;
        GetButtonBounds(left, top, right, bottom);
        float pad = 28.0f;
        if (x >= (left - pad) && x <= (right + pad) && y >= (top - pad) && y <= (bottom + pad)) {
            if ((type == 0 || type == 2) && gCooldown == 0) {
                gCooldown = 12;
                gSlowMo = !gSlowMo;
                if (ms_fTimeScale) *ms_fTimeScale = gSlowMo ? SLOW_SPEED : 1.0f;
            }
            return;
        }
    }
    AND_TouchEvent(type, num, x, y);
}

DECL_HOOK(EGLBoolean, My_eglSwapBuffers, EGLDisplay dpy, EGLSurface surface) {
    if (gCooldown > 0) gCooldown--;
    if (dpy != EGL_NO_DISPLAY && surface != EGL_NO_SURFACE) {
        eglQuerySurface(dpy, surface, EGL_WIDTH, &gScreenW);
        eglQuerySurface(dpy, surface, EGL_HEIGHT, &gScreenH);
        bool paused = (m_UserPause && *m_UserPause) || (m_CodePause && *m_CodePause);
        if (gSlowMo && ms_fTimeScale && !paused) *ms_fTimeScale = SLOW_SPEED;
        DrawHudButton();
    }
    return My_eglSwapBuffers(dpy, surface);
}

ON_MOD_LOAD() {
    void* hGTASA = aml->GetLibHandle("libGTASA.so");
    if (!hGTASA) return;

    SETSYM_TO(ms_fTimeScale, hGTASA, "_ZN6CTimer13ms_fTimeScaleE");
    SETSYM_TO(m_UserPause, hGTASA, "_ZN6CTimer11m_UserPauseE");
    SETSYM_TO(m_CodePause, hGTASA, "_ZN6CTimer11m_CodePauseE");
    HOOKSYM(AND_TouchEvent, hGTASA, "_Z14AND_TouchEventiiii");

    void* pSwap = dlsym(RTLD_DEFAULT, "eglSwapBuffers");
    if (pSwap) HOOK(My_eglSwapBuffers, pSwap);
}
