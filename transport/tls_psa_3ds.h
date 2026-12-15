#pragma once
/* Use the 3DS OS's cryptographic RNG rather than POSIX getrandom/urandom.
 * The implementation reports failure instead of using weak entropy. */
#define MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG
