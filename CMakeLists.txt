cmake_minimum_required(VERSION 3.20)
project(fogwalk LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

# -------- Build options (bulletproof base) --------
option(ENABLE_ASAN "Enable AddressSanitizer in Debug" ON)
option(ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer in Debug" ON)
option(ENABLE_WERROR "Treat compiler warnings as errors" OFF)

include(FetchContent)

# -------- GLFW --------
FetchContent_Declare(
  glfw
  GIT_REPOSITORY https://github.com/glfw/glfw.git
  GIT_TAG        3.4
)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(glfw)

# -------- GLM (header-only) --------
FetchContent_Declare(
  glm
  GIT_REPOSITORY https://github.com/g-truc/glm.git
  GIT_TAG        1.0.1
)
FetchContent_MakeAvailable(glm)

# -------- OpenGL (system) --------
find_package(OpenGL REQUIRED)

# -------- GLAD (vendored) --------
# Generated via:
#   python -m glad --out-path external/glad --api gl:core=3.3 c --loader
add_library(glad STATIC
  external/glad/src/gl.c
)
target_include_directories(glad PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/external/glad/include
)

# -------- App --------
add_executable(fogwalk
  src/main.cpp
)

target_include_directories(fogwalk PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(fogwalk PRIVATE
  glfw
  glad
  glm::glm
  OpenGL::GL
)

# Strong warnings (GCC/Clang); optional -Werror
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(fogwalk PRIVATE -Wall -Wextra -Wpedantic)
  if (ENABLE_WERROR)
    target_compile_options(fogwalk PRIVATE -Werror)
  endif()
endif()

# Debug: sanitizers + debug-only OpenGL checks
if (CMAKE_BUILD_TYPE STREQUAL "Debug")
  if (ENABLE_ASAN)
    target_compile_options(fogwalk PRIVATE -fno-omit-frame-pointer -fsanitize=address)
    target_link_options(fogwalk PRIVATE -fsanitize=address)
  endif()
  if (ENABLE_UBSAN)
    target_compile_options(fogwalk PRIVATE -fsanitize=undefined)
    target_link_options(fogwalk PRIVATE -fsanitize=undefined)
  endif()
  target_compile_definitions(fogwalk PRIVATE FOGWALK_DEBUG=1)
endif()
