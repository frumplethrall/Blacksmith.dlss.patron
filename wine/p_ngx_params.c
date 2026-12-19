/*
 * dlss.patron/wine/p_ngx_params.c
 * Pure-C23 NGX Parameter Bag + 17-slot MSVC x64 C++ NVSDK_NGX_Parameter vtable.
 *
 * MSVC x64 reverses overloaded virtual method groups in the vtable:
 *   Slots 0..7  (+0x00..+0x38): Set(void*, D3D12*, D3D11*, int, uint, double, float, ull)
 *   Slots 8..15 (+0x40..+0x78): Get(void**, D3D12**, D3D11**, int*, uint*, double*, float*, ull*)
 *   Slot  16    (+0x80):        Reset()
 * ZERO CRT mem/heap/string relocs — routes memory through bs_wine_patron_bridge.
 */
#include "p_ngx_params.h"
#include "bs_wine_patron_bridge.h"

#define P_NGX_MAX_PARAMS 128u

typedef struct p_ngx_kv {
    char     key[64];
    uint32_t kind; /* 0=empty, 1=u64/i64, 2=f64, 3=ptr */
    uint64_t uval;
    double   dval;
    void    *pval;
} p_ngx_kv_t;

struct p_ngx_param_bag {
    const void *const *vtable;
    p_ngx_kv_t         items[P_NGX_MAX_PARAMS];
};

static const void *const kNgxParamVtable[17] = {
    /* 0  (+0x00) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_SetVoidPointer,
    /* 1  (+0x08) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_SetD3d12Resource,
    /* 2  (+0x10) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_SetD3d11Resource,
    /* 3  (+0x18) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_SetI,
    /* 4  (+0x20) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_SetUI,
    /* 5  (+0x28) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_SetD,
    /* 6  (+0x30) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_SetF,
    /* 7  (+0x38) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_SetULL,
    /* 8  (+0x40) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_GetVoidPointer,
    /* 9  (+0x48) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_GetD3d12Resource,
    /* 10 (+0x50) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_GetD3d11Resource,
    /* 11 (+0x58) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_GetI,
    /* 12 (+0x60) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_GetUI,
    /* 13 (+0x68) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_GetD,
    /* 14 (+0x70) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_GetF,
    /* 15 (+0x78) */ (const void *)(uintptr_t)NVSDK_NGX_Parameter_GetULL,
    /* 16 (+0x80) */ (const void *)(uintptr_t)p_ngx_params_reset,
};

