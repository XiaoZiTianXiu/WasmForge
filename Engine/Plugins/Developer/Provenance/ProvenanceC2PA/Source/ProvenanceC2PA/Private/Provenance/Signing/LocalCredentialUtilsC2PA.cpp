// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Signing/LocalCredentialUtilsC2PA.h"

#include "Containers/ArrayView.h"
#include "Containers/StringConv.h"
#include "HAL/FileManager.h"
#include "HAL/UnrealMemory.h"
#include "LogProvenanceC2PA.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Provenance/Settings/ConfiguredPathUtilsC2PA.h"
#include "Settings/ProvenanceSettingsPerUserC2PA.h"
#include "Templates/UniquePtr.h"

// OpenSSL's UI typedef clashes with the engine's UI namespace, so it is renamed while the headers are included.
#define UI UI_ST
THIRD_PARTY_INCLUDES_START
#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
THIRD_PARTY_INCLUDES_END
#undef UI

#if PLATFORM_MAC || PLATFORM_UNIX
#include <sys/stat.h>
#endif

namespace UE::ProvenanceC2PA::LocalCredentialDetail
{
constexpr const TCHAR* CertificateChainFileName = TEXT("C2PA_SigningChain.pem");
constexpr const TCHAR* PrivateKeyFileName = TEXT("C2PA_SigningKey.key");
constexpr const TCHAR* TrustAnchorFilePrefix = TEXT("C2PA_TrustAnchor_");
constexpr const TCHAR* TrustAnchorFileExtension = TEXT(".pem");

/** UTC, down to the millisecond, so that two generations in one session cannot share a trust anchor file. */
constexpr const TCHAR* TrustAnchorTimestampFormat = TEXT("%Y%m%d-%H%M%S-%s");

/** Names the directories files are generated into before they are moved into place. Each generation has its own. */
constexpr const TCHAR* StagingDirectoryPrefix = TEXT("Staging_");

constexpr int32 RootValidityDays = 3650;
constexpr int32 LeafValidityDays = 1825;

/** Backdated, so that a verifier whose clock runs slightly behind accepts a certificate generated a moment ago. */
constexpr int32 NotBeforeOffsetSeconds = -3600;

constexpr int32 SerialNumberByteCount = 16;

/** X.509 encodes version 3 as 2. */
constexpr long X509Version3 = 2;

/** The subject names are published in every signed manifest, so they must not identify the user, the machine or the project. */
constexpr const char* RootCommonName = "Unreal Editor Local Signing Root";
constexpr const char* LeafCommonName = "Unreal Editor Local Signer";
constexpr const char* Organization = "Local, untrusted";

constexpr int32 ErrorStringBufferSize = 256;

struct FExtension
{
	int Nid;
	const char* Value;
};

/** The subject key identifier comes before the authority key identifier, which copies it on a self-signed certificate. */
constexpr FExtension RootExtensions[] = {
	{ NID_basic_constraints, "critical,CA:TRUE,pathlen:0" },
	{ NID_key_usage, "critical,keyCertSign,cRLSign" },
	{ NID_subject_key_identifier, "hash" },
	{ NID_authority_key_identifier, "keyid:always" },
};

/** c2pa requires the authority key identifier, and accepts emailProtection without further trust configuration. */
constexpr FExtension LeafExtensions[] = {
	{ NID_basic_constraints, "critical,CA:FALSE" },
	{ NID_key_usage, "critical,digitalSignature" },
	{ NID_ext_key_usage, "emailProtection" },
	{ NID_subject_key_identifier, "hash" },
	{ NID_authority_key_identifier, "keyid:always" },
};

struct FKeyDeleter
{
	void operator()(EVP_PKEY* InKey) const { EVP_PKEY_free(InKey); }
};

struct FCertificateDeleter
{
	void operator()(X509* InCertificate) const { X509_free(InCertificate); }
};

using FKeyPtr = TUniquePtr<EVP_PKEY, FKeyDeleter>;
using FCertificatePtr = TUniquePtr<X509, FCertificateDeleter>;

static FString ConsumeOpenSslErrors()
{
	FString Errors;
	for (unsigned long Code = ERR_get_error(); Code != 0; Code = ERR_get_error())
	{
		char Buffer[ErrorStringBufferSize];
		ERR_error_string_n(Code, Buffer, ErrorStringBufferSize);
		Errors += UTF8_TO_TCHAR(Buffer);
		Errors += TEXT(" ");
	}
	return Errors;
}

/** Logs that InStep failed, with what OpenSSL reported. @return false, for returning straight away. */
static bool LogFailure(const TCHAR* InStep)
{
	UE_LOGF(LogProvenanceC2PA, Warning, "Could not generate local signing credentials: %ls failed. %ls", InStep, *ConsumeOpenSslErrors());
	return false;
}

static FKeyPtr GenerateKey()
{
	EVP_PKEY_CTX* const Context = EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr);
	if (!Context)
	{
		return nullptr;
	}
	ON_SCOPE_EXIT { EVP_PKEY_CTX_free(Context); };

