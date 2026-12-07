#pragma once

#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// Over-the-air updates for the Lite build. The HTTP client does not check TLS
// certificates, so an image is only trusted through this signature.
// scripts_local/publish_lite.sh signs: ECDSA P-256 over SHA-256 of
// "<version>\n" followed by the image, so an old image cannot pose as a new one.
namespace lite_release {

// Public half of ~/x4pro-firmware/ota-signing/ota-key.pem (SubjectPublicKeyInfo).
inline constexpr uint8_t kPublicKey[] = {
    0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01, 0x06, 0x08, 0x2a,
    0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00, 0x04, 0xdf, 0x26, 0x7e, 0xb5, 0xc8,
    0x2d, 0x57, 0x22, 0x8e, 0x51, 0x21, 0x95, 0x9b, 0x2f, 0x1f, 0xf4, 0xd4, 0x29, 0xcb, 0x6b, 0xd5,
    0xbe, 0x2a, 0xb5, 0x3c, 0x87, 0xc7, 0x29, 0x7f, 0xda, 0x2c, 0x47, 0x7e, 0x43, 0x3d, 0xa3, 0xac,
    0x39, 0x7c, 0xef, 0x26, 0x09, 0xe0, 0x54, 0x37, 0x28, 0xd0, 0x57, 0x12, 0xd8, 0x4b, 0x7f, 0x08,
    0x9b, 0x34, 0x22, 0xf9, 0xb2, 0x4c, 0xf7, 0x39, 0xad, 0x62, 0xe6,
};
inline constexpr size_t kMaxSignature = 72;  // DER, P-256

// major, minor, patch, lite. "2.1.0-lite7" is from before this firmware had its
// own numbering; "1.0.0" and up came later, so any plain version beats any lite one.
struct Version {
  int part[4] = {0, 0, 0, 0};
  bool plain = false;
};

inline bool parse(const char* text, Version& out) {
  int used = 0;
  if (sscanf(text, "%d.%d.%d%n", &out.part[0], &out.part[1], &out.part[2], &used) != 3) return false;
  out.plain = text[used] == 0;
  return out.plain || sscanf(text + used, "-lite%d", &out.part[3]) == 1;
}

inline bool newer(const char* latest, const char* current) {
  Version a, b;
  if (!parse(latest, a) || !parse(current, b)) return false;
  if (a.plain != b.plain) return a.plain;
  for (int i = 0; i < 4; ++i)
    if (a.part[i] != b.part[i]) return a.part[i] > b.part[i];
  return false;
}

class Verifier {
 public:
  explicit Verifier(const char* version) {
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    feed(reinterpret_cast<const uint8_t*>(version), strlen(version));
    feed(reinterpret_cast<const uint8_t*>("\n"), 1);
  }
  ~Verifier() { mbedtls_sha256_free(&sha); }
  Verifier(const Verifier&) = delete;
  Verifier& operator=(const Verifier&) = delete;

  void feed(const uint8_t* data, size_t len) { mbedtls_sha256_update(&sha, data, len); }

  bool matches(const uint8_t* signature, size_t len) {
    uint8_t digest[32];
    if (mbedtls_sha256_finish(&sha, digest) != 0) return false;
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    const bool ok = mbedtls_pk_parse_public_key(&key, kPublicKey, sizeof(kPublicKey)) == 0 &&
                    mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, digest, sizeof(digest), signature, len) == 0;
    mbedtls_pk_free(&key);
    return ok;
  }

 private:
  mbedtls_sha256_context sha;
};

}  // namespace lite_release
