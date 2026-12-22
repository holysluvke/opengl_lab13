#include "textured_model.hpp"

#include <SFML/Window.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#endif

namespace
{
// Вершинный шейдер задаёт фиксированный ракурс в три четверти и передаёт UV дальше.
constexpr char vertexSource[] = R"glsl(
#version 330 core
layout (location = 0) in vec3 position;
layout (location = 1) in vec2 uv;
uniform vec4 uFrame;
uniform float uAspect;
out vec2 textureUv;

void main()
{
    vec3 tilted = mat3(0.765, 0.326, 0.556,
                       0.000, 0.863, -0.505,
                       0.644, -0.386, -0.660) * ((position - uFrame.xyz) * uFrame.w);
    gl_Position = vec4(tilted.x * uAspect, tilted.yz, 1.0);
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

std::array<float, 4> modelFrame(const ObjMesh& mesh)
{
    auto low = mesh.vertices.front().position;
    auto high = low;
    for (const auto& vertex : mesh.vertices)
    {
        for (std::size_t axis = 0; axis < low.size(); ++axis)
        {
            low[axis] = std::min(low[axis], vertex.position[axis]);
            high[axis] = std::max(high[axis], vertex.position[axis]);
        }
    }

    // Центрируем модель и подбираем масштаб по её размерам.
    std::array<float, 4> frame{};
    for (std::size_t axis = 0; axis < low.size(); ++axis)
        frame[axis] = 0.5f * low[axis] + 0.5f * high[axis];
    const float radius = std::hypot(high[0] - frame[0], high[1] - frame[1], high[2] - frame[2]);
    if (radius <= 0 || !std::isfinite(radius))
        throw std::runtime_error("Model dimensions are out of range");
    frame[3] = 0.95f / radius;
    if (!std::isfinite(frame[3]))
        throw std::runtime_error("Model dimensions are out of range");
    return frame;
}

#ifdef _WIN32
constexpr int loadButtonId = 1;

LRESULT CALLBACK handleLoadButton(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                  UINT_PTR, DWORD_PTR data)
{
    if (message == WM_COMMAND && LOWORD(wParam) == loadButtonId && HIWORD(wParam) == BN_CLICKED)
    {
        *reinterpret_cast<bool*>(data) = true;
        return 0;
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

std::filesystem::path chooseFile(HWND owner, const wchar_t* title, const wchar_t* filter)
{
    std::wstring filename(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrTitle = title;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = filename.data();
    dialog.nMaxFile = static_cast<DWORD>(filename.size());
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog))
        return filename.c_str();
    if (CommDlgExtendedError() != 0)
        throw std::runtime_error("Cannot open the file dialog");
    return {};
}
#endif

void showModel(sf::Window& window, const std::filesystem::path& assets)
{
    const GLuint program = createProgram();
    glUseProgram(program);
    // Значение сэмплера 0 соответствует текстурному блоку GL_TEXTURE0.
    glUniform1i(glGetUniformLocation(program, "uTexture"), 0);
    // Проверка глубины оставляет видимыми ближайшие поверхности самолёта.
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.055f, 0.082f, 0.13f, 1.0f);
    const auto size = window.getSize();
#ifdef _WIN32
    constexpr int toolbarHeight = 48;
#else
    constexpr int toolbarHeight = 0;
#endif
    const auto viewportHeight = static_cast<GLsizei>(size.y) - toolbarHeight;
    glViewport(0, 0, static_cast<GLsizei>(size.x), viewportHeight);
    glUniform1f(glGetUniformLocation(program, "uAspect"),
                static_cast<float>(viewportHeight) / static_cast<float>(size.x));

    std::unique_ptr<TexturedModel> model;
    const GLint frameLocation = glGetUniformLocation(program, "uFrame");
    const auto load = [&](const std::filesystem::path& obj, const std::filesystem::path& texture)
    {
        const auto mesh = loadObj(obj);
        const auto frame = modelFrame(mesh);
        model = std::make_unique<TexturedModel>(mesh, texture);
        glUniform4fv(frameLocation, 1, frame.data());
        std::cout << "Loaded " << obj.filename().u8string() << " with " << texture.filename().u8string() << '\n'
                  << "OBJ polygons: " << mesh.polygonCount << '\n'
                  << "Triangles: " << mesh.indices.size() / 3 << '\n' << std::flush;
    };
    load(assets / "toy_plane.obj", assets / "toy_plane.png");

#ifdef _WIN32
    const HWND owner = window.getNativeHandle();
    SetWindowLongPtrW(owner, GWL_STYLE, GetWindowLongPtrW(owner, GWL_STYLE) | WS_CLIPCHILDREN);
    const HWND button = CreateWindowW(L"BUTTON", L"Загрузить OBJ", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                      12, 10, 132, 28, owner, reinterpret_cast<HMENU>(INT_PTR{loadButtonId}),
                                      GetModuleHandleW(nullptr), nullptr);
    bool loadRequested = false;
    if (!button || !SetWindowSubclass(owner, handleLoadButton, loadButtonId,
                                     reinterpret_cast<DWORD_PTR>(&loadRequested)))
        throw std::runtime_error("Cannot create the load button");
    SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
#endif

    window.setFramerateLimit(30);
    bool closing = false;
    while (!closing)
    {
        while (const auto event = window.pollEvent())
        {
            const auto* key = event->getIf<sf::Event::KeyPressed>();
            if (event->is<sf::Event::Closed>() || (key && key->scancode == sf::Keyboard::Scancode::Escape))
            {
                closing = true;
                break;
            }
        }
        if (closing)
            break;

#ifdef _WIN32
        if (std::exchange(loadRequested, false))
        {
            try
            {
                const auto obj = chooseFile(owner, L"Выберите модель OBJ", L"Модели OBJ (*.obj)\0*.obj\0");
                if (!obj.empty())
                {
                    auto texture = obj;
                    texture.replace_extension(L".png");
                    if (!std::filesystem::is_regular_file(texture))
                        texture = chooseFile(owner, L"Выберите текстуру модели",
                                             L"Текстуры (*.png; *.jpg; *.jpeg)\0*.png;*.jpg;*.jpeg\0");
                    if (!texture.empty())
                        load(obj, texture);
                }
            }
            catch (const std::exception& error)
            {
                std::cerr << error.what() << '\n';
                MessageBoxW(owner, L"Не удалось загрузить модель или текстуру. Подробности в консоли.",
                            L"Загрузка OBJ", MB_OK | MB_ICONERROR);
            }
            SetFocus(owner);
        }
#endif

        // Очищаем цвет и глубину, рисуем модель и выводим готовый кадр в окно.
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        model->draw();
        window.display();
    }
#ifdef _WIN32
    RemoveWindowSubclass(owner, handleLoadButton, loadButtonId);
#endif
    glUseProgram(0);
    glDeleteProgram(program);
}
} // namespace

int main(int, char* argv[])
try
{
    const auto assets = assetDirectory(argv[0]);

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

    std::cout << "OpenGL " << glGetString(GL_VERSION) << '\n';
    showModel(window, assets);
    return 0;
}
catch (const std::exception& error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