	EVP_PKEY* Key = nullptr;
	const bool bGenerated = EVP_PKEY_keygen_init(Context) > 0
		&& EVP_PKEY_CTX_set_ec_paramgen_curve_nid(Context, NID_X9_62_prime256v1) > 0
		&& EVP_PKEY_CTX_set_ec_param_enc(Context, OPENSSL_EC_NAMED_CURVE) > 0
		&& EVP_PKEY_keygen(Context, &Key) > 0;
	if (!bGenerated)
	{
		EVP_PKEY_free(Key);
		return nullptr;
	}
	return FKeyPtr(Key);
}

static bool SetRandomSerialNumber(X509& InCertificate)
{
	uint8 Bytes[SerialNumberByteCount];
	if (RAND_bytes(Bytes, SerialNumberByteCount) != 1)
	{
		return false;
	}

	BIGNUM* const SerialNumber = BN_bin2bn(Bytes, SerialNumberByteCount, nullptr);
	if (!SerialNumber)
	{
		return false;
	}
	ON_SCOPE_EXIT { BN_free(SerialNumber); };

	return BN_to_ASN1_INTEGER(SerialNumber, X509_get_serialNumber(&InCertificate)) != nullptr;
}

static bool AddNameEntries(X509_NAME& InName, const char* InCommonName)
{
	const unsigned char* const CommonNameBytes = reinterpret_cast<const unsigned char*>(InCommonName);
	const unsigned char* const OrganizationBytes = reinterpret_cast<const unsigned char*>(Organization);
	return X509_NAME_add_entry_by_txt(&InName, "CN", MBSTRING_UTF8, CommonNameBytes, -1, -1, 0) == 1
		&& X509_NAME_add_entry_by_txt(&InName, "O", MBSTRING_UTF8, OrganizationBytes, -1, -1, 0) == 1;
}

/** Sets everything but the issuer, the extensions and the signature. */
static bool InitializeCertificate(X509& InCertificate, EVP_PKEY& InKey, const char* InCommonName, int32 InValidityDays)
{
	return X509_set_version(&InCertificate, X509Version3) == 1
		&& SetRandomSerialNumber(InCertificate)
		&& X509_gmtime_adj(X509_getm_notBefore(&InCertificate), NotBeforeOffsetSeconds) != nullptr
		&& X509_time_adj_ex(X509_getm_notAfter(&InCertificate), InValidityDays, 0, nullptr) != nullptr
		&& AddNameEntries(*X509_get_subject_name(&InCertificate), InCommonName)
		&& X509_set_pubkey(&InCertificate, &InKey) == 1;
}

