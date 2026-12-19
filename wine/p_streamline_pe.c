/*
 * dlss.patron/wine/p_streamline_pe.c
 * Thin Windows PE (ARM64EC / x64) Clean-Room MIT Streamline Interposer (sl.interposer.dll).
 * Bridges into dlss.patron via Blacksmith SDK bs_wine_patron_bridge ("guest.rpc.dlss").
 * ZERO CRT mem/heap relocs.
 */
#include "bs_wine_patron_bridge.h"
#include "p_dlss_rpc.h"

#include <stdint.h>

#define SL_RESULT_OK                0
#define SL_RESULT_ERROR_UNSUPPORTED 1

#define SL_FEAT_DLSS    0u
#define SL_FEAT_DLSS_G  1000u
#define SL_FEAT_DLSS_RR 1004u

static bs_wine_patron_client_t g_client;
static int32_t                 g_sl_inited = 0;

static int sl_ensure_bound(void) {
    return (bs_wine_patron_bind(&g_client, P_DLSS_RPC_CAP_NAME) == BS_WPB_OK) ? 1 : 0;
}

int32_t slInit(const void *pref, uint64_t sdkVersion) {
    (void)pref; (void)sdkVersion;
    if (!sl_ensure_bound()) return SL_RESULT_ERROR_UNSUPPORTED;
    __atomic_store_n(&g_sl_inited, 1, __ATOMIC_RELEASE);
    return SL_RESULT_OK;
}

int32_t slShutdown(void) {
    __atomic_store_n(&g_sl_inited, 0, __ATOMIC_RELEASE);
    return SL_RESULT_OK;
}

int32_t slIsFeatureSupported(uint32_t feature, const void *adapterInfo) {
    (void)adapterInfo;
    (void)__atomic_load_n(&g_sl_inited, __ATOMIC_ACQUIRE);
    if (!sl_ensure_bound()) return SL_RESULT_ERROR_UNSUPPORTED;
    p_dlss_rpc_caps_t caps = { 0u, 0u, 0u, 0u };
    uint32_t out_len = 0u;
    if (bs_wine_patron_call(&g_client, P_DLSS_RPC_OP_GET_CAPS, NULL, 0u,
                            &caps, (uint32_t)sizeof(caps), &out_len, 0u) != BS_WPB_OK ||
        out_len < (uint32_t)sizeof(caps)) {
        return SL_RESULT_ERROR_UNSUPPORTED;
    }
    if (feature == SL_FEAT_DLSS)    return caps.sr_supported ? SL_RESULT_OK : SL_RESULT_ERROR_UNSUPPORTED;
    if (feature == SL_FEAT_DLSS_RR) return caps.rr_supported ? SL_RESULT_OK : SL_RESULT_ERROR_UNSUPPORTED;
    if (feature == SL_FEAT_DLSS_G)  return caps.fg_supported ? SL_RESULT_OK : SL_RESULT_ERROR_UNSUPPORTED;
    return SL_RESULT_ERROR_UNSUPPORTED;
}

int32_t slIsFeatureLoaded(uint32_t feature, uint8_t *outLoaded) {
    int32_t sup = slIsFeatureSupported(feature, NULL);
    if (outLoaded) *outLoaded = (sup == SL_RESULT_OK) ? 1u : 0u;
    return SL_RESULT_OK;
}

int32_t slSetFeatureLoaded(uint32_t feature, uint8_t loaded) {
    (void)feature; (void)loaded;
    return SL_RESULT_OK;
}

int32_t slSetVulkanInfo(const void *vkInfo) { (void)vkInfo; return SL_RESULT_OK; }

int32_t slSetConstants(const void *values, const void *frame, const void *viewport) {
    (void)values; (void)frame; (void)viewport;
    return SL_RESULT_OK;
}

int32_t slSetTag(const void *viewport, const void *tags, uint32_t numTags, void *cmdBuf) {
    (void)viewport; (void)tags; (void)numTags; (void)cmdBuf;
    return SL_RESULT_OK;
}

int32_t slAllocateResources(void *cmdBuf, uint32_t feature, const void *viewport) {
    (void)cmdBuf; (void)feature; (void)viewport;
    return SL_RESULT_OK;
}

int32_t slFreeResources(uint32_t feature, const void *viewport) {
    (void)feature; (void)viewport;
    return SL_RESULT_OK;
}

int32_t slEvaluateFeature(uint32_t feature, const void *frame, const void *const *inputs,
                          uint32_t numInputs, void *cmdBuf) {
    (void)feature; (void)frame; (void)inputs; (void)numInputs; (void)cmdBuf;
    return SL_RESULT_OK;
}

int32_t slGetFeatureFunction(uint32_t feature, const char *funcName, void **outFunc) {
    (void)feature; (void)funcName;
    if (outFunc) *outFunc = NULL;
    return SL_RESULT_ERROR_UNSUPPORTED;
}

int32_t slGetNativeInterface(void *proxyInterface, void **baseInterface) {
    if (baseInterface) *baseInterface = proxyInterface;
    return SL_RESULT_OK;
}

int32_t slUpgradeInterface(void **baseInterface) {
    (void)baseInterface;
    return SL_RESULT_OK;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        bs_wine_patron_init(&g_client);
        return TRUE;
    }
    if (reason == DLL_PROCESS_DETACH) {
        bs_wine_patron_shutdown(&g_client, reserved != NULL ? 1 : 0);
    }
    return TRUE;
}
