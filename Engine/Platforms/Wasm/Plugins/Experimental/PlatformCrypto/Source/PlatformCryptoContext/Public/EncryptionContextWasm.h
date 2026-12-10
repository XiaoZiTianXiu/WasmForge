// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "Misc/IEngineCrypto.h"
#include "Templates/PimplPtr.h"

class IPlatformCryptoDecryptor;
class IPlatformCryptoEncryptor;
enum class EPlatformCryptoResult;
class IPlatformCryptoContext;
struct FCryptoKeyPair;

/**
 * The Wasm backend has no OpenSSL. Implemented: random bytes (crypto.getRandomValues through emscripten's getentropy)
 * and SHA-256 (Boost.Hash2). Not implemented: AES, RSA and ed25519; the browser's only implementation of those is
 * crypto.subtle, which is asynchronous and cannot back this synchronous API. They return their failure result and log
 * once per entry point. The API is the same as EncryptionContextOpenSSL.h.
 */

/** Implementation details for SHA256 computation on Wasm (Boost.Hash2) */
struct FSHA256HasherWasm final
{
	FSHA256HasherWasm(FSHA256HasherWasm&&) = default;
	FSHA256HasherWasm& operator=(FSHA256HasherWasm&&) = default;

	/**
	 * Initialize the necessary state to begin computing a message digest.
	 * It is only necessary to call this function if the object is being used to compute multiple hashes, as the constructor will automatically call it the first time.
	 */
	PLATFORMCRYPTOCONTEXT_API EPlatformCryptoResult Init();

	/**
	 * Update the message digest computation with additional bytes
	 *
	 * @param InDataBuffer Buffer pointing to the data
	 */
	PLATFORMCRYPTOCONTEXT_API EPlatformCryptoResult Update(const TArrayView<const uint8> InDataBuffer);

	/**
	 * Finalize the computation of the message digest. After calling this method, Init must be called again if this object is meant to be reused for hashing a new input.
	 *
	 * @param OutDataBuffer A buffer that can hold the message digest bytes. Call GetOutputByteLength to determine the necessary size.
	 */
	PLATFORMCRYPTOCONTEXT_API EPlatformCryptoResult Finalize(const TArrayView<uint8> OutDataBuffer);

	/**
	 * The final message digest length in bytes.
	 */
	static constexpr const uint32 OutputByteLength = 32;

private:
	FSHA256HasherWasm();
	FSHA256HasherWasm(const FSHA256HasherWasm&) = delete;
	FSHA256HasherWasm& operator=(const FSHA256HasherWasm&) = delete;
	friend class FEncryptionContextWasm;

	struct FImplDetails;
	TPimplPtr<FImplDetails> Inner;
};
using FSHA256Hasher = FSHA256HasherWasm;

/** ed25519 signing: not available on Wasm (SetPrivateKey and Sign fail) */
class FSignerEd25519Wasm final
{
public:
	FSignerEd25519Wasm() = default;

	FSignerEd25519Wasm(FSignerEd25519Wasm&&) = default;
	FSignerEd25519Wasm(const FSignerEd25519Wasm&) = delete;
	FSignerEd25519Wasm& operator=(FSignerEd25519Wasm&&) = default;
	FSignerEd25519Wasm& operator=(const FSignerEd25519Wasm&) = delete;

	PLATFORMCRYPTOCONTEXT_API bool SetPrivateKey(const TArrayView<const uint8> Key);
	PLATFORMCRYPTOCONTEXT_API bool Sign(const TArrayView<const uint8> Message, const TArrayView<uint8> Signature);
	bool IsReady() const { return false; }

	static constexpr const uint32 OutputSignatureLength = 64;
	static constexpr const uint32 KeyBufferLength = 32;
};
using FSignerEd25519 = FSignerEd25519Wasm;

/** ed25519 signature verification: not available on Wasm (SetPublicKey and Verify fail) */
class FVerifierEd25519Wasm final
{
public:
	FVerifierEd25519Wasm() = default;

	FVerifierEd25519Wasm(FVerifierEd25519Wasm&&) = default;
	FVerifierEd25519Wasm(const FVerifierEd25519Wasm&) = delete;
	FVerifierEd25519Wasm& operator=(FVerifierEd25519Wasm&&) = default;
	FVerifierEd25519Wasm& operator=(const FVerifierEd25519Wasm&) = delete;

