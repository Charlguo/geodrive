#include "app/gl_util.hpp"

#include <vector>

#include <glm/gtc/type_ptr.hpp>

namespace gfx {

namespace {

GLuint compile(GLenum type, const char* src, std::string& error) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<std::size_t>(len) + 1);
        glGetShaderInfoLog(shader, len, nullptr, log.data());
        error = std::string(type == GL_VERTEX_SHADER ? "vertex" : "fragment") + " shader: " + log.data();
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

}  // namespace

Program::~Program() {
    if (id_) glDeleteProgram(id_);
}

bool Program::build(const char* vertex_src, const char* fragment_src, std::string& error) {
    const GLuint vs = compile(GL_VERTEX_SHADER, vertex_src, error);
    if (!vs) return false;
    const GLuint fs = compile(GL_FRAGMENT_SHADER, fragment_src, error);
    if (!fs) {
        glDeleteShader(vs);
        return false;
    }
    id_ = glCreateProgram();
    glAttachShader(id_, vs);
    glAttachShader(id_, fs);
    glLinkProgram(id_);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(id_, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(id_, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<std::size_t>(len) + 1);
        glGetProgramInfoLog(id_, len, nullptr, log.data());
        error = std::string("link: ") + log.data();
        return false;
    }
    return true;
}

GLint Program::loc(const char* name) const {
    const auto it = locations_.find(name);
    if (it != locations_.end()) return it->second;
    const GLint l = glGetUniformLocation(id_, name);
    locations_.emplace(name, l);
    return l;
}

void Program::set(const char* name, const glm::vec2& v) const { glUniform2fv(loc(name), 1, glm::value_ptr(v)); }
void Program::set(const char* name, const glm::vec3& v) const { glUniform3fv(loc(name), 1, glm::value_ptr(v)); }
void Program::set(const char* name, const glm::mat4& m) const {
    glUniformMatrix4fv(loc(name), 1, GL_FALSE, glm::value_ptr(m));
}

void Mesh::destroy() {
    if (ibo) glDeleteBuffers(1, &ibo);
    if (vbo) glDeleteBuffers(1, &vbo);
    if (vao) glDeleteVertexArrays(1, &vao);
    vao = vbo = ibo = 0;
    index_count = 0;
}

void Mesh::draw() const {
    glBindVertexArray(vao);
    glDrawElements(GL_TRIANGLES, index_count, GL_UNSIGNED_INT, nullptr);
}

}  // namespace gfx
