// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Signing/StandardSigningSetupC2PA.h"

#include "LogProvenanceC2PA.h"
#include "Misc/Paths.h"
#include "Provenance/Settings/ConfiguredPathUtilsC2PA.h"
#include "Provenance/Signing/LocalCredentialUtilsC2PA.h"
#include "Settings/ProvenanceSettingsPerUserC2PA.h"

#if WITH_C2PA
#include "C2pa/C2paFFI.h"
#include "C2pa/Signing/SigningUtils.h"
#endif

namespace UE::ProvenanceC2PA::StandardSigningSetupDetail
{
/** @return Whether the signing settings name exactly the generated certificate and key. */
static bool PointsAtGeneratedFiles(const FSigningSettingsC2PA& InSettings, const LocalCredentialUtils::FLocalCredentialPaths& InPaths)
{
	const FString CertificateChain = ConfiguredPathUtils::ToAbsolute(InSettings.CertificateChainFile.FilePath);
	const FString PrivateKey = ConfiguredPathUtils::ToAbsolute(InSettings.PrivateKeyFile.FilePath);
	return FPaths::IsSamePath(CertificateChain, InPaths.CertificateChain) && FPaths::IsSamePath(PrivateKey, InPaths.PrivateKey);
}

/**
 * @return Whether anything is configured for signing, even if it does not work. Configured but broken credentials count,
 * so they are never replaced. Generated ones that are missing or expired do not, because nothing the user chose is lost.
 */
static bool IsSigningSetUp(const FSigningSettingsC2PA& InSettings, const LocalCredentialUtils::FLocalCredentialPaths& InPaths)
{
	const bool bAnythingConfigured = !InSettings.CertificateChainFile.FilePath.IsEmpty() || !InSettings.PrivateKeyFile.FilePath.IsEmpty();
	return bAnythingConfigured && (!PointsAtGeneratedFiles(InSettings, InPaths) || LocalCredentialUtils::AreUsable(InPaths));
}

static void WriteSettings(UProvenanceSettingsPerUserC2PA& InSettings, const LocalCredentialUtils::FLocalCredentialPaths& InPaths)
{
	InSettings.SigningSettings.Algorithm = ESigningAlgorithmC2PA::Es256;
	InSettings.SigningSettings.CertificateChainFile.FilePath = ConfiguredPathUtils::ToConfigured(InPaths.CertificateChain);
	InSettings.SigningSettings.PrivateKeyFile.FilePath = ConfiguredPathUtils::ToConfigured(InPaths.PrivateKey);

	// Appended, never replacing: the anchors already listed keep trusting what earlier generations and other signers signed.
	InSettings.TrustSettings.TrustAnchorFiles.AddDefaulted_GetRef().FilePath = ConfiguredPathUtils::ToConfigured(InPaths.TrustAnchor);
}
}

namespace UE::ProvenanceC2PA
{
AssetProvenance::ESetUpDefaultSigningResult FStandardSigningSetupC2PA::SetUpDefaultSigningIfNeeded()
{
	using namespace StandardSigningSetupDetail;
	using AssetProvenance::ESetUpDefaultSigningResult;

	const LocalCredentialUtils::FLocalCredentialPaths Paths = LocalCredentialUtils::MakePaths();
	if (IsSigningSetUp(GetDefault<UProvenanceSettingsPerUserC2PA>()->SigningSettings, Paths))
	{
		return ESetUpDefaultSigningResult::AlreadySetUp;
	}

	// Always a new set, never reused: each generation's root has a file of its own, which is the one to trust.
	if (!LocalCredentialUtils::Generate(Paths))
	{
		return ESetUpDefaultSigningResult::Failed;
	}

	UProvenanceSettingsPerUserC2PA& Settings = *GetMutableDefault<UProvenanceSettingsPerUserC2PA>();
	WriteSettings(Settings, Paths);
	Settings.SaveConfig();

	UE_LOGF(LogProvenanceC2PA, Display, "Signing was set up with credentials generated in '%ls'.", *FPaths::GetPath(Paths.CertificateChain));
	return ESetUpDefaultSigningResult::Success;
}

bool FStandardSigningSetupC2PA::CanSign() const
{
#if WITH_C2PA
	C2paFFI::FC2paSigner* const Signer = SigningUtils::CreateSigner(GetDefault<UProvenanceSettingsPerUserC2PA>()->SigningSettings);
	if (!Signer)
	{
		return false;
	}

	C2paFFI::c2pa_free(Signer);
	return true;
#else
	// Signing itself reports that this build cannot sign.
	return true;
#endif
}
}
