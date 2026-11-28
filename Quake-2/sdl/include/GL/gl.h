/*
** GL header shim for the SDL port (not id code).
** macOS: the legacy GL headers live in the OpenGL framework.
** Linux: use the system <GL/gl.h> (libgl-dev / mesa-common-dev).
*/
#ifdef __APPLE__
#include <OpenGL/gl.h>
#else
#include_next <GL/gl.h>
#endif
