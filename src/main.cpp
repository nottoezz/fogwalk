#include <glad/gl.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <app_common.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#include <libgen.h>
#include <cstring>

// -----------------------------------------------------------------------------
// Debug-only OpenGL error check (implementation; header declares CHECK_GL)
// -----------------------------------------------------------------------------
#ifdef FOGWALK_DEBUG
void fogwalk_check_gl(const char* file, int line) {
  GLenum err;
  while ((err = glGetError()) != GL_NO_ERROR) {
    const char* msg = "?";
    switch (err) {
      case GL_INVALID_ENUM: msg = "GL_INVALID_ENUM"; break;
      case GL_INVALID_VALUE: msg = "GL_INVALID_VALUE"; break;
      case GL_INVALID_OPERATION: msg = "GL_INVALID_OPERATION"; break;
      case GL_INVALID_FRAMEBUFFER_OPERATION: msg = "GL_INVALID_FRAMEBUFFER_OPERATION"; break;
      case GL_OUT_OF_MEMORY: msg = "GL_OUT_OF_MEMORY"; break;
      default: break;
    }
    LOG_ERR("OpenGL error at %s:%d: %s (0x%x)\n", file, line, msg, err);
    std::abort();
  }
}
#endif

#ifdef FOGWALK_DEBUG
static void APIENTRY fogwalk_gl_debug_callback(GLenum source, GLenum type, GLuint id,
                                                GLenum severity, GLsizei /*length*/,
                                                const GLchar* message, const void* /*userParam*/) {
  (void)id;
  const char* srcStr = "?";
  const char* typeStr = "?";
  switch (source) {
    case GL_DEBUG_SOURCE_API: srcStr = "API"; break;
    case GL_DEBUG_SOURCE_WINDOW_SYSTEM: srcStr = "Window"; break;
    case GL_DEBUG_SOURCE_SHADER_COMPILER: srcStr = "Shader"; break;
    case GL_DEBUG_SOURCE_APPLICATION: srcStr = "App"; break;
    default: break;
  }
  switch (type) {
    case GL_DEBUG_TYPE_ERROR: typeStr = "ERROR"; break;
    case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: typeStr = "Deprecated"; break;
    case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR: typeStr = "UB"; break;
    default: typeStr = "Other"; break;
  }
  if (type == GL_DEBUG_TYPE_ERROR || severity == GL_DEBUG_SEVERITY_HIGH)
    LOG_ERR("[GL %s/%s] %s\n", srcStr, typeStr, message);
  else
    LOG_WARN("[GL %s/%s] %s\n", srcStr, typeStr, message);
}
#endif

// -----------------------------------------------------------------------------
// Input state: current and previous key state per frame; helpers isDown/wasPressed/wasReleased
// Only polls keys we use to avoid GLFW "Invalid key" errors for out-of-range codes.
// -----------------------------------------------------------------------------
struct Input {
  static constexpr int MAX_KEYS = 512;
  bool keys_curr[MAX_KEYS] = {};
  bool keys_prev[MAX_KEYS] = {};

  static constexpr int KEYS_POLLED[] = {
    GLFW_KEY_W, GLFW_KEY_A, GLFW_KEY_S, GLFW_KEY_D,
    GLFW_KEY_ESCAPE, GLFW_KEY_P, GLFW_KEY_LEFT_SHIFT
  };

  void nextFrame(GLFWwindow* win) {
    for (int key : KEYS_POLLED) {
      if (key >= 0 && key < MAX_KEYS) {
        keys_prev[key] = keys_curr[key];
        keys_curr[key] = (glfwGetKey(win, key) == GLFW_PRESS);
      }
    }
  }

  bool isDown(int key) const {
    if (key < 0 || key >= MAX_KEYS) return false;
    return keys_curr[key];
  }
  bool wasPressed(int key) const {
    if (key < 0 || key >= MAX_KEYS) return false;
    return keys_curr[key] && !keys_prev[key];
  }
  bool wasReleased(int key) const {
    if (key < 0 || key >= MAX_KEYS) return false;
    return !keys_curr[key] && keys_prev[key];
  }
};

// -----------------------------------------------------------------------------
// App state (no globals): window size, mouse, camera, pixel toggle, timing
// -----------------------------------------------------------------------------
struct App {
  int winW = 1280, winH = 720;

