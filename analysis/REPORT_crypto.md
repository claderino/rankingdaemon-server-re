# REPORT Crypto library and its run-time use in RankingDaemon.exe

## 1. Summary

The binary contains a complete, statically linked C++ crypto library (namespace/class set
`Crypto`, `Rsa`, `RsaPublic`, `OaepEncoder`, `CryptoEncoder`, `Ripemd160`, `Ripemd128`,
`Aes128`, `Blowfish`, `Ctr`, `CryptoMode`, `NIC`). It supports:

* RIPEMD-160 (20-byte) and RIPEMD-128 (16-byte) hashes,
* AES-128 in ECB block form (software T-tables *and* AES-NI paths) plus a CTR-mode wrapper,
* Blowfish with the standard pi P-array/S-boxes,
* big-integer arithmetic (up to 0x400 words of 32 bits) and 1024-bit RSA with
  e=0x10001, OAEP-style encoding,
* a machine-fingerprint / licence verification facility built on all of the above
  (`RANK` + dotted IP + colon MAC address hashed with RIPEMD-160 and wrapped in AES-128).

**Bottom line for functional equivalence: none of this is on the daemon's packet path in the
shipped build.** The static call graph from all non-crypto modules into `Crypto.cpp` contains
exactly two edges:

1. `Network::Initialize` (`sub_30A50`, Network.cpp:0x67) calls `Crypto_Init`
   (`sub_3EA60`) once at start-up; the return value is **ignored** (`mov al,1` at 0x30B2A).
2. `DataManager::InitInstance` (`sub_02CC0`) calls `sub_49630`, which is merely a getter for
   the string `L"32"` (datareader version check), not a cryptographic operation.

All other crypto entry points (`sub_3DE70` licence verify, `sub_3E380` RSA/OAEP verify,
`sub_48200/0x48330` CTR encrypt/decrypt, `sub_455D0/0x45840` OAEP encode/decode,
`sub_45080` random-byte generator, …) have **no callers outside `Crypto.cpp`**, and
`sub_3DE70` (the only top-level licence verifier) has no callers at all (not even via a
vtable or code-pointer table). The per-packet "encryption hook" in `PacketBuffer` is an
optional virtual call on `Session+0x108`; that pointer is initialised to NULL in
`Session` construction (`sub_2CD70`) and is never written to a non-NULL value anywhere in
the image. The inverse hook uses `TrustedPacketBufferHandler::Handle` (`sub_349B0`), which
only validates the u16 header size (2..4000) and returns the packet unchanged.

Consequently **all three listeners (game, infogate, manage) carry plaintext packets** under
the shipped configuration: the wire format is `[u16 totalSize][u16 cmd][fields…]`, exactly
as described in AGENT_BRIEF.md. There is no config key, handshake byte or flag anywhere in
the daemon that can switch crypto on; if a caller ever installed an encoder object into
`Session+0x108`/`+0x120`, `sub_36490` would call its vtable slot `+0x20` to encrypt the
outbound body (and store the result at `Packet+0xfc8/+0xfc0`), but no such caller exists.

The two large `.rdata` blobs are algorithm constants, not encrypted payloads:
`0x62960..0x69900` is the concatenated Blowfish pi tables, AES T-tables/S-boxes, Rcon table,
bitmask table and the 128-byte RSA modulus; `0x9BE78..0x9D3E8` is high-entropy data with
**no code or data references at all** (UNVERIFIED: precise purpose; it is not used by the
crypto library, nor by any other identified function).

## 2. Functions

`RVA` = file offset in `mem/image.raw`, `size` = bytes. "Class" is from the RTTI/vftable
assignments in the pseudo-C; `global` means a free function in the library. Signatures are
inferred from the decompiler and from x64 register usage (this pointers are `param_1`).

