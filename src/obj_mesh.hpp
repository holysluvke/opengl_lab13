#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

struct Vertex
{
    std::array<float, 3> position; // Координаты X, Y, Z в пространстве модели.
    std::array<float, 2> uv;       // Координаты U, V на изображении текстуры.
};

struct ObjMesh
{
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices; // Каждая тройка индексов задаёт треугольник.
    std::size_t polygonCount = 0;      // Число граней в исходном OBJ до триангуляции.
};

// Читает OBJ и собирает вершины и индексы для передачи в OpenGL.
ObjMesh loadObj(const std::filesystem::path& path);
