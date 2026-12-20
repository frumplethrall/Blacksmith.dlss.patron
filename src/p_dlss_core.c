/*
 * Blacksmith/patrons/patron_dlss/src/p_dlss_core.c
 * Sealed Pure-C23 Optional Patron "dlss.v1" (NVIDIA NGX / DLSS & Streamline).
 *
 * Encapsulation: ZERO proprietary NVIDIA SDK files, ZERO Metal/MetalFX/ObjC/Vulkan/Win32 headers.
 * Calls Forge doorways ONLY: "forge.polish.v1" (lifecycle, caps, math, normalize)
 * and "forge.frame.v1" (Anvil emit_polish_fx for direct execution [A1]).
 * Rule 6: ZERO mutable globals.
 */
#include "p_dlss_contract.h"
#include "bs_abi_guest_rpc.h"
#include "bs_forge_runtime_contract.h"
#include "bs_bellows_lock.h"
#include "bs_bellows_mem_ops.h"
#include "bs_forge_display_contract.h"
#include "bs_forge_frame_contract.h"
#include "bs_forge_polish_contract.h"
#include "bs_forge_resource_contract.h"
#include "bs_forge_sync_contract.h"
#include "bs_forge_temper_contract.h"
#include "bs_nibbler.h"
#include "p_dlss_rpc.h"
#include "p_dlss_selftest.h"

#include <string.h>

#define DLSS_TAG_SR_RR   1u
#define DLSS_TAG_FG      2u
#define P_DLSS_MAX_CTXS 16u

typedef struct dlss_ctx_slot {
    uint8_t               in_use;
    uint32_t              tag;
    bs_fx_id              fx_id;
    bs_core_polish_norm_t norm;
} dlss_ctx_slot_t;

typedef struct dlss_patron_ctx {
    bs_forge_services_v1_t                svc;
    const bs_forge_polish_service_v1_t   *polish;
    const bs_forge_frame_service_v1_t    *frame;
    const bs_forge_resource_service_v1_t *res;
    const bs_forge_display_service_v1_t  *disp;
    const bs_forge_sync_service_v1_t     *sync;
    const bs_forge_temper_service_v1_t   *temper;
    bs_nibbler_t                         *nib;
    bs_lock_t                             lock;
    dlss_ctx_slot_t                       ctxs[P_DLSS_MAX_CTXS];
    p_dlss_service_v1_t                   service;
    bs_guest_rpc_service_v1_t             rpc_service;
    p_dlss_selftest_t                     selftest;
} dlss_patron_ctx_t;

static void dlss_set_cas(const dlss_patron_ctx_t *s, uint32_t enable, float sharpness) {
    if (!s || !s->polish || !s->polish->vt || !s->polish->vt->pfx_set_owner_cas) return;
    (void)s->polish->vt->pfx_set_owner_cas(s->polish->polish, P_DLSS_PATRON_ID, enable, sharpness);
}

static uint32_t dlss_map_quality(uint32_t q) {
    switch (q) {
        case P_DLSS_QUAL_MAX_PERF:      return BS_POLISH_QUAL_PERFORMANCE;
        case P_DLSS_QUAL_BALANCED:      return BS_POLISH_QUAL_BALANCED;
        case P_DLSS_QUAL_MAX_QUALITY:   return BS_POLISH_QUAL_QUALITY;
        case P_DLSS_QUAL_ULTRA_PERF:    return BS_POLISH_QUAL_ULTRA_PERFORMANCE;
        case P_DLSS_QUAL_ULTRA_QUALITY: return BS_POLISH_QUAL_ULTRA_QUALITY;
        case P_DLSS_QUAL_DLAA:          return BS_POLISH_QUAL_NATIVE_AA;
        default:                         return BS_POLISH_QUAL_QUALITY;
    }
}

static uint32_t dlss_map_flags(uint32_t df) {
    uint32_t uf = 0u;
    if (df & P_DLSS_FLAG_IS_HDR)         uf |= BS_POLISH_FLAG_HDR;
    if (df & P_DLSS_FLAG_DEPTH_INVERTED) uf |= BS_POLISH_FLAG_DEPTH_REVERSED;
    if (df & P_DLSS_FLAG_AUTO_EXPOSURE)  uf |= BS_POLISH_FLAG_AUTO_EXPOSURE;
    return uf;
}

