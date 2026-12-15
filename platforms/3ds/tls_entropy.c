#include <3ds.h>
#include <psa/crypto.h>
#include <mbedtls/platform.h>
#include <mbedtls/platform_time.h>
#include <string.h>
// Native OS entropy provider for TF-PSA-Crypto's own audited DRBG.
// libctru documents PS_GenerateRandomBytes as cryptographically secure.
// Never substitute the clock, game RNG or device ID.
int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags,
    size_t *estimate_bits,unsigned char *output,size_t size){
    if(!estimate_bits || (!output && size) || size>SIZE_MAX/8)return PSA_ERROR_INVALID_ARGUMENT;
    *estimate_bits=0;
    if(flags!=0)return PSA_ERROR_NOT_SUPPORTED;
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
    psExit();*estimate_bits=size*8;return PSA_SUCCESS;
}
mbedtls_ms_time_t mbedtls_ms_time(void){
    const u64 ticks=svcGetSystemTick();
    return (mbedtls_ms_time_t)((ticks/SYSCLOCK_ARM11)*1000+
        ((ticks%SYSCLOCK_ARM11)*1000)/SYSCLOCK_ARM11);
}
