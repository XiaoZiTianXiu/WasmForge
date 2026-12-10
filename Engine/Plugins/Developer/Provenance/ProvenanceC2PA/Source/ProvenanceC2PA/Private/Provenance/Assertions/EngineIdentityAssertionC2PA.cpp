// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Assertions/EngineIdentityAssertionC2PA.h"

#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "Dom/JsonObject.h"
#include "LogProvenanceC2PA.h"
#include "Provenance/Settings/EngineIdentitySettings.h"

namespace UE::ProvenanceC2PA::EngineIdentityAssertionDetail
{
/**
 * What the build's values are called.
 *
 * Unnamespaced, because the assertion's own label already is and an action reaching this through a namespaced parameter
 * key namespaces it there. @see Keys::Unreal::CustomData::DataParameter.
 */
constexpr const TCHAR* MajorField = TEXT("major");
constexpr const TCHAR* MinorField = TEXT("minor");
constexpr const TCHAR* PatchField = TEXT("patch");
constexpr const TCHAR* ChangelistField = TEXT("changelist");
constexpr const TCHAR* BranchField = TEXT("branch");

/** What shape the Unreal data around the build is written in. On the assertion only; an action states no format. */
constexpr const TCHAR* FormatVersionField = TEXT("formatVersion");
}

namespace UE::ProvenanceC2PA::EngineIdentityAssertion
{
TSharedRef<FJsonObject> MakeEngineObject(const FEngineIdentity& InIdentity, const FEngineIdentitySettings& InEngineIdentitySettings)
{
	using namespace EngineIdentityAssertionDetail;

	const TSharedRef<FJsonObject> Engine = MakeShared<FJsonObject>();
	Engine->SetNumberField(MajorField, InIdentity.Major);
	Engine->SetNumberField(MinorField, InIdentity.Minor);
	Engine->SetNumberField(PatchField, InIdentity.Patch);
	Engine->SetNumberField(ChangelistField, InIdentity.Changelist);

	// Left out rather than written empty. A manifest is signed and may be published, and an internal stream name is not
	// something to disclose by accident.
	if (InEngineIdentitySettings.bIncludeBranchName && !InIdentity.Branch.IsEmpty())
	{
		Engine->SetStringField(BranchField, InIdentity.Branch);
	}

	return Engine;
}

TSharedRef<FJsonObject> MakeAssertionData(
	const FEngineIdentity& InIdentity,
	EUnrealProvenanceFormatVersionC2PA InFormatVersion,
	const FEngineIdentitySettings& InEngineIdentitySettings)
{
	const TSharedRef<FJsonObject> Data = MakeEngineObject(InIdentity, InEngineIdentitySettings);

	// The number rather than the enumerator's name, so that a reader can tell an older format from a newer one instead of
	// only telling them apart.
	Data->SetNumberField(EngineIdentityAssertionDetail::FormatVersionField, static_cast<int32>(InFormatVersion));
	return Data;
}

TOptional<FEngineIdentity> ReadEngineObject(const FJsonObject& InData)
{
	using namespace EngineIdentityAssertionDetail;

	// The major version alone decides whether this names a build at all, matching FEngineIdentity::IsSet. Every other
	// field is left at zero where it is missing, so one added later reads the same way its absence always did.
	FEngineIdentity Identity;
	if (!InData.TryGetNumberField(MajorField, Identity.Major) || !Identity.IsSet())
	{
		return {};
	}

	InData.TryGetNumberField(MinorField, Identity.Minor);
	InData.TryGetNumberField(PatchField, Identity.Patch);
	InData.TryGetNumberField(ChangelistField, Identity.Changelist);
	InData.TryGetStringField(BranchField, Identity.Branch);
	return Identity;
}

TOptional<FEngineIdentity> ReadFromManifest(const FJsonObject& InManifest)
{
	const TSharedPtr<FJsonObject> Assertion = WorkingStoreJsonUtils::FindAssertion(InManifest, Keys::Unreal::Assertions::EngineLabel);
	if (!Assertion)
	{
		return {};
	}

	const TSharedPtr<FJsonObject>* Data = nullptr;
	if (!Assertion->TryGetObjectField(TEXT("data"), Data))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "This manifest names the engine build that recorded it, but carries no readable data for it.");
		return {};
	}

	return ReadEngineObject(**Data);
}
}
