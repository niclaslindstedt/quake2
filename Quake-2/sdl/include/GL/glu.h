/*
** GLU header shim for the SDL port (not id code).
** ref_gl/gl_local.h includes <GL/glu.h>, but no GLU function is used (the
** gluBuild2DMipmaps/gluScaleImage calls in gl_image.c are #if 0), so Linux
** does not need the GLU development package.
*/
#ifdef __APPLE__
#include <OpenGL/glu.h>
#else
#include <GL/gl.h>
#endif
