#include "textured_model.hpp"

#include <SFML/Window.hpp>

#include <iostream>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

namespace
{
// Вершинный шейдер задаёт фиксированный ракурс в три четверти и передаёт UV дальше.
constexpr char vertexSource[] = R"glsl(
#version 330 core
layout (location = 0) in vec3 position;
layout (location = 1) in vec2 uv;
out vec2 textureUv;

void main()
{
    vec3 tilted = mat3(0.765, 0.326, 0.556,
                       0.000, 0.863, -0.505,
                       0.644, -0.386, -0.660) * position;
    gl_Position = vec4(tilted.xy * vec2(0.42, 0.56), tilted.z * 0.4, 1.0);
    textureUv = uv;
}
)glsl";

// Фрагментный шейдер берёт цвет из текстуры по интерполированным UV.
constexpr char fragmentSource[] = R"glsl(
#version 330 core
in vec2 textureUv;
uniform sampler2D uTexture;
out vec4 fragmentColor;

void main()
{
    fragmentColor = texture(uTexture, textureUv);
}
)glsl";

GLuint createProgram()
{
    const GLuint program = glCreateProgram();
    const auto attach = [program](GLenum type, const char* source)
    {
        const GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);

        GLint compiled = GL_FALSE;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled != GL_TRUE)
        {
            char log[1024]{};
            glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
            std::cerr << log << '\n';
        }
        glAttachShader(program, shader);
        glDeleteShader(shader);
    };

    // Собираем оба шейдера в одну программу OpenGL.
    attach(GL_VERTEX_SHADER, vertexSource);
    attach(GL_FRAGMENT_SHADER, fragmentSource);
    glLinkProgram(program);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        char log[1024]{};
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        glDeleteProgram(program);
        throw std::runtime_error(std::string("Cannot link preview shaders: ") + log);
    }
    return program;
}

// При сборке папка assets копируется рядом с исполняемым файлом.
std::filesystem::path assetDirectory([[maybe_unused]] const char* program)
{
#ifdef _WIN32
    std::wstring filename(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, filename.data(), static_cast<DWORD>(filename.size()));
    if (length == 0 || length >= filename.size())
        throw std::runtime_error("Cannot find the executable directory");
    filename.resize(length);
    return std::filesystem::path(filename).parent_path() / "assets";
#else
    return std::filesystem::absolute(program).parent_path() / "assets";
#endif
}

void showModel(sf::Window& window, const TexturedModel& model)
{
    const GLuint program = createProgram();
    glUseProgram(program);
    // Значение сэмплера 0 соответствует текстурному блоку GL_TEXTURE0.
    glUniform1i(glGetUniformLocation(program, "uTexture"), 0);
    // Проверка глубины оставляет видимыми ближайшие поверхности самолёта.
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.055f, 0.082f, 0.13f, 1.0f);
    const auto size = window.getSize();
    glViewport(0, 0, static_cast<GLsizei>(size.x), static_cast<GLsizei>(size.y));

    while (true)
    {
        // Очищаем цвет и глубину, рисуем самолёт и выводим готовый кадр в окно.
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        model.draw();
        window.display();

        // Сцена неподвижна, поэтому после кадра ждём события окна.
        const auto event = window.waitEvent();
        if (!event || event->is<sf::Event::Closed>())
            break;
        const auto* key = event->getIf<sf::Event::KeyPressed>();
        if (key && key->scancode == sf::Keyboard::Scancode::Escape)
            break;
    }
    glUseProgram(0);
    glDeleteProgram(program);
}
} // namespace

int main(int, char* argv[])
try
{
    const auto assets = assetDirectory(argv[0]);
    const ObjMesh mesh = loadObj(assets / "toy_plane.obj");

    // SFML создаёт окно, буфер глубины и контекст OpenGL 3.3 Core.
    sf::ContextSettings settings;
    settings.depthBits = 24;
    settings.antiAliasingLevel = 4;
    settings.majorVersion = 3;
    settings.minorVersion = 3;
    settings.attributeFlags = sf::ContextSettings::Core;
    sf::Window window(sf::VideoMode({1000, 750}), "Lab 13 | Textured OBJ | Esc to close",
                      sf::Style::Titlebar | sf::Style::Close, sf::State::Windowed, settings);
    if (!window.isOpen() || !window.setActive())
        throw std::runtime_error("Cannot activate the OpenGL window");

    // GLEW загружает функции OpenGL после активации контекста окна.
    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK || !GLEW_VERSION_3_3 || window.getSettings().depthBits == 0)
        throw std::runtime_error("OpenGL 3.3 and a depth buffer are required");

    const TexturedModel model(mesh, assets / "toy_plane.png");
    std::cout << "OpenGL " << glGetString(GL_VERSION) << '\n'
              << "Loaded toy_plane.obj with toy_plane.png\n"
              << "OBJ polygons: " << mesh.polygonCount << '\n'
              << "Triangles: " << mesh.indices.size() / 3 << '\n' << std::flush;
    showModel(window, model);
    return 0;
}
catch (const std::exception& error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
