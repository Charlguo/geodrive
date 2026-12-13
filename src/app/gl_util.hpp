#pragma once
// Thin OpenGL helpers: shader programs and indexed meshes.

#include <string>
#include <unordered_map>

#include <glad/gl.h>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace gfx {

class Program {
public:
    Program() = default;
    ~Program();
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    bool build(const char* vertex_src, const char* fragment_src, std::string& error);
    void use() const { glUseProgram(id_); }
    GLint loc(const char* name) const;

    void set(const char* name, int v) const { glUniform1i(loc(name), v); }
    void set(const char* name, float v) const { glUniform1f(loc(name), v); }
    void set(const char* name, const glm::vec2& v) const;
    void set(const char* name, const glm::vec3& v) const;
    void set(const char* name, const glm::mat4& m) const;

private:
    GLuint id_ = 0;
    mutable std::unordered_map<std::string, GLint> locations_;
};

struct Mesh {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ibo = 0;
    GLsizei index_count = 0;

    void destroy();
    void draw() const;
};

}  // namespace gfx
