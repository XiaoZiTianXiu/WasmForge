// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Write/ManifestBuilderC2PA.h"

#include "Containers/Array.h"
#include "LogProvenanceC2PA.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "Provenance/Data/AssetDataC2PA.h"
#include "Provenance/Data/History/PerActionType/AssetPathChangedDetails.h"
#include "Provenance/Data/History/PerActionType/CreationByAIDetails.h"
#include "Provenance/Data/History/PerActionType/EditByAIDetails.h"
#include "Provenance/Data/History/PerActionType/EditByHumanDetails.h"
#include "Provenance/Write/HistoryRecordUtils.h"
#include "Provenance/Data/History/HistoryConversionUtils.h"
#include "Provenance/Data/History/RecordedPromptUtils.h"
#include "Provenance/Data/History/PerActionType/PlacementDetails.h"
#include "Provenance/Utils/ActionMetaDataBuilder.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UnrealTemplate.h"

#if WITH_C2PA
#include "C2pa/Context/C2paContextUtils.h"
#include "C2pa/Format/EIngredientRelationshipC2PA.h"
#include "Misc/ScopeExit.h"
#include "Provenance/Write/ActionBuilderC2PA.h"
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA::ManifestBuilderDetail
{
/**
 * Marks every ICapturedIngredient taken since the last signature as stale, now that an action has been appended past
 * them, and drops the flag: a fresh one is allocated the next time CaptureAsIngredient runs, so captures made before
 * and after this action never share one.
 */
static void InvalidateCapturesTakenBeforeThisAction(TSharedPtr<bool>& InOutCaptureFreshnessFlag)
{
	if (InOutCaptureFreshnessFlag.IsValid())
	{
		*InOutCaptureFreshnessFlag = false;
		InOutCaptureFreshnessFlag.Reset();
	}
}
}

namespace UE::ProvenanceC2PA
{
FManifestBuilderC2PA::FManifestBuilderC2PA(
	FAssetDataC2PA& InAssetData, TAttribute<FProvenanceThumbnailSettings> InThumbnailSettings, TSharedPtr<bool>& InCaptureFreshnessFlag
	)
	: AssetData(InAssetData)
	, ThumbnailSettings(MoveTemp(InThumbnailSettings))
	, CaptureFreshnessFlag(InCaptureFreshnessFlag)
{
}

bool FManifestBuilderC2PA::AddPlacedAction(
	TFunctionRef<void(AssetProvenance::IActionBuilder&)> InBuild,
	AssetProvenance::EPlacedSourceType InSourceType)
{
#if WITH_C2PA
	// Checked against what has already been recorded, which needs no round trip and nothing to heal: an identifier is
	// unique or not against data already in hand.
	FActionBuilderC2PA Builder(AssetData.History);
	InBuild(Builder);

	// Before anything is recorded, so that a callback naming something a manifest cannot carry leaves the history exactly
	// as it was rather than holding an action nobody can build.
	if (!HistoryRecordUtils::CanRecordActionData(Builder.Data))
	{
		return false;
	}

	if (Builder.GetIngredientIds().IsEmpty())
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "An action saying something was placed has to say what was placed, so no action was recorded.");
		return false;
	}

	// Verifying, because capturing an ingredient reads whatever manifest its bytes carry and checking it is the only
	// thing that entitles this asset to name it.
	C2paFFI::C2paContext* const Context = C2paContextUtils::CreateContext();
	if (!Context)
	{
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	// The bytes are read now, while they exist. Everything else about this action is data that can wait.
	if (!CapturePendingIngredients(*Context, Builder, EIngredientRelationshipC2PA::ComponentOf, AssetData.History))
	{
		return false;
	}

	FPlacementDetails Details;
	Details.SourceType = InSourceType;
	Details.IngredientIds = Builder.GetIngredientIds();

	HistoryRecordUtils::AppendAction(
		AssetData.History, ERecordedActionType::Placed, Builder.Data, Builder.SensitiveCustomDataIds, FInstancedStruct::Make(Details));
	ManifestBuilderDetail::InvalidateCapturesTakenBeforeThisAction(CaptureFreshnessFlag);

	return true;
#else
	UE_LOGF(LogProvenanceC2PA, Warning, "This build has no C2PA library, so an ingredient cannot be captured and no placement can be recorded.");
	return false;
#endif
}

bool FManifestBuilderC2PA::AddEditByHuman(
	TFunctionRef<void(AssetProvenance::IActionMetaDataBuilder&)> InBuild,
	AssetProvenance::EHumanEditType InEditType)
{
	// Metadata saying nothing is allowed through: an action naming nothing but the edit itself still says the content
	// changed, which is a claim worth recording and one a signature stands behind.
	AssetProvenance::FActionMetaDataBuilder Builder;
	InBuild(Builder);

	// Before anything is recorded, so that a callback naming something a manifest cannot carry leaves the history exactly
	// as it was rather than holding an action nobody can build.
	if (!HistoryRecordUtils::CanRecordActionData(Builder.Data))
	{
		return false;
	}

	FEditByHumanDetails Details;
	Details.EditType = InEditType;

	HistoryRecordUtils::AppendAction(
		AssetData.History, ERecordedActionType::EditedByHuman, Builder.Data, Builder.SensitiveCustomDataIds, FInstancedStruct::Make(Details));
	ManifestBuilderDetail::InvalidateCapturesTakenBeforeThisAction(CaptureFreshnessFlag);

	return true;
}