static int dlss_get_caps(void *ctx, uint32_t *out_sr, uint32_t *out_rr, uint32_t *out_fg) {
    dlss_patron_ctx_t *s = (dlss_patron_ctx_t *)ctx;
    if (!s || !s->polish) return BS_FORGE_ERR_INVALID;
    uint32_t cf = s->polish->vt->fx_get_caps(s->polish->polish);
    if (out_sr) *out_sr = (cf & BS_CORE_CAP_METALFX_TEMPORAL) ? 1u : 0u;
    if (out_rr) *out_rr = (cf & BS_CORE_CAP_METALFX_TEMPORAL) ? 1u : 0u;
    if (out_fg) *out_fg = (cf & BS_CORE_CAP_METALFX_FRAME_INTERP) ? 1u : 0u;
    return BS_FORGE_OK;
}

static int dlss_get_optimal_settings(void *ctx, uint32_t out_w, uint32_t out_h, uint32_t quality,
                                     uint32_t *out_rw, uint32_t *out_rh, float *out_mip_bias) {
    dlss_patron_ctx_t *s = (dlss_patron_ctx_t *)ctx;
    if (!s || !s->polish) return BS_FORGE_ERR_INVALID;
    uint32_t rw = 0u, rh = 0u;
    if (s->polish->vt->calc_render_size(out_w, out_h, dlss_map_quality(quality), &rw, &rh) != BS_CORE_OK) {
        return BS_FORGE_ERR_INVALID;
    }
    if (out_rw)       *out_rw       = rw;
    if (out_rh)       *out_rh       = rh;
    if (out_mip_bias) *out_mip_bias = s->polish->vt->mip_bias(rw, out_w);
    return BS_FORGE_OK;
}

static int dlss_create_feature(void *ctx, const p_dlss_create_desc_t *desc, uint32_t *out_handle) {
    dlss_patron_ctx_t *s = (dlss_patron_ctx_t *)ctx;
    if (!s || !s->polish || !desc || !out_handle || desc->output_w == 0u || desc->output_h == 0u) {
        return BS_FORGE_ERR_INVALID;
    }
    if (s->temper && s->temper->vt && s->temper->vt->validate_tex_dims &&
        !s->temper->vt->validate_tex_dims(s->temper->temper, BS_TEMPER_TEX_DIM_2D,
                                          desc->output_w, desc->output_h, 1u)) {
        if (s->nib) bs_nibbler_fault(s->nib, "patron.dlss", BS_NIB_LEVEL_ERROR, "temper_dim_oob",
                                     "dlss_create_feature", desc->output_w, desc->output_h, 0u, NULL, 0u);
        return BS_FORGE_ERR_INVALID;
    }
    *out_handle = 0u;

    uint32_t rw = desc->render_w, rh = desc->render_h;
    if (rw == 0u || rh == 0u) {
        if (desc->feature == P_DLSS_FEATURE_FG) {
            rw = desc->output_w; rh = desc->output_h;
        } else {
            (void)s->polish->vt->calc_render_size(desc->output_w, desc->output_h,
                                                  dlss_map_quality(desc->quality), &rw, &rh);
        }
    }

    uint32_t pf = dlss_map_flags(desc->flags);
    bs_core_fx_desc_t fxd;
    (void)bs_mem_zero(NULL, &fxd, sizeof(fxd));
    if (desc->feature == P_DLSS_FEATURE_RR)      fxd.kind = BS_CORE_FX_TEMPORAL_DENOISED;
    else if (desc->feature == P_DLSS_FEATURE_FG) fxd.kind = BS_CORE_FX_FRAME_INTERP;
    else                                          fxd.kind = BS_CORE_FX_TEMPORAL;

    fxd.input_w                = rw;
    fxd.input_h                = rh;
    fxd.output_w               = desc->output_w;
    fxd.output_h               = desc->output_h;
    fxd.color_format           = desc->color_mtl_fmt;
    fxd.output_format          = desc->output_mtl_fmt;
    fxd.depth_format           = desc->depth_mtl_fmt;
    fxd.motion_format          = desc->motion_mtl_fmt;
    fxd.diffuse_albedo_format  = desc->diffuse_albedo_mtl_fmt;
    fxd.specular_albedo_format = desc->specular_albedo_mtl_fmt;
    fxd.normal_format          = desc->normal_mtl_fmt;
    fxd.roughness_format       = desc->roughness_mtl_fmt;
    fxd.color_processing_mode  = (pf & BS_POLISH_FLAG_HDR) ? 2u : 0u;
    fxd.auto_exposure          = (pf & BS_POLISH_FLAG_AUTO_EXPOSURE) ? 1u : 0u;
    fxd.sync_init              = 1u;

    bs_lock_lock(&s->lock);
    uint32_t idx = P_DLSS_MAX_CTXS;
    for (uint32_t i = 0u; i < P_DLSS_MAX_CTXS; i++) {
        if (!s->ctxs[i].in_use) { idx = i; break; }
    }
    if (idx >= P_DLSS_MAX_CTXS) {
        bs_lock_unlock(&s->lock);
        return BS_FORGE_ERR_FULL;
    }
    bs_fx_id fid = s->polish->vt->fx_create(s->polish->polish, &fxd);
    if (!BS_FX_ID_IS_VALID(fid)) {
        bs_lock_unlock(&s->lock);
        if (s->nib) bs_nibbler_fault(s->nib, "patron.dlss", BS_NIB_LEVEL_ERROR, "fx_create_failed",
                                     "dlss_create_feature", fxd.output_w, fxd.output_h, 0u, NULL, desc->feature);
        return BS_FORGE_ERR_INVALID;
    }
    s->ctxs[idx].in_use        = 1u;
    s->ctxs[idx].tag           = (desc->feature == P_DLSS_FEATURE_FG) ? DLSS_TAG_FG : DLSS_TAG_SR_RR;
    s->ctxs[idx].fx_id         = fid;
    s->ctxs[idx].norm.input_w  = fxd.input_w;
    s->ctxs[idx].norm.input_h  = fxd.input_h;
    s->ctxs[idx].norm.output_w = fxd.output_w;
    s->ctxs[idx].norm.output_h = fxd.output_h;
    s->ctxs[idx].norm.flags    = pf;
    s->ctxs[idx].norm.reserved = 0u;
    *out_handle                = idx + 1u;
    bs_lock_unlock(&s->lock);
    return BS_FORGE_OK;
}

