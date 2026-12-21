#include "textured_model.hpp"

#define STB_IMAGE_IMPLEMENTATION // Реализация декодера компилируется в этом файле.
#define STBI_WINDOWS_UTF8        // Поддержка кириллицы в путях на Windows.
#include <stb_image.h>

#include <cstddef>
#include <limits>
#include <memory>
#include <stdexcept>

TexturedModel::TexturedModel(const ObjMesh& mesh, const std::filesystem::path& texturePath)
{
    if (mesh.indices.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()))
        throw std::runtime_error("Too many indices for one draw call");
    indexCount_ = static_cast<GLsizei>(mesh.indices.size());

    int width = 0;
    int height = 0;
    // В изображении первая строка сверху, а начало UV в OBJ снизу.
    stbi_set_flip_vertically_on_load_thread(1);
    const auto filename = texturePath.u8string();
    // Декодируем изображение в RGBA. Буфер пикселей освободится при выходе из конструктора.
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        stbi_load(filename.c_str(), &width, &height, nullptr, STBI_rgb_alpha), &stbi_image_free);
    if (!pixels)
        throw std::runtime_error("Cannot load texture: " + filename);

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vertexBuffer_);
    glGenBuffers(1, &indexBuffer_);
    glBindVertexArray(vao_);

    // Один раз копируем вершины и индексы в буферы OpenGL.
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(Vertex)),
                 mesh.vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(std::uint32_t)),
                 mesh.indices.data(), GL_STATIC_DRAW);
    // В структуре Vertex сначала идут три координаты позиции, затем две координаты UV.
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, uv)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    // Загружаем пиксели в текстуру, которую шейдер читает из блока 0.
    glGenTextures(1, &texture_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.get());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    // Уменьшенные копии текстуры сглаживают её при отрисовке мелких деталей.
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
}

TexturedModel::~TexturedModel()
{
    // Освобождаем ресурсы, пока контекст OpenGL ещё активен.
    glDeleteTextures(1, &texture_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteBuffers(1, &indexBuffer_);
    glDeleteBuffers(1, &vertexBuffer_);
}

void TexturedModel::draw() const
{
    // Используем готовую текстуру и буферы. EBO задаёт порядок вершин для GL_TRIANGLES.
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glBindVertexArray(vao_);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
}
