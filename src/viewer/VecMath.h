#pragma once
#include <cmath>
#include <algorithm>
#include <assimp/matrix4x4.h>
#include <assimp/vector3.h>

namespace ml {

struct vec3 {
    float x = 0, y = 0, z = 0;
    vec3() = default;
    vec3(float a, float b, float c) : x(a), y(b), z(c) {}
    explicit vec3(const aiVector3D& v) : x(v.x), y(v.y), z(v.z) {}
    vec3 operator+(const vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    vec3 operator-(const vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    vec3 operator-() const { return {-x, -y, -z}; }
    vec3& operator+=(const vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    float operator[](int i) const { return (&x)[i]; }
    float& operator[](int i) { return (&x)[i]; }
};
inline float dot(const vec3& a, const vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline vec3 cross(const vec3& a, const vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(const vec3& a) { return std::sqrt(dot(a, a)); }
inline vec3 normalize(const vec3& a) { float l = length(a); return l > 1e-20f ? a * (1.f / l) : vec3(0, 1, 0); }
inline vec3 vmin(const vec3& a, const vec3& b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
inline vec3 vmax(const vec3& a, const vec3& b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }

struct Box {
    vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    bool valid() const { return lo.x <= hi.x; }
    void add(const vec3& p) { lo = vmin(lo, p); hi = vmax(hi, p); }
    void add(const Box& b) { if (b.valid()) { add(b.lo); add(b.hi); } }
    vec3 center() const { return (lo + hi) * 0.5f; }
    vec3 size() const { return hi - lo; }
    float radius() const { return length(size()) * 0.5f; }
};

// Column-major 4x4 matrix, as OpenGL expects.
struct mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float& at(int row, int col) { return m[col * 4 + row]; }
    float at(int row, int col) const { return m[col * 4 + row]; }
    static mat4 identity() { return mat4(); }
    mat4 operator*(const mat4& b) const {
        mat4 r;
        for (int c = 0; c < 4; ++c)
            for (int rr = 0; rr < 4; ++rr) {
                float s = 0;
                for (int k = 0; k < 4; ++k) s += at(rr, k) * b.at(k, c);
                r.at(rr, c) = s;
            }
        return r;
    }
    vec3 point(const vec3& p) const {
        return {at(0, 0) * p.x + at(0, 1) * p.y + at(0, 2) * p.z + at(0, 3),
                at(1, 0) * p.x + at(1, 1) * p.y + at(1, 2) * p.z + at(1, 3),
                at(2, 0) * p.x + at(2, 1) * p.y + at(2, 2) * p.z + at(2, 3)};
    }
    vec3 dir(const vec3& p) const {
        return {at(0, 0) * p.x + at(0, 1) * p.y + at(0, 2) * p.z,
                at(1, 0) * p.x + at(1, 1) * p.y + at(1, 2) * p.z,
                at(2, 0) * p.x + at(2, 1) * p.y + at(2, 2) * p.z};
    }
};

inline mat4 FromAi(const aiMatrix4x4& a) {
    mat4 r;
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col) r.at(row, col) = a[row][col];
    return r;
}

inline mat4 Perspective(float fovy, float aspect, float n, float f) {
    mat4 r;
    float t = 1.f / std::tan(fovy * 0.5f);
    r.m[0] = t / aspect; r.m[5] = t;
    r.m[10] = (f + n) / (n - f); r.m[11] = -1;
    r.m[14] = 2 * f * n / (n - f); r.m[15] = 0;
    return r;
}

inline mat4 Ortho(float l, float r_, float b, float t, float n, float f) {
    mat4 r;
    r.m[0] = 2 / (r_ - l); r.m[5] = 2 / (t - b); r.m[10] = -2 / (f - n);
    r.m[12] = -(r_ + l) / (r_ - l); r.m[13] = -(t + b) / (t - b); r.m[14] = -(f + n) / (f - n);
    return r;
}

inline mat4 LookAt(const vec3& eye, const vec3& target, const vec3& up) {
    vec3 f = normalize(target - eye), s = normalize(cross(f, up)), u = cross(s, f);
    mat4 r;
    r.at(0, 0) = s.x; r.at(0, 1) = s.y; r.at(0, 2) = s.z; r.at(0, 3) = -dot(s, eye);
    r.at(1, 0) = u.x; r.at(1, 1) = u.y; r.at(1, 2) = u.z; r.at(1, 3) = -dot(u, eye);
    r.at(2, 0) = -f.x; r.at(2, 1) = -f.y; r.at(2, 2) = -f.z; r.at(2, 3) = dot(f, eye);
    return r;
}

inline mat4 RotateX(float a) {
    mat4 r;
    float c = std::cos(a), s = std::sin(a);
    r.at(1, 1) = c; r.at(1, 2) = -s; r.at(2, 1) = s; r.at(2, 2) = c;
    return r;
}

// Inverse-transpose of the upper 3x3, packed into a mat4 (for normals).
inline mat4 NormalMatrix(const mat4& a) {
    float m00 = a.at(0, 0), m01 = a.at(0, 1), m02 = a.at(0, 2);
    float m10 = a.at(1, 0), m11 = a.at(1, 1), m12 = a.at(1, 2);
    float m20 = a.at(2, 0), m21 = a.at(2, 1), m22 = a.at(2, 2);
    float det = m00 * (m11 * m22 - m12 * m21) - m01 * (m10 * m22 - m12 * m20) + m02 * (m10 * m21 - m11 * m20);
    float id = std::fabs(det) > 1e-30f ? 1.f / det : 0.f;
    mat4 r; // r = transpose(inverse(A)) = cofactor / det
    r.at(0, 0) = (m11 * m22 - m12 * m21) * id; r.at(0, 1) = -(m10 * m22 - m12 * m20) * id; r.at(0, 2) = (m10 * m21 - m11 * m20) * id;
    r.at(1, 0) = -(m01 * m22 - m02 * m21) * id; r.at(1, 1) = (m00 * m22 - m02 * m20) * id; r.at(1, 2) = -(m00 * m21 - m01 * m20) * id;
    r.at(2, 0) = (m01 * m12 - m02 * m11) * id; r.at(2, 1) = -(m00 * m12 - m02 * m10) * id; r.at(2, 2) = (m00 * m11 - m01 * m10) * id;
    return r;
}

inline float Det3(const aiMatrix4x4& a) {
    return a.a1 * (a.b2 * a.c3 - a.b3 * a.c2) - a.a2 * (a.b1 * a.c3 - a.b3 * a.c1) + a.a3 * (a.b1 * a.c2 - a.b2 * a.c1);
}

} // namespace ml