| RVA | size | Inferred signature / purpose | Class |
|---|---:|---|---|
| 3DCE0 | 385 | `bool NIC_IsFingerprintValid(void *code, int len)` – walk global NIC list at `0xA0E90`, recompute machine fingerprint with `sub_3E140`, `memcmp` | NIC |
| 3DE70 | 675 | `int Crypto_VerifyLicense(ulonglong limit, short *blob, int len, void *out, uint *outLen, void *opt, uint optLen)` – top-level licence check, result codes 0..10 | global/Crypto |
| 3E140 | 574 | `int NIC_MakeFingerprint(uint ipMacSeed, void *out)` – `RANK`+IP+MAC, RIPEMD-160 then AES-128, 0x24→0x20 bytes | NIC |
| 3E380 | 868 | `int RsaPublic_VerifyBlob(short *blob, int len, int *out1, ulonglong *out2, void *hdr, uint *hdrLen, void *body, uint *bodyLen, void *tail, uint *tailLen)` | RsaPublic |
| 3E6F0 | 139 | `NIC* NIC_GetInstance()` – malloc(0x18), vtable `NIC`, enumerate adapters, singleton at `0xA0E90` | NIC |
| 3E780 | 51 | `NIC* NIC_Dtor(NIC*)` | NIC |
| 3E7C0 | 583 | `int NIC_EnumAdapters()` – `GetAdaptersInfo`, store 12-byte records {6 MAC bytes, u32 IP} | NIC |
| 3EA10 | 48 | `BigInt* bi_set_one(BigInt*)` – sign=1, bits=32, zero 0x200 bytes | BigInt (global) |
| 3EA40 | 17 | `void bi_clear_limbs(BigInt*)` | BigInt (global) |
| 3EA60 | 108 | `bool Crypto_Init()` – refcount `0xA0F08`, `srand(_time64(0))`, select AES implementation, init per-thread CTR/AES RNG, seed it | global/Crypto |
| 3EAD0 | 328 | `Rsa* Rsa_Ctor(Rsa*)` – vtables Rsa/OaepEncoder/Ripemd128, e=0x10001 (17 bits) | Rsa |
| 3EC30 | 882 | `bool RsaPublic_PublicOp(RsaPublic*, BigInt *out, void *in, int len, BigInt *sig, uint *sigLen)` – OAEP encode + modexp | RsaPublic |
| 3EFB0 | 850 | `bool Rsa_PrivateOp(Rsa*, BigInt *out, void *in, int len, void *out2, uint *outLen)` – modexp + OAEP decode | Rsa |
| 3F310 | 166 | `RsaPublic* RsaPublic_Ctor(RsaPublic*)` | RsaPublic |
| 3F3C0 | 163 | `void RsaPublic_Ctor2(RsaPublic*)` – same assignments, no return | RsaPublic |
| 3F470 | 202 | `bool RsaPublic_SetModulus(RsaPublic*, uint *be, int len, uint bits)` | RsaPublic |
| 3F540 | 94 | `bool RsaPublic_Encrypt(RsaPublic*, void *in, int len, void *out, int *outLen)` → `sub_3EC30` | RsaPublic |
| 3F5A0 | 94 | `bool RsaPublic_Decrypt(RsaPublic*, void *in, int len, void *out, int *outLen)` → `sub_3EFB0` | RsaPublic |
| 3F610 | 5553 | `void ripemd160_compress(uint h[5], uint X[16])` – 80 rounds, two 5-word lines, K=5a827999/6ed9eba1/8f1bbcdc/a953fd4e, parallel line 50a28be6/5c4dd124/6d703ef3/7a6d76e9 | Ripemd160 |
| 40BE0 | 694 | `bool RIPEMD160_Hash(void *obj, void *data, uint len, void *out20, int *outLen)` – IV 67452301/efcdab89/98badcfe/10325476/c3d2e1f0, little-endian pad/length | Ripemd160 |
| 40EC0 | 61 | `Aes128* Aes128_Ctor(Aes128*)` – vtable `0x90B08`, zero 2×0xb0 | Aes128 |
| 40F00 | 51 | `void Aes128_ClearKeys(Aes128*)` | Aes128 |
| 40F50 | 25 | `void Aes128_EncryptDispatch()` – indirect call through pointer `0xA09C8` | Aes128 |
| 40F70 | 25 | `void Aes128_DecryptDispatch()` – indirect call through pointer `0xA09D0` | Aes128 |
| 40F90 | 166 | `void AES_SelectImplementation()` – CPUID.1:ECX bit 25 (AES-NI); pointers `0xA09C8/0xA09D0/0xA09D8` | global |
| 41040 | 181 | `void CryptoMode_DestroyCipher(CryptoMode*)` – dispatch on cipher id 3=AES128, 4=Blowfish, 0x41/0x51 | CryptoMode |
| 41100 | 123 | `void bi_norm(BigInt*)` – recompute bit length using bitmask table `0x68E40` | BigInt |
| 41180 | 60 | `void bi_mul_small_copy(BigInt *dst, BigInt *src, int m)` | BigInt |
| 411C0 | 209 | `void bi_set_i64(BigInt*, signed long long)` | BigInt |
| 412A0 | 146 | `bool bi_set_be(BigInt*, void *bytes, uint len)` – big-endian import (max 0x200) | BigInt |
| 41340 | 87 | `int bi_cmp(BigInt *a, BigInt *b)` – -1/0/1 | BigInt |
| 413A0 | 3739 | `void bi_modexp(BigInt *r, BigInt *base, BigInt *e, BigInt *n)` – Montgomery exponentiation | BigInt |
| 42240 | 4223 | `void bi_modinv(BigInt *r, BigInt *a, BigInt *m)` – extended Euclid / inverse | BigInt |
| 432C0 | 1439 | `void bi_mont_mul(BigInt *r, BigInt *a, BigInt *m, int *inv)` – Montgomery/Barrett product | BigInt |
| 43860 | 303 | `void bi_gcd(BigInt *r, BigInt *a, BigInt *b)` | BigInt |
| 43990 | 313 | `void bi_sub(BigInt *r, BigInt *a, BigInt *b)` – signed | BigInt |
| 43AD0 | 407 | `void bi_mul(BigInt *r, BigInt *a, BigInt *b)` | BigInt |
| 43C70 | 2698 | `void bi_divmod(BigInt *a, BigInt *b, BigInt *q, BigInt *r)` – Knuth algorithm D | BigInt |
| 44700 | 356 | `void bi_shl(BigInt *r, BigInt *a, uint bits)` | BigInt |
| 44870 | 490 | `void bi_shr(BigInt *r, BigInt *a, uint bits)` | BigInt |
| 44A60 | 122 | `void bi_pow2(BigInt *r, uint n)` | BigInt |
| 44AE0 | 347 | `void bi_square(BigInt *r, BigInt *a)` | BigInt |
| 44C40 | 334 | `void bi_add(BigInt *r, BigInt *a, BigInt *b, int sign)` | BigInt |
| 44D90 | 373 | `void bi_sub_abs(BigInt *r, BigInt *a, BigInt *b, int sign)` | BigInt |
| 44F10 | 169 | `void bi_shift_words(BigInt *r, BigInt *a, int words, bool zero)` | BigInt |
| 44FC0 | 50 | `CryptoMode* CryptoMode_Dtor(CryptoMode*)` – frees embedded cipher via `sub_41040` | CryptoMode |
| 45000 | 116 | `Ctr* Crypto_GetThreadRNG()` – TLS slot +8, malloc(0x1e0), vtable `Ctr` @0x90B78, inner `Aes128` @+0x70 | global |
| 45080 | 150 | `bool Crypto_RandomBytes(void *buf, int len)` – CTR keystream via vtable `+0x10` | global |
| 45120 | 171 | `bool Crypto_SeedRNG(Ctr*)` – 128 bytes from `rand()`, RIPEMD-160, set key via hash vtable `+8` | global |
| 451D0 | 173 | `bool Crypto_HashSeed(Ctr*, void *seed128)` – hash 0x94 bytes with RIPEMD-160 | global |
| 452A0 | 227 | `void be32_pack(void *in, int len, uint *out, int outLen)` – byte↔u32 reorder | BigInt util |
| 45390 | 212 | `void be32_unpack(void *in, int len, uint *out, int outLen)` | BigInt util |
| 45470 | 45 | `bool OaepEncoder_Encode(OaepEncoder*, …)` → `sub_455D0` | OaepEncoder |
| 454A0 | 24 | `bool OaepEncoder_Decode(OaepEncoder*, …)` → `sub_45840` | OaepEncoder |
| 454C0 | 112 | `CryptoEncoder* CryptoEncoder_Ctor(CryptoEncoder*)` | CryptoEncoder |
| 45530 | 158 | `bool OaepEncoder_Init(OaepEncoder*, int modulusBits)` – EM length, reserved area | OaepEncoder |
| 455D0 | 623 | `bool RSAES_OAEP_encode(...)` – label from global `0xA09E0` (16 bytes default), MGF1 via `sub_494D0`, 0x01 delimiter, big-endian output | OaepEncoder |
| 45840 | 525 | `bool RSAES_OAEP_decode(...)` – reverse byte order, unmask, scan 0x00/0x01, output msg | OaepEncoder |
| 45A50 | 589 | `void AES_ExpandKey(u8 *roundKeys, u8 *key, int len)` – Rcon table `0x689B0`, S-box `0x659B0`, up to 14 rounds | Aes128 (sw) |
| 45CA0 | 462 | `void AES_ExpandInvKey(u8 *invKeys, u8 *roundKeys)` – inverse S-box `0x681B0` | Aes128 (sw) |
| 45E70 | 1396 | `void AES_EncryptBlock_sw(uint out[4], uint in[4], uint *keys)` – Te0..Te3 `0x639B0..0x651B0` | Aes128 (sw) |
| 463F0 | 1396 | `void AES_DecryptBlock_sw(uint out[4], uint in[4], uint *keys)` – Td0..Td3 `0x661B0..0x679B0` | Aes128 (sw) |
| 46970 | 73 | `bool Aes128_SetKey_sw(Aes128*, void *key, int len)` – len≥16 else error 5 | Aes128 (sw) |
| 469C0 | 279 | `bool Aes128_Encrypt_sw(Aes128*, void *in, int len, void *out, int *outLen)` | Aes128 (sw) |
| 46AE0 | 183 | `bool Aes128_Decrypt_sw(Aes128*, void *in, int len, void *out, int *outLen)` | Aes128 (sw) |
| 46BA0 | 285 | `bool Aes128_SetKey_ni(...)` – `aeskeygenassist` rcon 1,2,4,8,10,20,40,80,1b,36; derive inverse keys with `aesimc` | Aes128 (NI) |
| 46CF0 | 311 | `bool Aes128_Encrypt_ni(...)` – 9×`aesenc` + `aesenclast` | Aes128 (NI) |
| 46E30 | 199 | `bool Aes128_Decrypt_ni(...)` – 9×`aesdec` + `aesdeclast` | Aes128 (NI) |
| 46F30 | 248 | `void BF_EncryptPair(uint *L, uint *R, uint *P_S)` – Blowfish F with tables at obj+0x45c/+0x5c/+0x85c/+0xc5c | Blowfish |
| 47030 | 234 | `void BF_DecryptPair(uint *L, uint *R, uint *P_S)` – reverse P-array | Blowfish |
| 47120 | 53 | `void BF_Reset(Blowfish*)` – P[0]=0xffffffff, zero limbs, copy 0x1000 S-box bytes | Blowfish |
| 47160 | 1223 | `bool Blowfish_SetKey(Blowfish*, void *key, int keyLen, int ivLen)` – pi P-array constants + S-boxes from `0x629B0`, key XOR cycle, 521 Feistel iterations | Blowfish |
| 47630 | 307 | `bool Blowfish_Encrypt(Blowfish*, void *in, int len, void *out, int *outLen)` – 8-byte blocks | Blowfish |
| 47770 | 246 | `bool Blowfish_Decrypt(Blowfish*, void *in, int len, void *out, int *outLen)` | Blowfish |
| 47870 | 362 | `void bi_modinv_small(BigInt *r, BigInt *m)` – inverse mod 2^k (`sub_44A60`) | BigInt |
| 479E0 | 510 | `void bi_muladd(BigInt *r, BigInt *a, int m)` | BigInt |
| 47BE0 | 722 | `void bi_square_full(BigInt *r, BigInt *a)` | BigInt |
| 47EC0 | 216 | `void bi_mul_small_inplace(BigInt *r, uint m)` | BigInt |
| 47FA0 | 604 | `void bi_mul_full(BigInt *a, BigInt *b, BigInt *r)` | BigInt |
| 48200 | 290 | `bool Ctr_Init(Ctr*, cipher*, key, keyLen, iv, ivLen, offset)` – encrypt counter, set cipher id 3/4 | Ctr |
| 48330 | 180 | `bool Ctr_Xor(Ctr*, u8 *in, int len, u8 *out)` – counter keystream XOR, increment big-endian counter | Ctr |
| 483F0 | 26 | `void CryptoMode_ReleaseVtbl(CryptoMode*)` | CryptoMode |
| 48410 | 3596 | `void ripemd128_compress(uint h[4], uint X[16])` – 64 rounds, K=5a827999/6ed9eba1/8f1bbcdc/a953fd4e + parallel line | Ripemd128 |
| 49220 | 675 | `bool RIPEMD128_Hash(void*, void*, uint len, void *out16, int *outLen)` – IV 67452301/efcdab89/98badcfe/10325476 | Ripemd128 |
| 494D0 | 350 | `long MGF1(void *state, void *seed, int seedLen, u8 *out, int outLen)` – loops hash with 4-byte counter, ≤0x400 bytes per call | global |
| 49630 | 8 | `wchar_t *DataReader_GetVersion(void)` → `L"32"` @`0x69C00` (**not** crypto) | datareader |

