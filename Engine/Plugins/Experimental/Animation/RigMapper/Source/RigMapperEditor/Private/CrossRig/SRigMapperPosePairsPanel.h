// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CrossRig/RigMapperPoseAuthoringTypes.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class FRigMapperPoseAuthoringViewModel;
class SRigMapperPoseChannelEditor;
class SWidgetSwitcher;
class STextEntryPopup;

/** Guided setup followed by independently editable source and desired-target poses. */
class SRigMapperPosePairsPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRigMapperPosePairsPanel)
	{
	}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FRigMapperPoseAuthoringViewModel>& InViewModel);
	bool ConfirmClose();
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	TSharedRef<SWidget> BuildSessionBar();
	TSharedRef<SWidget> BuildRigPage();
	TSharedRef<SWidget> BuildProviderPage();
	TSharedRef<SWidget> BuildRigCard(bool bSource);
	TSharedRef<SWidget> BuildProviderCard(bool bSource);
	TSharedRef<SWidget> BuildPosePage();
	TSharedRef<SWidget> BuildReviewPage();
	TSharedRef<SWidget> BuildExampleBar();
	TSharedRef<SWidget> MakeRuleChoice(ERigMapperAuthoringRule InRule, const FText& InLabel, const FText& InToolTip);
	TSharedRef<SWidget> MakeAssetPicker(bool bSource, int32 InField, UClass* InClass);
	TSharedRef<ITableRow> GenerateExampleRow(TSharedPtr<int32> InIndex, const TSharedRef<STableViewBase>& InOwner);

	void RefreshSessionWidgets();
	/**
	 * Brings the widgets up to date with the shared session, whoever changed it (this panel, Python, AI tools).
	 * Revision-gated and idempotent. Structural refreshes are deferred while any widget holds mouse capture so
	 * a dragged slider or pressed button is never replaced mid-interaction; pose-value edits never rebuild.
	 */
	void SyncWithViewModel();
	/** Reflects the shared setup drafts (view model) into the provider combos and the cached preflight. */
	void AdoptSessionSetup();
	const FRigMapperAuthoringRigSettings& Draft(bool bSource) const;
	void RefreshExampleRows();
	void RecallExample(TSharedPtr<int32> InIndex);
	bool HasSelectedExample() const;
	FReply AddExample();
	FReply UpdateSelectedExample();
	FReply RenameSelectedExample();
	void CommitExampleRename(const FText& InText, ETextCommit::Type InCommitType, int32 InIndex, uint64 InRevision);
	void RefreshAndSelectExample(int32 InIndex);
	uint32 ComputeExamplesSignature() const;
	void RecordSeenRevisions();
	void SetPage(int32 InPage);
	void SelectProvider(bool bSource, int32 InIndex);
	void SyncProviderCombos();
	bool SaveSessionDialog(bool* bOutCancelled = nullptr);
	bool LoadSessionDialog();
	bool ConfirmDiscard(const FText& InAction);
	FReply StartPosing();
	FReply ReviewMapping();
	FReply CommitMapping();
	FText GetStatusText() const;
	FText GetChecklistText() const;
	FString GetSetupError() const;

	TSharedPtr<FRigMapperPoseAuthoringViewModel> ViewModel;
	TSharedPtr<SWidgetSwitcher> Pages;
	TSharedPtr<SRigMapperPoseChannelEditor> SourceChannels;
	TSharedPtr<SRigMapperPoseChannelEditor> TargetChannels;
	TSharedPtr<SListView<TSharedPtr<int32>>> ExamplesList;
	TArray<TSharedPtr<int32>> ExampleRows;
	TSharedPtr<int32> SelectedExample;
	TWeakPtr<STextEntryPopup> RenameExamplePopup;
	TArray<TSharedPtr<FString>> ProviderOptions;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> SourceProviderCombo;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> TargetProviderCombo;
	FString ExampleLabel;
	int32 CurrentPage = 0;
	bool bReplaceExistingOutputs = false;
	// Last view model state this panel reflects; see SyncWithViewModel.
	uint64 SeenRevision = 0;
	uint64 SeenDraftRevision = 0;
	uint64 SeenConfigurationRevision = 0;
	uint64 SeenSourceSideRevision = 0;
	uint64 SeenTargetSideRevision = 0;
	uint32 SeenChannelRevision = 0;
	uint32 SeenExamplesSignature = 0;
};
