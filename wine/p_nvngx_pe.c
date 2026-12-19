/*
 * dlss.patron/wine/p_nvngx_pe.c
 * Thin Windows PE (ARM64EC / x64) Clean-Room NVIDIA NGX / DLSS shim
 * (_nvngx.dll, aliased to nvngx.dll / nvngx_dlss.dll / nvngx_dlssg.dll / nvngx_dlssd.dll).
 *
 * Bridges into dlss.patron via Blacksmith SDK bs_wine_patron_bridge ("guest.rpc.dlss")
 * and splices MetalFX commands via vulkan-1.dll interop. ZERO <vulkan/vulkan.h>,
 * ZERO CRT mem/heap relocs, ZERO proprietary NVIDIA SDK files.
 */
#include "bs_wine_patron_bridge.h"
#include "bs_abi_gpu_wire.h"
#include "p_dlss_rpc.h"
#include "p_ngx_params.h"

#include <stdint.h>

#define P_NGX_FEAT_SUPERSAMPLING    1u
#define P_NGX_FEAT_FRAMEGENERATION 11u
#define P_NGX_FEAT_RAYRECON        13u

typedef void    *ngx_vk_handle_t;
typedef uint64_t ngx_vk_nd_handle_t;

typedef struct ngx_vk_subresource_range {
    uint32_t aspectMask;
    uint32_t baseMipLevel;
    uint32_t levelCount;
    uint32_t baseArrayLayer;
    uint32_t layerCount;
} ngx_vk_subresource_range_t;
_Static_assert(sizeof(ngx_vk_subresource_range_t) == 20u, "VkImageSubresourceRange ABI size");

typedef struct ngx_vk_extension_properties {
    char     extensionName[256];
    uint32_t specVersion;
} ngx_vk_extension_properties_t;
_Static_assert(sizeof(ngx_vk_extension_properties_t) == 260u, "VkExtensionProperties ABI size");

typedef struct NVSDK_NGX_Handle {
    uint32_t Id;
} NVSDK_NGX_Handle;

typedef struct NVSDK_NGX_ImageViewInfo_VK {
    ngx_vk_nd_handle_t         ImageView;
    ngx_vk_nd_handle_t         Image;
    ngx_vk_subresource_range_t SubresourceRange;
    uint32_t                   Format;
    uint32_t                   Width;
    uint32_t                   Height;
} NVSDK_NGX_ImageViewInfo_VK;

typedef struct NVSDK_NGX_Resource_VK {
    union { NVSDK_NGX_ImageViewInfo_VK ImageViewInfo; } Resource;
    uint32_t Type;
    uint8_t  ReadWrite;
} NVSDK_NGX_Resource_VK;

typedef struct NVSDK_NGX_FeatureRequirement {
    uint32_t FeatureSupported;
    uint32_t MinHWArchitecture;
    char     MinOSVersion[255];
} NVSDK_NGX_FeatureRequirement;

static const char *const kNgxRequiredDevExts[3] = {
    "VK_NVX_binary_import",
    "VK_NVX_image_view_handle",
    "VK_KHR_push_descriptor",
};

static const ngx_vk_extension_properties_t kNgxRequiredDevExtProps[3] = {
    { "VK_NVX_binary_import",     1u },
    { "VK_NVX_image_view_handle", 2u },
    { "VK_KHR_push_descriptor",   1u },
};

static bs_wine_patron_client_t g_client;

static int ngx_ensure_bound(int need_vk) {
    if (bs_wine_patron_bind(&g_client, P_DLSS_RPC_CAP_NAME) != BS_WPB_OK) return 0;
    if (need_vk && (!g_client.p_vk_resolve_image || !g_client.p_vk_record_fx)) {
        if (bs_wine_patron_bind_vk_interop(&g_client) != BS_WPB_OK) return 0;
    }
    return 1;
}

static void ngx_resolve_res(const void *p, const char *k, uint32_t *out_slot, uint32_t *out_gen) {
    if (out_slot) *out_slot = 0u;
    if (out_gen)  *out_gen  = 0u;
    void *ptr = p_ngx_params_get_ptr(p, k);
    if (!ptr) return;
    const NVSDK_NGX_Resource_VK *r = (const NVSDK_NGX_Resource_VK *)ptr;
    uint64_t h = r->Resource.ImageViewInfo.ImageView
                     ? r->Resource.ImageViewInfo.ImageView
                     : r->Resource.ImageViewInfo.Image;
    if (h && g_client.p_vk_resolve_image) {
        g_client.p_vk_resolve_image(h, out_slot, out_gen);
    }
}

