// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/SRigMapperCurveImportPicker.h"

#include "AssetRegistry/AssetData.h"
#include "CrossRig/RigMapperRigDescriptorBuilder.h"
#include "Engine/SkeletalMesh.h"
#include "PropertyCustomizationHelpers.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateColor.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "RigMapperCurveImportPicker"

namespace UE::RigMapper::CrossRig::Private
{
	static FText GetSourceDisplayText(ERigMapperRigElementSource InSource)
	{
		switch (InSource)
		{
		case ERigMapperRigElementSource::SkeletonCurve:
			return LOCTEXT("SourceSkeletonCurve", "Skeleton");
		case ERigMapperRigElementSource::MeshCurve:
			return LOCTEXT("SourceMeshCurve", "Mesh");
		case ERigMapperRigElementSource::ControlRigCurve:
			return LOCTEXT("SourceControlRigCurve", "Control Rig Curve");
		case ERigMapperRigElementSource::ControlRigControl:
			return LOCTEXT("SourceControlRigControl", "Control Rig Control");
		case ERigMapperRigElementSource::Bone:
			return LOCTEXT("SourceBone", "Bone");
		default:
			return LOCTEXT("SourceUnknown", "Unknown");
		}
	}
}

void SRigMapperCurveImportPicker::Construct(const FArguments& InArgs)
{
	OnConfirmedDelegate = InArgs._OnConfirmed;
	OnCancelledDelegate = InArgs._OnCancelled;

	ChildSlot
	[
		SNew(SVerticalBox)

		// Mesh picker.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("MeshLabel", "Skeletal Mesh"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SObjectPropertyEntryBox)
				.AllowedClass(USkeletalMesh::StaticClass())
				.ObjectPath(this, &SRigMapperCurveImportPicker::GetMeshPath)
				.OnObjectChanged(this, &SRigMapperCurveImportPicker::OnMeshChanged)
				.AllowClear(true)
				.DisplayThumbnail(true)
			]
		]

		// Search.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(SSearchBox)
			.HintText(LOCTEXT("SearchHint", "Search curves..."))
			.OnTextChanged(this, &SRigMapperCurveImportPicker::OnSearchTextChanged)
		]

		// Source-kind toggles.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				MakeSourceToggle(LOCTEXT("ToggleSkeleton", "Skeleton"), ERigMapperRigElementSource::SkeletonCurve)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				MakeSourceToggle(LOCTEXT("ToggleMesh", "Mesh"), ERigMapperRigElementSource::MeshCurve)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				MakeSourceToggle(LOCTEXT("ToggleControlRigCurves", "Control Rig Curves"), ERigMapperRigElementSource::ControlRigCurve)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				MakeSourceToggle(LOCTEXT("ToggleControlRigControls", "Control Rig Controls"), ERigMapperRigElementSource::ControlRigControl)
			]
		]

		// Curve list.
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			[
				SAssignNew(ListView, SListView<TSharedPtr<FRigMapperRigElement>>)
				.ListItemsSource(&FilteredElements)
				.OnGenerateRow(this, &SRigMapperCurveImportPicker::OnGenerateRow)
				.SelectionMode(ESelectionMode::Multi)
			]
		]

		// Result count + bulk selection.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(this, &SRigMapperCurveImportPicker::GetResultCountText)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("SelectAll", "Select Shown"))
				.ToolTipText(LOCTEXT("SelectAllTooltip", "Select every curve currently passing the search and filters"))
				.OnClicked(this, &SRigMapperCurveImportPicker::OnSelectAllClicked)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("SelectNone", "Clear"))
				.OnClicked(this, &SRigMapperCurveImportPicker::OnSelectNoneClicked)
			]
		]

		// Import / Cancel.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.HAlign(HAlign_Right)
		.Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("Import", "Import Selected"))
				.IsEnabled(this, &SRigMapperCurveImportPicker::CanImport)
				.OnClicked(this, &SRigMapperCurveImportPicker::OnImportClicked)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("Cancel", "Cancel"))
				.OnClicked(this, &SRigMapperCurveImportPicker::OnCancelClicked)
			]
		]
	];
}

TSharedRef<SWidget> SRigMapperCurveImportPicker::MakeSourceToggle(const FText& InLabel, ERigMapperRigElementSource InSource)
{
	return SNew(SCheckBox)
		.IsChecked(this, &SRigMapperCurveImportPicker::GetSourceToggleState, InSource)
		.OnCheckStateChanged(this, &SRigMapperCurveImportPicker::OnSourceToggleChanged, InSource)
		[
			SNew(STextBlock)
			.Text(InLabel)
		];
}

FString SRigMapperCurveImportPicker::GetMeshPath() const
{
	const USkeletalMesh* Mesh = SelectedMesh.Get();
	return Mesh ? Mesh->GetPathName() : FString();
}

