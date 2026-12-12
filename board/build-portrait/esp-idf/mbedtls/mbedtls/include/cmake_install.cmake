# Install script for directory: /Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include

# Set the install prefix
if(NOT DEFINED CMAKE_INSTALL_PREFIX)
  set(CMAKE_INSTALL_PREFIX "/usr/local")
endif()
string(REGEX REPLACE "/$" "" CMAKE_INSTALL_PREFIX "${CMAKE_INSTALL_PREFIX}")

# Set the install configuration name.
if(NOT DEFINED CMAKE_INSTALL_CONFIG_NAME)
  if(BUILD_TYPE)
    string(REGEX REPLACE "^[^A-Za-z0-9_]+" ""
           CMAKE_INSTALL_CONFIG_NAME "${BUILD_TYPE}")
  else()
    set(CMAKE_INSTALL_CONFIG_NAME "")
  endif()
  message(STATUS "Install configuration: \"${CMAKE_INSTALL_CONFIG_NAME}\"")
endif()

# Set the component getting installed.
if(NOT CMAKE_INSTALL_COMPONENT)
  if(COMPONENT)
    message(STATUS "Install component: \"${COMPONENT}\"")
    set(CMAKE_INSTALL_COMPONENT "${COMPONENT}")
  else()
    set(CMAKE_INSTALL_COMPONENT)
  endif()
endif()

# Is this installation the result of a crosscompile?
if(NOT DEFINED CMAKE_CROSSCOMPILING)
  set(CMAKE_CROSSCOMPILING "TRUE")
endif()

# Set path to fallback-tool for dependency-resolution.
if(NOT DEFINED CMAKE_OBJDUMP)
  set(CMAKE_OBJDUMP "/Volumes/data/esp/.espressif/tools/xtensa-esp-elf/esp-14.2.0_20260121/xtensa-esp-elf/bin/xtensa-esp32s3-elf-objdump")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/mbedtls" TYPE FILE PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ FILES
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/aes.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/aria.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/asn1.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/asn1write.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/base64.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/bignum.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/block_cipher.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/build_info.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/camellia.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ccm.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/chacha20.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/chachapoly.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/check_config.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/cipher.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/cmac.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/compat-2.x.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/config_adjust_legacy_crypto.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/config_adjust_legacy_from_psa.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/config_adjust_psa_from_legacy.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/config_adjust_psa_superset_legacy.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/config_adjust_ssl.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/config_adjust_x509.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/config_psa.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/constant_time.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ctr_drbg.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/debug.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/des.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/dhm.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ecdh.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ecdsa.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ecjpake.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ecp.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/entropy.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/error.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/gcm.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/hkdf.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/hmac_drbg.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/lms.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/mbedtls_config.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/md.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/md5.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/memory_buffer_alloc.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/net_sockets.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/nist_kw.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/oid.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/pem.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/pk.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/pkcs12.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/pkcs5.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/pkcs7.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/platform.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/platform_time.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/platform_util.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/poly1305.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/private_access.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/psa_util.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ripemd160.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/rsa.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/sha1.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/sha256.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/sha3.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/sha512.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ssl.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ssl_cache.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ssl_ciphersuites.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ssl_cookie.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/ssl_ticket.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/threading.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/timing.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/version.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/x509.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/x509_crl.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/x509_crt.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/mbedtls/x509_csr.h"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/psa" TYPE FILE PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ FILES
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/build_info.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_adjust_auto_enabled.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_adjust_config_dependencies.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_adjust_config_key_pair_types.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_adjust_config_synonyms.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_builtin_composites.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_builtin_key_derivation.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_builtin_primitives.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_compat.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_config.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_driver_common.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_driver_contexts_composites.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_driver_contexts_key_derivation.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_driver_contexts_primitives.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_extra.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_legacy.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_platform.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_se_driver.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_sizes.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_struct.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_types.h"
    "/Volumes/data/esp/esp-idf/components/mbedtls/mbedtls/include/psa/crypto_values.h"
    )
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/data/Developer/projects/estima-eva-dash/board/build-portrait/esp-idf/mbedtls/mbedtls/include/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
