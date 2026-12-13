#include "app/renderer.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace app {

namespace {

constexpr float kNear = 0.3f;
constexpr float kFar = 400000.0f;
constexpr float kFogDensity = 1.0f / 45000.0f;
const glm::vec3 kHorizon(0.72f, 0.80f, 0.90f);
const glm::vec3 kZenith(0.28f, 0.48f, 0.84f);
const glm::vec3 kSunDir = glm::normalize(glm::vec3(-0.4f, 0.75f, 0.5f));
constexpr int kMaxMask = 81;  // up to a 9x9 ring of finer tiles

// ---------------------------------------------------------------------------------------------
// Shaders
// ---------------------------------------------------------------------------------------------

const char* kTerrainVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
uniform mat4 uViewProj;
uniform vec3 uOffset;   // tile north-west corner relative to the camera
uniform float uScale;   // Mercator metres -> ground metres
out vec3 vRel;
out vec3 vNormal;
out vec2 vUV;
out float vLogZ;
void main() {
    vec3 p = vec3(aPos.x * uScale, aPos.y, aPos.z * uScale) + uOffset;
    vRel = p;
    vNormal = aNormal;
    vUV = aUV;
    gl_Position = uViewProj * vec4(p, 1.0);
    vLogZ = 1.0 + gl_Position.w;
}
)";

const char* kTerrainFs = R"(#version 330 core
in vec3 vRel;
in vec3 vNormal;
in vec2 vUV;
in float vLogZ;
uniform sampler2D uTex;
uniform vec3 uSunDir;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uFogEnd;  // fully fogged here, just before the outermost terrain ring ends
uniform float uLogDepth;
uniform vec2 uCamMod;  // camera x/z modulo 1024 m, so the detail pattern stays fixed to the ground
// Coarse layers skip pixels where the finer layer has a tile loaded.
uniform int uMaskN;
uniform vec2 uMaskOrigin;
uniform float uMaskCell;
uniform int uMask[81];
out vec4 fragColor;

// Periodic value noise for close-up ground detail (satellite imagery is ~15 m per pixel).
float hash(vec2 c) { return fract(sin(dot(c, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p, float period) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash(mod(i, period));
    float b = hash(mod(i + vec2(1.0, 0.0), period));
    float c = hash(mod(i + vec2(0.0, 1.0), period));
    float d = hash(mod(i + vec2(1.0, 1.0), period));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void main() {
    if (uMaskN > 0) {
        ivec2 c = ivec2(floor((vRel.xz - uMaskOrigin) / uMaskCell));
        if (c.x >= 0 && c.y >= 0 && c.x < uMaskN && c.y < uMaskN && uMask[c.y * uMaskN + c.x] != 0) discard;
    }
    float dist = length(vRel);
    vec3 albedo = texture(uTex, vUV).rgb * 1.12;
    float near = 1.0 - smoothstep(40.0, 600.0, dist);
    if (near > 0.0) {
        vec2 wp = vRel.xz + uCamMod;
        float n = 0.5 * vnoise(wp, 1024.0) + 0.3 * vnoise(wp / 4.0, 256.0) + 0.2 * vnoise(wp / 16.0, 64.0);
        albedo *= mix(1.0, 0.8 + 0.4 * n, near);
    }
    float diffuse = max(dot(normalize(vNormal), uSunDir), 0.0);
    vec3 color = albedo * (0.5 + 0.7 * diffuse);
    float fog = max(1.0 - exp(-dist * uFogDensity), smoothstep(uFogEnd * 0.55, uFogEnd, dist));
    fragColor = vec4(mix(color, uFogColor, fog), 1.0);
    gl_FragDepth = log2(vLogZ) * uLogDepth;
}
)";

const char* kObjectVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec3 vRel;
out vec3 vNormal;
out vec3 vColor;
out float vLogZ;
void main() {
    vec4 w = uModel * vec4(aPos, 1.0);
    vRel = w.xyz;
    vNormal = mat3(uModel) * aNormal;
    vColor = aColor;
    gl_Position = uViewProj * w;
    vLogZ = 1.0 + gl_Position.w;
}
)";

const char* kObjectFs = R"(#version 330 core
in vec3 vRel;
in vec3 vNormal;
in vec3 vColor;
in float vLogZ;
uniform vec3 uSunDir;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uLogDepth;
out vec4 fragColor;
void main() {
    vec3 n = normalize(vNormal);
    float diffuse = max(dot(n, uSunDir), 0.0);
    float rim = 0.15 * max(n.y, 0.0);
    vec3 color = vColor * (0.38 + 0.75 * diffuse + rim);
    float fog = 1.0 - exp(-length(vRel) * uFogDensity);
    fragColor = vec4(mix(color, uFogColor, fog), 1.0);
    gl_FragDepth = log2(vLogZ) * uLogDepth;
}
)";

