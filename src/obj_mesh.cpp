#include "obj_mesh.hpp"

#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <locale>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace
{
std::size_t resolveIndex(std::string_view token, std::size_t count)
{
    if (token.empty())
        throw std::runtime_error("Face corner is missing a position or UV index");

    int index = 0;
    const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), index);
    if (error != std::errc{} || end != token.data() + token.size() || index == 0)
        throw std::runtime_error("Invalid OBJ index '" + std::string(token) + "'");

    // В OBJ индекс 1 указывает на первый элемент, а индекс -1 указывает на последний прочитанный.
    const auto offset = static_cast<std::int64_t>(count);
    const auto resolved = index > 0 ? index - 1 : offset + index;
    if (resolved < 0 || resolved >= offset)
        throw std::runtime_error("OBJ index out of range '" + std::string(token) + "'");
    return static_cast<std::size_t>(resolved);
}

std::pair<std::size_t, std::size_t> parseCorner(std::string_view token,
                                               std::size_t positionCount, std::size_t uvCount)
{
    // Запись угла грани имеет вид v/vt или v/vt/vn. Берём позиции и UV.
    const auto slash = token.find('/');
    if (slash == std::string_view::npos)
        throw std::runtime_error("Face corner is missing a UV index");
    const auto uvAndNormal = token.substr(slash + 1);
    const auto uvIndex = uvAndNormal.substr(0, uvAndNormal.find('/'));
    return {resolveIndex(token.substr(0, slash), positionCount), resolveIndex(uvIndex, uvCount)};
}

template <std::size_t Size>
std::array<float, Size> readCoordinates(std::istringstream& line)
{
    std::array<float, Size> coordinates{};
    for (float& coordinate : coordinates)
    {
        if (!(line >> coordinate) || !std::isfinite(coordinate))
            throw std::runtime_error("Invalid vertex or UV coordinates");
    }
    return coordinates;
}
} // namespace

ObjMesh loadObj(const std::filesystem::path& path)
{
    std::ifstream input(path);
    if (!input)
        throw std::runtime_error("Cannot open OBJ file: " + path.u8string());

    ObjMesh mesh;
    // OBJ хранит позиции и текстурные координаты в отдельных списках.
    std::vector<std::array<float, 3>> positions;
    std::vector<std::array<float, 2>> uvs;
    // Сопоставляем каждой паре индексов из OBJ номер собранной вершины OpenGL.
    std::map<std::pair<std::size_t, std::size_t>, std::uint32_t> vertexIndices;
    std::vector<std::uint32_t> face;
    std::size_t lineNumber = 0;
    std::string line;
    while (std::getline(input, line))
    {
        ++lineNumber;
        if (const auto comment = line.find('#'); comment != std::string::npos)
            line.resize(comment);
        std::istringstream fields(line);
        // Координаты в OBJ используют точку независимо от языка системы.
        fields.imbue(std::locale::classic());
        std::string record;
        fields >> record;

        try
        {
            // v задаёт позицию, vt задаёт координаты текстуры, а f задаёт грань со списком индексов.
            if (record == "v")
                positions.push_back(readCoordinates<3>(fields));
            else if (record == "vt")
                uvs.push_back(readCoordinates<2>(fields));
            else if (record == "f")
            {
                face.clear();
                std::string token;
                while (fields >> token)
                {
                    // Одна позиция может иметь разные UV по обе стороны шва.
                    const auto corner = parseCorner(token, positions.size(), uvs.size());
                    if (mesh.vertices.size() >= std::numeric_limits<std::uint32_t>::max())
                        throw std::runtime_error("Too many unique vertices");
                    const auto [vertex, inserted] = vertexIndices.try_emplace(
                        corner, static_cast<std::uint32_t>(mesh.vertices.size()));
                    if (inserted)
                        mesh.vertices.push_back({positions[corner.first], uvs[corner.second]});
                    face.push_back(vertex->second);
                }

                if (face.size() < 3)
                    throw std::runtime_error("Face must have at least three corners");
                // Разбиваем выпуклую грань на треугольники с общей вершиной face[0].
                for (std::size_t i = 1; i + 1 < face.size(); ++i)
                    mesh.indices.insert(mesh.indices.end(), {face[0], face[i], face[i + 1]});
                ++mesh.polygonCount;
            }
        }
        catch (const std::runtime_error& error)
        {
            // Имя файла и номер строки помогают найти ошибочную запись в OBJ.
            throw std::runtime_error(path.u8string() + ":" + std::to_string(lineNumber) + ": " + error.what());
        }
    }

    if (input.bad())
        throw std::runtime_error("Cannot finish reading OBJ file: " + path.u8string());
    if (mesh.indices.empty())
        throw std::runtime_error("OBJ file contains no textured faces: " + path.u8string());
    return mesh;
}
