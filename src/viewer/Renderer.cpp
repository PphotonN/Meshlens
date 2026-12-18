#include "Renderer.h"
#include "Textures.h"
#include <glad/glad.h>
#include <cstdio>
#include <string>
#include <algorithm>
#include <iterator>

namespace ml {

// ------------------------------------------------------------------ camera
vec3 Camera::eye() const {
    float cp = std::cos(pitch);
    return target + vec3(std::sin(yaw) * cp, std::sin(pitch), std::cos(yaw) * cp) * dist;
}
mat4 Camera::view() const { return LookAt(eye(), target, vec3(0, 1, 0)); }
void Camera::frame(const Box& b) {
    if (!b.valid()) return;
    target = b.center();
    float r = std::max(b.radius(), 1e-4f);
    dist = r / std::sin(fov * 0.5f) * 1.05f;
}

// ------------------------------------------------------------------ shared GLSL
// Studio environment (linear HDR): smooth gradient + rectangular soft boxes. No hard edges anywhere,
// so diffuse lighting stays a smooth ramp (the old analytic env had a step at the horizon).
#define GLSL_COMMON R"(
const float PI = 3.14159265;
vec3 cubeDir(int f, vec2 st) {
    vec2 c = st * 2.0 - 1.0;
    if (f == 0) return vec3(1.0, -c.y, -c.x);
    if (f == 1) return vec3(-1.0, -c.y, c.x);
    if (f == 2) return vec3(c.x, 1.0, c.y);
    if (f == 3) return vec3(c.x, -1.0, -c.y);
    if (f == 4) return vec3(c.x, -c.y, 1.0);
    return vec3(-c.x, -c.y, -1.0);
}
float softbox(vec3 d, vec3 axis, vec2 halfSize, float soft) {
    float cd = dot(d, axis);
    if (cd <= 0.0) return 0.0;
    vec3 u = normalize(cross(axis, abs(axis.y) > 0.9 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0)));
    vec3 v = cross(u, axis);
    vec2 p = vec2(dot(d, u), dot(d, v)) / cd;
    vec2 q = abs(p) - halfSize;
    float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
    return 1.0 - smoothstep(-soft, soft, dist);
}
vec3 studio(vec3 d) {
    float y = d.y;
    vec3 top = vec3(0.50, 0.55, 0.62), hor = vec3(0.66, 0.65, 0.63), gnd = vec3(0.13, 0.125, 0.12);
    vec3 c = mix(hor, top, smoothstep(0.0, 0.95, y));
    c = mix(c, gnd, 1.0 - smoothstep(-0.45, 0.05, y));
    c += vec3(1.00, 0.97, 0.92) * 5.0 * softbox(d, normalize(vec3(-0.55, 0.62, 0.56)), vec2(0.42, 0.55), 0.10);
    c += vec3(0.85, 0.92, 1.00) * 1.4 * softbox(d, normalize(vec3(0.85, 0.25, 0.30)), vec2(0.60, 0.70), 0.20);
    c += vec3(1.00, 1.00, 1.00) * 2.2 * softbox(d, normalize(vec3(0.05, 1.0, -0.15)), vec2(0.70, 0.35), 0.15);
    c += vec3(1.00, 0.98, 0.95) * 3.5 * softbox(d, normalize(vec3(0.30, 0.30, -0.90)), vec2(0.12, 0.60), 0.06);
    return c;
}
float radicalInverse(uint bits) {
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10;
}
vec3 envBRDF(vec3 F0, float r, float NoV) {
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
    vec4 rr = r * c0 + c1;
    float a004 = min(rr.x * rr.x, exp2(-9.28 * NoV)) * rr.x + rr.y;
    vec2 AB = vec2(-1.04, 1.04) * a004 + rr.zw;
    return F0 * AB.x + AB.y;
}
// Khronos PBR Neutral: keeps base colours true (ACES shifts hues), soft highlight roll-off.
vec3 neutralTonemap(vec3 color) {
    const float start = 0.76, desat = 0.15;
    float x = min(color.r, min(color.g, color.b));
    float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    color -= offset;
    float peak = max(color.r, max(color.g, color.b));
    if (peak < start) return color;
    const float d = 1.0 - start;
    float newPeak = 1.0 - d * d / (peak + d - start);
    color *= newPeak / peak;
    float g = 1.0 - 1.0 / (desat * (peak - newPeak) + 1.0);
    return mix(color, vec3(newPeak), g);
}
vec3 toSrgb(vec3 c) {
    c = clamp(c, 0.0, 1.0);
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}
vec3 toLinear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}
)"

static const char* kQuadVS = R"(#version 330 core
out vec2 vUv;
void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); vUv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); })";

static const char* kEnvGenFS = "#version 330 core\n" GLSL_COMMON R"(
uniform int uFace; uniform float uSize; out vec4 o;
void main() { o = vec4(studio(normalize(cubeDir(uFace, gl_FragCoord.xy / uSize))), 1.0); })";

static const char* kIrradianceFS = "#version 330 core\n" GLSL_COMMON R"(
uniform samplerCube tEnv; uniform int uFace; uniform float uSize; out vec4 o;
void main() {
    vec3 N = normalize(cubeDir(uFace, gl_FragCoord.xy / uSize));
    vec3 up = abs(N.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 R = normalize(cross(up, N)), U = cross(N, R);
    vec3 sum = vec3(0.0); float n = 0.0;
    for (int i = 0; i < 96; ++i) {
        float phi = (float(i) + 0.5) / 96.0 * 2.0 * PI;
        for (int j = 0; j < 24; ++j) {
            float th = (float(j) + 0.5) / 24.0 * 0.5 * PI;
            vec3 t = vec3(sin(th) * cos(phi), sin(th) * sin(phi), cos(th));
            sum += textureLod(tEnv, t.x * R + t.y * U + t.z * N, 3.0).rgb * cos(th) * sin(th);
            n += 1.0;
        }
    }
    o = vec4(PI * sum / n, 1.0);
})";

static const char* kPrefilterFS = "#version 330 core\n" GLSL_COMMON R"(
uniform samplerCube tEnv; uniform int uFace; uniform float uSize, uRough, uEnvSize; out vec4 o;
void main() {
    vec3 N = normalize(cubeDir(uFace, gl_FragCoord.xy / uSize));
    if (uRough < 0.01) { o = vec4(textureLod(tEnv, N, 0.0).rgb, 1.0); return; }
    vec3 up = abs(N.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 TX = normalize(cross(up, N)), TY = cross(N, TX);
    float a = uRough * uRough, a2 = a * a;
    const uint COUNT = 512u;
    vec3 sum = vec3(0.0); float w = 0.0;
    for (uint i = 0u; i < COUNT; ++i) {
        vec2 Xi = vec2(float(i) / float(COUNT), radicalInverse(i));
        float phi = 2.0 * PI * Xi.x;
        float cosT = sqrt((1.0 - Xi.y) / (1.0 + (a2 - 1.0) * Xi.y));
        float sinT = sqrt(1.0 - cosT * cosT);
        vec3 H = normalize(TX * (cos(phi) * sinT) + TY * (sin(phi) * sinT) + N * cosT);
        vec3 L = normalize(2.0 * dot(N, H) * H - N);
        float NoL = dot(N, L);
        if (NoL > 0.0) {
            float NoH = max(dot(N, H), 0.0);
            float dd = NoH * NoH * (a2 - 1.0) + 1.0;
            float D = a2 / (PI * dd * dd);
            float pdf = D / 4.0 + 1e-4;
            float saTexel = 4.0 * PI / (6.0 * uEnvSize * uEnvSize);
            float saSample = 1.0 / (float(COUNT) * pdf + 1e-4);
            float mip = max(0.5 * log2(saSample / saTexel) + 1.0, 0.0);
            sum += textureLod(tEnv, L, mip).rgb * NoL;
            w += NoL;
        }
    }
    o = vec4(sum / max(w, 1e-4), 1.0);
})";

