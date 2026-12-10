// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/SRigMapperCrossRigLauncher.h"

#include "CrossRig/RigMapperRigDescriptorBuilder.h"
#include "RigMapperDefinition.h"

#include "AssetRegistry/AssetData.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/PackageName.h"
#include "PropertyCustomizationHelpers.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "RigMapperCrossRigLauncher"

void SRigMapperCrossRigLauncher::Construct(const FArguments& InArgs)
{
	StatusText = LOCTEXT("Idle", "Pick source and target meshes.");

	ChildSlot
	[
		SNew(SVerticalBox)

		// Source mesh picker.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("SourceLabel", "Source Rig"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SObjectPropertyEntryBox)
				.AllowedClass(USkeletalMesh::StaticClass())
				.ObjectPath(this, &SRigMapperCrossRigLauncher::GetSourceMeshPath)
				.OnObjectChanged(this, &SRigMapperCrossRigLauncher::OnSourceMeshChanged)
				.AllowClear(true)
				.DisplayThumbnail(true)
			]
		]

		// Target mesh picker.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("TargetLabel", "Target Rig"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SObjectPropertyEntryBox)
				.AllowedClass(USkeletalMesh::StaticClass())
				.ObjectPath(this, &SRigMapperCrossRigLauncher::GetTargetMeshPath)
				.OnObjectChanged(this, &SRigMapperCrossRigLauncher::OnTargetMeshChanged)
				.AllowClear(true)
				.DisplayThumbnail(true)
			]
		]

		// Find / Create actions.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("FindButton", "Find Existing"))
				.ToolTipText(LOCTEXT("FindButtonTooltip", "Scan the project for RigMapperDefinitions that already fit this pair"))
				.IsEnabled(this, &SRigMapperCrossRigLauncher::HasBothMeshes)
				.OnClicked(this, &SRigMapperCrossRigLauncher::OnFindClicked)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("CreateButton", "Create Draft"))
				.ToolTipText(LOCTEXT("CreateButtonTooltip", "Create a new RigMapperDefinition with Inputs/Outputs populated from both rigs"))
				.IsEnabled(this, &SRigMapperCrossRigLauncher::HasBothMeshes)
				.OnClicked(this, &SRigMapperCrossRigLauncher::OnCreateDraftClicked)
			]
		]

		// Status line.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f, 0.0f, 4.0f, 4.0f)
		[
			SNew(STextBlock)
			.Text(this, &SRigMapperCrossRigLauncher::GetStatusText)
			.ToolTipText(this, &SRigMapperCrossRigLauncher::GetStatusText)
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
		]

		// Results.
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(4.0f)
		[
			SAssignNew(MatchListView, SListView<TSharedPtr<FRigMapperDefinitionMatch>>)
			.ListItemsSource(&Matches)
			.OnGenerateRow(this, &SRigMapperCrossRigLauncher::OnGenerateMatchRow)
			.OnMouseButtonDoubleClick(this, &SRigMapperCrossRigLauncher::OnMatchDoubleClicked)
			.SelectionMode(ESelectionMode::Single)
		]
	];
}

FString SRigMapperCrossRigLauncher::GetSourceMeshPath() const
{
	return SourceMesh.IsValid() ? SourceMesh->GetPathName() : FString();
}

FString SRigMapperCrossRigLauncher::GetTargetMeshPath() const
{
	return TargetMesh.IsValid() ? TargetMesh->GetPathName() : FString();
}

void SRigMapperCrossRigLauncher::OnSourceMeshChanged(const FAssetData& InAssetData)
{
	SourceMesh = Cast<USkeletalMesh>(InAssetData.GetAsset());
	ResetResults();
}

void SRigMapperCrossRigLauncher::OnTargetMeshChanged(const FAssetData& InAssetData)
{
	TargetMesh = Cast<USkeletalMesh>(InAssetData.GetAsset());
	ResetResults();
}

bool SRigMapperCrossRigLauncher::HasBothMeshes() const
{
	return SourceMesh.IsValid() && TargetMesh.IsValid();
}

void SRigMapperCrossRigLauncher::ResetResults()
{
	// Stale results from a previous pair would be actively misleading here - a coverage score is only
	// meaningful for the pair it was computed against.
	Matches.Reset();

	if (MatchListView.IsValid())
	{
		MatchListView->RequestListRefresh();
	}

	StatusText = LOCTEXT("Idle", "Pick source and target meshes.");
}

