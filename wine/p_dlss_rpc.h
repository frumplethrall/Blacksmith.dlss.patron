/*
 * dlss.patron/wine/p_dlss_rpc.h
 * Pure-C23 fixed-width Guest RPC wire contract for "guest.rpc.dlss".
 * Shared strictly between dlss.patron (macOS arm64) and its bundled Windows PE DLLs
 * (_nvngx.dll, sl.interposer.dll). ZERO static inline, ZERO Blacksmith repo internals.
 */
#ifndef P_DLSS_RPC_H
#define P_DLSS_RPC_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P_DLSS_RPC_CAP_NAME "guest.rpc.dlss"

#define P_DLSS_RPC_FEATURE_SR       1u
#define P_DLSS_RPC_FEATURE_RR       2u
#define P_DLSS_RPC_FEATURE_FG       3u
#define P_DLSS_RPC_QUAL_MAX_QUALITY 2u

enum p_dlss_rpc_op {
    P_DLSS_RPC_OP_GET_CAPS     = 1u,
    P_DLSS_RPC_OP_OPT_SETTINGS = 2u,
    P_DLSS_RPC_OP_CREATE_FEAT  = 3u,
    P_DLSS_RPC_OP_RELEASE_FEAT = 4u,
    P_DLSS_RPC_OP_PREPARE_EVAL = 5u,
    P_DLSS_RPC_OP_COUNT        = 6u,
};

typedef struct p_dlss_rpc_caps {
    uint32_t sr_supported;
    uint32_t rr_supported;
    uint32_t fg_supported;
    uint32_t reserved;
} p_dlss_rpc_caps_t;
_Static_assert(sizeof(p_dlss_rpc_caps_t) == 16u, "p_dlss_rpc_caps_t ABI size");

typedef struct p_dlss_rpc_opt_in {
    uint32_t out_w;
    uint32_t out_h;
    uint32_t quality;
    uint32_t reserved;
} p_dlss_rpc_opt_in_t;
_Static_assert(sizeof(p_dlss_rpc_opt_in_t) == 16u, "p_dlss_rpc_opt_in_t ABI size");

typedef struct p_dlss_rpc_opt_out {
    uint32_t render_w;
    uint32_t render_h;
    float    mip_bias;
    uint32_t reserved;
} p_dlss_rpc_opt_out_t;
_Static_assert(sizeof(p_dlss_rpc_opt_out_t) == 16u, "p_dlss_rpc_opt_out_t ABI size");

typedef struct p_dlss_rpc_handle {
    uint32_t handle;
} p_dlss_rpc_handle_t;
_Static_assert(sizeof(p_dlss_rpc_handle_t) == 4u, "p_dlss_rpc_handle_t ABI size");

typedef struct p_dlss_rpc_create {
    uint32_t feature;
    uint32_t render_w;
    uint32_t render_h;
    uint32_t output_w;
    uint32_t output_h;
    uint32_t quality;
    uint32_t flags;
    uint32_t color_mtl_fmt;
    uint32_t output_mtl_fmt;
    uint32_t depth_mtl_fmt;
    uint32_t motion_mtl_fmt;
    uint32_t diffuse_albedo_mtl_fmt;
    uint32_t specular_albedo_mtl_fmt;
    uint32_t normal_mtl_fmt;
    uint32_t roughness_mtl_fmt;
} p_dlss_rpc_create_t;
_Static_assert(sizeof(p_dlss_rpc_create_t) == 60u, "p_dlss_rpc_create_t ABI size");

typedef struct p_dlss_rpc_eval {
    uint32_t feature_handle;
    uint32_t color_slot;
    uint32_t color_gen;
    uint32_t prev_color_slot;
    uint32_t prev_color_gen;
    uint32_t output_slot;
    uint32_t output_gen;
    uint32_t depth_slot;
    uint32_t depth_gen;
    uint32_t motion_slot;
    uint32_t motion_gen;
    uint32_t diffuse_albedo_slot;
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
    uint32_t input_content_w;
    uint32_t input_content_h;
} p_dlss_rpc_eval_t;
_Static_assert(sizeof(p_dlss_rpc_eval_t) == 132u, "p_dlss_rpc_eval_t ABI size");

#ifdef __cplusplus
}
#endif

#endif /* P_DLSS_RPC_H */