// Small lit spheres: the matcap texture and the shading-mode icons of the toolbar.
static const char* kSphereFS = "#version 330 core\n" GLSL_COMMON R"(
uniform samplerCube tIrr, tSpec; uniform int uKind; uniform float uSize; uniform vec3 uAccent; out vec4 o;
vec3 shade(vec3 n, vec3 albedo, float rough, float metal, float key) {
    vec3 V = vec3(0.0, 0.0, 1.0);
    float NoV = max(dot(n, V), 1e-4);
    vec3 F0 = mix(vec3(0.04), albedo, metal);
    vec3 c = albedo * (1.0 - metal) * texture(tIrr, n).rgb * (1.0 - key * 0.45);
    c += textureLod(tSpec, reflect(-V, n), rough * 5.0).rgb * envBRDF(F0, rough, NoV);
    // directional key light: gives clay its form (soft wrap, no hard terminator)
    vec3 L = normalize(vec3(-0.55, 0.62, 0.56));
    float w = clamp((dot(n, L) + 0.25) / 1.25, 0.0, 1.0);
    c += albedo * w * w * key * 1.3;
    // occlusion towards the silhouette, like a real clay matcap
    c *= mix(1.0, mix(0.55, 1.0, smoothstep(0.0, 0.75, n.z)), key);
    return toSrgb(neutralTonemap(c));
}
void main() {
    vec2 p = gl_FragCoord.xy / uSize * 2.0 - 1.0;
    float r = length(p);
    float aa = 2.0 / uSize * 1.5;
    float cover = 1.0 - smoothstep(1.0 - aa * 2.0, 1.0 - aa * 0.5, r);
    if (uKind == 0) p *= min(1.0, 0.995 / max(r, 1e-4));   // matcap: no transparent border
    vec3 n = vec3(p, sqrt(max(0.0, 1.0 - dot(p, p))));
    if (uKind == 0 || uKind == 4) { o = vec4(shade(n, vec3(0.42), 0.45, 0.0, 1.0), uKind == 0 ? 1.0 : cover); return; }
    if (uKind == 1) {
        // wireframe: latitude / longitude lines on a dim, see-through sphere
        float ty = 0.35, cy = cos(ty), sy = sin(ty);
        vec3 q = vec3(n.x, n.y * cy - n.z * sy, n.y * sy + n.z * cy);
        float lon = atan(q.x, q.z) / (2.0 * PI) * 10.0, lat = asin(clamp(q.y, -1.0, 1.0)) / PI * 6.0;
        vec2 g = abs(fract(vec2(lon, lat) + 0.5) - 0.5) / max(fwidth(vec2(lon, lat)), vec2(1e-4));
        float line = 1.0 - smoothstep(0.4, 1.4, min(g.x, g.y));
        float rim = 1.0 - smoothstep(0.0, 1.4, abs(r - 1.0 + aa) / aa);
        float a = max(line * 0.95, rim);
        o = vec4(vec3(0.88, 0.90, 0.94), max(a, 0.10) * cover);
        return;
    }
    if (uKind == 2) {
        // flat colour (unlit base colour): segments, no shading
        float ang = atan(p.y, p.x) / (2.0 * PI) + 0.5;
        int k = int(floor(ang * 3.0 + 0.25)) % 3;
        vec3 c = k == 0 ? vec3(0.93, 0.42, 0.30) : k == 1 ? vec3(0.35, 0.68, 0.95) : vec3(0.98, 0.80, 0.30);
        o = vec4(c, cover);
        return;
    }
    // full render: glossy material with reflections
    o = vec4(shade(n, toLinear(uAccent), 0.22, 0.0, 0.0), cover);
})";

static const char* kMainVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNrm;
layout(location=2) in vec4 aTan;
layout(location=3) in vec2 aUv0;
layout(location=4) in vec2 aUv1;
layout(location=5) in vec4 aCol;
uniform mat4 uModel, uView, uProj, uNormalMat;
out vec3 vWorld; out vec3 vN; out vec4 vT; out vec2 vUv0; out vec2 vUv1; out vec4 vCol;
void main() {
    vec4 w = uModel * vec4(aPos, 1.0);
    vWorld = w.xyz;
    vN = mat3(uNormalMat) * aNrm;
    vT = vec4(mat3(uModel) * aTan.xyz, aTan.w);
    vUv0 = aUv0; vUv1 = aUv1; vCol = aCol;
    gl_Position = uProj * uView * w;
})";

static const char* kMainFS = "#version 330 core\n" GLSL_COMMON R"(
in vec3 vWorld; in vec3 vN; in vec4 vT; in vec2 vUv0; in vec2 vUv1; in vec4 vCol;
out vec4 oColor;
uniform vec4 uBaseColor; uniform float uMetal; uniform float uRough; uniform vec3 uEmissive;
uniform int uHasBase, uHasNormal, uHasMR, uHasRough, uHasMetal, uHasAO, uHasEmis, uHasOpacity, uUvSet, uVColor;
uniform sampler2D tBase, tNormal, tMR, tRough, tMetal, tAO, tEmis, tOpacity, tChecker, tMatcap;
uniform sampler2DShadow tShadow;
uniform samplerCube tIrr, tSpec;
uniform int uMode, uBackHL, uAlphaMode, uShadowOn;
uniform float uCutoff, uExposure, uShadowTexel, uNormalBias;
uniform vec3 uCamPos, uLightDir;
uniform mat3 uEnvRot, uViewRot;
uniform mat4 uLightVP;

const vec2 poisson[16] = vec2[](
  vec2(-0.94201624,-0.39906216), vec2(0.94558609,-0.76890725), vec2(-0.09418410,-0.92938870), vec2(0.34495938,0.29387760),
  vec2(-0.91588581,0.45771432), vec2(-0.81544232,-0.87912464), vec2(-0.38277543,0.27676845), vec2(0.97484398,0.75648379),
  vec2(0.44323325,-0.97511554), vec2(0.53742981,-0.47373420), vec2(-0.26496911,-0.41893023), vec2(0.79197514,0.19090188),
  vec2(-0.24188840,0.99706507), vec2(-0.81409955,0.91437590), vec2(0.19984126,0.78641367), vec2(0.14383161,-0.14100790));

