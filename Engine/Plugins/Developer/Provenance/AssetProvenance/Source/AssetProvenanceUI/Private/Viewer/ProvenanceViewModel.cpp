// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Viewer/ProvenanceViewModel.h"

#include "Containers/BitArray.h"
#include "Internationalization/Internationalization.h"
#include "Misc/EngineVersion.h"
#include "Provenance/Interface/Read/IGenericManifestReader.h"
#include "Provenance/Interface/Read/IProvenanceReader.h"
#include "Provenance/Interface/Read/IUnrealManifestReader.h"
#include "Provenance/Utils/GenerativeAIAssetUtils.h"

#define LOCTEXT_NAMESPACE "ProvenanceViewer"

namespace UE::AssetProvenanceUI::ProvenanceViewModelDetail
{
/** Fills in what a readable manifest says was done, through the richer Unreal reader where Unreal wrote it. */
static void DescribeManifest(const AssetProvenance::IProvenanceReader& InReader, int32 InIndex, FProvenanceManifestView& OutManifest)
{
	using ProvenanceDescribeUtils::EActionDetail;

	const AssetProvenance::IGenericManifestReader& GenericReader = *InReader.GetGenericManifestReader(InIndex);
	const AssetProvenance::IUnrealManifestReader* const UnrealReader = InReader.IsUnrealGeneratedManifest(InIndex)
		? InReader.GetUnrealManifestReader(InIndex)
		: nullptr;

	if (UnrealReader)
	{
		for (int32 ActionIndex = 0; ActionIndex < UnrealReader->NumActions(); ++ActionIndex)
		{
			OutManifest.Actions.Add(ProvenanceDescribeUtils::DescribeUnrealAction(*UnrealReader, ActionIndex, EActionDetail::ActionsAndIngredients));
		}
	}
	else
	{
		for (int32 ActionIndex = 0; ActionIndex < GenericReader.NumActions(); ++ActionIndex)
		{
			OutManifest.Actions.Add(ProvenanceDescribeUtils::DescribeGenericAction(GenericReader, ActionIndex, EActionDetail::ActionsAndIngredients));
		}
	}

	OutManifest.Disclosures = ProvenanceDescribeUtils::DescribeDisclosures(GenericReader);
}

static FProvenanceManifestView MakeUnreadableManifest(int32 InIndex)
{
	FProvenanceManifestView Manifest;
	Manifest.bIsReadable = false;
	Manifest.Heading = FText::Format(LOCTEXT("ManifestUnreadable", "Manifest {0} could not be read."), FText::AsNumber(InIndex + 1));
	return Manifest;
}

static FText GetOriginText(bool bInIsUnreal, const TOptional<FEngineVersion>& InEngineVersion)
{
	if (!bInIsUnreal)
	{
		return LOCTEXT("Origin.Elsewhere", "Written elsewhere");
	}

	return InEngineVersion
		? FText::Format(LOCTEXT("Origin.UnrealVersion", "Unreal {0}"), FText::FromString(InEngineVersion->ToString()))
		: LOCTEXT("Origin.UnrealUnrecorded", "Unreal (version unrecorded)");
}
}

