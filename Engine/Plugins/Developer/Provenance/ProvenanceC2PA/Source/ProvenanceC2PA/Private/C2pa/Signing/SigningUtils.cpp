// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "C2pa/Signing/SigningUtils.h"

#if WITH_C2PA

#include "C2pa/Context/C2paErrorUtils.h"
#include "C2pa/Stream/C2paFileHandleStream.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/UnrealMemory.h"
#include "LogProvenanceC2PA.h"
#include "Misc/AssertionMacros.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Provenance/Settings/ConfiguredPathUtilsC2PA.h"
#include "Settings/SigningSettingsC2PA.h"
#include "Templates/UniquePtr.h"

namespace UE::ProvenanceC2PA::SigningDetail
{
/** c2pa_builder_sign reports the size of the manifest it embedded, and a failure as -1. */
constexpr int64 SignFailureResult = -1;
}

namespace UE::ProvenanceC2PA::SigningUtils
{
const char* GetSigningAlgorithmName(ESigningAlgorithmC2PA InAlgorithm)
{
	static_assert(static_cast<int32>(ESigningAlgorithmC2PA::Count) == 7, "ESigningAlgorithmC2PA gained a value; handle it below.");
	switch (InAlgorithm)
	{
	case ESigningAlgorithmC2PA::Es256:   return "es256";
	case ESigningAlgorithmC2PA::Es384:   return "es384";
	case ESigningAlgorithmC2PA::Es512:   return "es512";
	case ESigningAlgorithmC2PA::Ps256:   return "ps256";
	case ESigningAlgorithmC2PA::Ps384:   return "ps384";
	case ESigningAlgorithmC2PA::Ps512:   return "ps512";
	case ESigningAlgorithmC2PA::Ed25519: return "ed25519";
	default: checkNoEntry(); return nullptr;
	}
}

C2paFFI::FC2paSigner* CreateSigner(const FSigningSettingsC2PA& InSettings)
{
	const char* const AlgorithmName = GetSigningAlgorithmName(InSettings.Algorithm);
	if (!AlgorithmName)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "No C2PA name is known for the configured signing algorithm.");
		return nullptr;
	}

	const FString& ConfiguredCertificateChain = InSettings.CertificateChainFile.FilePath;
	const FString& ConfiguredPrivateKey = InSettings.PrivateKeyFile.FilePath;
	if (ConfiguredCertificateChain.IsEmpty() || ConfiguredPrivateKey.IsEmpty())
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Signing needs both a certificate chain and a private key. Set them in Editor Preferences under Provenance C2PA.");
		return nullptr;
	}

	const FString CertificateChainPath = ConfiguredPathUtils::ToAbsolute(ConfiguredCertificateChain);
	const FString PrivateKeyPath = ConfiguredPathUtils::ToAbsolute(ConfiguredPrivateKey);

	FString CertificateChain;
	FString PrivateKey;
	ON_SCOPE_EXIT
	{
		// Never left sitting in memory once whatever needed it has read it.
		FMemory::Memzero(PrivateKey.GetCharArray().GetData(), PrivateKey.GetCharArray().Num() * sizeof(TCHAR));
	};

	if (!FFileHelper::LoadFileToString(CertificateChain, *CertificateChainPath) || !FFileHelper::LoadFileToString(PrivateKey, *PrivateKeyPath))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not read the signing credentials from '%ls' and '%ls'.", *CertificateChainPath, *PrivateKeyPath);
		return nullptr;
	}

	// The conversions have to outlive the call, because C2paSignerInfo only borrows what it points at.
	const auto CertificateChainUtf8 = StringCast<UTF8CHAR>(*CertificateChain);
	const auto PrivateKeyUtf8 = StringCast<UTF8CHAR>(*PrivateKey);
	ON_SCOPE_EXIT
	{
		// Security: prevent key leaking into freed heap memory.
		FMemory::Memzero(const_cast<UTF8CHAR*>(PrivateKeyUtf8.Get()), (PrivateKeyUtf8.Length() + 1) * sizeof(UTF8CHAR));
	};
	const auto TimestampAuthorityUrlUtf8 = StringCast<UTF8CHAR>(*InSettings.TimestampAuthorityUrl);

	C2paFFI::C2paSignerInfo SignerInfo = {};
	SignerInfo.alg = AlgorithmName;
	SignerInfo.sign_cert = reinterpret_cast<const char*>(CertificateChainUtf8.Get());
	SignerInfo.private_key = reinterpret_cast<const char*>(PrivateKeyUtf8.Get());
	// Leaving the timestamp authority unset keeps signing off the network.
	SignerInfo.ta_url = InSettings.TimestampAuthorityUrl.IsEmpty() ? nullptr : reinterpret_cast<const char*>(TimestampAuthorityUrlUtf8.Get());

	C2paFFI::FC2paSigner* const Signer = C2paFFI::c2pa_signer_from_info(&SignerInfo);
	if (!Signer)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA signer from the configured credentials. %ls", *C2paErrorUtils::ConsumeLastError());
	}

	return Signer;
}

bool SignAndEmbed(
	C2paFFI::FC2paBuilder& InBuilder,
	C2paFFI::FC2paSigner& InSigner,
	FStringView InFormat,
	IFileHandle& InSourceFile,
	IFileHandle& InDestinationFile)
{
	const TUniquePtr<FC2paFileHandleStream> SourceStream = FC2paFileHandleStream::Create(InSourceFile);
	const TUniquePtr<FC2paFileHandleStream> DestinationStream = FC2paFileHandleStream::Create(InDestinationFile);
	if (!SourceStream || !DestinationStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not wrap the export files in C2PA streams. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	const FString Format(InFormat);
	const auto FormatUtf8 = StringCast<UTF8CHAR>(*Format);

	// The signed manifest is embedded in the destination as well as handed back, and nothing here needs the copy, so
	// it is released as soon as signing returns.
	const unsigned char* ManifestBytes = nullptr;
	const int64 ManifestSize = C2paFFI::c2pa_builder_sign(
		&InBuilder,
		reinterpret_cast<const char*>(FormatUtf8.Get()),
		SourceStream->GetStream(),
		DestinationStream->GetStream(),
		&InSigner,
		&ManifestBytes);
	if (ManifestBytes)
	{
		C2paFFI::c2pa_free(ManifestBytes);
	}

	if (ManifestSize == SigningDetail::SignFailureResult)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not sign and embed a C2PA manifest as '%ls'. %ls", *Format, *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	return true;
}
}

#endif // WITH_C2PA