static void dlss_release_feature(void *ctx, uint32_t h) {
    dlss_patron_ctx_t *s = (dlss_patron_ctx_t *)ctx;
    if (!s || !s->polish || h == 0u || h > P_DLSS_MAX_CTXS) return;
    bs_fx_id fid = { 0ull };
    uint32_t sr_left = 0u;
    bs_lock_lock(&s->lock);
    dlss_ctx_slot_t *c = &s->ctxs[h - 1u];
    if (c->in_use) {
        fid = c->fx_id;
        (void)bs_mem_zero(NULL, c, sizeof(*c));
    }
    for (uint32_t i = 0u; i < P_DLSS_MAX_CTXS; i++) {
        if (s->ctxs[i].in_use && s->ctxs[i].tag == DLSS_TAG_SR_RR) sr_left++;
    }
    bs_lock_unlock(&s->lock);
    if (BS_FX_ID_IS_VALID(fid)) {
        s->polish->vt->fx_destroy(s->polish->polish, fid, 0ull);
    }
    if (sr_left == 0u) dlss_set_cas(s, 0u, 0.0f);
}

static int dlss_prepare_eval(void *ctx, const p_dlss_eval_desc_t *ev,
                             bs_core_fx_encode_t *out_fx_params) {
    dlss_patron_ctx_t *s = (dlss_patron_ctx_t *)ctx;
    if (!s || !s->polish || !ev || !out_fx_params ||
        ev->feature_handle == 0u || ev->feature_handle > P_DLSS_MAX_CTXS) {
        return BS_FORGE_ERR_INVALID;
    }
    bs_lock_lock(&s->lock);
    dlss_ctx_slot_t snap = s->ctxs[ev->feature_handle - 1u];
    bs_lock_unlock(&s->lock);
    if (!snap.in_use || !BS_FX_ID_IS_VALID(snap.fx_id)) return BS_FORGE_ERR_INVALID;

    if (snap.tag == DLSS_TAG_SR_RR) {
        dlss_set_cas(s, (ev->sharpness > 0.0f) ? 1u : 0u, ev->sharpness);
    }

    (void)bs_mem_zero(NULL, out_fx_params, sizeof(*out_fx_params));
    out_fx_params->fx_slot              = BS_POLISH_FX_ID_TAG | (uint32_t)(snap.fx_id.raw & 0xFFFFFFFFull);
    out_fx_params->fx_gen               = (uint32_t)(snap.fx_id.raw >> 32);
    out_fx_params->color_slot           = ev->color_slot;
    out_fx_params->color_gen            = ev->color_gen;
    out_fx_params->prev_color_slot      = ev->prev_color_slot;
    out_fx_params->prev_color_gen       = ev->prev_color_gen;
    out_fx_params->output_slot          = ev->output_slot;
    out_fx_params->output_gen           = ev->output_gen;
    out_fx_params->depth_slot           = ev->depth_slot;
    out_fx_params->depth_gen            = ev->depth_gen;
    out_fx_params->motion_slot          = ev->motion_slot;
    out_fx_params->motion_gen           = ev->motion_gen;
    out_fx_params->diffuse_albedo_slot  = ev->diffuse_albedo_slot;
    out_fx_params->diffuse_albedo_gen   = ev->diffuse_albedo_gen;
    out_fx_params->specular_albedo_slot = ev->specular_albedo_slot;
    out_fx_params->specular_albedo_gen  = ev->specular_albedo_gen;
    out_fx_params->normal_slot          = ev->normal_slot;
    out_fx_params->normal_gen           = ev->normal_gen;
    out_fx_params->roughness_slot       = ev->roughness_slot;
    out_fx_params->roughness_gen        = ev->roughness_gen;
    out_fx_params->jitter_x             = ev->jitter_x;
    out_fx_params->jitter_y             = ev->jitter_y;
    out_fx_params->motion_scale_x       = (ev->mv_scale_x != 0.0f) ? ev->mv_scale_x : 1.0f;
    out_fx_params->motion_scale_y       = (ev->mv_scale_y != 0.0f) ? ev->mv_scale_y : 1.0f;
    out_fx_params->pre_exposure         = (ev->pre_exposure > 0.0f) ? ev->pre_exposure : 1.0f;
    out_fx_params->delta_time           = ev->delta_time;
    out_fx_params->near_plane           = ev->near_plane;
    out_fx_params->far_plane            = ev->far_plane;
    out_fx_params->fov_rad              = ev->fov_rad;
    out_fx_params->aspect_ratio         = ev->aspect_ratio;
    out_fx_params->reset_history        = ev->reset ? 1u : 0u;
    out_fx_params->input_content_w      = ev->input_content_w;
    out_fx_params->input_content_h      = ev->input_content_h;

    return (s->polish->vt->normalize_fx_encode(&snap.norm, out_fx_params) == BS_CORE_OK)
               ? BS_FORGE_OK : BS_FORGE_ERR_INVALID;
}

