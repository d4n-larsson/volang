/* Spec 035: what std.crypto builds on SHA-256 (src/sha256.c): HMAC (RFC 2104), PBKDF2 (RFC 8018) and a
 * comparison whose time does not depend on where the inputs differ. */
#include "vo.h"
#include "monocypher-ed25519.h" /* spec 126: third_party/monocypher */

/* Hashes the key's two pads once; every message for this key starts from them. */
void hmac_key(Hmac *h, char *key, long klen)
{
    char k[64] = {0}, pad[64];
    if (klen > 64)
        sha256(key, klen, k); /* a long key is used as its hash */
    else
        for (long i = 0; i < klen; i++) k[i] = key[i];
    for (int i = 0; i < 64; i++) pad[i] = (char)(k[i] ^ 0x36);
    sha256_start(&h->inner);
    sha256_add(&h->inner, pad, 64);
    for (int i = 0; i < 64; i++) pad[i] = (char)(k[i] ^ 0x5c);
    sha256_start(&h->outer);
    sha256_add(&h->outer, pad, 64);
}

void hmac_sha256(Hmac *h, char *msg, long mlen, char *out)
{
    Sha256 c = h->inner;
    char inner[32];
    sha256_add(&c, msg, mlen);
    sha256_end(&c, inner);
    c = h->outer;
    sha256_add(&c, inner, 32);
    sha256_end(&c, out);
}

/* The first 32-byte block of PBKDF2-HMAC-SHA256: U1 = HMAC(pw, salt || 00000001), Un = HMAC(pw, Un-1),
 * out = U1 ^ ... ^ Un. After U1 every message is 32 bytes on top of a 64-byte pad, so each HMAC is two
 * compressions of a block laid out once: 32 bytes, 0x80, zeros, the length 768 bits. */
void pbkdf2_sha256(char *pw, long pwlen, char *salt, long saltlen, long iterations, char *out)
{
    Hmac h;
    hmac_key(&h, pw, pwlen);
    Sha256 c = h.inner;
    char u[32], one[4] = {0, 0, 0, 1};
    sha256_add(&c, salt, saltlen);
    sha256_add(&c, one, 4);
    sha256_end(&c, u);
    c = h.outer;
    sha256_add(&c, u, 32);
    sha256_end(&c, u);
    unsigned char block[64] = {0};
    uint32_t acc[8], st[8];
    for (int i = 0; i < 32; i++) block[i] = (unsigned char)u[i];
    block[32] = 0x80;
    block[62] = 0x03; /* (64 + 32) * 8 = 768 bits */
    for (int i = 0; i < 8; i++)
        acc[i] = (uint32_t)block[4 * i] << 24 | (uint32_t)block[4 * i + 1] << 16 | (uint32_t)block[4 * i + 2] << 8 |
                 block[4 * i + 3];
    for (long n = 1; n < iterations; n++) {
        if (!(n & 1023)) POLL(16384); /* --timeout applies inside a hash */
        for (int pass = 0; pass < 2; pass++) { /* inner, then outer, each from its saved pad state */
            for (int i = 0; i < 8; i++) st[i] = pass ? h.outer.h[i] : h.inner.h[i];
            sha256_compress(st, block);
            for (int i = 0; i < 8; i++) {
                block[4 * i] = (unsigned char)(st[i] >> 24);
                block[4 * i + 1] = (unsigned char)(st[i] >> 16);
                block[4 * i + 2] = (unsigned char)(st[i] >> 8);
                block[4 * i + 3] = (unsigned char)st[i];
            }
        }
        for (int i = 0; i < 8; i++) acc[i] ^= st[i];
    }
    for (int i = 0; i < 8; i++) {
        out[4 * i] = (char)(acc[i] >> 24);
        out[4 * i + 1] = (char)(acc[i] >> 16);
        out[4 * i + 2] = (char)(acc[i] >> 8);
        out[4 * i + 3] = (char)acc[i];
    }
}

/* a == b without stopping at the first difference (the lengths are not secret). */
int bytes_same(char *a, long alen, char *b, long blen)
{
    if (alen != blen) return 0;
    volatile unsigned char diff = 0; /* volatile: the loop must not be cut short by the compiler */
    for (long i = 0; i < alen; i++) diff = (unsigned char)(diff | (a[i] ^ b[i]));
    return diff == 0;
}

/* ---- the builtins of std.crypto ---- */

static Str *digest_str(char *d)
{
    return str_new(d, 32);
}

Str *crypto_sha256(Str *b)
{
    char d[32];
    sha256(b->data, b->len, d);
    return digest_str(d);
}

Str *crypto_hmac(Str *key, Str *msg)
{
    Hmac h;
    char d[32];
    hmac_key(&h, key->data, key->len);
    hmac_sha256(&h, msg->data, msg->len, d);
    return digest_str(d);
}

/* Spec 116: SHA-1 (src/sha1.c) for HMAC and the formats that require it (TOTP, older webhook signatures,
 * OAuth 1.0a); hashed into stack buffers, the result allocated last. */
Str *crypto_sha1(Str *b)
{
    Sha1 c;
    char d[20];
    sha1_start(&c);
    sha1_add(&c, b->data, b->len);
    sha1_end(&c, d);
    return str_new(d, 20);
}