`Crypto.cpp.c` actually contains 86 functions (the brief guessed 88); three small helpers
(`sub_40EA0/0x40EB0/0x45280` and others) were grouped into `unknown.c` by Ghidra.

## 3. Data structures

### 3.1 Classes / vtables (addresses are RVAs of the vftable arrays in `.rdata`)

Vtable bases were obtained from the RIP-relative `lea` that stores the vtable pointer in each
constructor. Slot numbers are qword indices from that base; a few slots are shared thunks
whose exact class ownership could not be established (marked `?`).

| vftable | class | observed slots (index → function) |
|---|---|---|
| 0x90978 | Ripemd160 | 7→`d_092670`, 8→`sub_3E780`; earlier slots are data because the array start is ambiguous — UNVERIFIED |
| 0x90990 | CryptoHash (base) | 4→`d_092670`, 5→`sub_3E780`; ambiguous |
| 0x909B8 | NIC | 0→`sub_3E780` (dtor); rest are string data — the NIC object only uses slots 0, +8, +0x10 in code |
| 0x90A48 | Rsa | 5→`sub_3DCC0`, 9→`d_0926E8`, 10→`sub_3F470`, 12→`sub_3EC20` |
| 0x90A98 | RsaPublic | 0→`sub_3F470`(SetKey), 1→`sub_35450`, 2→`sub_3EC20`, 5→`sub_3DCC0`, 6→`sub_3F540`(Encrypt), 7→`sub_3F5A0`(Decrypt), 8→`sub_3F310` |
| 0x90AE8 | Ripemd128 | 0→`sub_3F600`, 1→`sub_3DCB0`, 2→`sub_40BE0` |
| 0x90B08 | Aes128 | 0→`d_040F40`(dtor), 1→`sub_40F00`, 3/4→`d_040EA0`, 5→`d_040EB0`(block size), 6→`sub_40F50`(Encrypt), 7→`sub_40F70`(Decrypt) |
| 0x90B50 | CryptoMode | 0→`sub_44FC0`, 5→`sub_44FC0`, 6→`sub_48200`(Init), 7→`sub_48330`(XOR), 8→`sub_483F0` |
| 0x90B78 | Ctr | 0→`sub_44FC0`, 1→`sub_48200`, 2→`sub_48330`, 3→`sub_483F0` |
| 0x90BA0 | CryptoEncoder | 5→`sub_454C0`, 6→`sub_45530`, 7→`sub_45470`(Encode), 8→`sub_454A0`(Decode) |
| 0x90BC8 | OaepEncoder | 0→`sub_454C0`, 1→`sub_45530`, 2→`sub_45470`, 3→`sub_454A0`, 6→`sub_47160`, 7→`sub_47120`, 12→`sub_47630`, 13→`sub_47770` |
| 0x90BF8 | Blowfish | 0→`sub_47160`(SetKey), 1→`sub_47120`(Reset), 6→`sub_47630`(Enc), 7→`sub_47770`(Dec) |
| 0x90C40 | Crypto (base) | 2→`sub_49220` (RIPEMD-128 Hash) |
| 0x7ED20 | TrustedPacketBufferHandler | 0→`sub_46F10`, 1→`sub_34930`, 2→`sub_34980`, 3→`sub_35450`, 4→`sub_59830`, **5 (offset 0x28)→`sub_349B0` = Handle()** |