static int dlss_execute_direct(void *ctx, struct bs_core_cmd_enc *enc_or_null,
                               const bs_anvil_polish_fx_ids_t *tex_ids,
                               const p_dlss_eval_desc_t *ev) {
    dlss_patron_ctx_t *s = (dlss_patron_ctx_t *)ctx;
    if (!s || !s->polish || !s->frame || !s->frame->vt->emit_polish_fx || !s->frame->vt->enc_primary ||
        !tex_ids || !ev) {
        return BS_FORGE_ERR_INVALID;
    }
    const bs_forge_frame_service_v1_t *fs = s->frame;

    bs_core_fx_encode_t fxp;
    int rc = dlss_prepare_eval(ctx, ev, &fxp);
    if (rc != BS_FORGE_OK) return rc;

    struct bs_core_cmd_enc *cenc = enc_or_null ? enc_or_null : fs->vt->enc_primary(fs->cmd);
    if (!cenc) return BS_FORGE_ERR_INVALID;

    bs_fx_id fid = { ((uint64_t)fxp.fx_gen << 32) | (uint64_t)(fxp.fx_slot & ~BS_POLISH_FX_ID_TAG) };
    return (fs->vt->emit_polish_fx(fs->anvil, cenc, fid, tex_ids, &fxp) == BS_ANVIL_OK)
               ? BS_FORGE_OK : BS_FORGE_ERR_INVALID;
}