const char* kSkyVs = R"(#version 330 core
out vec2 vNdc;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)) * 2.0 - 1.0;
    vNdc = p;
    gl_Position = vec4(p, 0.0, 1.0);
}
)";

const char* kSkyFs = R"(#version 330 core
in vec2 vNdc;
uniform mat4 uInvViewProj;
uniform vec3 uSunDir;
uniform vec3 uHorizon;
uniform vec3 uZenith;
out vec4 fragColor;
void main() {
    vec4 p = uInvViewProj * vec4(vNdc, 1.0, 1.0);
    vec3 dir = normalize(p.xyz / p.w);
    float up = clamp(dir.y, 0.0, 1.0);
    vec3 color = mix(uHorizon, uZenith, pow(up, 0.55));
    if (dir.y < 0.0) color = uHorizon * 0.97;
    float s = max(dot(dir, uSunDir), 0.0);
    color += vec3(1.0, 0.92, 0.75) * (pow(s, 900.0) * 2.0 + pow(s, 12.0) * 0.18);
    fragColor = vec4(color, 1.0);
}
)";

// ---------------------------------------------------------------------------------------------
// Vehicle geometry
// ---------------------------------------------------------------------------------------------

struct ObjVertex {
    glm::vec3 pos;
    glm::vec3 normal;
    glm::vec3 color;
};

struct ObjMesh {
    std::vector<ObjVertex> vertices;
    std::vector<std::uint32_t> indices;

    void quad(const ObjVertex& a, const ObjVertex& b, const ObjVertex& c, const ObjVertex& d) {
        const auto base = static_cast<std::uint32_t>(vertices.size());
        vertices.insert(vertices.end(), {a, b, c, d});
        indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }

    void box(const glm::vec3& centre, const glm::vec3& half, const glm::vec3& color) {
        for (int axis = 0; axis < 3; ++axis) {
            for (int sign = -1; sign <= 1; sign += 2) {
                glm::vec3 n(0.0f);
                n[axis] = static_cast<float>(sign);
                const int u = (axis + 1) % 3;
                const int v = (axis + 2) % 3;
                std::array<glm::vec3, 4> corners;
                const float su[4] = {-1, 1, 1, -1};
                const float sv[4] = {-1, -1, 1, 1};
                for (int k = 0; k < 4; ++k) {
                    glm::vec3 p = centre;
                    p[axis] += half[axis] * static_cast<float>(sign);
                    p[u] += half[u] * su[k];
                    p[v] += half[v] * sv[k];
                    corners[static_cast<std::size_t>(k)] = p;
                }
                quad({corners[0], n, color}, {corners[1], n, color}, {corners[2], n, color}, {corners[3], n, color});
            }
        }
    }

