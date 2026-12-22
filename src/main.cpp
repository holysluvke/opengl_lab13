#include "textured_model.hpp"

#include <SFML/System/Clock.hpp>
#include <SFML/Window.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#endif

namespace
{
using Mat4 = std::array<float, 16>;
using Vec3 = std::array<float, 3>;

constexpr float pi = 3.14159265358979323846f;

// Итоговый шейдер использует одну и ту же геометрию для всех экземпляров.
constexpr char vertexSource[] = R"glsl(
#version 330 core
layout (location = 0) in vec3 position;
layout (location = 1) in vec2 uv;
uniform mat4 uProjection;
uniform mat4 uView;
uniform mat4 uModel;
out vec2 textureUv;

void main()
{
    gl_Position = uProjection * uView * uModel * vec4(position, 1.0);
    textureUv = uv;
}
)glsl";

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

// Отдельный простой шейдер рисует тонкие направляющие орбит без текстуры.
constexpr char orbitVertexSource[] = R"glsl(
#version 330 core
layout (location = 0) in vec3 position;
uniform mat4 uProjection;
uniform mat4 uView;

void main()
{
    gl_Position = uProjection * uView * vec4(position, 1.0);
}
)glsl";

constexpr char orbitFragmentSource[] = R"glsl(
#version 330 core
uniform vec4 uColor;
out vec4 fragmentColor;

void main()
{
    fragmentColor = uColor;
}
)glsl";

GLuint compileShader(GLenum type, const char* source, const char* label)
{
    const GLuint shader = glCreateShader(type);
    if (shader == 0)
        throw std::runtime_error(std::string("Cannot create ") + label + " shader");

    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE)
    {
        char log[2048]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        glDeleteShader(shader);
        throw std::runtime_error(std::string("Cannot compile ") + label + " shader: " + log);
    }
    return shader;
}

GLuint createProgram(const char* vertex, const char* fragment, const char* label)
{
    const GLuint program = glCreateProgram();
    if (program == 0)
        throw std::runtime_error(std::string("Cannot create ") + label + " program");

    GLuint vertexShader = 0;
    GLuint fragmentShader = 0;
    try
    {
        vertexShader = compileShader(GL_VERTEX_SHADER, vertex, label);
        fragmentShader = compileShader(GL_FRAGMENT_SHADER, fragment, label);
    }
    catch (...)
    {
        if (vertexShader != 0)
            glDeleteShader(vertexShader);
        if (fragmentShader != 0)
            glDeleteShader(fragmentShader);
        glDeleteProgram(program);
        throw;
    }

    glAttachShader(program, vertexShader);
    glAttachShader(program, fragmentShader);
    glLinkProgram(program);
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        char log[2048]{};
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        glDeleteProgram(program);
        throw std::runtime_error(std::string("Cannot link ") + label + " program: " + log);
    }
    return program;
}

Mat4 identityMatrix()
{
    Mat4 result{};
    result[0] = result[5] = result[10] = result[15] = 1.0f;
    return result;
}

// Матрицы хранятся в формате column-major, который ожидает OpenGL.
Mat4 multiply(const Mat4& left, const Mat4& right)
{
    Mat4 result{};
    for (std::size_t column = 0; column < 4; ++column)
        for (std::size_t row = 0; row < 4; ++row)
            for (std::size_t k = 0; k < 4; ++k)
                result[column * 4 + row] += left[k * 4 + row] * right[column * 4 + k];
    return result;
}

Mat4 translationMatrix(float x, float y, float z)
{
    Mat4 result = identityMatrix();
    result[12] = x;
    result[13] = y;
    result[14] = z;
    return result;
}

Mat4 scaleMatrix(float scale)
{
    Mat4 result{};
    result[0] = result[5] = result[10] = scale;
    result[15] = 1.0f;
    return result;
}

Mat4 rotationYMatrix(float angle)
{
    Mat4 result = identityMatrix();
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    result[0] = cosine;
    result[2] = -sine;
    result[8] = sine;
    result[10] = cosine;
    return result;
}

Mat4 perspectiveMatrix(float verticalFov, float aspect, float nearPlane, float farPlane)
{
    const float f = 1.0f / std::tan(verticalFov * 0.5f);
    Mat4 result{};
    result[0] = f / aspect;
    result[5] = f;
    result[10] = (farPlane + nearPlane) / (nearPlane - farPlane);
    result[11] = -1.0f;
    result[14] = (2.0f * farPlane * nearPlane) / (nearPlane - farPlane);
    return result;
}