	PLATFORMCRYPTOCONTEXT_API bool SetPublicKey(const TArrayView<const uint8> Key);
	PLATFORMCRYPTOCONTEXT_API bool Verify(const TArrayView<const uint8> Message, const TArrayView<const uint8> Signature);
	bool IsReady() const { return false; }

	static constexpr const uint32 SignatureLength = 64;
	static constexpr const uint32 KeyBufferLength = 32;
};
using FVerifierEd25519 = FVerifierEd25519Wasm;

/** Crypto key generator: not available on Wasm (returns no key) */
class FCryptoKeyGeneratorWasm final
{
public:
	PLATFORMCRYPTOCONTEXT_API TOptional<FCryptoKeyPair> GenerateEd25519() const;
};
using FCryptoKeyGenerator = FCryptoKeyGeneratorWasm;

/**
 * Interface to certain cryptographic algorithms on Wasm (see the comment at the top of this file for what is implemented).
 */
class FEncryptionContextWasm
{

public:

	static void OnStartup(IPlatformCryptoContext* const Context) {}
	static void OnShutdown(IPlatformCryptoContext* const Context) {}

	/** Not available on Wasm: OutResult is Failure and the result is empty */
	PLATFORMCRYPTOCONTEXT_API TArray<uint8> Encrypt_AES_256_ECB(const TArrayView<const uint8> Plaintext, const TArrayView<const uint8> Key, EPlatformCryptoResult& OutResult);
	PLATFORMCRYPTOCONTEXT_API TArray<uint8> Encrypt_AES_256_CBC(const TArrayView<const uint8> Plaintext, const TArrayView<const uint8> Key, const TArrayView<const uint8> InitializationVector, EPlatformCryptoResult& OutResult);
	PLATFORMCRYPTOCONTEXT_API TArray<uint8> Encrypt_AES_256_GCM(const TArrayView<const uint8> Plaintext, const TArrayView<const uint8> Key, const TArrayView<const uint8> Nonce, TArray<uint8>& OutAuthTag, EPlatformCryptoResult& OutResult);

	PLATFORMCRYPTOCONTEXT_API TArray<uint8> Decrypt_AES_256_ECB(const TArrayView<const uint8> Ciphertext, const TArrayView<const uint8> Key, EPlatformCryptoResult& OutResult);
	PLATFORMCRYPTOCONTEXT_API TArray<uint8> Decrypt_AES_256_CBC(const TArrayView<const uint8> Ciphertext, const TArrayView<const uint8> Key, const TArrayView<const uint8> InitializationVector, EPlatformCryptoResult& OutResult);
	PLATFORMCRYPTOCONTEXT_API TArray<uint8> Decrypt_AES_256_GCM(const TArrayView<const uint8> Ciphertext, const TArrayView<const uint8> Key, const TArrayView<const uint8> Nonce, const TArrayView<const uint8> AuthTag, EPlatformCryptoResult& OutResult);

	/** Not available on Wasm: nullptr */
	PLATFORMCRYPTOCONTEXT_API TUniquePtr<IPlatformCryptoEncryptor> CreateEncryptor_AES_256_ECB(const TArrayView<const uint8> Key);
	PLATFORMCRYPTOCONTEXT_API TUniquePtr<IPlatformCryptoEncryptor> CreateEncryptor_AES_256_CBC(const TArrayView<const uint8> Key, const TArrayView<const uint8> InitializationVector);
	PLATFORMCRYPTOCONTEXT_API TUniquePtr<IPlatformCryptoEncryptor> CreateEncryptor_AES_256_GCM(const TArrayView<const uint8> Key, const TArrayView<const uint8> Nonce);

	PLATFORMCRYPTOCONTEXT_API TUniquePtr<IPlatformCryptoDecryptor> CreateDecryptor_AES_256_ECB(const TArrayView<const uint8> Key);
	PLATFORMCRYPTOCONTEXT_API TUniquePtr<IPlatformCryptoDecryptor> CreateDecryptor_AES_256_CBC(const TArrayView<const uint8> Key, const TArrayView<const uint8> InitializationVector);
	PLATFORMCRYPTOCONTEXT_API TUniquePtr<IPlatformCryptoDecryptor> CreateDecryptor_AES_256_GCM(const TArrayView<const uint8> Key, const TArrayView<const uint8> Nonce, const TArrayView<const uint8> AuthTag);

public:

