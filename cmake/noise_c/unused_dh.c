/* SPDX-License-Identifier: Apache-2.0
 * VICTUS builds noise-c without its Curve448 (goldilocks) and NewHope backends (ADR-0467):
 * secure sessions use only Noise_NX_25519_ChaChaPoly_BLAKE2b, and those sources rely on GCC
 * extensions MSVC rejects. noise_dhstate_new() reports NOISE_ERROR_NO_MEMORY for them. */
#include <noise/protocol/dhstate.h>
#include <stddef.h>

NoiseDHState *noise_curve448_new(void);
NoiseDHState *noise_newhope_new(void);

NoiseDHState *noise_curve448_new(void) { return NULL; }
NoiseDHState *noise_newhope_new(void) { return NULL; }
