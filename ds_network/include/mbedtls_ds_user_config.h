/* Nintendo DS(i)-specific mbedTLS overrides for cross-compilation with
 * libnds/dswifi. Same settings as the Wii build of mbedTLS 4.0.0. */
/* No include guard on purpose: this file is used both as the TF-PSA-Crypto
 * and as the Mbed TLS user config and must be applied after each of the two
 * default configs. Every entry below is safe to apply twice. */

/* libnds is neither Unix nor Windows: the game provides mbedtls_ms_time(). */
#ifndef MBEDTLS_PLATFORM_MS_TIME_ALT
#define MBEDTLS_PLATFORM_MS_TIME_ALT
#endif

/*
 * The builtin entropy backends depend on Unix/Windows platform APIs.
 * The game provides mbedtls_platform_get_entropy() at link time.
 */
#ifdef MBEDTLS_PSA_BUILTIN_GET_ENTROPY
#undef MBEDTLS_PSA_BUILTIN_GET_ENTROPY
#endif
#ifndef MBEDTLS_PSA_DRIVER_GET_ENTROPY
#define MBEDTLS_PSA_DRIVER_GET_ENTROPY
#endif

/* DS sockets come from dswifi, not from mbedTLS net_sockets.c. */
#ifdef MBEDTLS_NET_C
#undef MBEDTLS_NET_C
#endif

/* dswifi defines AF_INET6 but has no inet_pton(): use the software version
 * in x509_crt.c (IP addresses in certificate names). */
#ifndef MBEDTLS_TEST_SW_INET_PTON
#define MBEDTLS_TEST_SW_INET_PTON
#endif


/* timing.c needs Unix/Windows timers; only DTLS and the self tests use it,
 * the game does not. */
#ifdef MBEDTLS_TIMING_C
#undef MBEDTLS_TIMING_C
#endif