namespace UE::AssetProvenanceUI::ProvenanceViewModelUtils
{
FProvenanceTimeline BuildProvenanceTimeline(const AssetProvenance::IProvenanceReader& InReader)
{
	const int32 NumManifests = InReader.NumManifests();

	FProvenanceTimeline Timeline;
	TBitArray<> InChain(false, NumManifests);

	int32 Current = InReader.GetActiveManifestIndex();
	Timeline.bHasHistory = Current >= 0 && Current < NumManifests;
	while (Current >= 0 && Current < NumManifests && !InChain[Current])
	{
		InChain[Current] = true;
		Timeline.VersionsNewestFirst.Add(Current);
		Current = InReader.GetParentManifestIndex(Current);
	}

	for (int32 Index = 0; Index < NumManifests; ++Index)
	{
		if (!InChain[Index])
		{
			Timeline.FromIngredients.Add(Index);
		}
	}

	return Timeline;
}

FText MakeVersionHeading(int32 InNumber, bool bInIsWorkInProgress, bool bInIsUnreal, const TOptional<FEngineVersion>& InEngineVersion, int32 InContinuesNumber)
{
	const FText StateText = bInIsWorkInProgress
		? LOCTEXT("State.WorkInProgress", "Work in progress (unsigned)")
		: LOCTEXT("State.Signed", "Signed");
	const FText OriginText = ProvenanceViewModelDetail::GetOriginText(bInIsUnreal, InEngineVersion);

	if (InContinuesNumber == INDEX_NONE)
	{
		return FText::Format(LOCTEXT("VersionHeading", "{0} - {1} - {2}"), FText::AsNumber(InNumber), StateText, OriginText);
	}

	return FText::Format(LOCTEXT("VersionHeadingContinues", "{0} - {1} - {2} - continues {3}"),
		FText::AsNumber(InNumber), StateText, OriginText, FText::AsNumber(InContinuesNumber));
}

FText GetActionKindText(AssetProvenance::EProvenanceActionType InActionType)
{
	static_assert(static_cast<int32>(AssetProvenance::EProvenanceActionType::Count) == 8, "EProvenanceActionType gained a value; name it below.");
	switch (InActionType)
	{
	case AssetProvenance::EProvenanceActionType::Created: return LOCTEXT("ActionKind.Created", "Created");
	case AssetProvenance::EProvenanceActionType::Opened: return LOCTEXT("ActionKind.Opened", "Opened");
	case AssetProvenance::EProvenanceActionType::Placed: return LOCTEXT("ActionKind.Placed", "Placed");
	case AssetProvenance::EProvenanceActionType::Edited: return LOCTEXT("ActionKind.Edited", "Edited");
	case AssetProvenance::EProvenanceActionType::Converted: return LOCTEXT("ActionKind.Converted", "Converted");
	case AssetProvenance::EProvenanceActionType::AssetPathChanged: return LOCTEXT("ActionKind.AssetPathChanged", "Asset path changed");
	case AssetProvenance::EProvenanceActionType::EngineVersionChanged: return LOCTEXT("ActionKind.EngineVersionChanged", "Engine version changed");
	case AssetProvenance::EProvenanceActionType::Unknown: [[fallthrough]];
	default: return LOCTEXT("ActionKind.Unknown", "Other action");
	}
}

FText MakeIngredientManifestHeading(const FString& InDisplayName, bool bInIsUnreal)
{
	const FText OriginText = bInIsUnreal
		? LOCTEXT("IngredientOrigin.Unreal", "Written by Unreal")
		: LOCTEXT("IngredientOrigin.Elsewhere", "Written elsewhere");
	return FText::Format(LOCTEXT("IngredientHeading", "'{0}' - {1}"), FText::FromString(InDisplayName), OriginText);
}

FText MakeSummary(FName InStandard, int32 InNumVersions, int32 InNumFromIngredients)
{
	const FText VersionsText = FText::Format(LOCTEXT("Summary.Versions", "{0} - {1} {1}|plural(one=version,other=versions)"),
		FText::FromName(InStandard), FText::AsNumber(InNumVersions));
	if (InNumFromIngredients <= 0)
	{
		return VersionsText;
	}

	return FText::Format(LOCTEXT("Summary.FromIngredients", "{0} - {1} from ingredients"), VersionsText, FText::AsNumber(InNumFromIngredients));
}

FProvenanceView BuildProvenanceView(const FString& InAssetName, const FString& InAssetPath, FName InStandard, const AssetProvenance::IProvenanceReader& InReader)
{
	const FProvenanceTimeline Timeline = BuildProvenanceTimeline(InReader);

	FProvenanceView View;
	View.AssetName = FText::FromString(InAssetName);
	View.AssetPath = FText::FromString(InAssetPath);
	View.Summary = MakeSummary(InStandard, Timeline.VersionsNewestFirst.Num(), Timeline.FromIngredients.Num());
	View.bRecordsGenerativeAI = AssetProvenance::GenerativeAIAssetUtils::RecordsGenerativeAI(InReader);
	View.bHasManifests = InReader.NumManifests() > 0;
	View.bHasHistory = Timeline.bHasHistory;

	const int32 NumVersions = Timeline.VersionsNewestFirst.Num();
	for (int32 Position = 0; Position < NumVersions; ++Position)
	{
		const int32 Index = Timeline.VersionsNewestFirst[Position];
		if (!InReader.GetGenericManifestReader(Index))
		{
			View.Versions.Add(ProvenanceViewModelDetail::MakeUnreadableManifest(Index));
			continue;
		}

		const bool bIsUnreal = InReader.IsUnrealGeneratedManifest(Index);
		const AssetProvenance::IUnrealManifestReader* const UnrealReader = bIsUnreal ? InReader.GetUnrealManifestReader(Index) : nullptr;
		const TOptional<FEngineVersion> EngineVersion = UnrealReader ? UnrealReader->GetEngineVersion() : TOptional<FEngineVersion>();

		const int32 Number = NumVersions - Position;
		const int32 ContinuesNumber = Position + 1 < NumVersions ? Number - 1 : INDEX_NONE;

		FProvenanceManifestView& Manifest = View.Versions.AddDefaulted_GetRef();
		Manifest.Heading = MakeVersionHeading(Number, Position == 0, bIsUnreal, EngineVersion, ContinuesNumber);
		ProvenanceViewModelDetail::DescribeManifest(InReader, Index, Manifest);
	}

	for (const int32 Index : Timeline.FromIngredients)
	{
		const AssetProvenance::IGenericManifestReader* const GenericReader = InReader.GetGenericManifestReader(Index);
		if (!GenericReader)
		{
			View.FromIngredients.Add(ProvenanceViewModelDetail::MakeUnreadableManifest(Index));
			continue;
		}

		FProvenanceManifestView& Manifest = View.FromIngredients.AddDefaulted_GetRef();
		Manifest.Heading = MakeIngredientManifestHeading(ProvenanceDescribeUtils::GetManifestDisplayName(*GenericReader), InReader.IsUnrealGeneratedManifest(Index));
		ProvenanceViewModelDetail::DescribeManifest(InReader, Index, Manifest);
	}

	return View;
}
}

#undef LOCTEXT_NAMESPACE