  bool firstMouse = true;
  double lastX = 0.0, lastY = 0.0;

  float yaw = -90.0f;
  float pitch = 0.0f;
  glm::vec3 camPos   = {0.0f, 1.7f,  5.0f};
  glm::vec3 camFront = {0.0f, 0.0f, -1.0f};
  glm::vec3 camUp    = {0.0f, 1.0f,  0.0f};

  bool usePixelScale = true;  // toggle with P (unchanged behavior)

  float lastTime = 0.0f;
  Input input;
};

// -----------------------------------------------------------------------------
// Callbacks: retrieve App* from window user pointer (no globals)
// -----------------------------------------------------------------------------
static void glfwErrorCallback(int code, const char* desc) {
  LOG_ERR("GLFW error %d: %s\n", code, desc);
}

static void framebufferSizeCallback(GLFWwindow* window, int w, int h) {
  App* app = static_cast<App*>(glfwGetWindowUserPointer(window));
  if (!app) return;
  app->winW = std::max(1, w);
  app->winH = std::max(1, h);
}

static void mouseCallback(GLFWwindow* window, double xpos, double ypos) {
  App* app = static_cast<App*>(glfwGetWindowUserPointer(window));
  if (!app) return;

  if (app->firstMouse) {
    app->lastX = xpos;
    app->lastY = ypos;
    app->firstMouse = false;
  }

  const float sensitivity = 0.10f;
  float xoffset = static_cast<float>(xpos - app->lastX) * sensitivity;
  float yoffset = static_cast<float>(app->lastY - ypos) * sensitivity;

  app->lastX = xpos;
  app->lastY = ypos;

  app->yaw   += xoffset;
  app->pitch += yoffset;
  app->pitch = std::clamp(app->pitch, -89.0f, 89.0f);

  glm::vec3 front;
  front.x = cos(glm::radians(app->yaw)) * cos(glm::radians(app->pitch));
  front.y = sin(glm::radians(app->pitch));
  front.z = sin(glm::radians(app->yaw)) * cos(glm::radians(app->pitch));
  app->camFront = glm::normalize(front);
}

// -----------------------------------------------------------------------------
// Renderer: beginFrame sets viewport + clear (no reliance on globals)
// -----------------------------------------------------------------------------
namespace Renderer {
  void beginFrame(int targetW, int targetH) {
    glViewport(0, 0, targetW, targetH);
    glClearColor(0.35f, 0.35f, 0.40f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  }
}

// -----------------------------------------------------------------------------
// Asset path: resolve base path from argv[0]; assert if assets dir not found
// Option A: exe dir + "../assets" or "assets", else CWD + "assets"
// -----------------------------------------------------------------------------
static std::string resolveAssetsPath(const char* argv0) {
  char exePath[PATH_MAX];
  std::string base;

  if (argv0 && argv0[0] != '\0') {
    if (argv0[0] == '/') {
      std::strncpy(exePath, argv0, sizeof(exePath) - 1);
      exePath[sizeof(exePath) - 1] = '\0';
    } else {
      if (getcwd(exePath, sizeof(exePath)) == nullptr) {
        LOG_ERR("getcwd failed\n");
        return "";
      }
      size_t len = std::strlen(exePath);
      if (len < sizeof(exePath) - 2) {
        exePath[len] = '/';
        exePath[len + 1] = '\0';
        std::strncat(exePath, argv0, sizeof(exePath) - std::strlen(exePath) - 1);
      }
    }
    char* dir = dirname(exePath);
    base = std::string(dir) + "/";
  } else {
    if (getcwd(exePath, sizeof(exePath)) == nullptr) {
      LOG_ERR("getcwd failed\n");
      return "";
    }
    base = std::string(exePath) + "/";
  }

  auto dirExists = [](const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
  };

  std::string candidates[] = { base + "assets", base + "../assets", "assets" };
  for (const auto& p : candidates) {
    if (dirExists(p)) return p;
  }

  char cwd[PATH_MAX];
  if (getcwd(cwd, sizeof(cwd)))
    LOG_WARN("CWD on startup: %s\n", cwd);
  LOG_ERR("Assets directory not found (tried relative to exe and 'assets' in CWD).\n");
  ASSERT(0 && "assets directory not found");
  return "";
}

// -----------------------------------------------------------------------------
// Shader compile/link with LOG_ERR + ASSERT (fatal on failure)
// -----------------------------------------------------------------------------
static GLuint compileShader(GLenum type, const char* src) {
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, nullptr);
  glCompileShader(s);