RTTI names in `.data`: `0x9FD88 .?AVNIC@@`, `0x9FDA8 .?AVRsaPublic@@`,
`0x9FDC8 .?AVRsa@@`, `0x9FDE8 .?AVCrypto@@`, `0x9FE08 .?AVRipemd160@@`,
`0x9FE28 .?AVCryptoHash@@`, `0x9FE50 .?AVAes128@@`, `0x9FE70 .?AVCtr@@`,
`0x9FE90 .?AVCryptoMode@@`, `0x9FEB8 .?AVOaepEncoder@@`,
`0x9FEE0 .?AVCryptoEncoder@@`, `0x9FF08 .?AVBlowfish@@`, `0x9FF28 .?AVRipemd128@@`.

### 3.2 Object layouts (offsets from `this`)

* **NIC singleton** (`0xA0E90`, malloc 0x18): +0 vtable, +4 `int count`, +8 `int capacity`
  (init −1), +0x10 pointer to array of 12-byte records. Each record:
  bytes 0..5 = MAC from `IP_ADAPTER_INFO.Address[0..5]`, bytes 8..11 = u32 IPv4 address
  parsed from the adapter's `Description` string `"%u.%u.%u.%u"` (sub_3E7C0 lines 502-541).

* **BigInt** (used by all RSA helpers): +0 `int sign` (+1/−1), +4 `int bitCount`,
  +8…+0x208 = 128 dwords (0x200 bytes) of little-endian 32-bit limbs. Capacity 0x400 bits.