    // Wheel: cylinder along x with alternating segment colours so you can see it roll.
    void wheel(float radius, float half_width, int segments) {
        const glm::vec3 tread_a(0.07f), tread_b(0.13f), rim_a(0.62f), rim_b(0.32f);
        for (int k = 0; k < segments; ++k) {
            const float a0 = 6.2831853f * static_cast<float>(k) / static_cast<float>(segments);
            const float a1 = 6.2831853f * static_cast<float>(k + 1) / static_cast<float>(segments);
            const glm::vec3 r0(0.0f, std::cos(a0), std::sin(a0));
            const glm::vec3 r1(0.0f, std::cos(a1), std::sin(a1));
            const glm::vec3 tread = (k % 2) ? tread_a : tread_b;
            const glm::vec3 rim = (k % 2) ? rim_a : rim_b;
            const glm::vec3 xl(-half_width, 0, 0), xr(half_width, 0, 0);
            quad({xl + r0 * radius, r0, tread}, {xr + r0 * radius, r0, tread}, {xr + r1 * radius, r1, tread},
                 {xl + r1 * radius, r1, tread});
            for (int side = -1; side <= 1; side += 2) {
                const glm::vec3 n(static_cast<float>(side), 0, 0);
                const glm::vec3 x = side < 0 ? xl : xr;
                const glm::vec3 hub = x + glm::vec3(0.02f * static_cast<float>(side), 0, 0);
                const auto base = static_cast<std::uint32_t>(vertices.size());
                vertices.insert(vertices.end(), {{hub, n, rim}, {x + r0 * radius * 0.78f, n, rim}, {x + r1 * radius * 0.78f, n, rim}});
                indices.insert(indices.end(), {base, base + 1, base + 2});
                quad({x + r0 * radius * 0.78f, n, glm::vec3(0.05f)}, {x + r0 * radius, n, glm::vec3(0.05f)},
                     {x + r1 * radius, n, glm::vec3(0.05f)}, {x + r1 * radius * 0.78f, n, glm::vec3(0.05f)});
            }
        }
    }

    gfx::Mesh upload() const {
        gfx::Mesh m;
        glGenVertexArrays(1, &m.vao);
        glGenBuffers(1, &m.vbo);
        glGenBuffers(1, &m.ibo);
        glBindVertexArray(m.vao);
        glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(ObjVertex)), vertices.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint32_t)), indices.data(), GL_STATIC_DRAW);
        constexpr GLsizei stride = sizeof(ObjVertex);
        for (GLuint a = 0; a < 3; ++a) {
            glEnableVertexAttribArray(a);
            glVertexAttribPointer(a, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(static_cast<std::uintptr_t>(a * sizeof(glm::vec3))));
        }
        glBindVertexArray(0);
        m.index_count = static_cast<GLsizei>(indices.size());
        return m;
    }
};

// ---------------------------------------------------------------------------------------------
// Frustum culling
// ---------------------------------------------------------------------------------------------

struct Frustum {
    std::array<glm::vec4, 6> planes;

    explicit Frustum(const glm::mat4& m) {
        const auto row = [&](int r) { return glm::vec4(m[0][r], m[1][r], m[2][r], m[3][r]); };
        planes = {row(3) + row(0), row(3) - row(0), row(3) + row(1), row(3) - row(1), row(3) + row(2), row(3) - row(2)};
    }

    bool visible(const glm::vec3& lo, const glm::vec3& hi) const {
        for (const glm::vec4& p : planes) {
            const glm::vec3 v(p.x >= 0 ? hi.x : lo.x, p.y >= 0 ? hi.y : lo.y, p.z >= 0 ? hi.z : lo.z);
            if (p.x * v.x + p.y * v.y + p.z * v.z + p.w < 0.0f) return false;
        }
        return true;
    }
};

glm::mat4 camera_relative(const glm::dvec3& position, const glm::dquat& orientation, const glm::dvec3& camera) {
    return glm::translate(glm::mat4(1.0f), glm::vec3(position - camera)) * glm::mat4_cast(glm::quat(orientation));
}

}  // namespace

Renderer::~Renderer() {
    body_.destroy();
    wheel_.destroy();
    if (sky_vao_) glDeleteVertexArrays(1, &sky_vao_);
}