typedef int (*dlss_rpc_fn_t)(dlss_patron_ctx_t *s, const void *in_buf, uint32_t in_len,
                             void *out_buf, uint32_t out_cap, uint32_t *out_len);

static int dlss_rpc_get_caps(dlss_patron_ctx_t *s, const void *in_buf, uint32_t in_len,
                             void *out_buf, uint32_t out_cap, uint32_t *out_len) {
    (void)in_buf; (void)in_len;
    if (!out_buf || out_cap < (uint32_t)sizeof(p_dlss_rpc_caps_t)) return BS_FORGE_ERR_INVALID;
    p_dlss_rpc_caps_t caps = { 0u, 0u, 0u, 0u };
    int rc = dlss_get_caps(s, &caps.sr_supported, &caps.rr_supported, &caps.fg_supported);
    if (rc != BS_FORGE_OK) return rc;
    (void)bs_mem_copy(NULL, out_buf, out_cap, &caps, sizeof(caps));
    if (out_len) *out_len = (uint32_t)sizeof(caps);
    return BS_FORGE_OK;
}

static int dlss_rpc_opt_settings(dlss_patron_ctx_t *s, const void *in_buf, uint32_t in_len,
                                 void *out_buf, uint32_t out_cap, uint32_t *out_len) {
    if (!in_buf || in_len < (uint32_t)sizeof(p_dlss_rpc_opt_in_t) ||
        !out_buf || out_cap < (uint32_t)sizeof(p_dlss_rpc_opt_out_t)) {
        return BS_FORGE_ERR_INVALID;
    }
    p_dlss_rpc_opt_in_t req;
    (void)bs_mem_copy(NULL, &req, sizeof(req), in_buf, sizeof(req));
    p_dlss_rpc_opt_out_t rep = { 0u, 0u, 0.0f, 0u };
    int rc = dlss_get_optimal_settings(s, req.out_w, req.out_h, req.quality,
                                       &rep.render_w, &rep.render_h, &rep.mip_bias);
    if (rc != BS_FORGE_OK) return rc;
    (void)bs_mem_copy(NULL, out_buf, out_cap, &rep, sizeof(rep));
    if (out_len) *out_len = (uint32_t)sizeof(rep);
    return BS_FORGE_OK;
}

static int dlss_rpc_create_feat(dlss_patron_ctx_t *s, const void *in_buf, uint32_t in_len,
                                void *out_buf, uint32_t out_cap, uint32_t *out_len) {
    if (!in_buf || in_len < (uint32_t)sizeof(p_dlss_rpc_create_t) ||
        !out_buf || out_cap < (uint32_t)sizeof(p_dlss_rpc_handle_t)) {
        return BS_FORGE_ERR_INVALID;
    }
    p_dlss_rpc_create_t req;
    (void)bs_mem_copy(NULL, &req, sizeof(req), in_buf, sizeof(req));
    p_dlss_create_desc_t cd = {
        req.feature, req.render_w, req.render_h, req.output_w, req.output_h,
        req.quality, req.flags, req.color_mtl_fmt, req.output_mtl_fmt,
        req.depth_mtl_fmt, req.motion_mtl_fmt, req.diffuse_albedo_mtl_fmt,
        req.specular_albedo_mtl_fmt, req.normal_mtl_fmt, req.roughness_mtl_fmt
    };
    p_dlss_rpc_handle_t rep = { 0u };
    int rc = dlss_create_feature(s, &cd, &rep.handle);
    if (rc != BS_FORGE_OK) return rc;
    (void)bs_mem_copy(NULL, out_buf, out_cap, &rep, sizeof(rep));
    if (out_len) *out_len = (uint32_t)sizeof(rep);
    return BS_FORGE_OK;
}

static int dlss_rpc_release_feat(dlss_patron_ctx_t *s, const void *in_buf, uint32_t in_len,
                                 void *out_buf, uint32_t out_cap, uint32_t *out_len) {
    (void)out_buf; (void)out_cap; (void)out_len;
    if (!in_buf || in_len < (uint32_t)sizeof(p_dlss_rpc_handle_t)) return BS_FORGE_ERR_INVALID;
    p_dlss_rpc_handle_t req;
    (void)bs_mem_copy(NULL, &req, sizeof(req), in_buf, sizeof(req));
    dlss_release_feature(s, req.handle);
    return BS_FORGE_OK;
}

