/*
 * dlss.patron/wine/p_ngx_params.h
 * Pure-C23 Clean-Room NVIDIA NGX Parameter Bags + MSVC x64 C++ NVSDK_NGX_Parameter vtable.
 * ZERO Vulkan, Forge, Metal, or CRT heap dependencies. ZERO static inline functions.
 */
#ifndef P_NGX_PARAMS_H
#define P_NGX_PARAMS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P_NGX_SUCCESS            0x00000001u
#define P_NGX_FAIL_UNSUPPORTED   0xBAD00002u
#define P_NGX_FAIL_INVALID_PARAM 0xBAD00005u

typedef uint32_t NVSDK_NGX_Result;
typedef struct p_ngx_param_bag p_ngx_param_bag_t;

p_ngx_param_bag_t *p_ngx_params_create(void);
void               p_ngx_params_destroy(p_ngx_param_bag_t *bag);
void               p_ngx_params_reset(void *bag);

uint32_t           p_ngx_params_get_u32(const void *bag, const char *key, uint32_t def);
float              p_ngx_params_get_f32(const void *bag, const char *key, float def);
void              *p_ngx_params_get_ptr(const void *bag, const char *key);

void NVSDK_NGX_Parameter_SetULL(void *p, const char *name, uint64_t val);
void NVSDK_NGX_Parameter_SetF(void *p, const char *name, float val);
void NVSDK_NGX_Parameter_SetD(void *p, const char *name, double val);
void NVSDK_NGX_Parameter_SetUI(void *p, const char *name, uint32_t val);
void NVSDK_NGX_Parameter_SetI(void *p, const char *name, int32_t val);
void NVSDK_NGX_Parameter_SetD3d11Resource(void *p, const char *name, void *val);
void NVSDK_NGX_Parameter_SetD3d12Resource(void *p, const char *name, void *val);
void NVSDK_NGX_Parameter_SetVoidPointer(void *p, const char *name, void *val);

NVSDK_NGX_Result NVSDK_NGX_Parameter_GetULL(const void *p, const char *name, uint64_t *out);
NVSDK_NGX_Result NVSDK_NGX_Parameter_GetF(const void *p, const char *name, float *out);
NVSDK_NGX_Result NVSDK_NGX_Parameter_GetD(const void *p, const char *name, double *out);
NVSDK_NGX_Result NVSDK_NGX_Parameter_GetUI(const void *p, const char *name, uint32_t *out);
NVSDK_NGX_Result NVSDK_NGX_Parameter_GetI(const void *p, const char *name, int32_t *out);
NVSDK_NGX_Result NVSDK_NGX_Parameter_GetD3d11Resource(const void *p, const char *name, void **out);
NVSDK_NGX_Result NVSDK_NGX_Parameter_GetD3d12Resource(const void *p, const char *name, void **out);
NVSDK_NGX_Result NVSDK_NGX_Parameter_GetVoidPointer(const void *p, const char *name, void **out);

#ifdef __cplusplus
}
#endif

#endif /* P_NGX_PARAMS_H */
