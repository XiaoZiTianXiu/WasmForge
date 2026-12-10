// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Write/ChangeTrackingManifestBuilder.h"

#include "LogAssetProvenance.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance::ChangeTrackingManifestBuilderDetail
{
/** Resolves InInner, logging why nothing will be recorded if the standard's builder is already gone. */
static IManifestBuilder* GetOrLogGone(const TAttribute<IManifestBuilder*>& InInner)
{
	IManifestBuilder* const InnerBuilder = InInner.Get();
	if (!InnerBuilder)
	{
		UE_LOGF(LogAssetProvenance, Warning,
			"The provenance data this edit belongs to was destroyed while the edit was still open, so this could not be recorded."
			);
	}
	return InnerBuilder;
}
}

namespace UE::AssetProvenance
{
bool FChangeTrackingManifestBuilder::AddPlacedAction(TFunctionRef<void(IActionBuilder&)> InBuild, EPlacedSourceType InSourceType)
{
	IManifestBuilder* const InnerBuilder = ChangeTrackingManifestBuilderDetail::GetOrLogGone(Inner);
	if (!InnerBuilder)
	{
		return false;
	}

	const bool bRecorded = InnerBuilder->AddPlacedAction(InBuild, InSourceType);
	bHasChanges |= bRecorded;
	return bRecorded;
}

bool FChangeTrackingManifestBuilder::AddEditByHuman(TFunctionRef<void(IActionMetaDataBuilder&)> InBuild, EHumanEditType InEditType)
{
	IManifestBuilder* const InnerBuilder = ChangeTrackingManifestBuilderDetail::GetOrLogGone(Inner);
	if (!InnerBuilder)
	{
		return false;
	}

	const bool bRecorded = InnerBuilder->AddEditByHuman(InBuild, InEditType);
	bHasChanges |= bRecorded;
	return bRecorded;
}

bool FChangeTrackingManifestBuilder::AddEditByAI(
	TFunctionRef<void(IActionMetaDataBuilder&)> InBuild,
	EGenerativeEditType InEditType,
	TOptional<FAIUsageDisclosure> InDisclosure,
	TOptional<FPromptArgs> InPrompt)
{
	IManifestBuilder* const InnerBuilder = ChangeTrackingManifestBuilderDetail::GetOrLogGone(Inner);
	if (!InnerBuilder)
	{
		return false;
	}

	const bool bRecorded = InnerBuilder->AddEditByAI(InBuild, InEditType, MoveTemp(InDisclosure), MoveTemp(InPrompt));
	bHasChanges |= bRecorded;
	return bRecorded;
}

EUpdateAssetInfoResult FChangeTrackingManifestBuilder::UpdateUnrealAssetInfo(
	const FUnrealAssetInfo& InAssetInfo,
	EUpdateAssetInfoFlags InFlags)
{
	IManifestBuilder* const InnerBuilder = ChangeTrackingManifestBuilderDetail::GetOrLogGone(Inner);
	if (!InnerBuilder)
	{
		return EUpdateAssetInfoResult::Failed;
	}

	const EUpdateAssetInfoResult Result = InnerBuilder->UpdateUnrealAssetInfo(InAssetInfo, InFlags);
	bHasChanges |= Result == EUpdateAssetInfoResult::Recorded;
	return Result;
}

bool FChangeTrackingManifestBuilder::SetThumbnail(FMemoryView InImage, FStringView InMimeType)
{
	IManifestBuilder* const InnerBuilder = ChangeTrackingManifestBuilderDetail::GetOrLogGone(Inner);
	if (!InnerBuilder)
	{
		return false;
	}

	// Counts as a change even though it is not an edit: it alters what the manifest carries, so the asset holding the old
	// one is out of date. Whether it makes the asset worth signing is a different question, and HasUnsignedChanges answers it.
	const bool bRecorded = InnerBuilder->SetThumbnail(InImage, InMimeType);
	bHasChanges |= bRecorded;
	return bRecorded;
}
}