static bool AddExtensions(X509& InCertificate, X509& InIssuer, TConstArrayView<FExtension> InExtensions)
{
	X509V3_CTX Context = {};
	X509V3_set_ctx_nodb(&Context);
	X509V3_set_ctx(&Context, &InIssuer, &InCertificate, nullptr, nullptr, 0);

	for (const FExtension& Extension : InExtensions)
	{
		X509_EXTENSION* const Created = X509V3_EXT_conf_nid(nullptr, &Context, Extension.Nid, Extension.Value);
		if (!Created)
		{
			return false;
		}
		const int Added = X509_add_ext(&InCertificate, Created, -1);
		X509_EXTENSION_free(Created);
		if (Added != 1)
		{
			return false;
		}
	}
	return true;
}

static FCertificatePtr CreateRootCertificate(EVP_PKEY& InKey)
{
	FCertificatePtr Root(X509_new());
	if (!Root)
	{
		return nullptr;
	}

	const bool bCreated = InitializeCertificate(*Root, InKey, RootCommonName, RootValidityDays)
		&& X509_set_issuer_name(Root.Get(), X509_get_subject_name(Root.Get())) == 1
		&& AddExtensions(*Root, *Root, RootExtensions)
		&& X509_sign(Root.Get(), &InKey, EVP_sha256()) > 0;
	if (!bCreated)
	{
		return nullptr;
	}
	return Root;
}

static FCertificatePtr CreateLeafCertificate(EVP_PKEY& InKey, X509& InRoot, EVP_PKEY& InRootKey)
{
	FCertificatePtr Leaf(X509_new());
	if (!Leaf)
	{
		return nullptr;
	}

	const bool bCreated = InitializeCertificate(*Leaf, InKey, LeafCommonName, LeafValidityDays)
		&& X509_set_issuer_name(Leaf.Get(), X509_get_subject_name(&InRoot)) == 1
		&& AddExtensions(*Leaf, InRoot, LeafExtensions)
		&& X509_sign(Leaf.Get(), &InRootKey, EVP_sha256()) > 0;
	if (!bCreated)
	{
		return nullptr;
	}
	return Leaf;
}

static TArray<uint8> ReadAll(BIO& InBio)
{
	char* Data = nullptr;
	const long Size = BIO_get_mem_data(&InBio, &Data);
	return TArray<uint8>(reinterpret_cast<const uint8*>(Data), static_cast<int32>(Size));
}

/**
 * Makes the private key readable by its owner only.
 * Not implemented on Windows, where the file keeps the access rights of its directory.
 */
static void RestrictToOwner(const FString& InPath)
{
#if PLATFORM_MAC || PLATFORM_UNIX
	const FTCHARToUTF8 Path(*InPath);
	if (chmod(Path.Get(), S_IRUSR | S_IWUSR) != 0)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not restrict access to the generated private key '%ls'.", *InPath);
	}
#endif
}

static bool WriteCertificate(X509& InCertificate, const FString& InPath)
{
	BIO* const Bio = BIO_new(BIO_s_mem());
	ON_SCOPE_EXIT { BIO_free(Bio); };
	if (!Bio || PEM_write_bio_X509(Bio, &InCertificate) != 1)
	{
		return LogFailure(TEXT("Encoding a certificate"));
	}

	const TArray<uint8> Pem = ReadAll(*Bio);
	if (!FFileHelper::SaveArrayToFile(Pem, *InPath))
	{
		return LogFailure(*FString::Printf(TEXT("Writing '%s'"), *InPath));
	}
	return true;
}

static bool WritePrivateKey(EVP_PKEY& InKey, const FString& InPath)
{
	// Secure memory is cleared when it is freed.
	BIO* const Bio = BIO_new(BIO_s_secmem());
	ON_SCOPE_EXIT { BIO_free(Bio); };
	if (!Bio || PEM_write_bio_PKCS8PrivateKey(Bio, &InKey, nullptr, nullptr, 0, nullptr, nullptr) != 1)
	{
		return LogFailure(TEXT("Encoding the private key"));
	}

	TArray<uint8> Pem = ReadAll(*Bio);
	ON_SCOPE_EXIT { FMemory::Memzero(Pem.GetData(), Pem.Num()); };

	if (!FFileHelper::SaveArrayToFile(Pem, *InPath))
	{
		return LogFailure(*FString::Printf(TEXT("Writing '%s'"), *InPath));
	}
	RestrictToOwner(InPath);
	return true;
}