  GLint ok = 0;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    GLint len = 0;
    glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
    std::string log(static_cast<size_t>(len), '\0');
    glGetShaderInfoLog(s, len, nullptr, log.data());
    LOG_ERR("Shader compile failed: %s\n", log.c_str());
    ASSERT(0);
  }
#ifdef FOGWALK_DEBUG
  CHECK_GL();
#endif
  return s;
}

static GLuint linkProgram(GLuint vs, GLuint fs) {
  GLuint p = glCreateProgram();
  glAttachShader(p, vs);
  glAttachShader(p, fs);
  glLinkProgram(p);

  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) {
    GLint len = 0;
    glGetProgramiv(p, GL_INFO_LOG_LENGTH, &len);
    std::string log(static_cast<size_t>(len), '\0');
    glGetProgramInfoLog(p, len, nullptr, log.data());
    LOG_ERR("Program link failed: %s\n", log.c_str());
    ASSERT(0);
  }
#ifdef FOGWALK_DEBUG
  CHECK_GL();
#endif
  return p;
}

// -----------------------------------------------------------------------------
// Pixel FBO (unchanged behavior; CHECK_GL after FBO setup in Debug)
// -----------------------------------------------------------------------------
struct PixelFBO {
  GLuint fbo = 0;
  GLuint color = 0;
  GLuint depth = 0;
  int w = 0, h = 0;

  void destroy() {
    if (depth) glDeleteRenderbuffers(1, &depth);
    if (color) glDeleteTextures(1, &color);
    if (fbo) glDeleteFramebuffers(1, &fbo);
    fbo = color = depth = 0;
    w = h = 0;
  }

  void ensure(int newW, int newH) {
    if (newW < 1) newW = 1;
    if (newH < 1) newH = 1;
    if (fbo && newW == w && newH == h) return;

    destroy();
    w = newW; h = newH;

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    glGenTextures(1, &color);
    glBindTexture(GL_TEXTURE_2D, color);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);

    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
      LOG_ERR("FBO incomplete!\n");
      ASSERT(0);
    }
#ifdef FOGWALK_DEBUG
    CHECK_GL();
#endif
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }
};

// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------
int main(int argc, char** argv) {
  (void)argc;
  glfwSetErrorCallback(glfwErrorCallback);
  if (!glfwInit()) {
    LOG_ERR("glfwInit failed\n");
    return 1;
  }

  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

  App app;
  GLFWwindow* win = glfwCreateWindow(app.winW, app.winH, "fogwalk", nullptr, nullptr);
  if (!win) {
    LOG_ERR("glfwCreateWindow failed\n");
    glfwTerminate();
    return 1;
  }

  glfwMakeContextCurrent(win);
  glfwSwapInterval(1);

  if (!gladLoadGL(glfwGetProcAddress)) {
    LOG_ERR("Failed to load OpenGL via GLAD\n");
    glfwDestroyWindow(win);
    glfwTerminate();
    return 1;
  }

#ifdef FOGWALK_DEBUG
  if (GLAD_GL_KHR_debug) {
    glDebugMessageCallback(fogwalk_gl_debug_callback, nullptr);
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
  }
#endif

  glfwSetWindowUserPointer(win, &app);
  glfwSetFramebufferSizeCallback(win, framebufferSizeCallback);
  glfwSetCursorPosCallback(win, mouseCallback);
  glfwSetInputMode(win, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

  // Asset path plumbing only; assert if assets dir not found
  std::string assetsBase = resolveAssetsPath(argv ? argv[0] : nullptr);
  (void)assetsBase;

  // --- Scene shader (fog) ---
  const char* vsSrc = R"GLSL(
    #version 330 core
    layout(location=0) in vec3 aPos;
    layout(location=1) in vec3 aCol;

    uniform mat4 uMVP;
    uniform mat4 uModel;

    out vec3 vCol;
    out vec3 vWorldPos;

    void main() {
      vec4 wp = uModel * vec4(aPos, 1.0);
      vWorldPos = wp.xyz;
      vCol = aCol;
      gl_Position = uMVP * vec4(aPos, 1.0);
    }
  )GLSL";

  const char* fsSrc = R"GLSL(
    #version 330 core
    in vec3 vCol;
    in vec3 vWorldPos;

    uniform vec3 uCamPos;

    uniform vec3 uFogColor;
    uniform float uFogDensity;

    out vec4 FragColor;

    float fogExp(float dist, float density) {
      return clamp(exp(-dist * density), 0.0, 1.0);
    }

    void main() {
      float dist = length(vWorldPos - uCamPos);
      float f = fogExp(dist, uFogDensity);
      vec3 col = mix(uFogColor, vCol, f);
      FragColor = vec4(col, 1.0);
    }
  )GLSL";

  GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc);
  GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);
  GLuint prog = linkProgram(vs, fs);
  glDeleteShader(vs);
  glDeleteShader(fs);

  // --- Screen shader (upscale) ---
  const char* quadVS = R"GLSL(
    #version 330 core
    layout(location=0) in vec2 aPos;
    layout(location=1) in vec2 aUV;
    out vec2 vUV;
    void main() {
      vUV = aUV;
      gl_Position = vec4(aPos, 0.0, 1.0);
    }
  )GLSL";

  const char* quadFS = R"GLSL(
    #version 330 core
    in vec2 vUV;
    uniform sampler2D uTex;
    out vec4 FragColor;
    void main() {
      FragColor = texture(uTex, vUV);
    }
  )GLSL";

  GLuint qvs = compileShader(GL_VERTEX_SHADER, quadVS);
  GLuint qfs = compileShader(GL_FRAGMENT_SHADER, quadFS);
  GLuint quadProg = linkProgram(qvs, qfs);
  glDeleteShader(qvs);
  glDeleteShader(qfs);

  // --- Cube geometry (pos + color) ---
  float cube[] = {
    -1,-1, 1,  0.8f,0.8f,0.9f,
     1,-1, 1,  0.8f,0.8f,0.9f,
     1, 1, 1,  0.8f,0.8f,0.9f,
    -1, 1, 1,  0.8f,0.8f,0.9f,
    -1,-1,-1,  0.6f,0.6f,0.7f,
     1,-1,-1,  0.6f,0.6f,0.7f,
     1, 1,-1,  0.6f,0.6f,0.7f,
    -1, 1,-1,  0.6f,0.6f,0.7f,
  };

  unsigned int idx[] = {
    0,1,2, 2,3,0,
    1,5,6, 6,2,1,
    5,4,7, 7,6,5,
    4,0,3, 3,7,4,
    3,2,6, 6,7,3,
    4,5,1, 1,0,4
  };

  GLuint vao = 0, vbo = 0, ebo = 0;
  glGenVertexArrays(1, &vao);
  glGenBuffers(1, &vbo);
  glGenBuffers(1, &ebo);

  glBindVertexArray(vao);
  glBindBuffer(GL_ARRAY_BUFFER, vbo);
  glBufferData(GL_ARRAY_BUFFER, sizeof(cube), cube, GL_STATIC_DRAW);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);

  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6*sizeof(float), (void*)0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6*sizeof(float), (void*)(3*sizeof(float)));
  glBindVertexArray(0);

  // Fullscreen quad
  float quadVerts[] = {
    -1,-1,  0,0,
     1,-1,  1,0,
     1, 1,  1,1,
    -1, 1,  0,1,
  };
  unsigned int quadIdx[] = { 0,1,2, 2,3,0 };

  GLuint qvao = 0, qvbo = 0, qebo = 0;
  glGenVertexArrays(1, &qvao);
  glGenBuffers(1, &qvbo);
  glGenBuffers(1, &qebo);
  glBindVertexArray(qvao);
  glBindBuffer(GL_ARRAY_BUFFER, qvbo);
  glBufferData(GL_ARRAY_BUFFER, sizeof(quadVerts), quadVerts, GL_STATIC_DRAW);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, qebo);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(quadIdx), quadIdx, GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4*sizeof(float), (void*)0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4*sizeof(float), (void*)(2*sizeof(float)));
  glBindVertexArray(0);

  glEnable(GL_DEPTH_TEST);

  PixelFBO pixel;
  app.lastTime = static_cast<float>(glfwGetTime());

  while (!glfwWindowShouldClose(win)) {
    float now = static_cast<float>(glfwGetTime());
    float dt = now - app.lastTime;
    app.lastTime = now;
    // Safety: clamp dt so window drag / breakpoints don't explode movement
    dt = std::min(dt, 0.05f);

    // Input: next frame then use wasPressed for P toggle (unchanged behavior)
    app.input.nextFrame(win);
    if (app.input.isDown(GLFW_KEY_ESCAPE))
      glfwSetWindowShouldClose(win, 1);

    if (app.input.wasPressed(GLFW_KEY_P))
      app.usePixelScale = !app.usePixelScale;

    float speed = app.input.isDown(GLFW_KEY_LEFT_SHIFT) ? 4.5f : 2.5f;
    glm::vec3 forward = glm::normalize(glm::vec3(app.camFront.x, 0.0f, app.camFront.z));
    glm::vec3 right = glm::normalize(glm::cross(forward, app.camUp));

    if (app.input.isDown(GLFW_KEY_W)) app.camPos += forward * speed * dt;
    if (app.input.isDown(GLFW_KEY_S)) app.camPos -= forward * speed * dt;
    if (app.input.isDown(GLFW_KEY_A)) app.camPos -= right   * speed * dt;
    if (app.input.isDown(GLFW_KEY_D)) app.camPos += right   * speed * dt;

    // --- Choose render target (pixel FBO or default); resize correct for both
    int targetW = app.winW, targetH = app.winH;
    if (app.usePixelScale) {
      targetW = std::max(320, app.winW / 3);
      targetH = std::max(180, app.winH / 3);
      pixel.ensure(targetW, targetH);
      glBindFramebuffer(GL_FRAMEBUFFER, pixel.fbo);
    } else {
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    Renderer::beginFrame(targetW, targetH);

    // --- Camera matrices (unchanged)
    glm::mat4 proj = glm::perspective(glm::radians(70.0f), static_cast<float>(targetW) / static_cast<float>(targetH), 0.1f, 100.0f);
    glm::mat4 view = glm::lookAt(app.camPos, app.camPos + app.camFront, app.camUp);

    glm::mat4 model = glm::mat4(1.0f);
    model = glm::translate(model, glm::vec3(0.0f, 1.0f, 0.0f));

    glm::mat4 mvp = proj * view * model;

    glUseProgram(prog);
    glUniformMatrix4fv(glGetUniformLocation(prog, "uMVP"), 1, GL_FALSE, &mvp[0][0]);
    glUniformMatrix4fv(glGetUniformLocation(prog, "uModel"), 1, GL_FALSE, &model[0][0]);
    glUniform3f(glGetUniformLocation(prog, "uCamPos"), app.camPos.x, app.camPos.y, app.camPos.z);
    glUniform3f(glGetUniformLocation(prog, "uFogColor"), 0.35f, 0.35f, 0.40f);
    glUniform1f(glGetUniformLocation(prog, "uFogDensity"), 0.12f);

    glBindVertexArray(vao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(sizeof(idx) / sizeof(idx[0])), GL_UNSIGNED_INT, 0);
    glBindVertexArray(0);
#ifdef FOGWALK_DEBUG
    CHECK_GL();
#endif

    // --- Upscale pass if pixel mode (unchanged)
    if (app.usePixelScale) {
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      glViewport(0, 0, app.winW, app.winH);
      glDisable(GL_DEPTH_TEST);

      glUseProgram(quadProg);
      glActiveTexture(GL_TEXTURE0);
      glBindTexture(GL_TEXTURE_2D, pixel.color);
      glUniform1i(glGetUniformLocation(quadProg, "uTex"), 0);

      glBindVertexArray(qvao);
      glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
      glBindVertexArray(0);

      glEnable(GL_DEPTH_TEST);
#ifdef FOGWALK_DEBUG
      CHECK_GL();
#endif
    }

    glfwSwapBuffers(win);
    glfwPollEvents();
  }

  pixel.destroy();
  glDeleteProgram(prog);
  glDeleteProgram(quadProg);
  glDeleteVertexArrays(1, &vao);
  glDeleteBuffers(1, &vbo);
  glDeleteBuffers(1, &ebo);
  glDeleteVertexArrays(1, &qvao);
  glDeleteBuffers(1, &qvbo);
  glDeleteBuffers(1, &qebo);

  glfwDestroyWindow(win);
  glfwTerminate();
  return 0;
}