float dot(const Vec3& a, const Vec3& b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vec3 subtract(const Vec3& a, const Vec3& b)
{
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

Vec3 cross(const Vec3& a, const Vec3& b)
{
    return {a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0]};
}

Vec3 normalized(const Vec3& value)
{
    const float length = std::sqrt(dot(value, value));
    if (length <= 0.0f || !std::isfinite(length))
        throw std::runtime_error("Invalid camera direction");
    return {value[0] / length, value[1] / length, value[2] / length};
}

Mat4 lookAtMatrix(const Vec3& eye, const Vec3& target, const Vec3& worldUp)
{
    const Vec3 forward = normalized(subtract(target, eye));
    const Vec3 side = normalized(cross(forward, worldUp));
    const Vec3 up = cross(side, forward);

    Mat4 result = identityMatrix();
    result[0] = side[0];
    result[4] = side[1];
    result[8] = side[2];
    result[12] = -dot(side, eye);
    result[1] = up[0];
    result[5] = up[1];
    result[9] = up[2];
    result[13] = -dot(up, eye);
    result[2] = -forward[0];
    result[6] = -forward[1];
    result[10] = -forward[2];
    result[14] = dot(forward, eye);
    return result;
}

void uploadMatrix(GLint location, const Mat4& matrix)
{
    glUniformMatrix4fv(location, 1, GL_FALSE, matrix.data());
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

    // Центрируем исходную геометрию и приводим её радиус к единичному масштабу.
    std::array<float, 4> frame{};
    for (std::size_t axis = 0; axis < low.size(); ++axis)
        frame[axis] = 0.5f * low[axis] + 0.5f * high[axis];
    const float radius = std::hypot(high[0] - frame[0], high[1] - frame[1], high[2] - frame[2]);
    if (radius <= 0.0f || !std::isfinite(radius))
        throw std::runtime_error("Model dimensions are out of range");
    frame[3] = 0.95f / radius;
    if (!std::isfinite(frame[3]))
        throw std::runtime_error("Model dimensions are out of range");
    return frame;
}

struct Body
{
    float size;
    float orbitRadius;
    float initialOrbitAngle;
    float orbitSpeed;
    float initialSpinAngle;
    float spinSpeed;
};

// Центральный экземпляр и пять спутников имеют независимые параметры движения.
constexpr std::array<Body, 6> bodies{{
    {1.55f,  0.0f, 0.00f,  0.00f, 0.00f,  0.52f},
    {0.48f,  3.25f, 0.35f, 0.92f, 0.20f,  1.75f},
    {0.38f,  4.95f, 1.82f, 0.63f, 0.85f, -1.32f},
    {0.43f,  6.75f, 3.08f, 0.47f, 1.70f,  1.08f},
    {0.31f,  8.65f, 4.42f, 0.36f, 2.45f, -1.63f},
    {0.36f, 10.55f, 5.61f, 0.28f, 3.05f,  1.41f}
}};

class OrbitRenderer
{
public:
    OrbitRenderer()
    {
        program_ = createProgram(orbitVertexSource, orbitFragmentSource, "orbit");
        projectionLocation_ = glGetUniformLocation(program_, "uProjection");
        viewLocation_ = glGetUniformLocation(program_, "uView");
        colorLocation_ = glGetUniformLocation(program_, "uColor");

        constexpr GLsizei segments = 160;
        std::vector<float> vertices;
        vertices.reserve((bodies.size() - 1) * static_cast<std::size_t>(segments) * 3);
        for (std::size_t bodyIndex = 1; bodyIndex < bodies.size(); ++bodyIndex)
        {
            const GLint first = static_cast<GLint>(vertices.size() / 3);
            const float radius = bodies[bodyIndex].orbitRadius;
            for (GLsizei segment = 0; segment < segments; ++segment)
            {
                const float angle = 2.0f * pi * static_cast<float>(segment) / static_cast<float>(segments);
                vertices.push_back(std::cos(angle) * radius);
                vertices.push_back(-0.08f);
                vertices.push_back(std::sin(angle) * radius);
            }
            rings_.push_back({first, segments});
        }

        glGenVertexArrays(1, &vao_);
        glGenBuffers(1, &buffer_);
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, buffer_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(float)),
                     vertices.data(), GL_STATIC_DRAW);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
        glEnableVertexAttribArray(0);
        glBindVertexArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }

    ~OrbitRenderer()
    {
        glDeleteBuffers(1, &buffer_);
        glDeleteVertexArrays(1, &vao_);
        glDeleteProgram(program_);
    }

    OrbitRenderer(const OrbitRenderer&) = delete;
    OrbitRenderer& operator=(const OrbitRenderer&) = delete;

    void draw(const Mat4& projection, const Mat4& view) const
    {
        glUseProgram(program_);
        uploadMatrix(projectionLocation_, projection);
        uploadMatrix(viewLocation_, view);
        glUniform4f(colorLocation_, 0.24f, 0.37f, 0.52f, 1.0f);
        glBindVertexArray(vao_);
        glLineWidth(1.4f);
        for (const auto& ring : rings_)
            glDrawArrays(GL_LINE_LOOP, ring.first, ring.count);
        glBindVertexArray(0);
    }

private:
    struct Ring
    {
        GLint first;
        GLsizei count;
    };

    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint buffer_ = 0;
    GLint projectionLocation_ = -1;
    GLint viewLocation_ = -1;
    GLint colorLocation_ = -1;
    std::vector<Ring> rings_;
};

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

