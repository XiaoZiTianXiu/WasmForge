// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

#include "CrossRig/RigMapperCrossRigTypes.h"

class ITableRow;
class STableViewBase;
class USkeletalMesh;
struct FAssetData;

/**
 * SRigMapperCurveImportPicker
 *
 * Replaces the unconditional "gather every curve on this mesh" step inside OpenImportCurvesDialogue with
 * a searchable, filterable, multi-select list. Without this, populating Inputs/Outputs from a rig the
 * size of a MetaHuman face means either importing everything at once (the WB-006 complaint - an
 * unreadably large resulting graph) or hand-typing names one at a time; neither is workable at scale.
 *
 * Deliberately narrow: this widget only SELECTS curve names. Turning the selection into graph nodes
 * (Input vs Output, node placement) stays the caller's job, exactly as it already was with the flat
 * TArray<FName> OpenImportCurvesDialogue returned - this is a drop-in replacement for that one step,
 * not a new workflow, and both existing toolbar actions (Populate Inputs/Outputs from Mesh) keep working
 * unchanged.
 *
 * The data layer already existed before this widget: FRigMapperRigDescriptorBuilder tags every element
 * with an ERigMapperRigElementSource, which is exactly the toggle set requested - this widget is a picker
 * over that existing headless gatherer, not new plumbing (Chunk 0 amendment 2 / Chunk 2).
 */
class SRigMapperCurveImportPicker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRigMapperCurveImportPicker)
	{
	}
		// Fired when the user presses Import. The owning window/dialog is expected to close itself.
		SLATE_EVENT(FSimpleDelegate, OnConfirmed)

		// Fired when the user presses Cancel.
		SLATE_EVENT(FSimpleDelegate, OnCancelled)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// True once the user has pressed Import, as opposed to Cancel or closing the window some other way.
	bool WasConfirmed() const
	{
		return bConfirmed;
	}

	// The curves selected in the list. Meaningful only after WasConfirmed() - a caller that reads this
	// after Cancel would see whatever was selected at the point of cancelling, not an empty result.
	TArray<FName> GetSelectedCurveNames() const;

private:
	TSharedRef<SWidget> MakeSourceToggle(const FText& InLabel, ERigMapperRigElementSource InSource);

	FString GetMeshPath() const;
	void OnMeshChanged(const FAssetData& InAssetData);

	void OnSearchTextChanged(const FText& InText);

	ECheckBoxState GetSourceToggleState(ERigMapperRigElementSource InSource) const;
	void OnSourceToggleChanged(ECheckBoxState InState, ERigMapperRigElementSource InSource);
	bool PassesSourceToggle(ERigMapperRigElementSource InSource) const;

	// Re-derives FilteredElements from AllElements. Filters only - never rebuilds AllElements, so the
	// TSharedPtr identity of a still-visible row is preserved across a search/toggle change and SListView's
	// selection (which it tracks by that identity) survives with it. Only OnMeshChanged rebuilds AllElements.
	void RefreshFilteredList();

	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FRigMapperRigElement> InElement, const TSharedRef<STableViewBase>& InOwnerTable);

	FReply OnSelectAllClicked();
	FReply OnSelectNoneClicked();
	FReply OnImportClicked();
	FReply OnCancelClicked();

	bool CanImport() const;
	FText GetResultCountText() const;

	TWeakObjectPtr<USkeletalMesh> SelectedMesh;
	FRigMapperRigDescriptor Descriptor;

	FString SearchText;

	// Individually named rather than a map keyed by ERigMapperRigElementSource: there are exactly four
	// toggles, Bone is deliberately never one of them (see the class comment), and four named bools read
	// more plainly at every call site than a lookup that can silently miss a key.
	bool bShowSkeletonCurves = true;
	bool bShowMeshCurves = true;
	bool bShowControlRigCurves = true;
	bool bShowControlRigControls = true;

	// Built once per mesh selection; stable TSharedPtr identity across filtering. See RefreshFilteredList.
	TArray<TSharedPtr<FRigMapperRigElement>> AllElements;

	// The subset of AllElements passing the current search text and source toggles, in display order.
	TArray<TSharedPtr<FRigMapperRigElement>> FilteredElements;

	TSharedPtr<SListView<TSharedPtr<FRigMapperRigElement>>> ListView;

	FSimpleDelegate OnConfirmedDelegate;
	FSimpleDelegate OnCancelledDelegate;

	bool bConfirmed = false;
};
