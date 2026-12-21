#pragma once

#include <GL/glew.h>

#include <filesystem>

#include "obj_mesh.hpp"

// Хранит ресурсы одной модели в OpenGL. Вызывать draw() можно для каждого экземпляра.
class TexturedModel
{
public:
    TexturedModel(const ObjMesh& mesh, const std::filesystem::path& texturePath);
    ~TexturedModel();

    TexturedModel(const TexturedModel&) = delete;
    TexturedModel& operator=(const TexturedModel&) = delete;

    // Активный шейдер использует атрибуты position (0), UV (1) и текстурный блок 0.
    void draw() const;

private:
    GLuint vao_ = 0;          // VAO хранит схему чтения атрибутов и привязку EBO.
    GLuint vertexBuffer_ = 0; // VBO хранит позиции и UV.
    GLuint indexBuffer_ = 0;  // EBO хранит индексы вершин треугольников.
    GLuint texture_ = 0;
    GLsizei indexCount_ = 0;
};