static int dlss_rpc_prepare_eval(dlss_patron_ctx_t *s, const void *in_buf, uint32_t in_len,
                                 void *out_buf, uint32_t out_cap, uint32_t *out_len) {
    if (!in_buf || in_len < (uint32_t)sizeof(p_dlss_rpc_eval_t) ||
        !out_buf || out_cap < (uint32_t)sizeof(bs_core_fx_encode_t)) {
        return BS_FORGE_ERR_INVALID;
    }
    p_dlss_rpc_eval_t req;
    (void)bs_mem_copy(NULL, &req, sizeof(req), in_buf, sizeof(req));
    p_dlss_eval_desc_t ev = {
        req.feature_handle, req.color_slot, req.color_gen,
        req.prev_color_slot, req.prev_color_gen, req.output_slot, req.output_gen,
        req.depth_slot, req.depth_gen, req.motion_slot, req.motion_gen,
        req.diffuse_albedo_slot, req.diffuse_albedo_gen,
        req.specular_albedo_slot, req.specular_albedo_gen,
        req.normal_slot, req.normal_gen, req.roughness_slot, req.roughness_gen,
        req.jitter_x, req.jitter_y, req.mv_scale_x, req.mv_scale_y,
        req.pre_exposure, req.delta_time, req.near_plane, req.far_plane,
        req.fov_rad, req.aspect_ratio, req.reset, req.sharpness,
        req.input_content_w, req.input_content_h
    };
    bs_core_fx_encode_t fxp;
    int rc = dlss_prepare_eval(s, &ev, &fxp);
    if (rc != BS_FORGE_OK) return rc;
    (void)bs_mem_copy(NULL, out_buf, out_cap, &fxp, sizeof(fxp));
    if (out_len) *out_len = (uint32_t)sizeof(fxp);
    return BS_FORGE_OK;
}

static const dlss_rpc_fn_t kDlssRpcOps[P_DLSS_RPC_OP_COUNT] = {
    [P_DLSS_RPC_OP_GET_CAPS]     = dlss_rpc_get_caps,
    [P_DLSS_RPC_OP_OPT_SETTINGS] = dlss_rpc_opt_settings,
    [P_DLSS_RPC_OP_CREATE_FEAT]  = dlss_rpc_create_feat,
    [P_DLSS_RPC_OP_RELEASE_FEAT] = dlss_rpc_release_feat,
    [P_DLSS_RPC_OP_PREPARE_EVAL] = dlss_rpc_prepare_eval,
};

static int dlss_rpc_call(void *ctx, uint32_t sub_op, const void *in_buf, uint32_t in_len,
                         void *out_buf, uint32_t out_cap, uint32_t *out_len) {
    dlss_patron_ctx_t *s = (dlss_patron_ctx_t *)ctx;
    if (out_len) *out_len = 0u;
    if (!s || sub_op >= P_DLSS_RPC_OP_COUNT || !kDlssRpcOps[sub_op]) return BS_FORGE_ERR_INVALID;
    return kDlssRpcOps[sub_op](s, in_buf, in_len, out_buf, out_cap, out_len);
}

