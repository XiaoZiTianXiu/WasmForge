// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EncryptionContextWasm.h"
#include "PlatformCryptoTypes.h"

#include <errno.h>
#include <unistd.h>

THIRD_PARTY_INCLUDES_START
#include <boost/hash2/sha2.hpp>
THIRD_PARTY_INCLUDES_END

DEFINE_LOG_CATEGORY_STATIC(LogPlatformCryptoWasm, Log, All);

namespace UE::PlatformCryptoWasm::Private
{
	// One warning per entry point and process: callers that probe a feature (or retry) do not flood the log
	struct FUnsupportedOnce
	{
		explicit FUnsupportedOnce(const TCHAR* Name)
		{
			UE_LOGF(LogPlatformCryptoWasm, Warning, "%ls is not supported on Wasm: PlatformCryptoContext has no OpenSSL there (random bytes and SHA-256 only); the call fails.", Name);
		}
	};
}

#define UE_WASM_CRYPTO_UNSUPPORTED(Name) { static UE::PlatformCryptoWasm::Private::FUnsupportedOnce ANONYMOUS_VARIABLE(Unsupported)(TEXT(Name)); }

struct FSHA256HasherWasm::FImplDetails
{
	boost::hash2::sha2_256 Ctx;
	enum class EState { NeedsInit, Ready, ReadyNeedsFinalize } State = EState::NeedsInit;
};

FSHA256HasherWasm::FSHA256HasherWasm() : Inner(MakePimpl<FSHA256HasherWasm::FImplDetails>())
{
	check(Inner);
	Init();
}

EPlatformCryptoResult FSHA256HasherWasm::Init()
{
	if (Inner->State == FImplDetails::EState::ReadyNeedsFinalize)
	{
		UE_LOGF(LogPlatformCryptoWasm, Warning, "FSHA256Hasher::Init was called while there was still a digest being computed.");
		return EPlatformCryptoResult::Failure;
	}
	if (Inner->State == FImplDetails::EState::Ready)
	{
		return EPlatformCryptoResult::Success;
	}

	Inner->Ctx = boost::hash2::sha2_256();
	Inner->State = FImplDetails::EState::Ready;
	return EPlatformCryptoResult::Success;
}

EPlatformCryptoResult FSHA256HasherWasm::Update(const TArrayView<const uint8> InDataBuffer)
{
	if (Inner->State == FImplDetails::EState::NeedsInit)
	{
		UE_LOGF(LogPlatformCryptoWasm, Warning, "FSHA256Hasher::Update was called after the hasher was finalized without first calling Init");
		return EPlatformCryptoResult::Failure;
	}

	// an empty view can have a null pointer, which Boost would pass to memcpy after a partial block
	if (InDataBuffer.Num() > 0)
	{
		Inner->Ctx.update(InDataBuffer.GetData(), static_cast<size_t>(InDataBuffer.Num()));
	}
	Inner->State = FImplDetails::EState::ReadyNeedsFinalize;
	return EPlatformCryptoResult::Success;
}

EPlatformCryptoResult FSHA256HasherWasm::Finalize(const TArrayView<uint8> OutDataBuffer)
{
	if (Inner->State == FImplDetails::EState::NeedsInit)
	{
		UE_LOGF(LogPlatformCryptoWasm, Warning, "FSHA256Hasher::Finalize was called after the hasher was finalized without first calling Init");
		return EPlatformCryptoResult::Failure;
	}
	if (OutDataBuffer.Num() < (int32)OutputByteLength)
	{
		UE_LOGF(LogPlatformCryptoWasm, Warning, "FSHA256Hasher::Finalize called with a buffer that is too small");
		return EPlatformCryptoResult::Failure;
	}

	const boost::hash2::sha2_256::result_type Digest = Inner->Ctx.result();
	static_assert(std::is_same_v<boost::hash2::sha2_256::result_type, boost::hash2::digest<OutputByteLength>>);
	FMemory::Memcpy(OutDataBuffer.GetData(), Digest.data(), OutputByteLength);
	Inner->State = FImplDetails::EState::NeedsInit;
	return EPlatformCryptoResult::Success;
}