* **Aes128** (size ≥0x1e0): +0 vtable, +8 error code, +0x10/+0xc0 round keys (2×0xb0),
  +0x160 inverse keys. Software/NI dispatch pointers live in globals, not in the object.

* **Blowfish** (size ≥0x105c): +0 vtable, +8 error, +0x10 `int rounds` (key-byte length),
  +0x14 P-array (18 dwords, 0x48 bytes), +0x5c S-boxes (0x1000 bytes);
  +0x45c/+0x85c/+0xc5c are S-box 1/2/3 used by the F function.

* **Ctr** (TLS object, malloc 0x1e0): +0 xor buffer, +0x18 counter low u64, +0x20 counter
  high u64 (−1), +0x30 vtable `Ctr` @0x90B78, +0x38/+0x40 len/cap, +0x70 embedded
  `Aes128` (vtable @0x90B08), +0xf0 flag, +0xf8 spare.

* **CryptoEncoder/OaepEncoder** (sub_454C0): +0 vtable, +8 error, +0xc hash-object ptr
  (RIPEMD-128), +0x10..+0x1fc hash working state, +0x20 max EM len, +0x24 msg len,
  +0x68 algorithm ptr, +0x170 hash output length (0x10).

* **Session** (relevant fields only): +0x68 session id, +0xe0 buffer object, +0xe8
  packet-handler object (**TrustedPacketBufferHandler**), +0x108 **optional encryptor
  (`NULL` forever)**, +0x110/+0x118 spare, +0x120 **optional second encryptor (`NULL`)**.

* **Packet** (relevant): +0x1e body bytes, +0x20 u16 `size`, +0xfc0 length of encrypted
  copy, +0xfc8 pointer to encrypted copy, +0xfd0 next packet in list.

### 3.3 PacketBuffer encrypt path (sub_36490, PacketBuffer.cpp:0x3c7)

```
if (encryptor != NULL):
  for each packet in list:
    if packet.encryptedCopy == NULL:
       cap = 0xfa2
       if secondEncryptor != NULL:
          n = *(u16*)(packet+0x20) - 2
          secondEncryptor->vtbl[+8](secondEncryptor, packet+0x22, &n, &tag)  // optional MAC
       rc = encryptor->vtbl[+0x20](encryptor, packet+0x1e, &capOut, bodyLen, tag)
       if rc != 0: LogWrite(0, ..., "PacketBuffer, cannot ecrypt packet, error-code:%d", rc); return false
       packet.encryptedCopy = packet+0x1e; packet.encryptedLen = capOut
return true
```
Both hook pointers are NULL in all sessions, so the loop body never runs.

## 4. Externally visible behaviour

* **Start-up**: `RankingDaemon::InitInstance` → `Network::Initialize` (`sub_30A50`)
  → creates the IOCP, starts worker threads, reads global `0xA0EC8`; if it is `<=0` it is
  set to `4000` and `sub_3EA60` (crypto init) is called once. The function then returns
  `true` unconditionally. If `0xA0EC8 > 0` already (a second call / non-fresh global), it
  logs at level 0: `source\Network.cpp,103,` `"Crypt Module initialized failed(%d)"`, arg
  `4`, and returns `false`; the daemon then logs
  `"[RankingDaemon], …; failed to initialize network"` and aborts initialisation.
  The message is a *double-initialisation guard*, not a crypto self-test failure.

* `sub_3EA60` itself: increments refcount at `0xA0F08` (lock xadd); on the first call only,
  seeds `srand((unsigned)__time64(0))`, calls `AES_SelectImplementation`, calls
  `Crypto_GetThreadRNG()` twice (idempotent), then `Crypto_SeedRNG()`. It returns the seed
  result, but Network discards it. **No log record is produced by crypto init on the
  success path.**

* **No licence check is performed at start-up.** `sub_3DE70` has zero callers; the NIC
  list at `0xA0E90` is populated only if `NIC_GetInstance()` is called, which also has no
  callers outside `Crypto.cpp`. The strings `"RANK"`, `"%03d.%03d.%03d.%03d"`,
  `"%02X:%02X:%02X:%02X:%02X:%02X"` only appear inside `sub_3E140`.

* **Wire packets (all three ports)**: unchanged from the brief — `[u16 size][u16 cmd]`
  followed by fields encoded per the ASCII format strings. The receive path
  `sub_2CDE00` calls the handler at `Session+0xe8` slot `0x28`, i.e.
  `TrustedPacketBufferHandler::Handle` (`sub_349B0`): it checks `1 < bytesReceived`,
  `2 <= header->size <= 4000`, `header->size <= bytesReceived`, then returns the packet
  pointer. **No decryption, no authentication, no sequence check.** On invalid size it
  logs `"== CRASH == [session], TrustedPacketBufferHandler; invalid packet size,
  id:%I64X, header->size:%d"` (PacketBufferHandler.cpp:0x3f) and asserts.

* **Send path**: all sends funnel through `Session_SendPacket`/`Session_SendPacketPtr`
  (`sub_2E0F0`/`sub_2E090`) or `Channel::SendPacketPtr` (`sub_31D30`), which all call
  `sub_36490` first. With a NULL encryptor this is a no-op and the plaintext body is
  queued to `WSASend` by `Connection` (`sub_3CE30`/`sub_2E410`).

