#pragma once
/* Supply cryptographic OS entropy to the upstream PSA DRBG on native 3DS. */
#undef MBEDTLS_PSA_BUILTIN_GET_ENTROPY
#define MBEDTLS_PSA_DRIVER_GET_ENTROPY
#define MBEDTLS_PLATFORM_MS_TIME_ALT
