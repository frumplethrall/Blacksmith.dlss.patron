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

#include "bs_abi_patron_services.h"
#include "bs_forge_services_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

const bs_forge_services_contract_v1_t *p_dlss_get_contract_v1(void);

#ifdef __cplusplus
}
#endif

#endif /* P_DLSS_CONTRACT_H */