bool FManifestBuilderC2PA::AddEditByAI(
	TFunctionRef<void(AssetProvenance::IActionMetaDataBuilder&)> InBuild,
	AssetProvenance::EGenerativeEditType InEditType,
	TOptional<AssetProvenance::FAIUsageDisclosure> InDisclosure,
	TOptional<AssetProvenance::FPromptArgs> InPrompt
	)
{
	AssetProvenance::FActionMetaDataBuilder Builder;
	InBuild(Builder);

	// Before anything is recorded, so that a callback naming something a manifest cannot carry leaves the history exactly
	// as it was rather than holding an action nobody can build.
	if (!HistoryRecordUtils::CanRecordActionData(Builder.Data))
	{
		return false;
	}

	FEditByAIDetails Details;
	Details.EditType = InEditType;
	RecordedPromptUtils::RecordPrompt(Details, InPrompt);
	Details.DisclosureIndex = InDisclosure
		? HistoryRecordUtils::FindOrAddDisclosure(AssetData.History, *InDisclosure)
		: INDEX_NONE;

	// Names no ingredients of its own. The public call takes no ingredient callback, so the only input a generative edit
	// can record here is its prompt, which the manifest grows an ingredient for when it is built.
	HistoryRecordUtils::AppendAction(
		AssetData.History, ERecordedActionType::EditedByAI, Builder.Data, Builder.SensitiveCustomDataIds, FInstancedStruct::Make(Details)
		);
	ManifestBuilderDetail::InvalidateCapturesTakenBeforeThisAction(CaptureFreshnessFlag);

	return true;
}

AssetProvenance::EUpdateAssetInfoResult FManifestBuilderC2PA::UpdateUnrealAssetInfo(const AssetProvenance::FUnrealAssetInfo& InAssetInfo, AssetProvenance::EUpdateAssetInfoFlags InFlags)
{
	FProvenanceC2PA_ManifestMetaData& MetaData = AssetData.History.MetaData;
	
	// Reconciled rather than set, and may be called on every save, read and signature
	if (MetaData.bHasAssetInfo && MetaData.AssetInfo == InAssetInfo)
	{
		return AssetProvenance::EUpdateAssetInfoResult::NoChange;
	}

	// bHasAssetInfo, not an empty path, distinguishes "never recorded" from "moved" - matches AssetPathChange::HasAssetPathChanged's rule.
	const bool bMoved = MetaData.bHasAssetInfo
		&& MetaData.AssetInfo.AssetPath != InAssetInfo.AssetPath;
	if (bMoved && EnumHasAnyFlags(InFlags, AssetProvenance::EUpdateAssetInfoFlags::TrackPathChangeAsAction))
	{
		UE_LOGF(LogProvenanceC2PA, Log, "This asset recorded '%ls', so the change to '%ls' is being recorded as an action.",
			*MetaData.AssetInfo.AssetPath.ToString(), *InAssetInfo.AssetPath.ToString()
			);

		FAssetPathChangedDetails Details;
		Details.NewAssetPath = InAssetInfo.AssetPath;

		const AssetProvenance::FUnrealActionData ActionData;
		HistoryRecordUtils::AppendAction(
			AssetData.History, ERecordedActionType::AssetPathChanged, ActionData, {}, FInstancedStruct::Make(Details));
		ManifestBuilderDetail::InvalidateCapturesTakenBeforeThisAction(CaptureFreshnessFlag);
	}

	MetaData.AssetInfo = InAssetInfo;
	MetaData.bHasAssetInfo = true;
	return AssetProvenance::EUpdateAssetInfoResult::Recorded;
}

bool FManifestBuilderC2PA::SetThumbnail(FMemoryView InImage, FStringView InMimeType)
{
	const FProvenanceThumbnailSettings Settings = ThumbnailSettings.Get();

	// Refused rather than stored and dropped later: bytes that no manifest will ever carry would still cost the asset the
	// room to hold them, and a caller told the recording succeeded would have been told something untrue.
	if (!Settings.bAllowThumbnails)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Thumbnails are turned off for this project, so what the asset looks like was not recorded.");
		return false;
	}

	if (InImage.IsEmpty())
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "An empty image cannot be recorded as a thumbnail.");
		return false;
	}

	// InImage is whatever the caller handed over, so the ceiling is enforced here rather than trusted of them. 
	// Disallow narrowing conversion; it would correspond to a thumbnail of 2GB, which is not intended to have such sizes anyway. 
	const uint64 MaxSizeInBytes = FMath::Min(Settings.GetMaxSizeInBytes(), static_cast<uint64>(TNumericLimits<uint32>::Max()));
	if (InImage.GetSize() > MaxSizeInBytes)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "A thumbnail of %" UINT64_FMT " bytes is more than the %" UINT64_FMT " bytes a manifest may carry, so what the asset looks like was not recorded.",
			InImage.GetSize(), MaxSizeInBytes
			);
		return false;
	}

	// Latest wins. The thumbnail is state rather than an action, so recording it again replaces what was there instead of
	// accumulating - which is what the previous design needed a whole definition rewrite to achieve.
	const int32 ImageSizeInBytes = static_cast<int32>(InImage.GetSize());
	AssetData.History.MetaData.Thumbnail = TArray<uint8>(static_cast<const uint8*>(InImage.GetData()), ImageSizeInBytes);
	AssetData.History.MetaData.ThumbnailMimeType = FString(InMimeType);

	return true;
}
}