FReply SRigMapperCrossRigLauncher::OnFindClicked()
{
	Matches.Reset();

	if (!HasBothMeshes())
	{
		return FReply::Handled();
	}

	const FRigMapperRigDescriptor SourceDescriptor = FRigMapperRigDescriptorBuilder::BuildDescriptor(SourceMesh.Get());
	const FRigMapperRigDescriptor TargetDescriptor = FRigMapperRigDescriptorBuilder::BuildDescriptor(TargetMesh.Get());

	const TArray<FRigMapperDefinitionMatch> Found = FRigMapperCrossRigPairFinder::FindDefinitionsForPair(SourceDescriptor, TargetDescriptor);

	Matches.Reserve(Found.Num());
	for (const FRigMapperDefinitionMatch& Match : Found)
	{
		Matches.Add(MakeShared<FRigMapperDefinitionMatch>(Match));
	}

	if (MatchListView.IsValid())
	{
		MatchListView->RequestListRefresh();
	}

	StatusText = Matches.IsEmpty()
		? LOCTEXT("NoMatches", "No matching definitions.")
		: FText::Format(LOCTEXT("FoundMatches", "{0} match(es), best first. Double-click to open."), Matches.Num());

	return FReply::Handled();
}

FReply SRigMapperCrossRigLauncher::OnCreateDraftClicked()
{
	if (!HasBothMeshes())
	{
		return FReply::Handled();
	}

	const FRigMapperRigDescriptor SourceDescriptor = FRigMapperRigDescriptorBuilder::BuildDescriptor(SourceMesh.Get());
	const FRigMapperRigDescriptor TargetDescriptor = FRigMapperRigDescriptorBuilder::BuildDescriptor(TargetMesh.Get());

	// Same folder convention as the existing "Populate from Mesh" workflow: land next to the source mesh,
	// since that is the asset the user already had in mind when they opened this tool.
	const FString PackagePath = FPackageName::GetLongPackagePath(SourceMesh->GetPathName());

	if (URigMapperDefinition* Draft = FRigMapperCrossRigPairFinder::CreateDraftDefinition(SourceDescriptor, TargetDescriptor, PackagePath))
	{
		StatusText = FText::Format(LOCTEXT("Created", "Created '{0}'."), FText::FromString(Draft->GetName()));
		OpenDefinitionEditor(Draft);
	}
	else
	{
		StatusText = LOCTEXT("CreateFailed", "Create failed. See Output Log.");
	}

	return FReply::Handled();
}

TSharedRef<ITableRow> SRigMapperCrossRigLauncher::OnGenerateMatchRow(TSharedPtr<FRigMapperDefinitionMatch> InMatch, const TSharedRef<STableViewBase>& InOwnerTable)
{
	const FString DefinitionName = InMatch.IsValid() ? InMatch->Definition.GetAssetName() : FString();
	const double SourceCoveragePercent = InMatch.IsValid() ? InMatch->SourceCoverage * 100.0 : 0.0;
	const double TargetCoveragePercent = InMatch.IsValid() ? InMatch->TargetCoverage * 100.0 : 0.0;

	return SNew(STableRow<TSharedPtr<FRigMapperDefinitionMatch>>, InOwnerTable)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		.Padding(4.0f, 2.0f)
		[
			SNew(STextBlock)
			.Text(FText::FromString(DefinitionName))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.0f, 2.0f)
		[
			SNew(STextBlock)
			.Text(FText::Format(
				LOCTEXT("CoverageColumn", "source {0}% / target {1}%"),
				FText::AsNumber(FMath::RoundToInt(SourceCoveragePercent)),
				FText::AsNumber(FMath::RoundToInt(TargetCoveragePercent))))
		]
	];
}

void SRigMapperCrossRigLauncher::OnMatchDoubleClicked(TSharedPtr<FRigMapperDefinitionMatch> InMatch)
{
	if (!InMatch.IsValid())
	{
		return;
	}

	// LoadSynchronous rather than requiring the caller to have loaded it already: a match found by
	// asset-registry scan is not guaranteed to still be resident.
	if (URigMapperDefinition* Definition = InMatch->Definition.LoadSynchronous())
	{
		OpenDefinitionEditor(Definition);
	}
}

FText SRigMapperCrossRigLauncher::GetStatusText() const
{
	return StatusText;
}

void SRigMapperCrossRigLauncher::OpenDefinitionEditor(URigMapperDefinition* InDefinition)
{
	if (!InDefinition || !GEditor)
	{
		return;
	}

	if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
	{
		// Brings an already-open editor for this definition to the front rather than opening a duplicate.
		AssetEditorSubsystem->OpenEditorForAsset(InDefinition);
	}
}

#undef LOCTEXT_NAMESPACE