	/** Not available on Wasm: false, nullptr, 0 or -1 (the OpenSSL backend's failure values) */
	PLATFORMCRYPTOCONTEXT_API bool DigestSign_RS256(const TArrayView<const uint8> Message, TArray<uint8>& Signature, FRSAKeyHandle Key);
	PLATFORMCRYPTOCONTEXT_API bool DigestVerify_PS256(const TArrayView<const char> Message, const TArrayView<const uint8> Signature, const TArrayView<const uint8> PKCS1Key);
	PLATFORMCRYPTOCONTEXT_API bool DigestVerify_RS256(const TArrayView<const uint8> Message, const TArrayView<const uint8> Signature, FRSAKeyHandle Key);
	PLATFORMCRYPTOCONTEXT_API bool GenerateKey_RSA(const int32 InNumKeyBits, TArray<uint8>& OutPublicExponent, TArray<uint8>& OutPrivateExponent, TArray<uint8>& OutModulus);
	PLATFORMCRYPTOCONTEXT_API FRSAKeyHandle CreateKey_RSA(const TArrayView<const uint8> PublicExponent, const TArrayView<const uint8> PrivateExponent, const TArrayView<const uint8> Modulus);
	PLATFORMCRYPTOCONTEXT_API FRSAKeyHandle GetPublicKey_RSA(const FStringView PemSource);
	PLATFORMCRYPTOCONTEXT_API void DestroyKey_RSA(FRSAKeyHandle Key);
	PLATFORMCRYPTOCONTEXT_API int32 GetKeySize_RSA(FRSAKeyHandle Key);
	PLATFORMCRYPTOCONTEXT_API int32 GetMaxDataSize_RSA(FRSAKeyHandle Key);
	PLATFORMCRYPTOCONTEXT_API int32 EncryptPublic_RSA(TArrayView<const uint8> Source, TArray<uint8>& Dest, FRSAKeyHandle Key);
	PLATFORMCRYPTOCONTEXT_API int32 EncryptPrivate_RSA(TArrayView<const uint8> Source, TArray<uint8>& Dest, FRSAKeyHandle Key);
	PLATFORMCRYPTOCONTEXT_API int32 DecryptPublic_RSA(TArrayView<const uint8> Source, TArray<uint8>& Dest, FRSAKeyHandle Key);
	PLATFORMCRYPTOCONTEXT_API int32 DecryptPrivate_RSA(TArrayView<const uint8> Source, TArray<uint8>& Dest, FRSAKeyHandle Key);

public:

	/**
	 * Create random bytes (crypto.getRandomValues, a CSPRNG).
	 *
	 * @param OutData Array for the random bytes
	 *
	 * @return Failure where the page has no crypto.getRandomValues (an audio worklet)
	 */
	PLATFORMCRYPTOCONTEXT_API EPlatformCryptoResult CreateRandomBytes(const TArrayView<uint8> OutData);

	/**
	 * Create pseudo random bytes: the same source as CreateRandomBytes (as the OpenSSL 1.1 backend).
	 *
	 * @param OutData Array for the pseudo random bytes
	 *
	 * @return The platform crypto result enum
	 */
	PLATFORMCRYPTOCONTEXT_API EPlatformCryptoResult CreatePseudoRandomBytes(const TArrayView<uint8> OutData);

public:

	/**
	 * Create a new SHA256 hasher.
	 *
	 * @return Reference to the hasher
	 */
	PLATFORMCRYPTOCONTEXT_API FSHA256Hasher CreateSHA256Hasher();

	/**
	 * Calculate the SHA256 hash of a message.
	 *
	 * @param Source Binary source data
	 * @param OutHash Array to store the hash in
	 *
	 * @return Whether the hash operation was successful
	 */
	PLATFORMCRYPTOCONTEXT_API bool CalcSHA256(const TArrayView<const uint8> Source, TArray<uint8>& OutHash);
};

typedef FEncryptionContextWasm FEncryptionContext;