static bool GenerateAndWrite(const LocalCredentialUtils::FLocalCredentialPaths& InPaths)
{
	const FKeyPtr RootKey = GenerateKey();
	const FKeyPtr LeafKey = GenerateKey();
	if (!RootKey || !LeafKey)
	{
		return LogFailure(TEXT("Generating the keys"));
	}

	const FCertificatePtr Root = CreateRootCertificate(*RootKey);
	if (!Root)
	{
		return LogFailure(TEXT("Creating the root certificate"));
	}

	const FCertificatePtr Leaf = CreateLeafCertificate(*LeafKey, *Root, *RootKey);
	if (!Leaf)
	{
		return LogFailure(TEXT("Creating the signing certificate"));
	}

	const FString Directory = FPaths::GetPath(InPaths.CertificateChain);
	if (!IFileManager::Get().MakeDirectory(*Directory, /*Tree*/ true))
	{
		return LogFailure(*FString::Printf(TEXT("Creating the directory '%s'"), *Directory));
	}

	return WriteCertificate(*Leaf, InPaths.CertificateChain)
		&& WritePrivateKey(*LeafKey, InPaths.PrivateKey)
		&& WriteCertificate(*Root, InPaths.TrustAnchor);
}

static void DeleteAll(const LocalCredentialUtils::FLocalCredentialPaths& InPaths)
{
	IFileManager& FileManager = IFileManager::Get();
	FileManager.Delete(*InPaths.CertificateChain, /*bRequireExists*/ false, /*bEvenReadOnly*/ true, /*bQuiet*/ true);
	FileManager.Delete(*InPaths.PrivateKey, /*bRequireExists*/ false, /*bEvenReadOnly*/ true, /*bQuiet*/ true);
	FileManager.Delete(*InPaths.TrustAnchor, /*bRequireExists*/ false, /*bEvenReadOnly*/ true, /*bQuiet*/ true);
}

/** @return InPaths with the same file names, in InDirectory. */
static LocalCredentialUtils::FLocalCredentialPaths PathsInDirectory(
	const LocalCredentialUtils::FLocalCredentialPaths& InPaths, const FString& InDirectory
	)
{
	return LocalCredentialUtils::FLocalCredentialPaths{
		.CertificateChain = FPaths::Combine(InDirectory, FPaths::GetCleanFilename(InPaths.CertificateChain)),
		.PrivateKey = FPaths::Combine(InDirectory, FPaths::GetCleanFilename(InPaths.PrivateKey)),
		.TrustAnchor = FPaths::Combine(InDirectory, FPaths::GetCleanFilename(InPaths.TrustAnchor))
	};
}

/** Deletes the staging directories in InDirectory, which a generation that was stopped part way through left behind. */
static void DeleteStagingDirectories(const FString& InDirectory)
{
	IFileManager& FileManager = IFileManager::Get();
	TArray<FString> Found;
	const FString Pattern = FPaths::Combine(InDirectory, FString(StagingDirectoryPrefix) + TEXT("*"));
	FileManager.FindFiles(Found, *Pattern, /*Files*/ false, /*Directories*/ true);
	for (const FString& Name : Found)
	{
		FileManager.DeleteDirectory(*FPaths::Combine(InDirectory, Name), /*bRequireExists*/ false, /*bTree*/ true);
	}
}

/**
 * Moves the files at InStaged to InFinal. Each move is a rename within one directory tree.
 * @return Whether all three were moved. The log says why not.
 */
