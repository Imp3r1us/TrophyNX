// PC build of the app (Makefile.host) only: compiles stb_image_write once, for platform_host.cpp, which saves each
// frame as a PNG in <root>/out/. The Switch build never includes it.
#ifndef __SWITCH__
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#endif