* **Config keys** (table at `0x9F768`, decoded from UTF-16 names):
  `path`, `root-path`, `data-path`, `log-path`, `config-path`,
  `transaction-log-path`, `cert-file`, `worker-thread`, `max-world`, `dump-type`,
  `timer-interval`, `timer-max-time`, `world-listen-port` (default 12510),
  `infogate-listen-port` (default 12520), `manage-listen-port` (default 32510),
  `service-world-id`, `max-ranking-list-count-per-contents`, `max-ranking-count`,
  `max-search-count-one-time`, `pc-list-hash-count`, `ranking-list-update-period`,
  `accumulate-season-interim-score-period`, `skip-list-ex-max-level`,
  `skip-list-ex-prob`, `skip-list-ex-max-node-count`.
  There is **no key** that enables/disables encryption, sets a key, or selects a cipher.
  `cert-file` is never referenced by any recovered function (UNVERIFIED: whether the
  config parser simply logs it). The shipped XML files (`game-list.config.xml`,
  `infogate-list.config.xml`, plus the daemon config) set the listen ports to 22501,
  22502 and 32500; the binary only stores the defaults above.

* **Log lines involving crypto** (verbatim format strings with RVA):
  `0x8CE70 W "Crypt Module initialized failed(%d)"`;
  `0x8E470 W "PacketBuffer, cannot ecrypt packet, error-code:%d"`;
  `source\Session.cpp:0x3c4 W "[session], packet handler failed, id:%I64x, this:%p, port-running:%s"`;
  `source\PacketBufferHandler.cpp:0x3f W "== CRASH == [session], TrustedPacketBufferHandler; invalid packet size, id:%I64X, header->size:%d"`.
  There is no "cannot decrypt packet" string in the image.

## 5. Algorithms

### 5.1 `Crypto_Init` (sub_3EA60) — pseudocode, preserving order

```
lock xadd [0xA0F08], eax with addend 1; old = eax-1; count = old+1
if count > 1: return true                      // idempotent
srand((uint)_time64(NULL))
AES_SelectImplementation()                     // CPUID.1:ECX bit25 -> AES-NI or T-tables
if !Crypto_GetThreadRNG(): return false        // allocates TLS Ctr+Aes128
if !Crypto_GetThreadRNG(): return false        // second call is a no-op
return Crypto_SeedRNG(tls->ctr)                 // tail-call at 0x3EAC7
```

`Crypto_SeedRNG` (sub_45120): fill `u8 seed[128]` with the low byte of 128 successive
`rand()` calls; hash `seed` (plus a 0x14-byte prefix area, total 0x94 bytes) with
RIPEMD-160 (`sub_451D0`); call hash-object vtable `+8` to install the 20-byte digest as the
AES key of the embedded `Aes128` (CTR mode); returns success. This gives a
*non-cryptographic, time-seeded* keystream generator that is initialised but never read
outside OAEP encoding.

### 5.2 `AES_SelectImplementation` (sub_40F90)

```
if ptrs[0xA09C8] == NULL:
   if (cpuid(1).ecx >> 25) & 1 == 0:
      ptr[0xA09C8] = sub_46970   // software SetKey
      ptr[0xA09D0] = sub_469C0   // software Encrypt
      ptr[0xA09D8] = sub_46AE0   // software Decrypt
   else:
      ptr[0xA09C8] = sub_46BA0   // AES-NI SetKey (aeskeygenassist)
      ptr[0xA09D0] = sub_46CF0   // AES-NI Encrypt (aesenc/aesenclast)
      ptr[0xA09D8] = sub_46E30   // AES-NI Decrypt (aesdec/aesdeclast)
```

### 5.3 Machine fingerprint (sub_3E140), unused at run time

```
if out == NULL: return 1
u8 buf[0x24];
*(u32*)buf = 'RANK'                      // 0x4b4e4152 little-endian
sprintf_s(buf+4,  0x10, "%03d.%03d.%03d.%03d")        // IPv4 from NIC record
sprintf_s(buf+16, 0x12, "%02X:%02X:%02X:%02X:%02X:%02X") // MAC from NIC record
RIPEMD160_Hash(buf, 0x24, digest20, &len)             // len becomes 0x14
AES128_SetKey(&aes, digest20, 0x14?)                  // via ptr 0xA09C8
AES128_Encrypt(&aes, &local_88 /* 0x24 bytes */, out) // via ptr 0xA09D0
RIPEMD160_Hash(encrypted, 0x30, out20, &len)          // 0x20 output
return 0 on success, 2 on any error
```

### 5.4 Licence verification (sub_3DE70 → sub_3E380), unused at run time

```
if blob == NULL: return 2
if minLen < 1000: return 3
rc = sub_3E380(blob, minLen, algs, ...)
switch rc:
  case 0: if out1==NULL -> 5; if field == 0x11 and param==0 -> 9;
          if magic != 0x9679f76f and magic <= limit -> 10;
          if !NIC_IsFingerprintValid(fingerprint, 0x20) -> 9;
          return 0
  case 2,5,6,7: return 4
  case 3: return 5
  case 8: return 6
  case 9: return 7
  default: return 1
```

`sub_3E380` checks `blob[0] == (short)0xCEB1` (pseudo-C `-0x314f`) and
`blob[1] == 6`, hashes 0x380 bytes with RIPEMD-160 and compares the first 0x20 bytes,
builds a 1024-bit big integer from the 128-byte modulus at `0x690D4`, sets exponent
`0x10001`, performs the public operation, and splits the result into a 64-bit field, a
4-byte field and two variable-length byte fields. All error paths `memset` the caller's
output buffer.

