// Asgard OS shim: no AHardwareBuffers on Linux; allocation fails, so the GL interop (vka_gl.c) stays off
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct AHardwareBuffer AHardwareBuffer;
typedef struct AHardwareBuffer_Desc { uint32_t width, height, layers, format; uint64_t usage; uint32_t stride, rfu0; uint64_t rfu1; } AHardwareBuffer_Desc;
enum { AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM = 1 };
enum { AHARDWAREBUFFER_USAGE_CPU_READ_RARELY = 2ULL, AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE = 1ULL << 8, AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT = 1ULL << 9 };
int AHardwareBuffer_allocate(const AHardwareBuffer_Desc *desc, AHardwareBuffer **out);
void AHardwareBuffer_acquire(AHardwareBuffer *b);
void AHardwareBuffer_release(AHardwareBuffer *b);
void AHardwareBuffer_describe(const AHardwareBuffer *b, AHardwareBuffer_Desc *out);
#ifdef __cplusplus
}
#endif
