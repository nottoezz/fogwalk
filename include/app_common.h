/** app_common.h - Logging, asserts, and debug OpenGL check (include after glad/gl.h for CHECK_GL). */

#ifndef FOGWALK_APP_COMMON_H
#define FOGWALK_APP_COMMON_H

#include <cstdio>
#include <cstdlib>

/* Logging: stderr, no newline added by macro (caller adds \n). */
#define LOG_INFO(...)  do { std::fprintf(stderr, "[INFO] " __VA_ARGS__); } while(0)
#define LOG_WARN(...)  do { std::fprintf(stderr, "[WARN] " __VA_ARGS__); } while(0)
#define LOG_ERR(...)   do { std::fprintf(stderr, "[ERR] "  __VA_ARGS__); } while(0)

/* Assert: print file:line and abort if condition fails. */
#define ASSERT(x) \
  do { \
    if (!(x)) { \
      std::fprintf(stderr, "Assert failed: %s:%d: %s\n", __FILE__, __LINE__, #x); \
      std::abort(); \
    } \
  } while(0)

/* Debug-only OpenGL error check at critical points. Include glad/gl.h before using CHECK_GL. */
#ifdef FOGWALK_DEBUG
  void fogwalk_check_gl(const char* file, int line);
  #define CHECK_GL() fogwalk_check_gl(__FILE__, __LINE__)
#else
  #define CHECK_GL() ((void)0)
#endif

#endif /* FOGWALK_APP_COMMON_H */