void showScene(sf::Window& window, const std::filesystem::path& assets)
{
    const GLuint program = createProgram(vertexSource, fragmentSource, "scene");
    glUseProgram(program);

    const GLint textureLocation = glGetUniformLocation(program, "uTexture");
    const GLint projectionLocation = glGetUniformLocation(program, "uProjection");
    const GLint viewLocation = glGetUniformLocation(program, "uView");
    const GLint modelLocation = glGetUniformLocation(program, "uModel");
    glUniform1i(textureLocation, 0);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);
    glClearColor(0.025f, 0.045f, 0.085f, 1.0f);

    // Камера остаётся в одной точке на протяжении всей демонстрации.
    const Mat4 view = lookAtMatrix({0.0f, 18.0f, 27.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
#ifdef _WIN32
    constexpr int toolbarHeight = 48;
#else
    constexpr int toolbarHeight = 0;
#endif
    Mat4 projection = identityMatrix();
    const auto updateViewport = [&](unsigned int width, unsigned int height)
    {
        const GLsizei viewportWidth = static_cast<GLsizei>(std::max(1u, width));
        const unsigned int reservedHeight = static_cast<unsigned int>(toolbarHeight);
        const unsigned int availableHeight = height > reservedHeight ? height - reservedHeight : 1u;
        const GLsizei viewportHeight = static_cast<GLsizei>(std::max(1u, availableHeight));
        glViewport(0, 0, viewportWidth, viewportHeight);
        const float aspect = static_cast<float>(viewportWidth) / static_cast<float>(viewportHeight);
        projection = perspectiveMatrix(48.0f * pi / 180.0f, aspect, 0.1f, 120.0f);
        glUseProgram(program);
        uploadMatrix(projectionLocation, projection);
    };
    const auto initialSize = window.getSize();
    updateViewport(initialSize.x, initialSize.y);
    uploadMatrix(viewLocation, view);

    std::unique_ptr<TexturedModel> model;
    std::array<float, 4> frame{};
    unsigned int modelLoadCount = 0;
    const auto load = [&](const std::filesystem::path& obj, const std::filesystem::path& texture)
    {
        const auto mesh = loadObj(obj);
        const auto newFrame = modelFrame(mesh);
        auto newModel = std::make_unique<TexturedModel>(mesh, texture);
        model = std::move(newModel);
        frame = newFrame;
        ++modelLoadCount;
        std::cout << "Loaded " << obj.filename().u8string() << " with " << texture.filename().u8string() << '\n'
                  << "OBJ polygons: " << mesh.polygonCount << '\n'
                  << "Triangles: " << mesh.indices.size() / 3 << '\n'
                  << "Active TexturedModel uploads: 1; shared by " << bodies.size() << " instances"
                  << (modelLoadCount == 1 ? " (created once at startup)" : " (shared model replaced)")
                  << '\n' << std::flush;
    };

    // Один набор VAO/VBO/EBO и одна текстура используются всеми шестью телами.
    load(assets / "toy_plane.obj", assets / "toy_plane.png");
    OrbitRenderer orbitRenderer;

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

    sf::Clock animationClock;
    window.setFramerateLimit(60);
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
            if (const auto* resized = event->getIf<sf::Event::Resized>())
                updateViewport(resized->size.x, resized->size.y);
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

        const float elapsed = animationClock.getElapsedTime().asSeconds();
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        // Сначала показываем орбиты, затем экземпляры поверх них.
        orbitRenderer.draw(projection, view);
        glUseProgram(program);
        for (const Body& body : bodies)
        {
            const float orbitAngle = body.initialOrbitAngle + elapsed * body.orbitSpeed;
            const float x = std::cos(orbitAngle) * body.orbitRadius;
            const float z = std::sin(orbitAngle) * body.orbitRadius;
            const float spinAngle = body.initialSpinAngle + elapsed * body.spinSpeed;

            const Mat4 modelMatrix = multiply(
                translationMatrix(x, 0.0f, z),
                multiply(rotationYMatrix(spinAngle),
                         multiply(scaleMatrix(body.size * frame[3]),
                                  translationMatrix(-frame[0], -frame[1], -frame[2]))));
            // Перед каждым draw() загружаем собственную матрицу текущего экземпляра.
            uploadMatrix(modelLocation, modelMatrix);
            model->draw();
        }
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
    sf::Window window(sf::VideoMode({1000, 750}), "Lab 13 | Orbits and textured instances | Esc to close",
                      sf::Style::Titlebar | sf::Style::Close, sf::State::Windowed, settings);
    if (!window.isOpen() || !window.setActive())
        throw std::runtime_error("Cannot activate the OpenGL window");

    // GLEW загружает функции OpenGL после активации контекста окна.
    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK || !GLEW_VERSION_3_3 || window.getSettings().depthBits == 0)
        throw std::runtime_error("OpenGL 3.3 and a depth buffer are required");

    std::cout << "OpenGL " << glGetString(GL_VERSION) << '\n';
    showScene(window, assets);
    return 0;
}
catch (const std::exception& error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
