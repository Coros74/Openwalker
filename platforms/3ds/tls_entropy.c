#include <3ds.h>
#include <psa/crypto.h>
#include <psa/crypto_extra.h>
#include <string.h>
// PSA external RNG hook. libctru documents PS_GenerateRandomBytes as
// cryptographically secure. Never fall back to clock, game RNG or device ID.
psa_status_t mbedtls_psa_external_get_random(
    mbedtls_psa_external_random_context_t *context,uint8_t *output,
    size_t size,size_t *output_length){
    (void)context;
    if(!output_length || (!output && size))return PSA_ERROR_INVALID_ARGUMENT;
    *output_length=0;
    if(!size)return PSA_SUCCESS;
    if(R_FAILED(psInit()))return PSA_ERROR_INSUFFICIENT_ENTROPY;
    size_t offset=0;
    while(offset<size){
        size_t chunk=size-offset<256?size-offset:256;
        if(R_FAILED(PS_GenerateRandomBytes(output+offset,chunk))){
            psExit();memset(output,0,size);return PSA_ERROR_HARDWARE_FAILURE;
        }
        offset+=chunk;
    }
    psExit();*output_length=size;return PSA_SUCCESS;
}