/* Spec 116: HMAC-SHA1 (RFC 2104): a key over the 64-byte block is hashed first, then zero-padded. */
Str *crypto_hmac_sha1(Str *key, Str *msg)
{
    unsigned char k[64] = {0}, pad[64];
    char inner[20], d[20];
    Sha1 c;
    if (key->len > 64) {
        sha1_start(&c);
        sha1_add(&c, key->data, key->len);
        sha1_end(&c, (char *)k);
    } else {
        for (long i = 0; i < key->len; i++) k[i] = (unsigned char)key->data[i];
    }
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
    sha1_start(&c);
    sha1_add(&c, (char *)pad, 64);
    sha1_add(&c, msg->data, msg->len);
    sha1_end(&c, inner);
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
    sha1_start(&c);
    sha1_add(&c, (char *)pad, 64);
    sha1_add(&c, inner, 20);
    sha1_end(&c, d);
    return str_new(d, 20);
}

/* R0007 for a cost outside 1 to 10,000,000 (std.crypto checks stored texts before it calls). */
Str *crypto_pbkdf2(Str *pw, Str *salt, long iterations, Node *call)
{
    if (iterations < 1 || iterations > 10000000)
        rt_raise("R0007", msg("A password hash needs 1 to 10000000 iterations, found $1.", int_to_str(iterations), 0, 0),
                 std_user_call(call));
    char d[32];
    GC_ROOT(&pw); /* (POLL may collect) */
    GC_ROOT(&salt);
    pbkdf2_sha256(pw->data, pw->len, salt->data, salt->len, iterations, d);
    GC_UNROOT(2);
    return digest_str(d);
}

/* Spec 126: Ed25519 (RFC 8032) through Monocypher. The secret is the 32-byte seed; the 64-byte key
 * Monocypher signs with is derived from it on each call and wiped. std.crypto checks lengths first;
 * these only refuse to read past a short input. */
static int ed25519_expand(Str *seed, uint8_t secret[64], uint8_t pub[32])
{
    uint8_t s[32];
    if (seed->len != 32) return 0;
    for (int i = 0; i < 32; i++) s[i] = (uint8_t)seed->data[i];
    crypto_ed25519_key_pair(secret, pub, s); /* wipes s */
    return 1;
}

Str *crypto_ed25519_public(Str *seed)
{
    uint8_t secret[64], pub[32];
    if (!ed25519_expand(seed, secret, pub)) return str_new("", 0);
    crypto_wipe(secret, 64);
    return str_new((char *)pub, 32);
}

Str *crypto_ed25519_sign_msg(Str *seed, Str *msg)
{
    uint8_t secret[64], pub[32], sig[64];
    if (!ed25519_expand(seed, secret, pub)) return str_new("", 0);
    crypto_ed25519_sign(sig, secret, (const uint8_t *)msg->data, (size_t)msg->len);
    crypto_wipe(secret, 64);
    return str_new((char *)sig, 64);
}

/* False for a key or signature of the wrong length, a key that is not a curve point, or a signature
 * that does not check (Monocypher rejects a non-canonical S). */
int crypto_ed25519_verify(Str *pub, Str *msg, Str *sig)
{
    if (pub->len != 32 || sig->len != 64) return 0;
    return crypto_ed25519_check((const uint8_t *)sig->data, (const uint8_t *)pub->data, (const uint8_t *)msg->data,
                                (size_t)msg->len) == 0;
}

/* Spec 150: XChaCha20-Poly1305 through Monocypher, which wipes what it derives from the key. The sealed form is a
 * version byte, the nonce, the tag and the encrypted text. Monocypher reads and writes the values' own memory, so
 * no other copy of the key or the plain data is made here. std.crypto checks the key's length first. */
#define SEAL_VERSION 1
#define SEAL_HEAD (1 + 24 + 16)

Str *crypto_seal(Str *key, Str *plain, Str *context, Node *call)
{
    GC_ROOT(&key);
    GC_ROOT(&plain);
    GC_ROOT(&context);
    Str *nonce = io_entropy(24, call);
    GC_ROOT(&nonce);
    Str *s = alloc_obj(OBJ_STR, SEAL_HEAD + plain->len + 9);
    GC_UNROOT(4);
    s->len = SEAL_HEAD + plain->len;
    s->data[0] = SEAL_VERSION;
    mem_copy(s->data + 1, nonce->data, 24);
    crypto_aead_lock((uint8_t *)s->data + SEAL_HEAD, (uint8_t *)s->data + 25, (const uint8_t *)key->data,
                     (const uint8_t *)nonce->data, (const uint8_t *)context->data, (size_t)context->len,
                     (const uint8_t *)plain->data, (size_t)plain->len);
    return s;
}

/* One error for every cause, so that it tells a caller nothing. Nothing is decrypted unless the tag is right. */
Variant *crypto_unseal(Str *key, Str *sealed, Str *context)
{
    long n = sealed->len - SEAL_HEAD;
    if (n >= 0 && sealed->data[0] == SEAL_VERSION) {
        GC_ROOT(&key);
        GC_ROOT(&sealed);
        GC_ROOT(&context);
        Str *s = alloc_obj(OBJ_STR, n + 9);
        GC_UNROOT(3);
        s->len = n;
        const uint8_t *from = (const uint8_t *)sealed->data;
        if (!crypto_aead_unlock((uint8_t *)s->data, from + 25, (const uint8_t *)key->data, from + 1,
                                (const uint8_t *)context->data, (size_t)context->len, from + SEAL_HEAD, (size_t)n))
            return make_result(0, (long)s);
    }
    return make_result(1, (long)str_from_cstr("cannot unseal"));
}