void SRigMapperCurveImportPicker::OnMeshChanged(const FAssetData& InAssetData)
{
	SelectedMesh = Cast<USkeletalMesh>(InAssetData.GetAsset());

	/**
	 * Clears selection BEFORE AllElements is rebuilt, not after.
	 *
	 * AllElements is about to be replaced with fresh TSharedPtr instances, and SListView tracks
	 * selection by that identity - every currently selected row is about to be orphaned, not removed.
	 * An orphaned TSharedPtr stays alive and Element.IsValid() in GetSelectedCurveNames() only checks
	 * that, so without this an Import press after switching meshes would still succeed and return curve
	 * names gathered from the PREVIOUS mesh.
	 */
	if (ListView.IsValid())
	{
		ListView->ClearSelection();
	}

	AllElements.Reset();
	Descriptor = FRigMapperRigDescriptor();

	if (USkeletalMesh* Mesh = SelectedMesh.Get())
	{
		/**
		 * Bones are excluded at the gather step, not merely hidden from the list. A definition can only
		 * ever read or write float curves, so an Input or Output named after a bone would produce a graph
		 * that can never be applied - offering one behind a toggle would be offering a mistake.
		 */
		FRigMapperRigDescriptorBuilder::FOptions Options;
		Options.bIncludeBones = false;

		Descriptor = FRigMapperRigDescriptorBuilder::BuildDescriptor(Mesh, Options);

		AllElements.Reserve(Descriptor.Elements.Num());
		for (const FRigMapperRigElement& Element : Descriptor.Elements)
		{
			// Belt and braces against the gather options above: IsDrivable is the authority on whether a
			// name may appear in a definition, so honor it here rather than trusting bIncludeBones alone.
			if (Element.IsDrivable())
			{
				AllElements.Add(MakeShared<FRigMapperRigElement>(Element));
			}
		}

		// Alphabetical, case-sensitive: a MetaHuman-scale list is unusable in gather order (skeleton
		// curves, then mesh curves, then control channels), and the case-sensitive comparison matches how
		// names are treated everywhere else in this module.
		AllElements.Sort(
			[](const TSharedPtr<FRigMapperRigElement>& InA, const TSharedPtr<FRigMapperRigElement>& InB)
			{
				return InA->Name.Compare(InB->Name, ESearchCase::CaseSensitive) < 0;
			});
	}

	RefreshFilteredList();
}

void SRigMapperCurveImportPicker::OnSearchTextChanged(const FText& InText)
{
	SearchText = InText.ToString();
	RefreshFilteredList();
}

ECheckBoxState SRigMapperCurveImportPicker::GetSourceToggleState(ERigMapperRigElementSource InSource) const
{
	return PassesSourceToggle(InSource) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SRigMapperCurveImportPicker::OnSourceToggleChanged(ECheckBoxState InState, ERigMapperRigElementSource InSource)
{
	const bool bChecked = InState == ECheckBoxState::Checked;

	switch (InSource)
	{
	case ERigMapperRigElementSource::SkeletonCurve:
		bShowSkeletonCurves = bChecked;
		break;
	case ERigMapperRigElementSource::MeshCurve:
		bShowMeshCurves = bChecked;
		break;
	case ERigMapperRigElementSource::ControlRigCurve:
		bShowControlRigCurves = bChecked;
		break;
	case ERigMapperRigElementSource::ControlRigControl:
		bShowControlRigControls = bChecked;
		break;
	default:
		// Bone has no toggle by design; nothing else can reach here.
		return;
	}

	RefreshFilteredList();
}

bool SRigMapperCurveImportPicker::PassesSourceToggle(ERigMapperRigElementSource InSource) const
{
	switch (InSource)
	{
	case ERigMapperRigElementSource::SkeletonCurve:
		return bShowSkeletonCurves;
	case ERigMapperRigElementSource::MeshCurve:
		return bShowMeshCurves;
	case ERigMapperRigElementSource::ControlRigCurve:
		return bShowControlRigCurves;
	case ERigMapperRigElementSource::ControlRigControl:
		return bShowControlRigControls;
	default:
		return false;
	}
}

void SRigMapperCurveImportPicker::RefreshFilteredList()
{
	FilteredElements.Reset();
	FilteredElements.Reserve(AllElements.Num());

	for (const TSharedPtr<FRigMapperRigElement>& Element : AllElements)
	{
		if (!PassesSourceToggle(Element->Source))
		{
			continue;
		}

		/**
		 * Search is deliberately case-INSENSITIVE, unlike every name comparison elsewhere in this module.
		 * This is a human typing into a filter box, not a name being joined against rig data - the
		 * case-sensitivity rule exists because names leave the engine as text, which does not apply to a
		 * transient search string. Requiring the user to match "CTRL_L_eyeBlink" exactly would make the
		 * box near-useless on MetaHuman naming.
		 */
		if (!SearchText.IsEmpty() && !Element->Name.Contains(SearchText, ESearchCase::IgnoreCase))
		{
			continue;
		}

		FilteredElements.Add(Element);
	}

	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}
}