bool Renderer::init(const sim::VehicleParams& p, std::string& error) {
    if (!terrain_.build(kTerrainVs, kTerrainFs, error)) return false;
    if (!object_.build(kObjectVs, kObjectFs, error)) return false;
    if (!sky_.build(kSkyVs, kSkyFs, error)) return false;
    glGenVertexArrays(1, &sky_vao_);

    // An off-road truck built from boxes, sized to match the physics body.
    const glm::vec3 paint(0.95f, 0.42f, 0.07f);
    const glm::vec3 glass(0.10f, 0.13f, 0.18f);
    const glm::vec3 trim(0.16f);
    const float hx = static_cast<float>(p.half_extents.x);
    const float hz = static_cast<float>(p.half_extents.z);
    ObjMesh body;
    body.box({0.0f, -0.12f, 0.0f}, {hx * 0.95f, 0.30f, hz * 0.97f}, paint);              // lower body
    body.box({0.0f, 0.40f, -0.25f}, {hx * 0.86f, 0.24f, 0.95f}, glass);                  // cabin
    body.box({0.0f, 0.67f, -0.25f}, {hx * 0.90f, 0.04f, 1.00f}, paint);                  // roof
    body.box({0.0f, 0.22f, 1.35f}, {hx * 0.92f, 0.08f, 0.85f}, trim);                    // load bed rim
    body.box({0.0f, -0.32f, -hz}, {hx, 0.14f, 0.09f}, trim);                             // front bumper
    body.box({0.0f, -0.32f, hz}, {hx, 0.14f, 0.09f}, trim);                              // rear bumper
    body.box({0.0f, 0.75f, -0.95f}, {hx * 0.7f, 0.05f, 0.07f}, glm::vec3(0.95f, 0.95f, 0.85f));  // light bar
    for (float side : {-1.0f, 1.0f}) {
        body.box({side * hx * 0.62f, -0.02f, -hz * 0.98f}, {0.2f, 0.08f, 0.03f}, glm::vec3(1.0f, 0.96f, 0.75f));  // headlight
        body.box({side * hx * 0.70f, -0.02f, hz * 0.98f}, {0.16f, 0.08f, 0.03f}, glm::vec3(0.85f, 0.05f, 0.05f));  // tail light
        body.box({side * hx * 0.97f, 0.02f, -1.45f}, {0.08f, 0.12f, 0.62f}, trim);       // front wheel arch
        body.box({side * hx * 0.97f, 0.02f, 1.45f}, {0.08f, 0.12f, 0.62f}, trim);        // rear wheel arch
    }
    body_ = body.upload();

    ObjMesh wheel;
    wheel.wheel(static_cast<float>(p.wheel_radius), static_cast<float>(p.wheel_width) / 2.0f, 20);
    wheel_ = wheel.upload();
    return true;
}