### 5.5 OAEP encode/decode (sub_455D0 / sub_45840), not reached from daemon code

`EM = 0x00 || mask(seed, hLen) || seed || mask(DB, mLen) || DB`, with `hLen=0x10`
(RIPEMD-128), label default = 16 bytes at global `0xA09E0`, MGF1 counter big-endian,
`sub_494D0` caps each hash call at 0x400 input bytes. Decode reverses byte order,
recovers `seed`, verifies the `0x01` delimiter after zero padding and copies the message.

### 5.6 AES / Blowfish / hashes (all standard)

* AES-128: 10 rounds, key expansion via `0x689B0` Rcon (1,2,4,8,0x10,0x20,0x40,0x80,
  0x1b,0x36) and S-box `0x659B0`; encryption with Te0..Te3 (`0x639B0`, `0x641B0`,
  `0x649B0`, `0x651B0`) plus final S-box; decryption with Td0..Td3 (`0x661B0`,
  `0x669B0`, `0x671B0`, `0x679B0`) plus inverse S-box `0x681B0`; AES-NI path uses the
  equivalent instructions. All tables are stored as 8-byte slots with the 32-bit value
  in the low half. Block size 16, no chaining in the block primitives; the only chaining
  available is the CTR wrapper (big-endian counter, `sub_48330`).
* Blowfish: P-array = first 18 pi words stored as immediates in `sub_47160`
  (0x243f6a88, 0x85a308d3, 0x13198a2e, 0x03707344, …); S-boxes copied from `0x629B0`
  (0x1000 bytes, first entry `0xd1310ba6`); key applied by XOR-cycling key bytes over
  the 18 P words, then 521 Feistel iterations; 8-byte blocks.
* RIPEMD-160: two 5-word lines, 80 rounds, IV 67452301/efcdab89/98badcfe/10325476/
  c3d2e1f0, output 20 bytes little-endian. RIPEMD-128: 64 rounds, 4 words, output 16 bytes.
* BigInt: radix 2^32 limbs, sign in word 0, bit count in word 1; all modular arithmetic
  uses the 32-entry MSB mask table at `0x68E40` (`0x80000000, 0x40000000, …, 1`) to
  normalise bit lengths.

## 6. Constants, enums, result codes, strings

| Item | Value / location | Meaning |
|---|---|---|
| RSA modulus | `0x690D4`, 128 bytes big-endian, `EF 95 C8 3B 1E 66 D2 FA …` | embedded 1024-bit public modulus |
| RSA exponent | `0x10001` (17 bits), set in `sub_3EAD0` | fixed public exponent |
| Licence magic/version | `(u16)0xCEB1`, `(u16)6` at blob+0 | checked by `sub_3E380` |
| Licence hash length | 0x380 bytes, RIPEMD-160 digest 0x20 bytes | blob integrity |
| `0x9679f76f` | compared in `sub_3DE70:0x3DFB5` | magic field of decrypted licence record |
| Error codes `sub_3DE70` | 0 ok, 1 unknown, 2 null blob, 3 short buffer, 4 RSA/hash failure, 5 wrong field, 6/7 empty fields, 9 fingerprint/magic mismatch, 10 out-of-range | see §5.4 |
| Error codes `sub_3E380` | 1 bad params, 2 bad magic, 3 bad version, 4 hash mismatch, 5 setup fail, 6 RSA fail, 7/8 missing fields | |
| Cipher ids | 3 = Aes128, 4 = Blowfish, 0x41/0x51 = special (sub_41040) | `sub_41040` |
| Hash sizes | RIPEMD-160 = 0x14, RIPEMD-128 = 0x10 | |
| Bitmask table | `0x68E40..0x68EBF` (32 dwords) | MSB masks |
| Blowfish P-array | `0x62960..0x629A7` (18 dwords of pi) | also stored as code immediates |
| Blowfish S-boxes | `0x629B0..0x639AF` (4096 bytes, first `A6 0B 31 D1`) | pi digits |
| AES tables | `0x639B0..0x689AF` (10 × 2048 bytes) | Te/Se/Td/Si |
| Rcon table | `0x689B0..0x689FF` (1,2,4,8,0x10,0x20,0x40,0x80,0x1b,0x36 as qwords) | key expansion |
| Config default `0x629AC` | dword `0x64` = 100 | `max-world` default (sits immediately before S-boxes) |
| Datareader version | `0x69C00` wide `L"32"` | checked by `sub_02CC0` |
| Certificate config | key `"cert-file"` at `0x7C430` | no consumer found — UNVERIFIED |
| High-entropy blob | `0x9BE78..0x9D3E8`, 5488 bytes, Shannon H≈7.85 | no references — UNVERIFIED |

## 7. Interfaces used from / provided to other subsystems

### 7.1 Complete call graph from non-crypto modules into `Crypto.cpp`

| Caller | Site | Callee | When | Result used? |
|---|---|---|---|---|
| `Network::Initialize` `sub_30A50` | asm `0x30B25` | `sub_3EA60` `Crypto_Init` | once, after IOCP + worker threads, before any port is opened | **No** — `mov al,1` at 0x30B2A |
| `DataManager::InitInstance` `sub_02CC0` | line 25 | `sub_49630` | once, to compare datareader version with `L"32"` | Yes (log only on mismatch) |
| *none* | — | `sub_3DE70`, `sub_3E380`, `sub_3E140`, `sub_48200`, `sub_48330`, `sub_455D0`, `sub_45840`, `sub_45080`, `sub_40BE0`, `sub_49220`, AES/Blowfish/RSA primitives | — | never invoked from daemon code |

