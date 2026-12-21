#pragma once

#include "../dxvk/dxvk_include.h"

#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/wglext.h>

// Newer than some of the glext.h headers mingw ships, values from the
// Khronos registry
#ifndef GL_SR8_EXT
#define GL_SR8_EXT  0x8FBD
#endif

#ifndef GL_SRG8_EXT
#define GL_SRG8_EXT 0x8FBE
#endif

#include "dxgl_gl.h"