static NVSDK_NGX_Result ngx_dlss_optimal_settings_cb(void *params) {
    if (!params || !ngx_ensure_bound(0)) return P_NGX_FAIL_INVALID_PARAM;
    uint32_t target_w = p_ngx_params_get_u32(params, "Width", 0u);
    uint32_t target_h = p_ngx_params_get_u32(params, "Height", 0u);
    if (target_w == 0u || target_h == 0u) return P_NGX_FAIL_INVALID_PARAM;
    uint32_t qual = p_ngx_params_get_u32(params, "PerfQualityValue", P_DLSS_RPC_QUAL_MAX_QUALITY);

    p_dlss_rpc_opt_in_t req = { target_w, target_h, qual, 0u };
    p_dlss_rpc_opt_out_t rep = { 0u, 0u, 0.0f, 0u };
    uint32_t out_len = 0u;
    if (bs_wine_patron_call(&g_client, P_DLSS_RPC_OP_OPT_SETTINGS, &req, (uint32_t)sizeof(req),
                            &rep, (uint32_t)sizeof(rep), &out_len, 0u) != BS_WPB_OK ||
        out_len < (uint32_t)sizeof(rep) || rep.render_w == 0u || rep.render_h == 0u) {
        return P_NGX_FAIL_UNSUPPORTED;
    }

    uint32_t min_w = target_w / 2u;
    uint32_t min_h = target_h / 2u;
    if (min_w < 32u) min_w = (target_w < 32u) ? target_w : 32u;
    if (min_h < 32u) min_h = (target_h < 32u) ? target_h : 32u;
    if (min_w > rep.render_w) min_w = rep.render_w;
    if (min_h > rep.render_h) min_h = rep.render_h;

    NVSDK_NGX_Parameter_SetUI(params, "OutWidth",                           rep.render_w);
    NVSDK_NGX_Parameter_SetUI(params, "OutHeight",                          rep.render_h);
    NVSDK_NGX_Parameter_SetF(params,  "Sharpness",                          0.0f);
    NVSDK_NGX_Parameter_SetUI(params, "DLSS.Get.Dynamic.Max.Render.Width",  target_w);
    NVSDK_NGX_Parameter_SetUI(params, "DLSS.Get.Dynamic.Max.Render.Height", target_h);
    NVSDK_NGX_Parameter_SetUI(params, "DLSS.Get.Dynamic.Min.Render.Width",  min_w);
    NVSDK_NGX_Parameter_SetUI(params, "DLSS.Get.Dynamic.Min.Render.Height", min_h);
    return P_NGX_SUCCESS;
}

