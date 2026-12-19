/*
 * Blacksmith/patrons/patron_dlss/include/p_dlss_contract.h
 * Sealed Pure-C23 API for Optional Patron "dlss.v1" (NVIDIA NGX / DLSS & Streamline).
 *
 * Clean-room pure-C23 translation layer backed by forge_polish + forge_frame (Anvil -> Core Lane 5):
 *   - DLSS Super Resolution / DLAA  -> MetalFX Temporal Scaler
 *   - DLSS Ray Reconstruction (RR)  -> MetalFX Temporal Denoised Scaler (full G-buffer)
 *   - DLSS Frame Generation (FG)    -> Apple M5 MetalFX Frame Interpolator
 *
 * ZERO proprietary NVIDIA SDK files, ZERO Metal/ObjC/Vulkan/Win32 headers.
 * ZERO static inline functions. ZERO mutable globals (Rule 6).
 * Exports strictly ONE patron getter: p_dlss_get_contract_v1().
 */
#ifndef P_DLSS_CONTRACT_H
#define P_DLSS_CONTRACT_H

#include "bs_abi_gpu_wire.h"
#include "bs_forge_services_contract.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct bs_core_cmd_enc;
struct bs_anvil_polish_fx_ids;

#define P_DLSS_PATRON_ID    70u
#define P_DLSS_SERVICE_NAME "dlss.v1"

#define P_DLSS_FEATURE_SR             1u /* Super Resolution / DLAA */
#define P_DLSS_FEATURE_RR             2u /* Ray Reconstruction (Denoised SR) */
#define P_DLSS_FEATURE_FG             3u /* Frame Generation (M5 Frame Interp) */

#define P_DLSS_QUAL_MAX_PERF          0u /* Performance 2.0x */
#define P_DLSS_QUAL_BALANCED          1u /* Balanced 1.7x */
#define P_DLSS_QUAL_MAX_QUALITY       2u /* Quality 1.5x */
#define P_DLSS_QUAL_ULTRA_PERF        3u /* Ultra Performance 3.0x */
#define P_DLSS_QUAL_ULTRA_QUALITY     4u /* Ultra Quality 1.3x */
#define P_DLSS_QUAL_DLAA              5u /* Native AA 1.0x */

#define P_DLSS_FLAG_IS_HDR            (1u << 0)
#define P_DLSS_FLAG_MV_LOW_RES        (1u << 1)
#define P_DLSS_FLAG_MV_JITTERED       (1u << 2)
#define P_DLSS_FLAG_DEPTH_INVERTED    (1u << 3)
#define P_DLSS_FLAG_AUTO_EXPOSURE     (1u << 4)
#define P_DLSS_FLAG_ALPHA_UPSCALING   (1u << 5)

typedef struct p_dlss_create_desc {
    uint32_t feature;                  /* P_DLSS_FEATURE_* */
    uint32_t render_w;
    uint32_t render_h;
    uint32_t output_w;
    uint32_t output_h;
    uint32_t quality;                  /* P_DLSS_QUAL_* */
    uint32_t flags;                    /* P_DLSS_FLAG_* */
    uint32_t color_mtl_fmt;
    uint32_t output_mtl_fmt;
    uint32_t depth_mtl_fmt;
    uint32_t motion_mtl_fmt;
    uint32_t diffuse_albedo_mtl_fmt;   /* For P_DLSS_FEATURE_RR */
    uint32_t specular_albedo_mtl_fmt;  /* For P_DLSS_FEATURE_RR */
    uint32_t normal_mtl_fmt;           /* For P_DLSS_FEATURE_RR */
    uint32_t roughness_mtl_fmt;        /* For P_DLSS_FEATURE_RR */
} p_dlss_create_desc_t;

typedef struct p_dlss_eval_desc {
    uint32_t feature_handle;
    uint32_t color_slot;
    uint32_t color_gen;
    uint32_t prev_color_slot;          /* For P_DLSS_FEATURE_FG */
    uint32_t prev_color_gen;
    uint32_t output_slot;
    uint32_t output_gen;
    uint32_t depth_slot;
    uint32_t depth_gen;
    uint32_t motion_slot;
    uint32_t motion_gen;
    uint32_t diffuse_albedo_slot;      /* For P_DLSS_FEATURE_RR */
    uint32_t diffuse_albedo_gen;
    uint32_t specular_albedo_slot;
    uint32_t specular_albedo_gen;
    uint32_t normal_slot;
    uint32_t normal_gen;
    uint32_t roughness_slot;
    uint32_t roughness_gen;
    float    jitter_x;
    float    jitter_y;
    float    mv_scale_x;
    float    mv_scale_y;
    float    pre_exposure;
    float    delta_time;
    float    near_plane;
    float    far_plane;
    float    fov_rad;
    float    aspect_ratio;
    uint32_t reset;
    float    sharpness;
    uint32_t input_content_w;          /* Optional dynamic-res subrect width (0 = full color texture) */
    uint32_t input_content_h;          /* Optional dynamic-res subrect height (0 = full color texture) */
} p_dlss_eval_desc_t;

typedef struct p_dlss_service_v1 {
    uint32_t size;
    uint32_t abi_version;
    void    *ctx;

    int  (*get_caps)(void *ctx, uint32_t *out_sr, uint32_t *out_rr, uint32_t *out_fg);
    int  (*get_optimal_settings)(void *ctx, uint32_t out_w, uint32_t out_h, uint32_t quality,
                                 uint32_t *out_render_w, uint32_t *out_render_h, float *out_mip_bias);
    int  (*create_feature)(void *ctx, const p_dlss_create_desc_t *desc, uint32_t *out_handle);
    void (*release_feature)(void *ctx, uint32_t handle);
    int  (*prepare_eval)(void *ctx, const p_dlss_eval_desc_t *eval,
                         bs_core_fx_encode_t *out_fx_params);
    int  (*execute_direct)(void *ctx, struct bs_core_cmd_enc *enc_or_null,
                           const struct bs_anvil_polish_fx_ids *tex_ids,
                           const p_dlss_eval_desc_t *eval);
} p_dlss_service_v1_t;

const bs_forge_services_contract_v1_t *p_dlss_get_contract_v1(void);

#ifdef __cplusplus
}
#endif

#endif /* P_DLSS_CONTRACT_H */