static int ngx_streq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static void ngx_strcopy(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0u) return;
    size_t i = 0u;
    if (src) {
        while (src[i] && i + 1u < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static p_ngx_kv_t *ngx_kv_find_or_add(p_ngx_param_bag_t *bag, const char *key, int create) {
    if (!bag || !key) return NULL;
    p_ngx_kv_t *free_slot = NULL;
    for (uint32_t i = 0u; i < P_NGX_MAX_PARAMS; i++) {
        if (bag->items[i].kind != 0u) {
            if (ngx_streq(bag->items[i].key, key)) return &bag->items[i];
        } else if (!free_slot) {
            free_slot = &bag->items[i];
        }
    }
    if (!create || !free_slot) return NULL;
    bs_wine_patron_zero(free_slot, sizeof(*free_slot));
    ngx_strcopy(free_slot->key, sizeof(free_slot->key), key);
    return free_slot;
}

p_ngx_param_bag_t *p_ngx_params_create(void) {
    p_ngx_param_bag_t *bag = (p_ngx_param_bag_t *)bs_wine_patron_calloc(1u, sizeof(*bag));
    if (!bag) return NULL;
    bag->vtable = kNgxParamVtable;
    return bag;
}

void p_ngx_params_destroy(p_ngx_param_bag_t *bag) {
    bs_wine_patron_free(bag);
}

void p_ngx_params_reset(void *p) {
    p_ngx_param_bag_t *bag = (p_ngx_param_bag_t *)p;
    if (!bag) return;
    bs_wine_patron_zero(bag->items, sizeof(bag->items));
}

void NVSDK_NGX_Parameter_SetULL(void *p, const char *name, uint64_t val) {
    p_ngx_kv_t *kv = ngx_kv_find_or_add((p_ngx_param_bag_t *)p, name, 1);
    if (kv) { kv->kind = 1u; kv->uval = val; }
}

void NVSDK_NGX_Parameter_SetF(void *p, const char *name, float val) {
    p_ngx_kv_t *kv = ngx_kv_find_or_add((p_ngx_param_bag_t *)p, name, 1);
    if (kv) { kv->kind = 2u; kv->dval = (double)val; }
}

void NVSDK_NGX_Parameter_SetD(void *p, const char *name, double val) {
    p_ngx_kv_t *kv = ngx_kv_find_or_add((p_ngx_param_bag_t *)p, name, 1);
    if (kv) { kv->kind = 2u; kv->dval = val; }
}

void NVSDK_NGX_Parameter_SetUI(void *p, const char *name, uint32_t val) {
    NVSDK_NGX_Parameter_SetULL(p, name, (uint64_t)val);
}

void NVSDK_NGX_Parameter_SetI(void *p, const char *name, int32_t val) {
    NVSDK_NGX_Parameter_SetULL(p, name, (uint64_t)(int64_t)val);
}

void NVSDK_NGX_Parameter_SetVoidPointer(void *p, const char *name, void *val) {
    p_ngx_kv_t *kv = ngx_kv_find_or_add((p_ngx_param_bag_t *)p, name, 1);
    if (kv) { kv->kind = 3u; kv->pval = val; }
}

void NVSDK_NGX_Parameter_SetD3d11Resource(void *p, const char *name, void *val) {
    NVSDK_NGX_Parameter_SetVoidPointer(p, name, val);
}

void NVSDK_NGX_Parameter_SetD3d12Resource(void *p, const char *name, void *val) {
    NVSDK_NGX_Parameter_SetVoidPointer(p, name, val);
}

NVSDK_NGX_Result NVSDK_NGX_Parameter_GetULL(const void *p, const char *name, uint64_t *out) {
    const p_ngx_kv_t *kv = ngx_kv_find_or_add((p_ngx_param_bag_t *)(uintptr_t)p, name, 0);
    if (!kv || !out) return P_NGX_FAIL_INVALID_PARAM;
    *out = (kv->kind == 2u) ? (uint64_t)kv->dval : kv->uval;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_Parameter_GetUI(const void *p, const char *name, uint32_t *out) {
    uint64_t v = 0ull;
    NVSDK_NGX_Result r = NVSDK_NGX_Parameter_GetULL(p, name, &v);
    if (r == P_NGX_SUCCESS && out) *out = (uint32_t)v;
    return r;
}

NVSDK_NGX_Result NVSDK_NGX_Parameter_GetI(const void *p, const char *name, int32_t *out) {
    uint64_t v = 0ull;
    NVSDK_NGX_Result r = NVSDK_NGX_Parameter_GetULL(p, name, &v);
    if (r == P_NGX_SUCCESS && out) *out = (int32_t)v;
    return r;
}

NVSDK_NGX_Result NVSDK_NGX_Parameter_GetF(const void *p, const char *name, float *out) {
    const p_ngx_kv_t *kv = ngx_kv_find_or_add((p_ngx_param_bag_t *)(uintptr_t)p, name, 0);
    if (!kv || !out) return P_NGX_FAIL_INVALID_PARAM;
    *out = (kv->kind == 2u) ? (float)kv->dval : (float)kv->uval;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_Parameter_GetD(const void *p, const char *name, double *out) {
    const p_ngx_kv_t *kv = ngx_kv_find_or_add((p_ngx_param_bag_t *)(uintptr_t)p, name, 0);
    if (!kv || !out) return P_NGX_FAIL_INVALID_PARAM;
    *out = (kv->kind == 2u) ? kv->dval : (double)kv->uval;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_Parameter_GetVoidPointer(const void *p, const char *name, void **out) {
    const p_ngx_kv_t *kv = ngx_kv_find_or_add((p_ngx_param_bag_t *)(uintptr_t)p, name, 0);
    if (!kv || !out) return P_NGX_FAIL_INVALID_PARAM;
    *out = kv->pval;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_Parameter_GetD3d11Resource(const void *p, const char *name, void **out) {
    return NVSDK_NGX_Parameter_GetVoidPointer(p, name, out);
}

NVSDK_NGX_Result NVSDK_NGX_Parameter_GetD3d12Resource(const void *p, const char *name, void **out) {
    return NVSDK_NGX_Parameter_GetVoidPointer(p, name, out);
}

uint32_t p_ngx_params_get_u32(const void *bag, const char *key, uint32_t def) {
    uint32_t v = def;
    if (NVSDK_NGX_Parameter_GetUI(bag, key, &v) == P_NGX_SUCCESS) return v;
    return def;
}

float p_ngx_params_get_f32(const void *bag, const char *key, float def) {
    float v = def;
    if (NVSDK_NGX_Parameter_GetF(bag, key, &v) == P_NGX_SUCCESS) return v;
    return def;
}

void *p_ngx_params_get_ptr(const void *bag, const char *key) {
    void *ptr = NULL;
    if (NVSDK_NGX_Parameter_GetVoidPointer(bag, key, &ptr) == P_NGX_SUCCESS) return ptr;
    return NULL;
}
