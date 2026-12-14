#include <stb/stb_image_resize2.h>

// stb packs pairs of floats through stbir_uint64 pointers. Odd coefficient
// counts leave some pairs only float-aligned. Describe those accesses to the
// compiler without changing the types in stb's public declarations.
#if defined(__GNUC__) || defined(__clang__)
using CoefficientPair = stbir_uint64 __attribute__((aligned(alignof(float)), may_alias));
#define stbir_uint64 CoefficientPair
#endif

#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include <stb/stb_image_resize2.h>