TSharedRef<ITableRow> SRigMapperCurveImportPicker::OnGenerateRow(TSharedPtr<FRigMapperRigElement> InElement, const TSharedRef<STableViewBase>& InOwnerTable)
{
	using namespace UE::RigMapper::CrossRig::Private;

	const FString Name = InElement.IsValid() ? InElement->Name : FString();
	const FText SourceText = InElement.IsValid() ? GetSourceDisplayText(InElement->Source) : FText::GetEmpty();

	return SNew(STableRow<TSharedPtr<FRigMapperRigElement>>, InOwnerTable)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		.Padding(4.0f, 2.0f)
		[
			SNew(STextBlock)
			.Text(FText::FromString(Name))
		]
		// Provenance shown per row, not just used as a filter: two identically-named entries from
		// different sources are legitimate and the user needs to see which is which before importing.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.0f, 2.0f)
		[
			SNew(STextBlock)
			.Text(SourceText)
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		]
	];
}

FReply SRigMapperCurveImportPicker::OnSelectAllClicked()
{
	if (ListView.IsValid())
	{
		// Selects what is SHOWN, not everything gathered - selecting hidden rows would silently import
		// curves the user filtered out on purpose.
		ListView->SetItemSelection(FilteredElements, true, ESelectInfo::Direct);
	}

	return FReply::Handled();
}

FReply SRigMapperCurveImportPicker::OnSelectNoneClicked()
{
	if (ListView.IsValid())
	{
		ListView->ClearSelection();
	}

	return FReply::Handled();
}

FReply SRigMapperCurveImportPicker::OnImportClicked()
{
	bConfirmed = true;
	OnConfirmedDelegate.ExecuteIfBound();
	return FReply::Handled();
}

FReply SRigMapperCurveImportPicker::OnCancelClicked()
{
	bConfirmed = false;
	OnCancelledDelegate.ExecuteIfBound();
	return FReply::Handled();
}

bool SRigMapperCurveImportPicker::CanImport() const
{
	return ListView.IsValid() && ListView->GetNumItemsSelected() > 0;
}

FText SRigMapperCurveImportPicker::GetResultCountText() const
{
	const int32 SelectedCount = ListView.IsValid() ? ListView->GetNumItemsSelected() : 0;

	if (!SelectedMesh.IsValid())
	{
		return LOCTEXT("NoMesh", "Pick a Skeletal Mesh to list its curves.");
	}

	if (AllElements.IsEmpty())
	{
		// Distinct from "nothing matches the filter": this mesh genuinely exposes no drivable curve.
		return LOCTEXT("NoDrivableCurves", "This mesh exposes no curves or control channels a definition could drive.");
	}

	return FText::Format(
		LOCTEXT("ResultCount", "{0} of {1} shown, {2} selected"),
		FText::AsNumber(FilteredElements.Num()),
		FText::AsNumber(AllElements.Num()),
		FText::AsNumber(SelectedCount));
}

TArray<FName> SRigMapperCurveImportPicker::GetSelectedCurveNames() const
{
	TArray<FName> Names;

	if (!ListView.IsValid())
	{
		return Names;
	}

	TArray<TSharedPtr<FRigMapperRigElement>> Selected = ListView->GetSelectedItems();
	Names.Reserve(Selected.Num());

	/**
	 * The list intentionally shows the same name twice when it exists under two sources (a skeleton
	 * curve and a control channel both named "hand_l" are different rows, and selecting both is
	 * legitimate). Since the output is name-only, those two selections carry no distinguishable
	 * information, so they are collapsed here rather than leaving every caller to guard against it.
	 *
	 * Dedup is on the FString via FRigMapperNameSet, NOT a TSet<FName>: FName compares by comparison
	 * index, which is case-insensitive, so a TSet<FName> would silently drop one of "mouth_a" and
	 * "mouth_A" - two genuinely distinct curves the user explicitly selected. That is the exact collapse
	 * FRigMapperNameKeyFuncs exists to prevent (see AddUniqueElement in RigMapperRigDescriptorBuilder).
	 */
	FRigMapperNameSet SeenNames;
	SeenNames.Reserve(Selected.Num());

	for (const TSharedPtr<FRigMapperRigElement>& Element : Selected)
	{
		if (!Element.IsValid())
		{
			continue;
		}

		bool bAlreadySeen = false;
		SeenNames.Add(Element->Name, &bAlreadySeen);
		if (!bAlreadySeen)
		{
			Names.Add(FName(*Element->Name));
		}
	}

	/**
	 * SListView returns selection in its own internal order, which is not the display order. Sorting by
	 * name makes the resulting Input/Output node column deterministic - without this, importing the same
	 * selection twice could lay the graph out differently, which is the kind of churn that makes an asset
	 * diff unreadable.
	 */
	Names.Sort(
		[](const FName& InA, const FName& InB)
		{
			return InA.ToString().Compare(InB.ToString(), ESearchCase::CaseSensitive) < 0;
		});

	return Names;
}

#undef LOCTEXT_NAMESPACE