void Renderer::render(int width, int height, const CameraPose& camera, const TileManager& tiles,
                      const sim::Vehicle* vehicle, const RenderSettings& settings) {
    glViewport(0, 0, width, height);
    glClearColor(kHorizon.x, kHorizon.y, kHorizon.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (width <= 0 || height <= 0) return;

    const glm::mat4 view = glm::lookAt(glm::vec3(0.0f), glm::vec3(camera.forward), glm::vec3(camera.up));
    const glm::mat4 proj = glm::perspective(static_cast<float>(settings.fov_y_rad),
                                            static_cast<float>(width) / static_cast<float>(height), kNear, kFar);
    view_proj_ = proj * view;

    // Sky.
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    sky_.use();
    sky_.set("uInvViewProj", glm::inverse(view_proj_));
    sky_.set("uSunDir", kSunDir);
    sky_.set("uHorizon", kHorizon);
    sky_.set("uZenith", kZenith);
    glBindVertexArray(sky_vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);

    draw_terrain(view_proj_, camera, tiles, settings.wireframe);
    if (vehicle) draw_vehicle(camera, *vehicle);
    glBindVertexArray(0);
}

void Renderer::draw_terrain(const glm::mat4& view_proj, const CameraPose& camera, const TileManager& tiles, bool wireframe) {
    const geo::WorldFrame& frame = tiles.frame();
    const Frustum frustum(view_proj);
    const float log_depth = 1.0f / std::log2(kFar + 1.0f);

    terrain_.use();
    terrain_.set("uViewProj", view_proj);
    terrain_.set("uSunDir", kSunDir);
    terrain_.set("uFogColor", kHorizon);
    terrain_.set("uFogDensity", kFogDensity);
    terrain_.set("uLogDepth", log_depth);
    terrain_.set("uScale", static_cast<float>(frame.k));
    terrain_.set("uTex", 0);
    const LayerSpec& outer = tiles.layers().back();
    terrain_.set("uFogEnd", static_cast<float>(outer.radius * geo::tile_size_m(outer.zoom) * frame.k * 0.95));
    terrain_.set("uCamMod", glm::vec2(static_cast<float>(std::fmod(std::fmod(camera.position.x, 1024.0) + 1024.0, 1024.0)),
                                      static_cast<float>(std::fmod(std::fmod(camera.position.z, 1024.0) + 1024.0, 1024.0))));
    glActiveTexture(GL_TEXTURE0);
    if (wireframe) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

    const auto& layers = tiles.layers();
    for (int l = static_cast<int>(layers.size()) - 1; l >= 0; --l) {
        // Mask out the area already covered by loaded tiles of the next finer layer.
        int mask_n = 0;
        if (l > 0) {
            const LayerSpec& fine = layers[static_cast<std::size_t>(l - 1)];
            const geo::TileId c = tiles.layer_centre(l - 1);
            mask_n = 2 * fine.radius + 1;
            if (mask_n * mask_n > kMaxMask) mask_n = 0;
            std::array<int, kMaxMask> mask{};
            for (int j = 0; j < mask_n; ++j) {
                for (int i = 0; i < mask_n; ++i) {
                    const geo::TileId id{fine.zoom, geo::wrap_tile_x(c.x - fine.radius + i, fine.zoom), c.y - fine.radius + j};
                    mask[static_cast<std::size_t>(j * mask_n + i)] = tiles.is_loaded({l - 1, id}) ? 1 : 0;
                }
            }
            const geo::Mercator origin = geo::tile_north_west({fine.zoom, c.x - fine.radius, c.y - fine.radius});
            terrain_.set("uMaskOrigin", glm::vec2(static_cast<float>(frame.world_x(origin.x) - camera.position.x),
                                                  static_cast<float>(frame.world_z(origin.y) - camera.position.z)));
            terrain_.set("uMaskCell", static_cast<float>(geo::tile_size_m(fine.zoom) * frame.k));
            glUniform1iv(terrain_.loc("uMask"), mask_n * mask_n, mask.data());
        }
        terrain_.set("uMaskN", mask_n);

        const float skirt = layers[static_cast<std::size_t>(l)].skirt_m;
        for (const auto& [key, tile] : tiles.tiles()) {
            if (key.layer != l) continue;
            const glm::vec3 offset(static_cast<float>(frame.world_x(tile.north_west.x) - camera.position.x),
                                   static_cast<float>(-camera.position.y),
                                   static_cast<float>(frame.world_z(tile.north_west.y) - camera.position.z));
            const float extent = static_cast<float>(tile.size_m * frame.k);
            const glm::vec3 lo = offset + glm::vec3(0.0f, tile.heightfield.min_height() - skirt, 0.0f);
            const glm::vec3 hi = offset + glm::vec3(extent, tile.heightfield.max_height(), extent);
            if (!frustum.visible(lo, hi)) continue;
            terrain_.set("uOffset", offset);
            glBindTexture(GL_TEXTURE_2D, tile.texture);
            tile.mesh.draw();
        }
    }
    if (wireframe) glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

void Renderer::draw_vehicle(const CameraPose& camera, const sim::Vehicle& vehicle) {
    object_.use();
    object_.set("uViewProj", view_proj_);
    object_.set("uSunDir", kSunDir);
    object_.set("uFogColor", kHorizon);
    object_.set("uFogDensity", kFogDensity);
    object_.set("uLogDepth", 1.0f / std::log2(kFar + 1.0f));

    object_.set("uModel", camera_relative(vehicle.position(), vehicle.orientation(), camera.position));
    body_.draw();

    for (const sim::WheelState& w : vehicle.wheels()) {
        glm::mat4 m = camera_relative(w.centre, vehicle.orientation(), camera.position);
        m = glm::rotate(m, static_cast<float>(-w.steer), glm::vec3(0, 1, 0));
        m = glm::rotate(m, static_cast<float>(-w.spin), glm::vec3(1, 0, 0));
        object_.set("uModel", m);
        wheel_.draw();
    }
}

}  // namespace app
