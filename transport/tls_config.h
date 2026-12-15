#pragma once
/* We use our own nonblocking socket adapter, never upstream sample sockets. */
#undef MBEDTLS_NET_C
#undef MBEDTLS_TIMING_C
/* No legacy protocol or ticket resumption: exactly one fresh channel per walk. */
#undef MBEDTLS_SSL_SESSION_TICKETS
#undef MBEDTLS_SSL_RENEGOTIATION
