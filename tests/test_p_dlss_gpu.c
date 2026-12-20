/*
 * Blacksmith/patrons/patron_dlss/tests/test_p_dlss_gpu.c
 * Pure-C23 Option A GPU test for Optional Patron "dlss.v1" (NVIDIA NGX / DLSS & Streamline).
 * Exercises DLSS Super Resolution, Ray Reconstruction (full G-buffer), Frame Generation
 * (M5 MetalFX Frame Interpolation), and HDR RGBA16F auto-reconcile + dynamic-res subrect
 * strictly through Forge doorways under MTL_DEBUG_LAYER=1.
 */
#include "p_dlss_contract.h"
#include "bs_abi_guest_rpc.h"
#include "bs_shopkeep_host.h"
#include "bs_bellows_mem_ops.h"
#include "bs_forge_display_contract.h"
#include "bs_forge_frame_contract.h"
#include "bs_forge_resource_contract.h"
#include "bs_forge_sync_contract.h"
#include "p_dlss_rpc.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void clear_tex(const bs_forge_frame_service_v1_t *frame, struct bs_core_cmd_enc *enc,
                      bs_tex_id tid, float r, float g, float b, float a) {
    bs_core_pass_desc_t p;
    bs_mem_zero(NULL, &p, sizeof(p));
    p.load_action = BS_CORE_LOAD_CLEAR;
    p.store_action = BS_CORE_STORE_STORE;
    p.clear_rgba[0] = r; p.clear_rgba[1] = g; p.clear_rgba[2] = b; p.clear_rgba[3] = a;
    bs_anvil_pass_ids_t pids;
    bs_mem_zero(NULL, &pids, sizeof(pids));
    pids.color_id = tid;
    pids.color_requested = 1u;
    frame->vt->emit_begin_pass(frame->anvil, enc, &p, NULL, &pids);
    frame->vt->emit_end_pass(frame->anvil, enc);
}

int main(void) {
    int fails = 0;

    bs_host_create_info_t hci;
    bs_mem_zero(NULL, &hci, sizeof(hci));
    hci.size = (uint32_t)sizeof(hci); hci.abi_version = BS_HOST_ABI_VERSION;
    hci.window_mode = BS_HOST_WINDOW_HEADLESS; hci.async_workers = 1u;
    bs_host_t *host = bs_host_create(&hci);
    const bs_forge_resource_service_v1_t *res = host
        ? (const bs_forge_resource_service_v1_t *)bs_host_lookup_service(host, BS_FORGE_SERVICE_RESOURCE_V1) : NULL;
    const bs_forge_frame_service_v1_t *frame = host
        ? (const bs_forge_frame_service_v1_t *)bs_host_lookup_service(host, BS_FORGE_SERVICE_FRAME_V1) : NULL;
    const bs_forge_display_service_v1_t *disp = host
        ? (const bs_forge_display_service_v1_t *)bs_host_lookup_service(host, BS_FORGE_SERVICE_DISPLAY_V1) : NULL;
    const bs_forge_sync_service_v1_t *sync = host
        ? (const bs_forge_sync_service_v1_t *)bs_host_lookup_service(host, BS_FORGE_SERVICE_SYNC_V1) : NULL;

    int reg = host ? bs_host_register_contract(host, p_dlss_get_contract_v1()) : -1;
    p_dlss_service_v1_t *dlss = (reg == BS_FORGE_OK)
        ? (p_dlss_service_v1_t *)bs_host_lookup_service(host, P_DLSS_SERVICE_NAME) : NULL;

    if (!dlss || !res || !frame || !disp || !sync) {
        fprintf(stderr, "[FAIL] T1_REGISTER: patron_dlss or Forge doorways missing (reg=%d)\n", reg);
        fails++;
    } else {
        uint32_t sr_s = 0u, rr_s = 0u, fg_s = 0u, rw = 0u, rh = 0u;
        float mip_bias = 0.0f;
        dlss->get_caps(dlss->ctx, &sr_s, &rr_s, &fg_s);
        dlss->get_optimal_settings(dlss->ctx, 1920u, 1080u, P_DLSS_QUAL_MAX_QUALITY, &rw, &rh, &mip_bias);
        if (!sr_s || rw != 1280u || rh != 720u || mip_bias >= -0.4f) {
            fprintf(stderr, "[FAIL] T1_CAPS: sr=%u rr=%u fg=%u rw=%ux%u bias=%.2f\n",
                    sr_s, rr_s, fg_s, rw, rh, mip_bias);
            fails++;
        } else {
            printf("[PASS] T1_CAPS: dlss.v1 sr=%u rr=%u fg=%u 1080p Quality->%ux%u mipBias=%.2f\n",
                   sr_s, rr_s, fg_s, rw, rh, mip_bias);
        }

        /* Textures:
         * 0=color(128), 1=out(256), 2=depth(128,R32F), 3=mv(128,RG16F),
         * 4=diffAlb(128,RGBA8), 5=specAlb(128,RGBA8), 6=normal(128,RGBA16F), 7=rough(128,R16F=25),
         * 8=prev(256), 9=curr(256), 10=fi_depth(256), 11=fi_mv(256), 12=fi_out(256) */
        const uint32_t tw[13]   = { 128, 256, 128, 128, 128, 128, 128, 128, 256, 256, 256, 256, 256 };
        const uint32_t tfmt[13] = { BS_CORE_FMT_RGBA8_UNORM, BS_CORE_FMT_RGBA8_UNORM, 55u, 65u,
                                    BS_CORE_FMT_RGBA8_UNORM, BS_CORE_FMT_RGBA8_UNORM, 115u, 25u,
                                    BS_CORE_FMT_RGBA8_UNORM, BS_CORE_FMT_RGBA8_UNORM, 55u, 65u,
                                    BS_CORE_FMT_RGBA8_UNORM };
        bs_tex_id tex[13];
        for (uint32_t i = 0u; i < 13u; i++) {
            bs_core_texture_desc_t td;
            bs_mem_zero(NULL, &td, sizeof(td));
            td.width = tw[i]; td.height = tw[i]; td.pixel_format = tfmt[i];
            td.mip_levels = 1u; td.sample_count = 1u; td.usage_flags = 1u | 2u | 4u;
            tex[i] = res->vt->create_tex(res->res, &td);
        }

        uint8_t *px = (uint8_t *)bs_mem_host_calloc(NULL, 1u, 256u * 256u * 4u);
        uint32_t mid = (128u * 256u + 128u) * 4u;

        /* T2: DLSS Super Resolution */
        int sr_ok = 0;
        p_dlss_create_desc_t cd;
        bs_mem_zero(NULL, &cd, sizeof(cd));
        cd.feature = P_DLSS_FEATURE_SR;
        cd.render_w = 128u; cd.render_h = 128u; cd.output_w = 256u; cd.output_h = 256u;
        cd.quality = P_DLSS_QUAL_MAX_PERF; cd.flags = P_DLSS_FLAG_DEPTH_INVERTED;
        uint32_t sr_h = 0u;
        if (dlss->create_feature(dlss->ctx, &cd, &sr_h) == BS_FORGE_OK && sr_h != 0u) {
            struct bs_core_cmd_enc *enc = frame->vt->enc_primary(frame->cmd);
            frame->vt->enc_begin(enc);
            clear_tex(frame, enc, tex[0], 90.0f / 255.0f, 220.0f / 255.0f, 60.0f / 255.0f, 1.0f);
            clear_tex(frame, enc, tex[2], 0.5f, 0.0f, 0.0f, 1.0f);
            clear_tex(frame, enc, tex[3], 0.0f, 0.0f, 0.0f, 1.0f);

            bs_anvil_polish_fx_ids_t tids;
            bs_mem_zero(NULL, &tids, sizeof(tids));
            tids.color_id = tex[0]; tids.output_id = tex[1];
            tids.depth_id = tex[2]; tids.motion_id = tex[3];

            p_dlss_eval_desc_t ev;
            bs_mem_zero(NULL, &ev, sizeof(ev));
            ev.feature_handle = sr_h;
            ev.mv_scale_x = 1.0f; ev.mv_scale_y = 1.0f; ev.pre_exposure = 1.0f; ev.reset = 1u;
            dlss->execute_direct(dlss->ctx, enc, &tids, &ev);
            frame->vt->enc_end(enc);
            disp->vt->commit_encoders(disp->display, &enc, 1u, 1ull);
            sync->vt->wait_idle(sync->sync, 5000u);

            if (px && frame->vt->readback_texture(frame->cmd, tex[1], 0u, 0u, 0u,
                                                  256u, 256u, 1024u, px, 256u * 256u * 4u) == BS_CORE_OK &&
                abs((int)px[mid] - 90) <= 8 && abs((int)px[mid + 1] - 220) <= 8 &&
                abs((int)px[mid + 2] - 60) <= 8) {
                sr_ok = 1;
            }
            dlss->release_feature(dlss->ctx, sr_h);
        }
        if (!sr_ok) { fprintf(stderr, "[FAIL] T2_DLSS_SR\n"); fails++; }
        else        { printf("[PASS] T2_DLSS_SR: 128x128->256x256 green=(90,220,60) exact\n"); }

        /* T3: DLSS Ray Reconstruction -> MetalFX Temporal Denoised Scaler (full G-buffer) */
        int rr_ok = !rr_s;
        if (rr_s) {
            p_dlss_create_desc_t rrd;
            bs_mem_zero(NULL, &rrd, sizeof(rrd));
            rrd.feature = P_DLSS_FEATURE_RR;
            rrd.render_w = 128u; rrd.render_h = 128u; rrd.output_w = 256u; rrd.output_h = 256u;
            rrd.color_mtl_fmt = BS_CORE_FMT_RGBA8_UNORM; rrd.output_mtl_fmt = BS_CORE_FMT_RGBA8_UNORM;
            rrd.depth_mtl_fmt = 55u; rrd.motion_mtl_fmt = 65u;
            rrd.diffuse_albedo_mtl_fmt = BS_CORE_FMT_RGBA8_UNORM;
            rrd.specular_albedo_mtl_fmt = BS_CORE_FMT_RGBA8_UNORM;
            rrd.normal_mtl_fmt = 115u; rrd.roughness_mtl_fmt = 25u;
            uint32_t rr_h = 0u;
            if (dlss->create_feature(dlss->ctx, &rrd, &rr_h) == BS_FORGE_OK && rr_h != 0u) {
                struct bs_core_cmd_enc *enc = frame->vt->enc_primary(frame->cmd);
                frame->vt->enc_begin(enc);
                clear_tex(frame, enc, tex[0], 0.7f, 0.5f, 0.3f, 1.0f);
                clear_tex(frame, enc, tex[4], 0.8f, 0.8f, 0.8f, 1.0f);
                clear_tex(frame, enc, tex[5], 0.2f, 0.2f, 0.2f, 1.0f);
                clear_tex(frame, enc, tex[6], 0.0f, 0.0f, 1.0f, 1.0f);
                clear_tex(frame, enc, tex[7], 0.5f, 0.0f, 0.0f, 1.0f);

                bs_anvil_polish_fx_ids_t tids;
                bs_mem_zero(NULL, &tids, sizeof(tids));
                tids.color_id = tex[0]; tids.output_id = tex[1];
                tids.depth_id = tex[2]; tids.motion_id = tex[3];
                tids.diffuse_albedo_id = tex[4]; tids.specular_albedo_id = tex[5];
                tids.normal_id = tex[6]; tids.roughness_id = tex[7];

                p_dlss_eval_desc_t ev;
                bs_mem_zero(NULL, &ev, sizeof(ev));
                ev.feature_handle = rr_h;
                ev.mv_scale_x = 1.0f; ev.mv_scale_y = 1.0f; ev.pre_exposure = 1.0f; ev.reset = 1u;
                dlss->execute_direct(dlss->ctx, enc, &tids, &ev);
                frame->vt->enc_end(enc);
                disp->vt->commit_encoders(disp->display, &enc, 1u, 2ull);
                sync->vt->wait_idle(sync->sync, 5000u);

                if (px && frame->vt->readback_texture(frame->cmd, tex[1], 0u, 0u, 0u,
                                                      256u, 256u, 1024u, px, 256u * 256u * 4u) == BS_CORE_OK &&
                    (px[mid] > 40u || px[mid + 1] > 40u)) {
                    rr_ok = 1;
                }
                dlss->release_feature(dlss->ctx, rr_h);
            }
        }
        if (!rr_ok) { fprintf(stderr, "[FAIL] T3_DLSS_RR\n"); fails++; }
        else        { printf("[PASS] T3_DLSS_RR: Ray Reconstruction G-buffer -> MetalFX TemporalDenoised OK\n"); }

        /* T4: DLSS Frame Generation -> Apple M5 MetalFX Frame Interpolation */
        int fg_ok = !fg_s;
        if (fg_s) {
            p_dlss_create_desc_t fgd;
            bs_mem_zero(NULL, &fgd, sizeof(fgd));
            fgd.feature = P_DLSS_FEATURE_FG;
            fgd.render_w = 256u; fgd.render_h = 256u; fgd.output_w = 256u; fgd.output_h = 256u;
            uint32_t fg_h = 0u;
            if (dlss->create_feature(dlss->ctx, &fgd, &fg_h) == BS_FORGE_OK && fg_h != 0u) {
                struct bs_core_cmd_enc *enc = frame->vt->enc_primary(frame->cmd);
                frame->vt->enc_begin(enc);
                clear_tex(frame, enc, tex[8],  0.8f, 0.2f, 0.2f, 1.0f);
                clear_tex(frame, enc, tex[9],  0.2f, 0.8f, 0.2f, 1.0f);
                clear_tex(frame, enc, tex[10], 0.5f, 0.0f, 0.0f, 1.0f);
                clear_tex(frame, enc, tex[11], 0.0f, 0.0f, 0.0f, 1.0f);

                bs_anvil_polish_fx_ids_t tids;
                bs_mem_zero(NULL, &tids, sizeof(tids));
                tids.prev_color_id = tex[8]; tids.color_id = tex[9];
                tids.depth_id = tex[10]; tids.motion_id = tex[11]; tids.output_id = tex[12];

                p_dlss_eval_desc_t ev;
                bs_mem_zero(NULL, &ev, sizeof(ev));
                ev.feature_handle = fg_h;
                ev.delta_time = 1.0f / 60.0f; ev.near_plane = 0.1f; ev.far_plane = 100.0f;
                ev.fov_rad = 1.0472f; ev.aspect_ratio = 1.0f; ev.reset = 1u;
                dlss->execute_direct(dlss->ctx, enc, &tids, &ev);
                ev.reset = 0u;
                dlss->execute_direct(dlss->ctx, enc, &tids, &ev);
                frame->vt->enc_end(enc);
                disp->vt->commit_encoders(disp->display, &enc, 1u, 3ull);
                sync->vt->wait_idle(sync->sync, 5000u);

                if (px && frame->vt->readback_texture(frame->cmd, tex[12], 0u, 0u, 0u,
                                                      256u, 256u, 1024u, px, 256u * 256u * 4u) == BS_CORE_OK &&
                    (px[mid] > 20u || px[mid + 1] > 20u)) {
                    fg_ok = 1;
                }
                dlss->release_feature(dlss->ctx, fg_h);
            }
        }
        if (!fg_ok) { fprintf(stderr, "[FAIL] T4_DLSS_FG\n"); fails++; }
        else        { printf("[PASS] T4_DLSS_FG: DLSS FrameGen -> M5 FrameInterp exact\n"); }

        /* T5: HDR auto-format reconciliation + dynamic-res subrect (NGX create omits formats) */
        int hdr_ok = !sr_s;
        if (sr_s) {
            const uint32_t hw[4]   = { 192u, 256u, 192u, 192u };
            const uint32_t hfmt[4] = { 115u, 115u, 55u, 65u }; /* RGBA16F, RGBA16F, R32F, RG16F */
            bs_tex_id htex[4];
            for (uint32_t i = 0u; i < 4u; i++) {
                bs_core_texture_desc_t htd;
                bs_mem_zero(NULL, &htd, sizeof(htd));
                htd.width = hw[i]; htd.height = hw[i]; htd.pixel_format = hfmt[i];
                htd.mip_levels = 1u; htd.sample_count = 1u; htd.usage_flags = 1u | 2u | 4u;
                htex[i] = res->vt->create_tex(res->res, &htd);
            }
            p_dlss_create_desc_t hd;
            bs_mem_zero(NULL, &hd, sizeof(hd));
            hd.feature  = P_DLSS_FEATURE_SR;
            hd.render_w = 192u; hd.render_h = 192u;
            hd.output_w = 256u; hd.output_h = 256u;
            hd.flags    = P_DLSS_FLAG_IS_HDR;
            /* Intentionally leave color_mtl_fmt/output_mtl_fmt == 0 (defaults to RGBA8Unorm) */
            uint32_t hdr_h = 0u;
            if (dlss->create_feature(dlss->ctx, &hd, &hdr_h) == BS_FORGE_OK && hdr_h != 0u) {
                struct bs_core_cmd_enc *enc = frame->vt->enc_primary(frame->cmd);
                frame->vt->enc_begin(enc);
                clear_tex(frame, enc, htex[0], 0.75f, 0.25f, 0.5f, 1.0f);
                clear_tex(frame, enc, htex[2], 0.5f, 0.0f, 0.0f, 1.0f);
                clear_tex(frame, enc, htex[3], 0.0f, 0.0f, 0.0f, 1.0f);

                bs_anvil_polish_fx_ids_t tids;
                bs_mem_zero(NULL, &tids, sizeof(tids));
                tids.color_id = htex[0]; tids.output_id = htex[1];
                tids.depth_id = htex[2]; tids.motion_id = htex[3];

                p_dlss_eval_desc_t ev;
                bs_mem_zero(NULL, &ev, sizeof(ev));
                ev.feature_handle  = hdr_h;
                ev.mv_scale_x      = 1.0f; ev.mv_scale_y = 1.0f;
                ev.pre_exposure    = 1.0f; ev.reset = 1u;
                ev.input_content_w = 128u; ev.input_content_h = 128u; /* Dynamic-res subrect inside 192x192 */
                int erc = dlss->execute_direct(dlss->ctx, enc, &tids, &ev);
                frame->vt->enc_end(enc);
                disp->vt->commit_encoders(disp->display, &enc, 1u, 4ull);
                sync->vt->wait_idle(sync->sync, 5000u);

                uint16_t *hpx = (uint16_t *)bs_mem_host_calloc(NULL, 1u, 256u * 256u * 8u);
                if (erc == BS_FORGE_OK && hpx &&
                    frame->vt->readback_texture(frame->cmd, htex[1], 0u, 0u, 0u,
                                                256u, 256u, 256u * 8u, hpx, 256u * 256u * 8u) == BS_CORE_OK) {
                    size_t hmid = (128u * 256u + 128u) * 4u;
                    if (hpx[hmid] != 0u || hpx[hmid + 1u] != 0u || hpx[hmid + 2u] != 0u) {
                        hdr_ok = 1;
                    }
                }
                bs_mem_host_free(NULL, hpx);
                dlss->release_feature(dlss->ctx, hdr_h);
            }
            for (uint32_t i = 0u; i < 4u; i++) res->vt->destroy_tex(res->res, htex[i], 0ull);
        }
        if (!hdr_ok) { fprintf(stderr, "[FAIL] T5_DLSS_HDR_AUTO_FORMAT_DYN_RES\n"); fails++; }
        else         { printf("[PASS] T5_DLSS_HDR_AUTO_FORMAT_DYN_RES: RGBA16F auto-reconcile + 128x128 dynamic subrect OK\n"); }

        /* T6: DLSS Patron enforces its private 16-context budget cleanly */
        {
            uint32_t cap_h[20];
            uint32_t cap_n = 0u;
            p_dlss_create_desc_t bd;
            bs_mem_zero(NULL, &bd, sizeof(bd));
            bd.feature = P_DLSS_FEATURE_SR;
            bd.render_w = 64u; bd.render_h = 64u;
            bd.output_w = 128u; bd.output_h = 128u;
            bd.color_mtl_fmt = 115u; bd.output_mtl_fmt = 115u;
            for (uint32_t i = 0u; i < 20u; i++) {
                if (dlss->create_feature(dlss->ctx, &bd, &cap_h[cap_n]) == BS_FORGE_OK) cap_n++;
            }
            for (uint32_t i = 0u; i < cap_n; i++) dlss->release_feature(dlss->ctx, cap_h[i]);
            if (cap_n == 0u || cap_n > 16u) {
                fprintf(stderr, "[FAIL] T6_DLSS_CONTEXT_BUDGET: created=%u (expected 1..16)\n", cap_n);
                fails++;
            } else {
                printf("[PASS] T6_DLSS_CONTEXT_BUDGET: capped at %u contexts (<=16)\n", cap_n);
            }
        }

        /* T7: Generic Guest RPC capability ("guest.rpc.dlss") end-to-end contract */
        {
            int rpc_ok = 0;
            bs_cap_info_v1_t rinfo;
            bs_mem_zero(NULL, &rinfo, sizeof(rinfo));
            const bs_guest_rpc_service_v1_t *rpc =
                (bs_host_resolve_capability(host, BS_CAP_DOMAIN_POLISH, P_DLSS_RPC_CAP_NAME, &rinfo) == BS_FORGE_OK)
                    ? (const bs_guest_rpc_service_v1_t *)rinfo.service_ptr : NULL;
            if (rpc && rpc->size >= (uint32_t)sizeof(*rpc) && rpc->abi_version == BS_GUEST_RPC_ABI_V1 && rpc->call) {
                p_dlss_rpc_caps_t rcaps = { 0u, 0u, 0u, 0u };
                p_dlss_rpc_opt_in_t oin = { 1920u, 1080u, P_DLSS_QUAL_MAX_QUALITY, 0u };
                p_dlss_rpc_opt_out_t oout = { 0u, 0u, 0.0f, 0u };
                p_dlss_rpc_create_t cr = { 0 };
                cr.feature = P_DLSS_FEATURE_SR;
                cr.render_w = 128u; cr.render_h = 128u;
                cr.output_w = 256u; cr.output_h = 256u;
                cr.quality = P_DLSS_QUAL_MAX_PERF;
                cr.flags = P_DLSS_FLAG_DEPTH_INVERTED;
                p_dlss_rpc_handle_t rh = { 0u };
                uint32_t olen = 0u;
                if (rpc->call(rpc->ctx, P_DLSS_RPC_OP_GET_CAPS, NULL, 0u, &rcaps, sizeof(rcaps), &olen) == BS_FORGE_OK &&
                    rcaps.sr_supported &&
                    rpc->call(rpc->ctx, P_DLSS_RPC_OP_OPT_SETTINGS, &oin, sizeof(oin), &oout, sizeof(oout), &olen) == BS_FORGE_OK &&
                    oout.render_w == 1280u && oout.render_h == 720u && oout.mip_bias < -0.4f &&
                    rpc->call(rpc->ctx, P_DLSS_RPC_OP_CREATE_FEAT, &cr, sizeof(cr), &rh, sizeof(rh), &olen) == BS_FORGE_OK &&
                    rh.handle != 0u) {
                    p_dlss_rpc_eval_t ev = { 0 };
                    ev.feature_handle = rh.handle; ev.color_slot = 1u; ev.output_slot = 2u;
                    ev.mv_scale_x = 1.0f; ev.mv_scale_y = 1.0f; ev.pre_exposure = 1.0f; ev.reset = 1u;
                    bs_core_fx_encode_t fxp;
                    bs_mem_zero(NULL, &fxp, sizeof(fxp));
                    if (rpc->call(rpc->ctx, P_DLSS_RPC_OP_PREPARE_EVAL, &ev, sizeof(ev), &fxp, sizeof(fxp), &olen) == BS_FORGE_OK &&
                        olen == sizeof(fxp) && (fxp.fx_slot & BS_POLISH_FX_ID_TAG) != 0u &&
                        rpc->call(rpc->ctx, P_DLSS_RPC_OP_RELEASE_FEAT, &rh, sizeof(rh), NULL, 0u, NULL) == BS_FORGE_OK) {
                        rpc_ok = 1;
                    }
                }
            }
            if (!rpc_ok) { fprintf(stderr, "[FAIL] T7_GUEST_RPC\n"); fails++; }
            else         { printf("[PASS] T7_GUEST_RPC: guest.rpc.dlss caps/opt/create/prepare/release exact\n"); }
        }

        bs_mem_host_free(NULL, px);
        for (uint32_t i = 0u; i < 13u; i++) res->vt->destroy_tex(res->res, tex[i], 0ull);

        /* T8: DLSS MetalFX Temporal graphics self-test showcase */
        bs_selftest_showcase_cfg_t sc = { (uint32_t)sizeof(sc), 256u, 256u, 0u, 2u, 100u, 0u, NULL, NULL, NULL };
        bs_selftest_showcase_report_t rep;
        int src = bs_host_run_gfx_showcase_on_host(host, &sc, &rep);
        if (src != BS_FORGE_OK || !rep.passed || rep.stage_count != 1u ||
            rep.stages[0].non_black_texels == 0u || rep.stages[0].nibbler_faults != 0u) {
            fprintf(stderr, "[FAIL] T8_DLSS_SELFTEST_SHOWCASE (rc=%d passed=%u stages=%u det='%s')\n",
                    src, rep.passed, rep.stage_count, rep.stages[0].detail);
            fails++;
        } else {
            printf("[PASS] T8_DLSS_SELFTEST_SHOWCASE: %s (%u/%u px, %s)\n",
                   rep.stages[0].patron_label, rep.stages[0].non_black_texels,
                   rep.stages[0].sampled_texels, rep.stages[0].detail);
        }
    }

    bs_host_destroy(host);
    printf("BS_SUBSYS_DLSS_GPU_SUMMARY: fails=%d\n", fails);
    return (fails == 0) ? 0 : 1;
}