static bool MoveIntoPlace(
	const LocalCredentialUtils::FLocalCredentialPaths& InStaged, const LocalCredentialUtils::FLocalCredentialPaths& InFinal
	)
{
	IFileManager& FileManager = IFileManager::Get();
	const auto MoveFile = [&FileManager](const FString& InFrom, const FString& InTo)
	{
		return FileManager.Move(*InTo, *InFrom, /*bReplace*/ true, /*bEvenIfReadOnly*/ true)
			|| LogFailure(*FString::Printf(TEXT("Moving '%s' into place"), *InFrom));
	};

	// The trust anchor first, because its name is new and moving it cannot break a set already in place. The signing
	// certificate last, because a certificate in place is what makes a set look usable.
	return MoveFile(InStaged.TrustAnchor, InFinal.TrustAnchor)
		&& MoveFile(InStaged.PrivateKey, InFinal.PrivateKey)
		&& MoveFile(InStaged.CertificateChain, InFinal.CertificateChain);
}

/** @return Whether the certificate in InPath can be read and has not expired. */
static bool IsCertificateReadableAndUnexpired(const FString& InPath)
{
	TArray<uint8> Pem;
	if (!FFileHelper::LoadFileToArray(Pem, *InPath))
	{
		return false;
	}

	BIO* const Bio = BIO_new_mem_buf(Pem.GetData(), Pem.Num());
	if (!Bio)
	{
		return false;
	}
	ON_SCOPE_EXIT { BIO_free(Bio); };

	const FCertificatePtr Certificate(PEM_read_bio_X509(Bio, nullptr, nullptr, nullptr));
	ERR_clear_error();
	return Certificate && X509_cmp_current_time(X509_get0_notAfter(Certificate.Get())) > 0;
}
}

namespace UE::ProvenanceC2PA::LocalCredentialUtils
{
FString GetDirectory()
{
	const FString& Configured = GetDefault<UProvenanceSettingsPerUserC2PA>()->GeneratedCredentialDirectory.Path;
	if (Configured.IsEmpty())
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Provenance")));
	}

	return ConfiguredPathUtils::ToAbsolute(Configured);
}

FLocalCredentialPaths MakePaths()
{
	using namespace LocalCredentialDetail;

	const FString Directory = GetDirectory();
	const FString Timestamp = FDateTime::UtcNow().ToString(TrustAnchorTimestampFormat);
	const FString TrustAnchorFileName = TrustAnchorFilePrefix + Timestamp + TrustAnchorFileExtension;
	return FLocalCredentialPaths{
		.CertificateChain = FPaths::Combine(Directory, CertificateChainFileName),
		.PrivateKey = FPaths::Combine(Directory, PrivateKeyFileName),
		.TrustAnchor = FPaths::Combine(Directory, TrustAnchorFileName)
	};
}

bool Generate(const FLocalCredentialPaths& InPaths)
{
	using namespace LocalCredentialDetail;

	ERR_clear_error();

	const FString Directory = FPaths::GetPath(InPaths.CertificateChain);
	DeleteStagingDirectories(Directory);

	// Written in full before anything is moved, so that a generation stopped part way through leaves the set in place alone.
	const FString StagingDirectory = FPaths::Combine(Directory, StagingDirectoryPrefix + FGuid::NewGuid().ToString());
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*StagingDirectory, /*bRequireExists*/ false, /*bTree*/ true); };

	const LocalCredentialUtils::FLocalCredentialPaths Staged = PathsInDirectory(InPaths, StagingDirectory);
	if (!GenerateAndWrite(Staged))
	{
		return false;
	}

	if (!MoveIntoPlace(Staged, InPaths))
	{
		// Half moved is worse than none: a new key next to an old certificate still looks usable.
		DeleteAll(InPaths);
		return false;
	}
	return true;
}

bool AreUsable(const FLocalCredentialPaths& InPaths)
{
	using namespace LocalCredentialDetail;

	IFileManager& FileManager = IFileManager::Get();
	const bool bBothExist = FileManager.FileExists(*InPaths.CertificateChain) && FileManager.FileExists(*InPaths.PrivateKey);
	return bBothExist && IsCertificateReadableAndUnexpired(InPaths.CertificateChain);
}
}