bool FSignerEd25519Wasm::SetPrivateKey(const TArrayView<const uint8> Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("FSignerEd25519::SetPrivateKey");
	return false;
}

bool FSignerEd25519Wasm::Sign(const TArrayView<const uint8> Message, const TArrayView<uint8> Signature)
{
	UE_WASM_CRYPTO_UNSUPPORTED("FSignerEd25519::Sign");
	return false;
}

bool FVerifierEd25519Wasm::SetPublicKey(const TArrayView<const uint8> Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("FVerifierEd25519::SetPublicKey");
	return false;
}

bool FVerifierEd25519Wasm::Verify(const TArrayView<const uint8> Message, const TArrayView<const uint8> Signature)
{
	UE_WASM_CRYPTO_UNSUPPORTED("FVerifierEd25519::Verify");
	return false;
}

TOptional<FCryptoKeyPair> FCryptoKeyGeneratorWasm::GenerateEd25519() const
{
	UE_WASM_CRYPTO_UNSUPPORTED("FCryptoKeyGenerator::GenerateEd25519");
	return {};
}

TArray<uint8> FEncryptionContextWasm::Encrypt_AES_256_ECB(const TArrayView<const uint8> Plaintext, const TArrayView<const uint8> Key, EPlatformCryptoResult& OutResult)
{
	UE_WASM_CRYPTO_UNSUPPORTED("Encrypt_AES_256_ECB");
	OutResult = EPlatformCryptoResult::Failure;
	return TArray<uint8>();
}

TArray<uint8> FEncryptionContextWasm::Encrypt_AES_256_CBC(const TArrayView<const uint8> Plaintext, const TArrayView<const uint8> Key, const TArrayView<const uint8> InitializationVector, EPlatformCryptoResult& OutResult)
{
	UE_WASM_CRYPTO_UNSUPPORTED("Encrypt_AES_256_CBC");
	OutResult = EPlatformCryptoResult::Failure;
	return TArray<uint8>();
}

TArray<uint8> FEncryptionContextWasm::Encrypt_AES_256_GCM(const TArrayView<const uint8> Plaintext, const TArrayView<const uint8> Key, const TArrayView<const uint8> Nonce, TArray<uint8>& OutAuthTag, EPlatformCryptoResult& OutResult)
{
	UE_WASM_CRYPTO_UNSUPPORTED("Encrypt_AES_256_GCM");
	OutAuthTag.Reset();
	OutResult = EPlatformCryptoResult::Failure;
	return TArray<uint8>();
}

TArray<uint8> FEncryptionContextWasm::Decrypt_AES_256_ECB(const TArrayView<const uint8> Ciphertext, const TArrayView<const uint8> Key, EPlatformCryptoResult& OutResult)
{
	UE_WASM_CRYPTO_UNSUPPORTED("Decrypt_AES_256_ECB");
	OutResult = EPlatformCryptoResult::Failure;
	return TArray<uint8>();
}

TArray<uint8> FEncryptionContextWasm::Decrypt_AES_256_CBC(const TArrayView<const uint8> Ciphertext, const TArrayView<const uint8> Key, const TArrayView<const uint8> InitializationVector, EPlatformCryptoResult& OutResult)
{
	UE_WASM_CRYPTO_UNSUPPORTED("Decrypt_AES_256_CBC");
	OutResult = EPlatformCryptoResult::Failure;
	return TArray<uint8>();
}