static int dlss_patron_init(const bs_forge_services_v1_t *svc, void **out_ctx) {
    if (!svc || !out_ctx || !svc->lookup_service) return BS_FORGE_ERR_INVALID;
    const bs_forge_polish_service_v1_t *ps = bs_forge_lookup_polish_v1(svc);
    if (!ps || !ps->vt->fx_create || !ps->vt->fx_destroy || !ps->vt->fx_get_caps ||
        !ps->vt->calc_render_size || !ps->vt->mip_bias || !ps->vt->normalize_fx_encode) {
        return BS_FORGE_ERR_NOENT;
    }

    dlss_patron_ctx_t *s = (dlss_patron_ctx_t *)bs_mem_host_calloc(NULL, 1u, sizeof(*s));
    if (!s) return BS_FORGE_ERR_NOMEM;
    s->svc    = *svc;
    s->polish = ps;
    s->frame  = bs_forge_lookup_frame_v1(svc);
    s->res    = bs_forge_lookup_resource_v1(svc);
    s->disp   = bs_forge_lookup_display_v1(svc);
    s->sync   = bs_forge_lookup_sync_v1(svc);
    s->temper = bs_forge_lookup_temper_v1(svc);
    s->nib    = bs_forge_lookup_nibbler_v1(svc);
    s->lock   = (bs_lock_t)BS_LOCK_INIT;

    s->service.size                 = (uint32_t)sizeof(s->service);
    s->service.abi_version          = BS_FORGE_ABI_VERSION;
    s->service.ctx                  = s;
    s->service.get_caps             = dlss_get_caps;
    s->service.get_optimal_settings = dlss_get_optimal_settings;
    s->service.create_feature       = dlss_create_feature;
    s->service.release_feature      = dlss_release_feature;
    s->service.prepare_eval         = dlss_prepare_eval;
    s->service.execute_direct       = dlss_execute_direct;

    s->rpc_service.size        = (uint32_t)sizeof(s->rpc_service);
    s->rpc_service.abi_version = BS_GUEST_RPC_ABI_V1;
    s->rpc_service.ctx         = s;
    s->rpc_service.call        = dlss_rpc_call;
    s->rpc_service.exec_batch  = NULL;

    if (svc->size >= (uint32_t)sizeof(bs_forge_services_v1_t) && svc->register_capability) {
        bs_cap_desc_v1_t cap = {
            (uint32_t)sizeof(bs_cap_desc_v1_t), BS_CAP_DOMAIN_POLISH,
            "polish.dlss", "dlss.patron.3.5", BS_CAP_VERSION(3u, 5u, 0u),
            BS_CAP_PRIO_DROPIN, BS_FORGE_ABI_VERSION, 0u, &s->service
        };
        (void)svc->register_capability(svc->host_ctx, svc->self_service_id, &cap);
        bs_cap_desc_v1_t rpc_cap = {
            (uint32_t)sizeof(bs_cap_desc_v1_t), BS_CAP_DOMAIN_POLISH,
            P_DLSS_RPC_CAP_NAME, "dlss.rpc.3.5", BS_CAP_VERSION(3u, 5u, 0u),
            BS_CAP_PRIO_DROPIN, BS_GUEST_RPC_ABI_V1, 0u, &s->rpc_service
        };
        (void)svc->register_capability(svc->host_ctx, svc->self_service_id, &rpc_cap);
        p_dlss_selftest_register(&s->selftest, svc, &s->service, s->frame, s->res, s->disp, s->sync);
    }

    *out_ctx = s;
    return BS_FORGE_OK;
}

static void dlss_patron_shutdown(void *ctx) {
    dlss_patron_ctx_t *s = (dlss_patron_ctx_t *)ctx;
    if (!s) return;
    p_dlss_selftest_cleanup(&s->selftest);
    dlss_set_cas(s, 0u, 0.0f);
    if (s->polish) {
        bs_lock_lock(&s->lock);
        for (uint32_t i = 0u; i < P_DLSS_MAX_CTXS; i++) {
            if (s->ctxs[i].in_use && BS_FX_ID_IS_VALID(s->ctxs[i].fx_id)) {
                s->polish->vt->fx_destroy(s->polish->polish, s->ctxs[i].fx_id, 0ull);
                s->ctxs[i].in_use = 0u;
            }
        }
        bs_lock_unlock(&s->lock);
    }
    bs_mem_host_free(NULL, s);
}

static void *dlss_patron_query_service(void *ctx, const char *service_name) {
    dlss_patron_ctx_t *s = (dlss_patron_ctx_t *)ctx;
    if (!s || !service_name) return NULL;
    if (strcmp(service_name, P_DLSS_SERVICE_NAME) == 0) return &s->service;
    if (strcmp(service_name, P_DLSS_RPC_CAP_NAME) == 0) return &s->rpc_service;
    return NULL;
}

const bs_forge_services_contract_v1_t *p_dlss_get_contract_v1(void) {
    static const bs_forge_services_contract_v1_t kAbi = {
        (uint32_t)sizeof(bs_forge_services_contract_v1_t),
        BS_FORGE_ABI_VERSION,
        P_DLSS_PATRON_ID,
        P_DLSS_SERVICE_NAME,
        dlss_patron_init,
        dlss_patron_shutdown,
        NULL,
        NULL,
        dlss_patron_query_service,
        BS_FORGE_PRIO_NORMAL,
        0u,
        "NVIDIA DLSS / Streamline Patron"
    };
    return &kAbi;
}