Inside `Crypto.cpp` the only reachable chain at run time is
`sub_3EA60 → {sub_40F90, sub_45000, sub_45120 → sub_451D0 → sub_40BE0 → sub_3F610}`.
The TLS RNG object is then dormant.

### 7.2 Packet-level interface (framework → framework, crypto hook is dead)

| Sender | Code | Hook |
|---|---|---|
| `Session_SendPacket` (`sub_2E0F0`, Packet.cpp:0xf6) | `FUN_7ff6bf9d6490(packet, session[0x108], session[0x120])` | both NULL → no-op |
| `Session_SendPacketPtr` (`sub_2E090`, Session.cpp:0x458) | same | both NULL |
| `Channel::SendPacketPtr` (`sub_31D30`, Channel.h:0x34) | same on `session = channel->vtbl[+0x30]()` | both NULL |
| `HandleRankingInfoGate_HelloReq` (`sub_08F00`, InfoGatePacketHandler.cpp:0x86) | same, for reply packet | both NULL |
| Receive path `sub_2CDE00` (Packet.cpp:0x235) | `handler->vtbl[+0x28]` = `sub_349B0` TrustedPacketBufferHandler::Handle | validates size, returns plaintext |

### 7.3 What each listener does with the result

| Listener | Port (shipped config) | `Network::OpenPort(portId, portNumber, handlerType, handlerList, out, hint)` call site | Traffic |
|---|---|---|---|
| game ("world") | 22501 | `(2, cfg+0x44, 2, game handler list, …, serviceWorldId+1)` at RankingDaemon.cpp:0x267 | plaintext |
| infogate | 22502 | `(3, cfg+0x48, 2, infogate handler list, …, 0)` at RankingDaemon.cpp:0x23c | plaintext |
| manage | 32500 | `(1, cfg+0x4c, 3, `PTR_LAB_7ff6bfa1ed58`, …, 0)` at RankingDaemon.cpp:0x20d | plaintext |

`handlerType` must be 2 or 3 (assert at Network.cpp:0xaf); the first argument is the port
slot id, not a cipher selector. The last argument is a worker/queue hint (`sub_30E80`
derives an index from `g_network->count*2+1` when it is 0); it is not a crypto flag.
No handshake message negotiates encryption; `HelloReq` packets on the game and infogate
ports only exchange version/cluster IDs (`"hhh"` etc., see other reports).

## 8. Open questions / UNVERIFIED

* **UNVERIFIED: exact purpose of `0x9BE78..0x9D3E8` (5488 bytes).** The bytes are
  high-entropy (H≈7.85), the region spans the end of `.rdata` and the start of `.data`,
  and *no* function's `calls`, `data`, `codeptr` or RIP-relative operand in the full
  disassembly references any address in it. It is therefore not the embedded RSA modulus,
  not an AES/Blowfish table, and not decrypted by any recovered code. It could be leftover
  packed/obfuscated third-party data or a licence blob consumed by an external DLL, but
  the shipped daemon never reads it. No key, IV, hash or seed is taken from this range.
* **UNVERIFIED: precise vtable slot numbering for Ripemd160/CryptoHash/NIC** — several
  observed slots point to ASCII strings, indicating the array bases I derived are shifted
  by one qword; the class-level use is clear from the constructors, exact slot indices are
  not.
* **UNVERIFIED: `cert-file` config key** — present in the config table but no code path
  references it; may be consumed by an uninstrumented DLL or simply logged.
* **UNVERIFIED: whether `sub_3DE70` was called by a now-removed/licensed build** — no
  caller exists in this binary, but the API is fully implemented, suggesting the library
  was shared with other NCSoft binaries that did call it.
* **UNVERIFIED: decrypted copy layout used by `sub_36490` when an encryptor *is*
  installed** — the hook is never installed here, so the exact virtual method signature
  (vtable `+0x20`) was inferred only from register usage.

## 9. Reconstruction checklist

1. **Do not implement the crypto library for functional equivalence.** No hash, cipher,
   RSA operation or licence check is executed on the daemon's packet path. A faithful C++
   reconstruction only needs the plaintext packet framing (`[u16 size][u16 cmd][fields]`),
   the `TrustedPacketBufferHandler` size validation, and the framework's buffer queues.
2. **Do reproduce the start-up call sequence** for log/behavioural fidelity:
   `Network::Initialize` → create IOCP → start workers → (first call only) set global
   `0xA0EC8=4000` and call `Crypto_Init`. It is enough for `Crypto_Init` to return
   `true`; its result is discarded. If you model a second call, emit the exact log
   `"Crypt Module initialized failed(%d)"` with argument `4` and fail network init.
3. **Optional, no-op stubs**: `Session` fields `+0x108/+0x120` = nullptr; `PacketBuffer`
   encrypt hook returns success without touching the packet; receive handler validates
   `2 <= size <= 4000` and returns the packet pointer.
4. **If you choose to link a crypto library for binary completeness**, the exact
   parameters would be: AES-128 (10 rounds, T-tables/AES-NI), Blowfish (pi P-array and
   S-boxes at `0x62960`/`0x629B0`), RIPEMD-160/128, RSA-1024 e=65537 with modulus at
   `0x690D4`, OAEP with RIPEMD-128 (hLen=16) and a 16-byte default label of zeros,
   CTR with big-endian counter. **None of these are needed for functional equivalence.**
5. Carry over the constants only if you reproduce the data section byte-for-byte; they
   are inert: `0x62960..0x69900` tables, `0x68E40` bitmask, `0x690D4` modulus,
   `0x9BE78..0x9D3E8` unknown high-entropy data (dump verbatim if exact image layout is
   required, otherwise omit).