TArray<uint8> FEncryptionContextWasm::Decrypt_AES_256_GCM(const TArrayView<const uint8> Ciphertext, const TArrayView<const uint8> Key, const TArrayView<const uint8> Nonce, const TArrayView<const uint8> AuthTag, EPlatformCryptoResult& OutResult)
{
	UE_WASM_CRYPTO_UNSUPPORTED("Decrypt_AES_256_GCM");
	OutResult = EPlatformCryptoResult::Failure;
	return TArray<uint8>();
}

TUniquePtr<IPlatformCryptoEncryptor> FEncryptionContextWasm::CreateEncryptor_AES_256_ECB(const TArrayView<const uint8> Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("CreateEncryptor_AES_256_ECB");
	return nullptr;
}

TUniquePtr<IPlatformCryptoEncryptor> FEncryptionContextWasm::CreateEncryptor_AES_256_CBC(const TArrayView<const uint8> Key, const TArrayView<const uint8> InitializationVector)
{
	UE_WASM_CRYPTO_UNSUPPORTED("CreateEncryptor_AES_256_CBC");
	return nullptr;
}

TUniquePtr<IPlatformCryptoEncryptor> FEncryptionContextWasm::CreateEncryptor_AES_256_GCM(const TArrayView<const uint8> Key, const TArrayView<const uint8> Nonce)
{
	UE_WASM_CRYPTO_UNSUPPORTED("CreateEncryptor_AES_256_GCM");
	return nullptr;
}

TUniquePtr<IPlatformCryptoDecryptor> FEncryptionContextWasm::CreateDecryptor_AES_256_ECB(const TArrayView<const uint8> Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("CreateDecryptor_AES_256_ECB");
	return nullptr;
}

TUniquePtr<IPlatformCryptoDecryptor> FEncryptionContextWasm::CreateDecryptor_AES_256_CBC(const TArrayView<const uint8> Key, const TArrayView<const uint8> InitializationVector)
{
	UE_WASM_CRYPTO_UNSUPPORTED("CreateDecryptor_AES_256_CBC");
	return nullptr;
}

TUniquePtr<IPlatformCryptoDecryptor> FEncryptionContextWasm::CreateDecryptor_AES_256_GCM(const TArrayView<const uint8> Key, const TArrayView<const uint8> Nonce, const TArrayView<const uint8> AuthTag)
{
	UE_WASM_CRYPTO_UNSUPPORTED("CreateDecryptor_AES_256_GCM");
	return nullptr;
}

bool FEncryptionContextWasm::DigestSign_RS256(const TArrayView<const uint8> Message, TArray<uint8>& Signature, FRSAKeyHandle Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("DigestSign_RS256");
	Signature.Reset();
	return false;
}

bool FEncryptionContextWasm::DigestVerify_PS256(const TArrayView<const char> Message, const TArrayView<const uint8> Signature, const TArrayView<const uint8> PKCS1Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("DigestVerify_PS256");
	return false;
}

bool FEncryptionContextWasm::DigestVerify_RS256(const TArrayView<const uint8> Message, const TArrayView<const uint8> Signature, FRSAKeyHandle Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("DigestVerify_RS256");
	return false;
}

bool FEncryptionContextWasm::GenerateKey_RSA(const int32 InNumKeyBits, TArray<uint8>& OutPublicExponent, TArray<uint8>& OutPrivateExponent, TArray<uint8>& OutModulus)
{
	UE_WASM_CRYPTO_UNSUPPORTED("GenerateKey_RSA");
	return false;
}

FRSAKeyHandle FEncryptionContextWasm::CreateKey_RSA(const TArrayView<const uint8> PublicExponent, const TArrayView<const uint8> PrivateExponent, const TArrayView<const uint8> Modulus)
{
	UE_WASM_CRYPTO_UNSUPPORTED("CreateKey_RSA");
	return nullptr;
}

FRSAKeyHandle FEncryptionContextWasm::GetPublicKey_RSA(const FStringView PemSource)
{
	UE_WASM_CRYPTO_UNSUPPORTED("GetPublicKey_RSA");
	return nullptr;
}