float shadowAt(vec3 n) {
    if (uShadowOn == 0) return 1.0;
    vec4 lp = uLightVP * vec4(vWorld + n * uNormalBias, 1.0);
    vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
    if (p.z > 1.0 || p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0) return 1.0;
    float s = 0.0;
    for (int i = 0; i < 16; ++i) s += texture(tShadow, vec3(p.xy + poisson[i] * uShadowTexel * 2.5, p.z - 0.0008));
    return s / 16.0;
}

void main() {
    vec2 uv = uUvSet == 1 ? vUv1 : vUv0;
    vec3 n = normalize(vN);
    bool back = !gl_FrontFacing;
    if (back) n = -n;
    vec3 V = normalize(uCamPos - vWorld);

    vec4 base = uBaseColor;
    if (uHasBase == 1) { vec4 t = texture(tBase, uv); base *= vec4(toLinear(t.rgb), t.a); }
    if (uVColor == 1) base *= vCol;
    if (uHasOpacity == 1) base.a *= texture(tOpacity, uv).r;
    if (uAlphaMode == 1 && base.a < uCutoff) discard;
    if (uAlphaMode == 0) base.a = 1.0;

    if (uHasNormal == 1 && (uMode == 0 || uMode == 4)) {
        vec3 tn = texture(tNormal, uv).xyz * 2.0 - 1.0;
        vec3 T = vT.xyz - n * dot(n, vT.xyz);
        if (dot(T, T) > 1e-10) {
            T = normalize(T);
            vec3 B = cross(n, T) * (vT.w < 0.0 ? -1.0 : 1.0) * (back ? -1.0 : 1.0);
            n = normalize(T * tn.x + B * tn.y + n * max(tn.z, 0.05));
        }
    }

    vec3 disp;   // display-referred (sRGB) result
    if (uMode == 1) {
        vec3 nv = normalize(uViewRot * n);
        disp = texture(tMatcap, nv.xy * 0.495 + 0.5).rgb;
    } else if (uMode == 2) {
        disp = toSrgb(base.rgb);
    } else if (uMode == 3) {
        disp = n * 0.5 + 0.5;
    } else if (uMode == 5) {
        disp = clamp(vCol.rgb, 0.0, 1.0);
    } else {
        float metal = uMetal, rough = uRough, ao = 1.0;
        if (uHasMR == 1) { vec4 t = texture(tMR, uv); rough *= t.g; metal *= t.b; }
        if (uHasRough == 1) rough *= texture(tRough, uv).r;
        if (uHasMetal == 1) metal *= texture(tMetal, uv).r;
        if (uHasAO == 1) ao = texture(tAO, uv).r;
        vec3 albedo = base.rgb;
        vec3 emis = uEmissive;
        if (uHasEmis == 1) emis *= toLinear(texture(tEmis, uv).rgb);
        if (uMode == 4) { albedo = toLinear(texture(tChecker, uv).rgb); metal = 0.0; rough = 0.65; ao = 1.0; emis = vec3(0.0); }
        rough = clamp(rough, 0.03, 1.0);
        metal = clamp(metal, 0.0, 1.0);

        float NoV = max(dot(n, V), 1e-4);
        vec3 F0 = mix(vec3(0.04), albedo, metal);
        vec3 R = reflect(-V, n);
        vec3 irr = texture(tIrr, uEnvRot * n).rgb;
        vec3 pre = textureLod(tSpec, uEnvRot * R, rough * 5.0).rgb;
        // fade reflections that point below the surface (normal-mapped grazing angles)
        float horizon = clamp(1.0 + dot(R, normalize(vN) * (back ? -1.0 : 1.0)), 0.0, 1.0);
        vec3 color = albedo * (1.0 - metal) * irr * ao + pre * envBRDF(F0, rough, NoV) * ao * horizon * horizon;
        // key light: gives the contact shadow, kept moderate so the image stays soft
        vec3 L = uLightDir;
        float NoL = dot(n, L);
        if (NoL > 0.0) {
            vec3 H = normalize(L + V);
            float a = rough * rough, a2 = a * a;
            float NoH = max(dot(n, H), 0.0);
            float d = NoH * NoH * (a2 - 1.0) + 1.0;
            float D = a2 / (PI * d * d);
            float k = (rough + 1.0) * (rough + 1.0) / 8.0;
            float G = (NoV / (NoV * (1.0 - k) + k)) * (NoL / (NoL * (1.0 - k) + k));
            vec3 F = F0 + (1.0 - F0) * pow(1.0 - max(dot(H, V), 0.0), 5.0);
            vec3 specD = D * G * F / max(4.0 * NoV * NoL, 1e-4);
            vec3 kd = (1.0 - F) * (1.0 - metal);
            color += (kd * albedo / PI + specD) * NoL * vec3(1.0, 0.97, 0.92) * 1.6 * shadowAt(n);
        }
        color += emis;
        disp = toSrgb(neutralTonemap(color * uExposure));
    }
    if (back && uBackHL == 1) {
        float k = 0.35 + 0.65 * max(dot(n, V), 0.0);
        disp = mix(disp, vec3(0.95, 0.12, 0.10) * k, 0.85);
    }
    oColor = vec4(disp, base.a);
})";

static const char* kDepthVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
uniform mat4 uMVP;
void main() { gl_Position = uMVP * vec4(aPos, 1.0); })";
static const char* kDepthFS = R"(#version 330 core
void main() {})";

static const char* kFlatFS = R"(#version 330 core
uniform vec4 uColor; out vec4 o;
void main() { o = uColor; })";

static const char* kLineVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aCol;
uniform mat4 uMVP; out vec4 vCol;
void main() { vCol = aCol; gl_Position = uMVP * vec4(aPos, 1.0); })";
static const char* kLineFS = R"(#version 330 core
in vec4 vCol; out vec4 o;
void main() { o = vCol; })";

static const char* kBgVS = R"(#version 330 core
out vec2 vUv;
void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); vUv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.999, 1.0); })";
static const char* kBgFS = R"(#version 330 core
in vec2 vUv; out vec4 o; uniform vec3 uTop, uBottom;
void main() {
    vec3 c = mix(uBottom, uTop, smoothstep(0.0, 1.0, vUv.y));
    float v = length(vUv - vec2(0.5, 0.55));
    c *= 1.0 - 0.25 * smoothstep(0.35, 1.0, v);
    o = vec4(c, 1.0);
})";

static const char* kGroundVS = R"(#version 330 core
uniform vec3 uCenter; uniform float uExtent; uniform mat4 uVP;
out vec3 vWorld;
void main() {
    vec2 c = vec2((gl_VertexID & 1) != 0 ? 1.0 : -1.0, (gl_VertexID & 2) != 0 ? 1.0 : -1.0);
    vWorld = uCenter + vec3(c.x, 0.0, c.y) * uExtent;
    gl_Position = uVP * vec4(vWorld, 1.0);
})";
static const char* kGroundFS = R"(#version 330 core
in vec3 vWorld; out vec4 o;
uniform sampler2DShadow tShadow; uniform mat4 uLightVP; uniform float uShadowTexel;
uniform vec3 uCenter; uniform float uExtent; uniform float uStrength;
const vec2 poisson[12] = vec2[](
  vec2(-0.326,-0.406), vec2(-0.840,-0.074), vec2(-0.696,0.457), vec2(-0.203,0.621), vec2(0.962,-0.195), vec2(0.473,-0.480),
  vec2(0.519,0.767), vec2(0.185,-0.893), vec2(0.507,0.064), vec2(0.896,0.412), vec2(-0.322,-0.933), vec2(-0.792,-0.598));