static NVSDK_NGX_Result ngx_dlss_get_stats_cb(void *params) {
    if (!params) return P_NGX_FAIL_INVALID_PARAM;
    NVSDK_NGX_Parameter_SetULL(params, "SizeInBytes", 0ull);
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_RequiredExtensions(unsigned int *outExtCount,
                                                     const char ***outExts) {
    if (outExtCount) *outExtCount = 3u;
    if (outExts)     *outExts     = (const char **)(uintptr_t)kNgxRequiredDevExts;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(
    const void *discInfo, uint32_t *outCount, ngx_vk_extension_properties_t **outProps) {
    (void)discInfo;
    if (outCount) *outCount = 0u;
    if (outProps) *outProps = NULL;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(
    ngx_vk_handle_t inst, ngx_vk_handle_t phys, const void *discInfo,
    uint32_t *outCount, ngx_vk_extension_properties_t **outProps) {
    (void)inst; (void)phys; (void)discInfo;
    if (outCount) *outCount = 3u;
    if (outProps) *outProps = (ngx_vk_extension_properties_t *)(uintptr_t)kNgxRequiredDevExtProps;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_Init(uint64_t appId, const wchar_t *dataPath,
                                       ngx_vk_handle_t inst, ngx_vk_handle_t phys,
                                       ngx_vk_handle_t dev, void *gipa, void *gdpa,
                                       void *featureInfo, uint32_t sdkVer) {
    (void)appId; (void)dataPath; (void)inst; (void)phys; (void)dev;
    (void)gipa; (void)gdpa; (void)featureInfo; (void)sdkVer;
    return ngx_ensure_bound(1) ? P_NGX_SUCCESS : P_NGX_FAIL_UNSUPPORTED;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_Init_Ext(uint64_t appId, const wchar_t *dataPath,
                                           ngx_vk_handle_t inst, ngx_vk_handle_t phys,
                                           ngx_vk_handle_t dev, uint32_t sdkVer,
                                           void *featureInfo) {
    return NVSDK_NGX_VULKAN_Init(appId, dataPath, inst, phys, dev, NULL, NULL, featureInfo, sdkVer);
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_Init_Ext2(uint64_t appId, const wchar_t *dataPath,
                                            ngx_vk_handle_t inst, ngx_vk_handle_t phys,
                                            ngx_vk_handle_t dev, void *gipa, void *gdpa,
                                            uint32_t sdkVer, void *featureInfo) {
    return NVSDK_NGX_VULKAN_Init(appId, dataPath, inst, phys, dev, gipa, gdpa, featureInfo, sdkVer);
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_Init_with_ProjectID(const char *projId, uint32_t engineType,
                                                      const char *engineVer,
                                                      const wchar_t *dataPath,
                                                      ngx_vk_handle_t inst, ngx_vk_handle_t phys,
                                                      ngx_vk_handle_t dev, void *gipa, void *gdpa,
                                                      void *featureInfo, uint32_t sdkVer) {
    (void)projId; (void)engineType; (void)engineVer;
    return NVSDK_NGX_VULKAN_Init(0ull, dataPath, inst, phys, dev, gipa, gdpa, featureInfo, sdkVer);
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_Init_ProjectID(const char *projId, uint32_t engineType,
                                                 const char *engineVer, const wchar_t *dataPath,
                                                 ngx_vk_handle_t inst, ngx_vk_handle_t phys,
                                                 ngx_vk_handle_t dev, uint32_t sdkVer,
                                                 void *featureInfo) {
    return NVSDK_NGX_VULKAN_Init_with_ProjectID(projId, engineType, engineVer, dataPath,
                                                inst, phys, dev, NULL, NULL, featureInfo, sdkVer);
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_Init_ProjectID_Ext(const char *projId, uint32_t engineType,
                                                     const char *engineVer,
                                                     const wchar_t *dataPath,
                                                     ngx_vk_handle_t inst, ngx_vk_handle_t phys,
                                                     ngx_vk_handle_t dev, void *gipa, void *gdpa,
                                                     uint32_t sdkVer, void *featureInfo) {
    return NVSDK_NGX_VULKAN_Init_with_ProjectID(projId, engineType, engineVer, dataPath,
                                                inst, phys, dev, gipa, gdpa, featureInfo, sdkVer);
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_Shutdown(void) { return P_NGX_SUCCESS; }
NVSDK_NGX_Result NVSDK_NGX_VULKAN_Shutdown1(ngx_vk_handle_t dev) { (void)dev; return P_NGX_SUCCESS; }

NVSDK_NGX_Result NVSDK_NGX_UpdateFeature(const void *appId, uint32_t featId) {
    (void)appId; (void)featId;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_AllocateParameters(void **ppOutParams) {
    if (!ppOutParams) return P_NGX_FAIL_INVALID_PARAM;
    p_ngx_param_bag_t *bag = p_ngx_params_create();
    if (!bag) return P_NGX_FAIL_UNSUPPORTED;
    *ppOutParams = bag;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_DestroyParameters(void *pParams) {
    p_ngx_params_destroy((p_ngx_param_bag_t *)pParams);
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_GetCapabilityParameters(void **ppOutParams) {
    if (!ngx_ensure_bound(0) || !ppOutParams) return P_NGX_FAIL_INVALID_PARAM;
    if (NVSDK_NGX_VULKAN_AllocateParameters(ppOutParams) != P_NGX_SUCCESS) {
        return P_NGX_FAIL_UNSUPPORTED;
    }
    p_dlss_rpc_caps_t caps = { 0u, 0u, 0u, 0u };
    uint32_t out_len = 0u;
    (void)bs_wine_patron_call(&g_client, P_DLSS_RPC_OP_GET_CAPS, NULL, 0u,
                              &caps, (uint32_t)sizeof(caps), &out_len, 0u);

    void *p = *ppOutParams;
    NVSDK_NGX_Parameter_SetUI(p, "SuperSampling.Available",            caps.sr_supported);
    NVSDK_NGX_Parameter_SetUI(p, "SuperSampling.FeatureInitResult",
                              caps.sr_supported ? P_NGX_SUCCESS : P_NGX_FAIL_UNSUPPORTED);
    NVSDK_NGX_Parameter_SetUI(p, "SuperSampling.NeedsUpdatedDriver",   0u);
    NVSDK_NGX_Parameter_SetUI(p, "SuperSampling.MinDriverVersionMajor", 0u);
    NVSDK_NGX_Parameter_SetUI(p, "SuperSampling.MinDriverVersionMinor", 0u);
    NVSDK_NGX_Parameter_SetUI(p, "SuperSamplingDenoising.Available",   caps.rr_supported);
    NVSDK_NGX_Parameter_SetUI(p, "FrameGeneration.Available",          caps.fg_supported);
    NVSDK_NGX_Parameter_SetVoidPointer(p, "DLSSOptimalSettingsCallback",
                                       (void *)(uintptr_t)ngx_dlss_optimal_settings_cb);
    NVSDK_NGX_Parameter_SetVoidPointer(p, "NGX_DLSS_GET_STATS",
                                       (void *)(uintptr_t)ngx_dlss_get_stats_cb);
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_GetParameters(void **ppOutParams) {
    return NVSDK_NGX_VULKAN_GetCapabilityParameters(ppOutParams);
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_GetFeatureRequirements(ngx_vk_handle_t inst,
                                                         ngx_vk_handle_t phys,
                                                         const void *discInfo,
                                                         NVSDK_NGX_FeatureRequirement *outReq) {
    (void)inst; (void)phys; (void)discInfo;
    if (!outReq) return P_NGX_FAIL_INVALID_PARAM;
    bs_wine_patron_zero(outReq, sizeof(*outReq));
    outReq->FeatureSupported  = 0u;
    outReq->MinHWArchitecture = 0u;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_GetScratchBufferSize(uint32_t featId, const void *params,
                                                       size_t *outBytes) {
    (void)featId; (void)params;
    if (outBytes) *outBytes = 0u;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_CreateFeature(ngx_vk_handle_t cmdBuf, uint32_t featId,
                                                void *params, NVSDK_NGX_Handle **ppOutHandle) {
    (void)cmdBuf;
    if (!ngx_ensure_bound(1) || !params || !ppOutHandle) return P_NGX_FAIL_INVALID_PARAM;
    p_dlss_rpc_create_t cd;
    bs_wine_patron_zero(&cd, sizeof(cd));
    if (featId == P_NGX_FEAT_RAYRECON)             cd.feature = P_DLSS_RPC_FEATURE_RR;
    else if (featId == P_NGX_FEAT_FRAMEGENERATION) cd.feature = P_DLSS_RPC_FEATURE_FG;
    else                                           cd.feature = P_DLSS_RPC_FEATURE_SR;
    cd.render_w = p_ngx_params_get_u32(params, "Width", 0u);
    cd.render_h = p_ngx_params_get_u32(params, "Height", 0u);
    cd.output_w = p_ngx_params_get_u32(params, "OutWidth", cd.render_w);
    cd.output_h = p_ngx_params_get_u32(params, "OutHeight", cd.render_h);
    cd.quality  = p_ngx_params_get_u32(params, "PerfQualityValue", P_DLSS_RPC_QUAL_MAX_QUALITY);
    cd.flags    = p_ngx_params_get_u32(params, "DLSS.Feature.Create.Flags", 0u);

    p_dlss_rpc_handle_t out_h = { 0u };
    uint32_t out_len = 0u;
    if (bs_wine_patron_call(&g_client, P_DLSS_RPC_OP_CREATE_FEAT, &cd, (uint32_t)sizeof(cd),
                            &out_h, (uint32_t)sizeof(out_h), &out_len, 0u) != BS_WPB_OK ||
        out_len < (uint32_t)sizeof(out_h) || out_h.handle == 0u) {
        return P_NGX_FAIL_UNSUPPORTED;
    }
    NVSDK_NGX_Handle *h = (NVSDK_NGX_Handle *)bs_wine_patron_calloc(1u, sizeof(*h));
    if (!h) {
        (void)bs_wine_patron_call(&g_client, P_DLSS_RPC_OP_RELEASE_FEAT,
                                  &out_h, (uint32_t)sizeof(out_h), NULL, 0u, NULL, 0u);
        return P_NGX_FAIL_UNSUPPORTED;
    }
    h->Id        = out_h.handle;
    *ppOutHandle = h;
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_CreateFeature1(ngx_vk_handle_t dev, ngx_vk_handle_t cmdBuf,
                                                 uint32_t featId, void *params,
                                                 NVSDK_NGX_Handle **ppOutHandle) {
    (void)dev;
    return NVSDK_NGX_VULKAN_CreateFeature(cmdBuf, featId, params, ppOutHandle);
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_ReleaseFeature(NVSDK_NGX_Handle *h) {
    if (!h) return P_NGX_FAIL_INVALID_PARAM;
    if (h->Id && ngx_ensure_bound(0)) {
        p_dlss_rpc_handle_t in_h = { h->Id };
        (void)bs_wine_patron_call(&g_client, P_DLSS_RPC_OP_RELEASE_FEAT,
                                  &in_h, (uint32_t)sizeof(in_h), NULL, 0u, NULL, 0u);
    }
    bs_wine_patron_free(h);
    return P_NGX_SUCCESS;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_EvaluateFeature(ngx_vk_handle_t cmdBuf,
                                                  const NVSDK_NGX_Handle *h,
                                                  const void *params, void *progressCb) {
    (void)progressCb;
    if (!ngx_ensure_bound(1) || !cmdBuf || !h || !h->Id || !params) {
        return P_NGX_FAIL_INVALID_PARAM;
    }

    p_dlss_rpc_eval_t ev;
    bs_wine_patron_zero(&ev, sizeof(ev));
    ev.feature_handle = h->Id;
    ngx_resolve_res(params, "Color",          &ev.color_slot,           &ev.color_gen);
    ngx_resolve_res(params, "Output",         &ev.output_slot,          &ev.output_gen);
    ngx_resolve_res(params, "Depth",          &ev.depth_slot,           &ev.depth_gen);
    ngx_resolve_res(params, "MotionVectors",  &ev.motion_slot,          &ev.motion_gen);
    ngx_resolve_res(params, "DiffuseAlbedo",  &ev.diffuse_albedo_slot,  &ev.diffuse_albedo_gen);
    ngx_resolve_res(params, "SpecularAlbedo", &ev.specular_albedo_slot, &ev.specular_albedo_gen);
    ngx_resolve_res(params, "Normals",        &ev.normal_slot,          &ev.normal_gen);
    ngx_resolve_res(params, "Roughness",      &ev.roughness_slot,       &ev.roughness_gen);
    ngx_resolve_res(params, "PrevColor",      &ev.prev_color_slot,      &ev.prev_color_gen);
    ev.jitter_x        = p_ngx_params_get_f32(params, "Jitter.Offset.X", 0.0f);
    ev.jitter_y        = p_ngx_params_get_f32(params, "Jitter.Offset.Y", 0.0f);
    ev.mv_scale_x      = p_ngx_params_get_f32(params, "MV.Scale.X", 1.0f);
    ev.mv_scale_y      = p_ngx_params_get_f32(params, "MV.Scale.Y", 1.0f);
    ev.pre_exposure    = p_ngx_params_get_f32(params, "DLSS.Pre.Exposure",
                                              p_ngx_params_get_f32(params, "DLSS.Exposure.Scale", 1.0f));
    ev.reset           = p_ngx_params_get_u32(params, "Reset", 0u);
    ev.sharpness       = p_ngx_params_get_f32(params, "Sharpness", 0.0f);
    ev.input_content_w = p_ngx_params_get_u32(params, "DLSS.Render.Subrect.Dimensions.Width", 0u);
    ev.input_content_h = p_ngx_params_get_u32(params, "DLSS.Render.Subrect.Dimensions.Height", 0u);

    bs_core_fx_encode_t fxp;
    bs_wine_patron_zero(&fxp, sizeof(fxp));
    uint32_t out_len = 0u;
    if (bs_wine_patron_call(&g_client, P_DLSS_RPC_OP_PREPARE_EVAL, &ev, (uint32_t)sizeof(ev),
                            &fxp, (uint32_t)sizeof(fxp), &out_len, 0u) != BS_WPB_OK ||
        out_len < (uint32_t)sizeof(fxp)) {
        return P_NGX_FAIL_INVALID_PARAM;
    }
    return (g_client.p_vk_record_fx(cmdBuf, &fxp) == 0) ? P_NGX_SUCCESS : P_NGX_FAIL_UNSUPPORTED;
}

NVSDK_NGX_Result NVSDK_NGX_VULKAN_EvaluateFeature_C(ngx_vk_handle_t cmdBuf,
                                                    const NVSDK_NGX_Handle *h,
                                                    const void *params, void *progressCb) {
    return NVSDK_NGX_VULKAN_EvaluateFeature(cmdBuf, h, params, progressCb);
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