void FEncryptionContextWasm::DestroyKey_RSA(FRSAKeyHandle Key)
{
	// no key can have been created
}

int32 FEncryptionContextWasm::GetKeySize_RSA(FRSAKeyHandle Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("GetKeySize_RSA");
	return 0;
}

int32 FEncryptionContextWasm::GetMaxDataSize_RSA(FRSAKeyHandle Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("GetMaxDataSize_RSA");
	return 0;
}

int32 FEncryptionContextWasm::EncryptPublic_RSA(TArrayView<const uint8> Source, TArray<uint8>& Dest, FRSAKeyHandle Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("EncryptPublic_RSA");
	Dest.Empty(0);
	return -1;
}

int32 FEncryptionContextWasm::EncryptPrivate_RSA(TArrayView<const uint8> Source, TArray<uint8>& Dest, FRSAKeyHandle Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("EncryptPrivate_RSA");
	Dest.Empty(0);
	return -1;
}

int32 FEncryptionContextWasm::DecryptPublic_RSA(TArrayView<const uint8> Source, TArray<uint8>& Dest, FRSAKeyHandle Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("DecryptPublic_RSA");
	Dest.Empty(0);
	return -1;
}

int32 FEncryptionContextWasm::DecryptPrivate_RSA(TArrayView<const uint8> Source, TArray<uint8>& Dest, FRSAKeyHandle Key)
{
	UE_WASM_CRYPTO_UNSUPPORTED("DecryptPrivate_RSA");
	Dest.Empty(0);
	return -1;
}

EPlatformCryptoResult FEncryptionContextWasm::CreateRandomBytes(const TArrayView<uint8> OutData)
{
	// emscripten's getentropy is crypto.getRandomValues (through a copy on shared memory), at most 256 bytes a call
	constexpr int64 MaxBytesPerCall = 256;
	for (int64 Offset = 0; Offset < OutData.Num(); Offset += MaxBytesPerCall)
	{
		const int64 Count = FMath::Min<int64>(MaxBytesPerCall, OutData.Num() - Offset);
		if (getentropy(OutData.GetData() + Offset, Count) != 0)
		{
			// an audio worklet has no crypto.getRandomValues
			UE_LOGF(LogPlatformCryptoWasm, Warning, "CreateRandomBytes: getentropy failed (errno %d)", errno);
			return EPlatformCryptoResult::Failure;
		}
	}
	return EPlatformCryptoResult::Success;
}

EPlatformCryptoResult FEncryptionContextWasm::CreatePseudoRandomBytes(const TArrayView<uint8> OutData)
{
	return CreateRandomBytes(OutData);
}

FSHA256Hasher FEncryptionContextWasm::CreateSHA256Hasher()
{
	return FSHA256Hasher();
}

bool FEncryptionContextWasm::CalcSHA256(const TArrayView<const uint8> Source, TArray<uint8>& OutHash)
{
	FSHA256Hasher Hasher = CreateSHA256Hasher();

	if (Hasher.Init() != EPlatformCryptoResult::Success)
	{
		UE_LOGF(LogPlatformCryptoWasm, Verbose,
			"[FEncryptionContextWasm::CalcSHA256] Failed to create SHA256Hasher.");

		return false;
	}

	if (Hasher.Update(Source) != EPlatformCryptoResult::Success)
	{
		UE_LOGF(LogPlatformCryptoWasm, Verbose,
			"[FEncryptionContextWasm::CalcSHA256] Failed to update SHA256Hasher.");

		return false;
	}

	OutHash.Empty();
	OutHash.AddUninitialized(FSHA256Hasher::OutputByteLength);

	if (Hasher.Finalize(OutHash) != EPlatformCryptoResult::Success)
	{
		UE_LOGF(LogPlatformCryptoWasm, Verbose,
			"[FEncryptionContextWasm::CalcSHA256] Failed to finalize SHA256Hasher.");

		return false;
	}

	return true;
}