void main() {
    vec4 lp = uLightVP * vec4(vWorld, 1.0);
    vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
    float s = 0.0;
    for (int i = 0; i < 12; ++i) s += texture(tShadow, vec3(p.xy + poisson[i] * uShadowTexel * 4.0, p.z - 0.001));
    s /= 12.0;
    float fade = 1.0 - smoothstep(0.25, 1.0, length(vWorld.xz - uCenter.xz) / uExtent);
    o = vec4(0.0, 0.0, 0.0, (1.0 - s) * uStrength * fade);
})";

// Selection outline from a mask: R = visible part of the selection, G = whole silhouette.
static const char* kOutlineFS = R"(#version 330 core
in vec2 vUv; out vec4 o;
uniform sampler2D tMask; uniform vec2 uTexel; uniform vec3 uColor; uniform int uRadius;
uniform float uFill, uAlpha;
void main() {
    vec2 c = texture(tMask, vUv).rg;
    if (c.g > 0.5) { if (c.r > 0.5 && uFill > 0.0) { o = vec4(uColor, uFill); return; } discard; }
    float vis = 0.0, sil = 0.0;
    int R = uRadius;
    for (int y = -R; y <= R; ++y)
        for (int x = -R; x <= R; ++x) {
            if (x * x + y * y > R * R + R) continue;
            vec2 s = texture(tMask, vUv + vec2(x, y) * uTexel).rg;
            vis = max(vis, s.r); sil = max(sil, s.g);
        }
    if (sil < 0.5) discard;
    o = vec4(uColor, (vis > 0.5 ? 1.0 : 0.45) * uAlpha);
})";

static GLuint Compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        fprintf(stderr, "shader error: %s\n", log);
    }
    return s;
}

static GLuint Link(const char* vs, const char* fs) {
    GLuint p = glCreateProgram();
    GLuint a = Compile(GL_VERTEX_SHADER, vs), b = Compile(GL_FRAGMENT_SHADER, fs);
    glAttachShader(p, a); glAttachShader(p, b);
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(p, sizeof log, nullptr, log);
        fprintf(stderr, "link error: %s\n", log);
    }
    glDeleteShader(a); glDeleteShader(b);
    return p;
}

static GLint U(GLuint p, const char* n) { return glGetUniformLocation(p, n); }
static void SetMat(GLuint p, const char* n, const mat4& m) { glUniformMatrix4fv(U(p, n), 1, GL_FALSE, m.m); }

static GLuint MakeCube(int size, int levels) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_CUBE_MAP, t);
    for (int l = 0; l < levels; ++l) {
        int s = std::max(1, size >> l);
        for (int f = 0; f < 6; ++f)
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, l, GL_RGBA16F, s, s, 0, GL_RGBA, GL_FLOAT, nullptr);
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, levels - 1);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    for (GLenum w : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R}) glTexParameteri(GL_TEXTURE_CUBE_MAP, w, GL_CLAMP_TO_EDGE);
    return t;
}

void Renderer::buildEnvironment() {
    const int envSize = 256, irrSize = 32, specSize = 128, specLevels = 6;
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST); glDisable(GL_CULL_FACE);
    glDisable(GL_MULTISAMPLE);
    GLuint fbo;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glBindVertexArray(emptyVao_);
    auto faces = [&](GLuint prog, GLuint tex, int size, int level) {
        glViewport(0, 0, size, size);
        glUniform1f(U(prog, "uSize"), (float)size);
        for (int f = 0; f < 6; ++f) {
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, tex, level);
            glUniform1i(U(prog, "uFace"), f);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    };
    int envLevels = 1;
    while ((envSize >> envLevels) > 0) ++envLevels;
    envCube_ = MakeCube(envSize, envLevels);
    GLuint gen = Link(kQuadVS, kEnvGenFS);
    glUseProgram(gen);
    faces(gen, envCube_, envSize, 0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, envCube_);
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);

    irrCube_ = MakeCube(irrSize, 1);
    GLuint irr = Link(kQuadVS, kIrradianceFS);
    glUseProgram(irr);
    glUniform1i(U(irr, "tEnv"), 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, envCube_);
    faces(irr, irrCube_, irrSize, 0);

    specCube_ = MakeCube(specSize, specLevels);
    GLuint pre = Link(kQuadVS, kPrefilterFS);
    glUseProgram(pre);
    glUniform1i(U(pre, "tEnv"), 0);
    glUniform1f(U(pre, "uEnvSize"), (float)envSize);
    for (int l = 0; l < specLevels; ++l) {
        glUniform1f(U(pre, "uRough"), (float)l / (specLevels - 1));
        faces(pre, specCube_, specSize >> l, l);
    }

    // matcap + toolbar icons
    GLuint sph = Link(kQuadVS, kSphereFS);
    glUseProgram(sph);
    glUniform1i(U(sph, "tIrr"), 0);
    glUniform1i(U(sph, "tSpec"), 1);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_CUBE_MAP, irrCube_);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_CUBE_MAP, specCube_);
    glUniform3f(U(sph, "uAccent"), 0.85f, 0.40f, 0.22f);
    auto sphere = [&](int kind, int size) {
        GLuint t;
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
        glViewport(0, 0, size, size);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        glUniform1i(U(sph, "uKind"), kind);
        glUniform1f(U(sph, "uSize"), (float)size);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindTexture(GL_TEXTURE_2D, t);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return t;
    };
    matcap_ = sphere(0, 512);
    icons_[Icon_Wire] = sphere(1, 128);
    icons_[Icon_Matcap] = sphere(4, 128);
    icons_[Icon_Color] = sphere(2, 128);
    icons_[Icon_Render] = sphere(3, 128);

    for (GLuint p : {gen, irr, pre, sph}) glDeleteProgram(p);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_MULTISAMPLE);
}

