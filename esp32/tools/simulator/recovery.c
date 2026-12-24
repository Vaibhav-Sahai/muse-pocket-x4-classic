// The firmware's own recovery code, with a stand-in for the hash of the other slot.
//
// The real check hashes 5 MB of flash and compares it with the pinned CrossPoint digest.
// The simulator has no CrossPoint image, so these stand-ins answer with that digest, or a
// wrong one, depending on the "CrossPoint verified" switch. pocket_recovery.c is unchanged.
#include "../../main/pocket/pocket_recovery.c"

bool sim_crosspoint_verified(void);

psa_status_t psa_crypto_init(void) {
    return PSA_SUCCESS;
}

psa_status_t psa_hash_setup(psa_hash_operation_t *operation, psa_algorithm_t algorithm) {
    (void)operation;
    return algorithm == PSA_ALG_SHA_256 ? PSA_SUCCESS : -1;
}

psa_status_t psa_hash_update(psa_hash_operation_t *operation, const uint8_t *input, size_t size) {
    (void)operation, (void)input, (void)size;
    return PSA_SUCCESS;
}

psa_status_t psa_hash_finish(psa_hash_operation_t *operation, uint8_t *hash, size_t capacity,
                             size_t *size) {
    (void)operation;
    if (capacity < sizeof(crosspoint_sha_classic)) {
        return -1;
    }
    memcpy(hash, crosspoint_sha_classic, sizeof(crosspoint_sha_classic));
    if (!sim_crosspoint_verified()) {
        hash[0] ^= 1;
    }
    *size = sizeof(crosspoint_sha_classic);
    return PSA_SUCCESS;
}

psa_status_t psa_hash_abort(psa_hash_operation_t *operation) {
    (void)operation;
    return PSA_SUCCESS;
}