bool Renderer::init() {
    prog_ = Link(kMainVS, kMainFS);
    depthProg_ = Link(kDepthVS, kDepthFS);
    flatProg_ = Link(kDepthVS, kFlatFS);
    lineProg_ = Link(kLineVS, kLineFS);
    bgProg_ = Link(kBgVS, kBgFS);
    groundProg_ = Link(kGroundVS, kGroundFS);
    outlineProg_ = Link(kQuadVS, kOutlineFS);

    glUseProgram(prog_);
    const char* samplers[] = {"tBase", "tNormal", "tMR", "tRough", "tMetal", "tAO", "tEmis", "tOpacity", "tChecker", "tShadow",
                              "tIrr", "tSpec", "tMatcap"};
    for (int i = 0; i < 13; ++i) glUniform1i(U(prog_, samplers[i]), i);
    glUseProgram(groundProg_);
    glUniform1i(U(groundProg_, "tShadow"), 9);
    glUseProgram(outlineProg_);
    glUniform1i(U(outlineProg_, "tMask"), 0);
    glUseProgram(0);

    white_ = MakeSolidTexture(255, 255, 255, 255);
    flatNormal_ = MakeSolidTexture(128, 128, 255, 255);

    glGenTextures(1, &shadowTex_);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadowSize_, shadowSize_, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    float border[4] = {1, 1, 1, 1};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenFramebuffers(1, &shadowFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex_, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glGenVertexArrays(1, &emptyVao_);
    glGenVertexArrays(1, &lineVao_);
    glGenBuffers(1, &lineVbo_);
    glBindVertexArray(lineVao_);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo_);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 28, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 28, (void*)12);
    glBindVertexArray(0);

    buildEnvironment();
    checkerTexture(1024);
    return true;
}

void Renderer::shutdown() {
    GLuint progs[] = {prog_, depthProg_, flatProg_, lineProg_, bgProg_, groundProg_, outlineProg_};
    for (GLuint p : progs) glDeleteProgram(p);
    GLuint tex[] = {white_, flatNormal_, checker_, shadowTex_, envCube_, irrCube_, specCube_, matcap_,
                    icons_[Icon_Wire], icons_[Icon_Matcap], icons_[Icon_Color], icons_[Icon_Render], maskTex_};
    glDeleteTextures((GLsizei)std::size(tex), tex);
    glDeleteRenderbuffers(1, &maskDepth_);
    glDeleteFramebuffers(1, &maskFbo_);
    glDeleteFramebuffers(1, &shadowFbo_);
    glDeleteVertexArrays(1, &emptyVao_);
    glDeleteVertexArrays(1, &lineVao_);
    glDeleteBuffers(1, &lineVbo_);
}

unsigned Renderer::checkerTexture(int res) {
    res = std::clamp(res, 64, 8192);
    if (checker_ && checkerRes_ == res) return checker_;
    if (checker_) glDeleteTextures(1, &checker_);
    checker_ = MakeCheckerTexture(res);
    checkerRes_ = res;
    return checker_;
}

mat4 Renderer::rootCorrection(const Model* m, const RenderSettings& s) const {
    bool z = s.zUpOverride >= 0 ? s.zUpOverride == 1 : (m && m->zUp);
    return z ? RotateX(-3.14159265f / 2) : mat4();
}

Box Renderer::renderBounds(const Model* m, const RenderSettings& s) const {
    Box out;
    if (!m || !m->bounds.valid()) return out;
    mat4 C = rootCorrection(m, s);
    const Box& b = m->bounds;
    for (int i = 0; i < 8; ++i)
        out.add(C.point(vec3(i & 1 ? b.hi.x : b.lo.x, i & 2 ? b.hi.y : b.lo.y, i & 4 ? b.hi.z : b.lo.z)));
    return out;
}

// Which model matrix a mesh instance is drawn with.
static mat4 MeshModel(const Model& m, const MeshData& md, int node, const mat4& C) {
    if (!md.influence.empty() || node < 0) return C;
    return C * FromAi(m.nodes[node].world);
}

template <class F> static void ForInstances(const Model& m, const MeshData& md, const mat4& C, F&& f) {
    if (!md.influence.empty()) f(C);
    else for (int n : md.nodes) f(MeshModel(m, md, n, C));
}

void Renderer::drawShadowMap(Model& m, const mat4& C, const mat4& lightVP) {
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, shadowSize_, shadowSize_);
    glDisable(GL_SCISSOR_TEST);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 2.0f);
    glUseProgram(depthProg_);
    for (auto& md : m.meshes) {
        if (!md.ebo) continue;
        if (md.material < m.materials.size() && m.materials[md.material].alphaMode == 2) continue;
        glBindVertexArray(md.vao);
        ForInstances(m, md, C, [&](const mat4& M) {
            SetMat(depthProg_, "uMVP", lightVP * M);
            glDrawElements(GL_TRIANGLES, (GLsizei)md.tris.size(), GL_UNSIGNED_INT, nullptr);
        });
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static void BindTex(int unit, unsigned id, unsigned fallback) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, id ? id : fallback);
}

void Renderer::drawMeshes(Model& m, const mat4& C, const mat4& V, const mat4& P, const RenderSettings& s, bool blendPass) {
    GLuint p = prog_;
    glUseProgram(p);
    SetMat(p, "uView", V);
    SetMat(p, "uProj", P);
    auto texId = [&](int idx) -> unsigned { return idx >= 0 && idx < (int)m.textures.size() ? m.textures[idx].glTex : 0; };
    bool lit = s.mode == Shade_Render;
    bool textured = lit || s.mode == Shade_Color;
    for (size_t mi = 0; mi < m.meshes.size(); ++mi) {
        MeshData& md = m.meshes[mi];
        if (!md.ebo) continue;
        MaterialInfo defMat;
        const MaterialInfo& mat = md.material < m.materials.size() ? m.materials[md.material] : defMat;
        bool blended = mat.alphaMode == 2 && textured;
        if (blended != blendPass) continue;
        unsigned tb = textured ? texId(mat.texBase) : 0;
        unsigned tn = (lit || s.mode == Shade_UVChecker) ? texId(mat.texNormal) : 0;
        unsigned tmr = lit ? texId(mat.texMR) : 0;
        unsigned tr = lit ? texId(mat.texRough) : 0;
        unsigned tm = lit ? texId(mat.texMetal) : 0;
        unsigned tao = lit ? texId(mat.texAO) : 0;
        unsigned te = lit ? texId(mat.texEmissive) : 0;
        unsigned top = textured ? texId(mat.texOpacity) : 0;
        BindTex(0, tb, white_); BindTex(1, tn, flatNormal_); BindTex(2, tmr, white_); BindTex(3, tr, white_);
        BindTex(4, tm, white_); BindTex(5, tao, white_); BindTex(6, te, white_); BindTex(7, top, white_);
        glUniform1i(U(p, "uHasBase"), tb != 0); glUniform1i(U(p, "uHasNormal"), tn != 0);
        glUniform1i(U(p, "uHasMR"), tmr != 0); glUniform1i(U(p, "uHasRough"), tr != 0);
        glUniform1i(U(p, "uHasMetal"), tm != 0); glUniform1i(U(p, "uHasAO"), tao != 0);
        glUniform1i(U(p, "uHasEmis"), te != 0); glUniform1i(U(p, "uHasOpacity"), top != 0);
        int want = s.uvSet >= 0 ? s.uvSet : (int)mat.uvBase;
        int uvSet = want >= 1 && SetAltUv(const_cast<MeshData&>(md), want) ? 1 : 0;
        glUniform1i(U(p, "uUvSet"), uvSet);
        glUniform1i(U(p, "uVColor"), md.colorChannels > 0 && textured ? 1 : 0);
        glUniform4fv(U(p, "uBaseColor"), 1, mat.baseColor);
        glUniform1f(U(p, "uMetal"), mat.metallic);
        glUniform1f(U(p, "uRough"), mat.roughness);
        glUniform3fv(U(p, "uEmissive"), 1, mat.emissive);
        glUniform1i(U(p, "uAlphaMode"), textured ? mat.alphaMode : 0);
        glUniform1f(U(p, "uCutoff"), mat.alphaCutoff);
        glBindVertexArray(md.vao);
        ForInstances(m, md, C, [&](const mat4& M) {
            SetMat(p, "uModel", M);
            SetMat(p, "uNormalMat", NormalMatrix(M));
            glDrawElements(GL_TRIANGLES, (GLsizei)md.tris.size(), GL_UNSIGNED_INT, nullptr);
        });
    }
}

void Renderer::drawLines(const std::vector<float>& data, const mat4& VP, float width, bool depth) {
    if (data.empty()) return;
    glUseProgram(lineProg_);
    SetMat(lineProg_, "uMVP", VP);
    glBindVertexArray(lineVao_);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo_);
    glBufferData(GL_ARRAY_BUFFER, data.size() * 4, data.data(), GL_STREAM_DRAW);
    glLineWidth(width);
    if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    glDrawArrays(GL_LINES, 0, (GLsizei)(data.size() / 7));
    glEnable(GL_DEPTH_TEST);
    glLineWidth(1);
}

static void PushLine(std::vector<float>& v, const vec3& a, const vec3& b, const float* c) {
    float row[14] = {a.x, a.y, a.z, c[0], c[1], c[2], c[3], b.x, b.y, b.z, c[0], c[1], c[2], c[3]};
    v.insert(v.end(), row, row + 14);
}

void Renderer::drawSelection(Model& m, const mat4& C, const mat4& VP, int vx, int vy, int vw, int vh,
                             const std::vector<std::pair<int, int>>& sel, const RenderSettings& s, float fill, float alpha) {
    if (maskW_ != vw || maskH_ != vh || !maskFbo_) {
        if (!maskFbo_) {
            glGenFramebuffers(1, &maskFbo_);
            glGenTextures(1, &maskTex_);
            glGenRenderbuffers(1, &maskDepth_);
        }
        glBindTexture(GL_TEXTURE_2D, maskTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, vw, vh, 0, GL_RG, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindRenderbuffer(GL_RENDERBUFFER, maskDepth_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, vw, vh);
        glBindFramebuffer(GL_FRAMEBUFFER, maskFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, maskTex_, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, maskDepth_);
        maskW_ = vw; maskH_ = vh;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, maskFbo_);
    glViewport(0, 0, vw, vh);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glClearColor(0, 0, 0, 0);
    glClearDepth(1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    // 1) scene depth (opaque only, so a selection behind glass still reads as visible)
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glUseProgram(depthProg_);
    for (auto& md : m.meshes) {
        if (!md.ebo) continue;
        if (md.material < m.materials.size() && m.materials[md.material].alphaMode == 2) continue;
        glBindVertexArray(md.vao);
        ForInstances(m, md, C, [&](const mat4& M) {
            SetMat(depthProg_, "uMVP", VP * M);
            glDrawElements(GL_TRIANGLES, (GLsizei)md.tris.size(), GL_UNSIGNED_INT, nullptr);
        });
    }
    glUseProgram(flatProg_);
    float one[4] = {1, 1, 1, 1};
    glUniform4fv(U(flatProg_, "uColor"), 1, one);
    auto drawSel = [&]() {
        for (auto [mi, n] : sel) {
            const MeshData& md = m.meshes[mi];
            if (!md.ebo) continue;
            SetMat(flatProg_, "uMVP", VP * MeshModel(m, md, n, C));
            glBindVertexArray(md.vao);
            glDrawElements(GL_TRIANGLES, (GLsizei)md.tris.size(), GL_UNSIGNED_INT, nullptr);
        }
    };
    // 2) visible part of the selection -> R
    glColorMask(GL_TRUE, GL_FALSE, GL_FALSE, GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.f, -2.f);
    drawSel();
    glDisable(GL_POLYGON_OFFSET_FILL);
    // 3) full silhouette -> G
    glColorMask(GL_FALSE, GL_TRUE, GL_FALSE, GL_FALSE);
    glDisable(GL_DEPTH_TEST);
    drawSel();
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    // composite into the viewport
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(vx, vy, vw, vh);
    glEnable(GL_SCISSOR_TEST);
    glScissor(vx, vy, vw, vh);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(outlineProg_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, maskTex_);
    glUniform2f(U(outlineProg_, "uTexel"), 1.f / vw, 1.f / vh);
    glUniform3fv(U(outlineProg_, "uColor"), 1, s.accent);
    glUniform1i(U(outlineProg_, "uRadius"), std::clamp((int)std::lround(2.f * s.uiScale), 2, 4));
    glUniform1f(U(outlineProg_, "uFill"), fill);
    glUniform1f(U(outlineProg_, "uAlpha"), alpha);
    glBindVertexArray(emptyVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEnable(GL_DEPTH_TEST);
}

void Renderer::draw(Model* m, const Camera& cam, int vx, int vy, int vw, int vh, const RenderSettings& s,
                    int selNode, int selMesh) {
    if (vw <= 0 || vh <= 0) return;
    // background
    glViewport(vx, vy, vw, vh);
    glEnable(GL_SCISSOR_TEST);
    glScissor(vx, vy, vw, vh);
    glClear(GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glUseProgram(bgProg_);
    if (s.lightBackground) {
        glUniform3f(U(bgProg_, "uTop"), 0.86f, 0.87f, 0.89f);
        glUniform3f(U(bgProg_, "uBottom"), 0.68f, 0.69f, 0.71f);
    } else {
        glUniform3f(U(bgProg_, "uTop"), 0.235f, 0.24f, 0.25f);
        glUniform3f(U(bgProg_, "uBottom"), 0.115f, 0.118f, 0.125f);
    }
    glBindVertexArray(emptyVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (!m) { glDisable(GL_SCISSOR_TEST); return; }

    mat4 C = rootCorrection(m, s);
    Box rb = renderBounds(m, s);
    float r = std::max(rb.radius(), 1e-4f);
    vec3 c = rb.center();
    vec3 eye = cam.eye();
    float distToCenter = length(eye - c);
    float nearP = std::max(distToCenter - r * 3.f, distToCenter * 0.002f);
    nearP = std::max(nearP, r * 1e-4f);
    float farP = distToCenter + r * 6.f;
    mat4 V = cam.view();
    mat4 P = Perspective(cam.fov, (float)vw / vh, nearP, farP);
    mat4 VP = P * V;

    // key light (rotates with the studio)
    float yaw = s.lightYaw;
    vec3 L0 = normalize(vec3(-0.55f, 0.62f, 0.56f));
    float cy = std::cos(yaw), sy = std::sin(yaw);
    lightDir_ = normalize(vec3(L0.x * cy + L0.z * sy, L0.y, -L0.x * sy + L0.z * cy));
    float envRot[9] = {cy, 0, -sy, 0, 1, 0, sy, 0, cy}; // inverse rotation (column-major)
    float viewRot[9] = {V.at(0, 0), V.at(1, 0), V.at(2, 0), V.at(0, 1), V.at(1, 1), V.at(2, 1), V.at(0, 2), V.at(1, 2), V.at(2, 2)};

    float ext = r * 1.7f;
    vec3 up = std::fabs(lightDir_.y) > 0.95f ? vec3(1, 0, 0) : vec3(0, 1, 0);
    mat4 LV = LookAt(c + lightDir_ * r * 3.f, c, up);
    lightVP_ = Ortho(-ext, ext, -ext, ext, 0.01f * r, r * 6.f) * LV;

    bool wireMode = s.mode == Shade_Wire;
    bool shadows = s.shadows && (s.mode == Shade_Render || s.mode == Shade_UVChecker);
    if (shadows) {
        drawShadowMap(*m, C, lightVP_);
        glViewport(vx, vy, vw, vh);
        glEnable(GL_SCISSOR_TEST);
        glScissor(vx, vy, vw, vh);
    }

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    glEnable(GL_MULTISAMPLE);

    glUseProgram(prog_);
    glUniform1i(U(prog_, "uMode"), s.mode);
    glUniform1i(U(prog_, "uBackHL"), s.backfaces ? 1 : 0);
    glUniform1i(U(prog_, "uShadowOn"), shadows ? 1 : 0);
    glUniform1f(U(prog_, "uExposure"), s.exposure);
    glUniform1f(U(prog_, "uShadowTexel"), 1.f / shadowSize_);
    glUniform1f(U(prog_, "uNormalBias"), r * 0.004f);
    glUniform3f(U(prog_, "uCamPos"), eye.x, eye.y, eye.z);
    glUniform3f(U(prog_, "uLightDir"), lightDir_.x, lightDir_.y, lightDir_.z);
    glUniformMatrix3fv(U(prog_, "uEnvRot"), 1, GL_FALSE, envRot);
    glUniformMatrix3fv(U(prog_, "uViewRot"), 1, GL_FALSE, viewRot);
    SetMat(prog_, "uLightVP", lightVP_);
    glActiveTexture(GL_TEXTURE8); glBindTexture(GL_TEXTURE_2D, checkerTexture(s.checkerRes));
    glActiveTexture(GL_TEXTURE9); glBindTexture(GL_TEXTURE_2D, shadowTex_);
    glActiveTexture(GL_TEXTURE10); glBindTexture(GL_TEXTURE_CUBE_MAP, irrCube_);
    glActiveTexture(GL_TEXTURE11); glBindTexture(GL_TEXTURE_CUBE_MAP, specCube_);
    glActiveTexture(GL_TEXTURE12); glBindTexture(GL_TEXTURE_2D, matcap_);
    glActiveTexture(GL_TEXTURE0);

    auto wire = [&](const MeshData& md, const mat4& M, const float* col) {
        glUseProgram(flatProg_);
        SetMat(flatProg_, "uMVP", VP * M);
        glUniform4fv(U(flatProg_, "uColor"), 1, col);
        glBindVertexArray(md.vao);
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        glDrawElements(GL_TRIANGLES, (GLsizei)md.tris.size(), GL_UNSIGNED_INT, nullptr);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    };

    if (wireMode) {
        // hidden-line wireframe: depth-only fill, then edges; occluded edges shown faintly
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.f, 1.f);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glUseProgram(depthProg_);
        for (auto& md : m->meshes) {
            if (!md.ebo) continue;
            glBindVertexArray(md.vao);
            ForInstances(*m, md, C, [&](const mat4& M) {
                SetMat(depthProg_, "uMVP", VP * M);
                glDrawElements(GL_TRIANGLES, (GLsizei)md.tris.size(), GL_UNSIGNED_INT, nullptr);
            });
        }
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        float front[4] = {0.86f, 0.88f, 0.92f, 0.85f}, hidden[4] = {0.86f, 0.88f, 0.92f, 0.07f};
        if (s.lightBackground) { front[0] = front[1] = front[2] = hidden[0] = hidden[1] = hidden[2] = 0.08f; }
        glDepthMask(GL_FALSE);
        glDisable(GL_DEPTH_TEST);
        for (auto& md : m->meshes) if (md.ebo) ForInstances(*m, md, C, [&](const mat4& M) { wire(md, M, hidden); });
        glEnable(GL_DEPTH_TEST);
        for (auto& md : m->meshes) if (md.ebo) ForInstances(*m, md, C, [&](const mat4& M) { wire(md, M, front); });
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    } else {
        if (s.wireframe) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.5f, 3.f); }
        drawMeshes(*m, C, V, P, s, false);
    }

    // ground: soft shadow catcher + grid
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    float groundY = rb.lo.y;
    if (shadows) {
        glUseProgram(groundProg_);
        glUniform3f(U(groundProg_, "uCenter"), c.x, groundY, c.z);
        glUniform1f(U(groundProg_, "uExtent"), ext);
        glUniform1f(U(groundProg_, "uShadowTexel"), 1.f / shadowSize_);
        glUniform1f(U(groundProg_, "uStrength"), s.lightBackground ? 0.30f : 0.50f);
        SetMat(groundProg_, "uVP", VP);
        SetMat(groundProg_, "uLightVP", lightVP_);
        glActiveTexture(GL_TEXTURE9); glBindTexture(GL_TEXTURE_2D, shadowTex_);
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(emptyVao_);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    if (s.grid) {
        float step = std::pow(10.f, std::floor(std::log10(r * 2.f / 4.f)));
        float half = std::ceil(r * 2.5f / (step * 10)) * step * 10;
        float gx = std::round(c.x / (step * 10)) * step * 10, gz = std::round(c.z / (step * 10)) * step * 10;
        std::vector<float> g;
        int n = (int)std::round(half / step);
        float minor[4] = {1, 1, 1, s.lightBackground ? 0.10f : 0.045f};
        float major[4] = {1, 1, 1, s.lightBackground ? 0.22f : 0.10f};
        if (s.lightBackground) { minor[0] = minor[1] = minor[2] = major[0] = major[1] = major[2] = 0.f; }
        for (int i = -n; i <= n; ++i) {
            float* col = (i % 10 == 0) ? major : minor;
            float x = gx + i * step, z = gz + i * step;
            float xr[4] = {0.9f, 0.3f, 0.3f, 0.6f}, zb[4] = {0.3f, 0.45f, 0.95f, 0.6f};
            bool axisX = std::fabs(z) < step * 0.01f, axisZ = std::fabs(x) < step * 0.01f;
            PushLine(g, vec3(gx - half, groundY, z), vec3(gx + half, groundY, z), axisX ? xr : col);
            PushLine(g, vec3(x, groundY, gz - half), vec3(x, groundY, gz + half), axisZ ? zb : col);
        }
        drawLines(g, VP, 1.f, true);
    }
    glDepthMask(GL_TRUE);

    // transparent materials
    if (!wireMode) {
        glDepthMask(GL_FALSE);
        drawMeshes(*m, C, V, P, s, true);
        glDepthMask(GL_TRUE);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);

    // wireframe overlay
    if (s.wireframe && !wireMode) {
        float col[4] = {0.02f, 0.02f, 0.03f, 0.7f};   // dark edges read on matcap, colour and render alike
        for (auto& md : m->meshes) if (md.ebo) ForInstances(*m, md, C, [&](const mat4& M) { wire(md, M, col); });
    }
    // line primitives in the file
    for (auto& md : m->meshes) {
        if (!md.lineEbo) continue;
        float col[4] = {0.9f, 0.9f, 0.9f, 1};
        glUseProgram(flatProg_);
        glUniform4fv(U(flatProg_, "uColor"), 1, col);
        glBindVertexArray(md.vao);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, md.lineEbo);
        for (int n : md.nodes) {
            SetMat(flatProg_, "uMVP", VP * MeshModel(*m, md, n, C));
            glDrawElements(GL_LINES, (GLsizei)md.lines.size(), GL_UNSIGNED_INT, nullptr);
        }
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, md.ebo);
    }

    std::vector<float> lines;
    auto boxLines = [&](const Box& b, const mat4& M, const float* col) {
        vec3 p[8];
        for (int i = 0; i < 8; ++i) p[i] = M.point(vec3(i & 1 ? b.hi.x : b.lo.x, i & 2 ? b.hi.y : b.lo.y, i & 4 ? b.hi.z : b.lo.z));
        int e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (auto& ed : e) PushLine(lines, p[ed[0]], p[ed[1]], col);
    };
    if (s.bbox) { float col[4] = {0.4f, 0.8f, 1.f, 0.8f}; boxLines(rb, mat4(), col); }
    drawLines(lines, VP, 1.5f, true);

    // vertex normals
    if (s.normals) {
        std::vector<float> nl;
        float len = r * 0.025f;
        float cn[4] = {0.35f, 0.75f, 1.f, 0.85f};
        size_t budget = 400000;
        for (auto& md : m->meshes) {
            const auto& vs = md.dynamic ? md.deformed : md.verts;
            ForInstances(*m, md, C, [&](const mat4& M) {
                mat4 N = NormalMatrix(M);
                for (auto& v : vs) {
                    if (!budget) break;
                    --budget;
                    vec3 p = M.point(vec3(v.pos[0], v.pos[1], v.pos[2]));
                    vec3 d = normalize(N.dir(vec3(v.nrm[0], v.nrm[1], v.nrm[2])));
                    PushLine(nl, p, p + d * len, cn);
                }
            });
        }
        drawLines(nl, VP, 1.f, true);
    }

    // material highlight: every mesh that uses the material, fading out
    if (s.flashMaterial >= 0 && s.flashAlpha > 0.003f) {
        std::vector<std::pair<int, int>> fl;
        for (size_t i = 0; i < m->meshes.size(); ++i) {
            const MeshData& md = m->meshes[i];
            if ((int)md.material != s.flashMaterial) continue;
            if (!md.influence.empty() || md.nodes.empty()) fl.push_back({(int)i, -1});
            else for (int n : md.nodes) fl.push_back({(int)i, n});
        }
        if (!fl.empty()) {
            drawSelection(*m, C, VP, vx, vy, vw, vh, fl, s, 0.5f * s.flashAlpha, s.flashAlpha);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
    }

    // selection silhouette: node subtree or a single mesh
    std::vector<std::pair<int, int>> selected; // mesh, node
    if (selMesh >= 0 && selMesh < (int)m->meshes.size()) {
        const MeshData& md = m->meshes[selMesh];
        if (!md.influence.empty() || md.nodes.empty()) selected.push_back({selMesh, -1});
        else for (int n : md.nodes) selected.push_back({selMesh, n});
    } else if (selNode >= 0 && selNode < (int)m->nodes.size()) {
        std::vector<int> stack{selNode};
        while (!stack.empty()) {
            int n = stack.back(); stack.pop_back();
            for (unsigned mi : m->nodes[n].meshes)
                if (mi < m->meshes.size()) selected.push_back({(int)mi, m->meshes[mi].influence.empty() ? n : -1});
            for (int ch : m->nodes[n].children) stack.push_back(ch);
        }
    }
    if (!selected.empty()) {
        drawSelection(*m, C, VP, vx, vy, vw, vh, selected, s);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    // skeleton
    if (s.skeleton) {
        std::vector<float> sk;
        float cb[4] = {0.3f, 1.f, 0.75f, 0.95f};
        float cs[4] = {s.accent[0], s.accent[1], s.accent[2], 1.f};
        for (size_t i = 0; i < m->nodes.size(); ++i) {
            const NodeData& nd = m->nodes[i];
            if (!nd.isBone) continue;
            int p = nd.parent;
            while (p >= 0 && !m->nodes[p].isBone) p = m->nodes[p].parent;
            vec3 a = C.point(vec3(nd.world.a4, nd.world.b4, nd.world.c4));
            if (p >= 0) {
                const auto& pw = m->nodes[p].world;
                vec3 b = C.point(vec3(pw.a4, pw.b4, pw.c4));
                bool sel = (int)i == selNode || p == selNode;
                PushLine(sk, b, a, sel ? cs : cb);
            }
        }
        drawLines(sk, VP, 2.f, false);
        std::vector<float> jt;
        float js = r * 0.008f;
        for (size_t i = 0; i < m->nodes.size(); ++i) {
            const NodeData& nd = m->nodes[i];
            if (!nd.isBone) continue;
            vec3 a = C.point(vec3(nd.world.a4, nd.world.b4, nd.world.c4));
            const float* col = (int)i == selNode ? cs : cb;
            PushLine(jt, a - vec3(js, 0, 0), a + vec3(js, 0, 0), col);
            PushLine(jt, a - vec3(0, js, 0), a + vec3(0, js, 0), col);
            PushLine(jt, a - vec3(0, 0, js), a + vec3(0, 0, js), col);
        }
        drawLines(jt, VP, 2.f, false);
    }
    // selected node pivot
    if (selNode >= 0 && selNode < (int)m->nodes.size() && selMesh < 0) {
        const auto& w = m->nodes[selNode].world;
        mat4 M = C * FromAi(w);
        vec3 o = M.point(vec3(0, 0, 0));
        float l = r * 0.08f;
        std::vector<float> ax;
        float cx[4] = {0.95f, 0.3f, 0.3f, 1}, cyc[4] = {0.4f, 0.9f, 0.3f, 1}, cz[4] = {0.3f, 0.5f, 1.f, 1};
        PushLine(ax, o, o + normalize(M.dir(vec3(1, 0, 0))) * l, cx);
        PushLine(ax, o, o + normalize(M.dir(vec3(0, 1, 0))) * l, cyc);
        PushLine(ax, o, o + normalize(M.dir(vec3(0, 0, 1))) * l, cz);
        drawLines(ax, VP, 2.f, false);
    }

    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glBindVertexArray(0);
    glUseProgram(0);
}

} // namespace ml
