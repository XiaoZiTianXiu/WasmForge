// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Menus/SequencerMarkedFrameContextMenu.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AnimationEditorUtils.h"
#include "BakingAnimationKeySettings.h"
#include "Components/SkeletalMeshComponent.h"
#include "ContentBrowserModule.h"
#include "Editor.h"
#include "Exporters/AnimSeqExportOption.h"
#include "Factories/AnimSequenceFactory.h"
#include "Features/IModularFeatures.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IContentBrowserSingleton.h"
#include "IMovieSceneAnimSequenceBakeScope.h"
#include "IStructureDetailsView.h"
#include "Misc/ScopedSlowTask.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneSequence.h"
#include "MovieSceneToolHelpers.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "PropertyEditorModule.h"
#include "Sequencer.h"
#include "SequencerBakingSetupRestore.h"
#include "SequencerCommands.h"
#include "SequencerMarkedFrameHelper.h"
#include "SequencerSettings.h"
#include "SequencerTimeSliderController.h"
#include "SequencerToolMenuContext.h"
#include "SequencerUtilities.h"
#include "ToolMenus.h"
#include "TrackEditors/CommonAnimationTrackEditor.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Sidebar/SMarkedFrameDetails.h"
#include "Widgets/SMarkedFrameEdit.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "SequencerMarkedFrameContextMenu"

namespace UE::Sequencer::MarkedFrameContextMenu
{

const FName FSequencerMarkedFrameContextMenu::MenuName(TEXT("Sequencer.MarkedFrameContextMenu"));

class SMarkedFramesBakeTransform : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_RetVal_OneParam(FReply, FMarkedFramesOnBake, FBakingAnimationKeySettings)

	SLATE_BEGIN_ARGS(SMarkedFramesBakeTransform) {}
		SLATE_ARGUMENT(FBakingAnimationKeySettings, Settings)
		SLATE_ARGUMENT(TWeakPtr<ISequencer>, Sequencer)
		SLATE_EVENT(FMarkedFramesOnBake, OnBake)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		check(InArgs._OnBake.IsBound());

		WeakSequencer = InArgs._Sequencer;
		OnBake = InArgs._OnBake;

		Settings = MakeShared<TStructOnScope<FBakingAnimationKeySettings>>(InArgs._Settings);

		FStructureDetailsViewArgs StructureViewArgs;
		StructureViewArgs.bShowObjects = true;
		StructureViewArgs.bShowAssets = true;
		StructureViewArgs.bShowClasses = true;
		StructureViewArgs.bShowInterfaces = true;

		FDetailsViewArgs ViewArgs;
		ViewArgs.bAllowSearch = false;
		ViewArgs.bHideSelectionTip = false;
		ViewArgs.bShowObjectLabel = false;

		FPropertyEditorModule& PropertyEditor = FModuleManager::Get().LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		DetailsView = PropertyEditor.CreateStructureDetailView(ViewArgs, StructureViewArgs, TSharedPtr<FStructOnScope>());

		if (const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin())
		{
			DetailsView->GetDetailsView()->RegisterInstancedCustomPropertyTypeLayout(TEXT("FrameNumber"),
				FOnGetPropertyTypeCustomizationInstance::CreateSP(Sequencer.ToSharedRef(), &ISequencer::MakeFrameNumberDetailsCustomization));
		}

		DetailsView->SetStructureData(Settings);

		ChildSlot
		[
			SNew(SBorder)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					DetailsView->GetWidget().ToSharedRef()
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 16.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						SNew(SSpacer)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(8.f, 0.f)
					[
						SNew(SButton)
						.ContentPadding(FAppStyle::GetMargin(TEXT("StandardDialog.ContentPadding")))
						.Text(LOCTEXT("BakeTransformOK", "OK"))
						.OnClicked(this, &SMarkedFramesBakeTransform::OnBakeClicked)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(8.f, 0.f, 16.f, 0.f)
					[
						SNew(SButton)
						.ContentPadding(FAppStyle::GetMargin(TEXT("StandardDialog.ContentPadding")))
						.Text(LOCTEXT("BakeTransformCancel", "Cancel"))
						.OnClicked(this, &SMarkedFramesBakeTransform::OnCancelClicked)
					]
				]
			]
		];
	}

	void OpenDialog()
	{
		// Construct() bails without building content when the tools provider is unavailable.
		// Don't open an empty modal window in that case.
		if (!Settings.IsValid())
		{
			return;
		}

		const FVector2D CursorPos = FSlateApplication::Get().GetCursorPos();
		const TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(LOCTEXT("MarkedFramesBakeTransformTitle", "Bake Transform"))
			.CreateTitleBar(true)
			.Type(EWindowType::Normal)
			.SizingRule(ESizingRule::Autosized)
			.ScreenPosition(CursorPos)
			.FocusWhenFirstShown(true)
			.ActivationPolicy(EWindowActivationPolicy::FirstShown)
			[
				AsShared()
			];

		DialogWindow = Window;
		Window->SetWidgetToFocusOnActivate(AsShared());

		if (GEditor)
		{
			GEditor->EditorAddModalWindow(Window);
		}
	}

private:
	FReply OnBakeClicked()
	{
		const FReply Reply = (Settings.IsValid() && Settings->IsValid())
			? OnBake.Execute(*reinterpret_cast<const FBakingAnimationKeySettings*>(Settings->GetStructMemory()))
			: FReply::Handled();
		CloseDialog();
		return Reply;
	}

	FReply OnCancelClicked()
	{
		CloseDialog();
		return FReply::Handled();
	}

	void CloseDialog()
	{
		if (const TSharedPtr<SWindow> Window = DialogWindow.Pin())
		{
			Window->RequestDestroyWindow();
		}
		DialogWindow.Reset();
	}

	TWeakPtr<ISequencer> WeakSequencer;
	TWeakPtr<SWindow> DialogWindow;
	TSharedPtr<IStructureDetailsView> DetailsView;
	TSharedPtr<FStructOnScope> Settings;
	FMarkedFramesOnBake OnBake;
};

static TArray<int32> GetMarkRangeIndicesAtFrame(const UMovieScene& InMovieScene, const FFrameNumber InFrameNumber)
{
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InMovieScene.GetMarkedFrames();

	TArray<int32> RangeIndices;

	for (int32 MarkIndex = 0; MarkIndex < MarkedFrames.Num(); ++MarkIndex)
	{
		const FMovieSceneMarkedFrame& MarkedFrame = MarkedFrames[MarkIndex];
		// Right-click hit-testing treats the end-frame edge as part of the range so a range is grabbable
		// at either edge. This intentionally differs from UMovieScene::FindMarkedFrameRangeContainingFrame,
		// which uses a half-open [start, end) for playback containment, and from the display and bake
		// code below, which apply their own end-frame display conventions.
		if (MarkedFrame.ContainsFrame(InFrameNumber, /*bInInclusiveEnd=*/true))
		{
			RangeIndices.Add(MarkIndex);
		}
	}

	return RangeIndices;
}

FText FSequencerMarkedFrameContextMenu::GetMarkRangeDisplayText(const FMovieSceneMarkedFrame& InMarkRange
	, const int32 InMarkIndex, const TSharedRef<ISequencer>& InSequencer, const bool bInShowFrameNumbers)
{
	// Brackets make it clear the fallback is not an actual label
	const FText Label = InMarkRange.Label.IsEmpty()
		? FText::Format(LOCTEXT("UnnamedMarkRangeLabel", "[Unnamed {0}]"), FText::AsNumber(InMarkIndex + 1))
		: FText::FromString(InMarkRange.Label);

	if (bInShowFrameNumbers)
	{
		const FFrameRate TickResolution = InSequencer->GetFocusedTickResolution();
		const FFrameRate DisplayRate = InSequencer->GetFocusedDisplayRate();

		const FFrameNumber StartFrame = ConvertFrameTime(InMarkRange.GetStartFrame(), TickResolution, DisplayRate).FloorToFrame();
		const FFrameNumber EndFrame = ConvertFrameTime(InMarkRange.GetEndFrame(), TickResolution, DisplayRate).CeilToFrame();

		return FText::Format(LOCTEXT("MarkRangeDisplayTextFormat", "{0} ({1}-{2})")
			, Label
			, FText::AsNumber(StartFrame.Value)
			, FText::AsNumber(EndFrame.Value));
	}

	return Label;
}

// Helpers that need no class state live here as file-local statics rather than on FSequencerMarkedFrameContextMenu
static bool FindMarkedFrameAtMousePosition(const FSequencerMarkedFrameContextMenu::FArgs& InArgs, int32* OutMarkedFrameIndex = nullptr, bool* bOutIsRange = nullptr);
static int32 HitTestMarkedFrameIndex(const FSequencerTimeSliderController& InTimeSliderController
	, const FSequencerMarkedFrameContextMenu::FArgs& InArgs, const bool bInIncludeMarkLinesAndLabels);
static bool HasMarkedFrameType(const TSharedPtr<FSequencer>& InSequencer, const EMarkedFrameType InMarkedFrameType);
static bool HasSelectedMarkedFrameType(const TSharedPtr<FSequencer>& InSequencer, const EMarkedFrameType InMarkedFrameType);
static void DeleteMarkedFrames(const TSharedPtr<FSequencer>& InSequencer, const EMarkedFrameType InMarkedFrameType, const bool bInSelectedOnly);

/** @return True when the sequencer is alive and marks can be added and deleted. The marks lock does
 * not block adding or deleting, only moving and editing. This greys entries at sequencer level while
 * the execute paths gate scene-level. Reconciling that split is a tracked follow-up. */
static bool CanAddDeleteMarks(const TWeakPtr<FSequencer>& InWeakSequencer)
{
	const TSharedPtr<FSequencer> Sequencer = InWeakSequencer.Pin();
	return Sequencer.IsValid()
		&& FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(*Sequencer, /*bInShowError=*/false);
}

/** CanAddDeleteMarks as a CanExecute for the add and delete menu entries */
static FCanExecuteAction MakeCanAddDeleteMarksCanExecute(const TWeakPtr<FSequencer>& InWeakSequencer)
{
	return FCanExecuteAction::CreateLambda([InWeakSequencer]
		{
			return CanAddDeleteMarks(InWeakSequencer);
		});
}

/** Add a menu entry executing the sequencer's own action for the command, greyed when marks cannot
 * be added and deleted */
static void AddAddDeleteMarksCommandEntry(FToolMenuSection& InSection, const TSharedRef<FSequencer>& InSequencer
	, const TSharedPtr<FUICommandInfo>& InCommand, const FText& InLabel, const FText& InTooltip, const FName InEntryName)
{
	const TSharedPtr<FUICommandList> SequencerCommandBindings = InSequencer->GetCommandBindings();

	// Binding drift fails loudly and closed: a missing command list or unmapped command adds no entry
	// at all rather than an enabled-but-inert one resolved against whatever command list the menu
	// context carries
	const FUIAction* const SequencerAction = SequencerCommandBindings.IsValid()
		? SequencerCommandBindings->GetActionForCommand(InCommand) : nullptr;
	if (ensureMsgf(SequencerAction, TEXT("%s is not mapped in the sequencer's command bindings"), *InCommand->GetCommandName().ToString()))
	{
		FUIAction Action = *SequencerAction;
		// The permission gate combines with, not substitutes for, any CanExecute the binding carries
		const FCanExecuteAction BindingCanExecute = Action.CanExecuteAction;
		const FCanExecuteAction PermissionCanExecute = MakeCanAddDeleteMarksCanExecute(InSequencer);
		Action.CanExecuteAction = FCanExecuteAction::CreateLambda([BindingCanExecute, PermissionCanExecute]
			{
				return PermissionCanExecute.Execute() && (!BindingCanExecute.IsBound() || BindingCanExecute.Execute());
			});

		const TSharedRef<FUICommandList> CommandList = MakeShared<FUICommandList>();
		CommandList->MapAction(InCommand, Action);
		InSection.AddMenuEntryWithCommandList(InCommand, CommandList, InLabel, InTooltip, FSlateIcon(), NAME_None, InEntryName);
	}
}

static void AddOverlappingMarkRangesSection(UToolMenu& InMenu
	, const TSharedRef<FSequencer>& InSequencer
	, const UMovieScene& InMovieScene
	, const TOptional<FFrameNumber>& InMouseFrameNumber
	, const EMarkedFrameDisplayMode InDisplayMode)
{
	if (InDisplayMode != EMarkedFrameDisplayMode::Stack || !InMouseFrameNumber.IsSet())
	{
		return;
	}

	const TArray<int32> OverlappingMarkRangeIndices = GetMarkRangeIndicesAtFrame(InMovieScene, InMouseFrameNumber.GetValue());
	if (OverlappingMarkRangeIndices.Num() <= 1)
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InMovieScene.GetMarkedFrames();
	const TWeakPtr<FSequencer> WeakSequencer = InSequencer;

	FToolMenuSection& Section = InMenu.FindOrAddSection(TEXT("OverlappingMarkRanges")
		, LOCTEXT("OverlappingMarkRangesHeader", "Overlapping Mark Ranges"));

	for (const int32 Index : OverlappingMarkRangeIndices)
	{
		if (!MarkedFrames.IsValidIndex(Index))
		{
			continue;
		}

		const FMovieSceneMarkedFrame& MarkRange = MarkedFrames[Index];

		Section.AddMenuEntry(
			FName(*FString::Printf(TEXT("SelectMarkRange_%d"), Index)),
			FSequencerMarkedFrameContextMenu::GetMarkRangeDisplayText(MarkRange, Index, InSequencer, /*bInShowFrameNumbers=*/true),
			LOCTEXT("SelectMarkRangeTooltip", "Select this mark range"),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([WeakSequencer, Index]
					{
						if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
						{
							FSequencerMarkedFrameHelper::SelectMarkedFrame(*Sequencer, Index);
						}
					}),
				FCanExecuteAction(),
				FIsActionChecked::CreateLambda([WeakSequencer, Index]
					{
						const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
						return Sequencer.IsValid() && Sequencer->GetSelection().MarkedFrames.IsSelected(Index);
					})
			),
			EUserInterfaceActionType::RadioButton);
	}
}

static void OpenBakeDialogForMarkRange(const TWeakPtr<ISequencer>& InWeakSequencer
	, const FMovieSceneMarkedFrame& InMarkRange
	, const TArray<FMovieSceneBindingProxy>& InBindingProxies)
{
	const TSharedPtr<ISequencer> Sequencer = InWeakSequencer.Pin();
	if (!Sequencer.IsValid() || !InMarkRange.IsRange())
	{
		return;
	}

	if (InBindingProxies.IsEmpty())
	{
		return;
	}

	const FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
	const FFrameRate DisplayRate = Sequencer->GetFocusedDisplayRate();

	const FFrameNumber FirstBakeDisplayFrame = ConvertFrameTime(InMarkRange.GetStartFrame(), TickResolution, DisplayRate).CeilToFrame();
	const FFrameNumber LastBakeDisplayFrame = ConvertFrameTime(InMarkRange.GetEndFrame(), TickResolution, DisplayRate).CeilToFrame() - 1;
	if (LastBakeDisplayFrame < FirstBakeDisplayFrame)
	{
		return;
	}

	// Remember the last successful bake's settings for the editor session.
	// Only the frame range is re-seeded from the mark range each time.
	static FBakingAnimationKeySettings Settings;

	// FBakingAnimationKeySettings uses an inclusive end frame, while marked frame ranges are half-open.
	// Convert the marked range to the inclusive display-frame samples it contains.
	Settings.StartFrame = ConvertFrameTime(FirstBakeDisplayFrame, DisplayRate, TickResolution).RoundToFrame();
	Settings.EndFrame = ConvertFrameTime(LastBakeDisplayFrame, DisplayRate, TickResolution).RoundToFrame();

	const TSharedRef<SMarkedFramesBakeTransform> BakeWidget = SNew(SMarkedFramesBakeTransform)
		.Settings(Settings)
		.Sequencer(Sequencer)
		.OnBake_Lambda([InWeakSequencer, InBindingProxies](const FBakingAnimationKeySettings InSettings)
			{
				const TSharedPtr<ISequencer> Sequencer = InWeakSequencer.Pin();
				if (Sequencer.IsValid()
					&& FSequencerUtilities::BakeTransform(Sequencer.ToSharedRef(), InBindingProxies, InSettings))
				{
					Settings = InSettings;
				}
				return FReply::Handled();
			});

	BakeWidget->OpenDialog();
}

struct FAnimationExportContext
{
	FGuid Binding;
	TWeakObjectPtr<USkeletalMeshComponent> SkeletalMeshComponent;
};

struct FSelectedSkeletonMarkRangeActionContext
{
	FText DisplayName;
	TArray<FMovieSceneBindingProxy> BakeBindingProxies;
	TArray<FAnimationExportContext> ExportContexts;
	TArray<TSoftObjectPtr<UObject>> ExportSkeletons;
};

static TArray<FSelectedSkeletonMarkRangeActionContext> GetSelectedSkeletonMarkRangeActionContexts(const TSharedPtr<ISequencer>& InSequencer)
{
	TArray<FSelectedSkeletonMarkRangeActionContext> SelectedSkeletons;

	if (!InSequencer.IsValid())
	{
		return SelectedSkeletons;
	}

	UMovieSceneSequence* const FocusedSequence = InSequencer->GetFocusedMovieSceneSequence();
	const UMovieScene* const MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!FocusedSequence || !MovieScene)
	{
		return SelectedSkeletons;
	}

	TArray<FGuid> ObjectBindings;
	InSequencer->GetSelectedObjects(ObjectBindings);

	TSet<FGuid> AddedBindings;
	for (const FGuid& ObjectBinding : ObjectBindings)
	{
		if (AddedBindings.Contains(ObjectBinding))
		{
			continue;
		}

		USkeletalMeshComponent* const SkeletalMeshComponent = FCommonAnimationTrackEditor::AcquireSkeletalMeshFromObjectGuid(ObjectBinding, InSequencer);
		USkeletalMesh* const SkeletalMeshAsset = SkeletalMeshComponent ? SkeletalMeshComponent->GetSkeletalMeshAsset() : nullptr;
		USkeleton* const Skeleton = SkeletalMeshAsset ? SkeletalMeshAsset->GetSkeleton() : nullptr;
		if (!SkeletalMeshComponent || !Skeleton)
		{
			continue;
		}

		FSelectedSkeletonMarkRangeActionContext& SelectedSkeleton = SelectedSkeletons.AddDefaulted_GetRef();
		SelectedSkeleton.DisplayName = MovieScene->GetObjectDisplayName(ObjectBinding);
		if (SelectedSkeleton.DisplayName.IsEmpty())
		{
			SelectedSkeleton.DisplayName = FText::FromString(SkeletalMeshComponent->GetName());
		}

		SelectedSkeleton.BakeBindingProxies.Add(FMovieSceneBindingProxy(ObjectBinding, FocusedSequence));

		FAnimationExportContext& ExportContext = SelectedSkeleton.ExportContexts.AddDefaulted_GetRef();
		ExportContext.Binding = ObjectBinding;
		ExportContext.SkeletalMeshComponent = SkeletalMeshComponent;

		SelectedSkeleton.ExportSkeletons.Add(Skeleton);
		AddedBindings.Add(ObjectBinding);
	}

	return SelectedSkeletons;
}

static bool ExportCreatedAnimationSequencesForMarkRange(TArray<UObject*> InNewAssets
	, const TWeakPtr<ISequencer> InWeakSequencer
	, const TArray<FAnimationExportContext> InExportContexts
	, const FMovieSceneMarkedFrame InMarkRange)
{
	TSharedPtr<ISequencer> Sequencer = InWeakSequencer.Pin();
	if (!Sequencer.IsValid() || !InMarkRange.IsRange())
	{
		return false;
	}

	const int32 NumExports = FMath::Min(InNewAssets.Num(), InExportContexts.Num());
	bool bExportedAny = false;
	TArray<UObject*> ExportedAssets;
	ExportedAssets.Reserve(NumExports);

	FScopedSlowTask SlowTask(NumExports, LOCTEXT("ExportAnimationSequencesFromMarkRangeProgress", "Exporting animation sequences..."));
	SlowTask.MakeDialogDelayed(1.0f);

	const FFrameRate FocusedDisplayRate = Sequencer->GetFocusedDisplayRate();
	const FFrameRate FocusedTickResolution = Sequencer->GetFocusedTickResolution();

	for (int32 Index = 0; Index < NumExports; ++Index)
	{
		UAnimSequence* const AnimSequence = Cast<UAnimSequence>(InNewAssets[Index]);
		if (!AnimSequence)
		{
			continue;
		}

		const FText ProgressText = FText::Format(LOCTEXT("ExportAnimationSequenceFromMarkRangeProgressFormat", "Exporting {0}...")
			, FText::FromString(AnimSequence->GetName()));
		SlowTask.EnterProgressFrame(1.f, ProgressText);

		USkeletalMeshComponent* SkeletalMeshComponent = InExportContexts[Index].SkeletalMeshComponent.Get();
		if (!SkeletalMeshComponent)
		{
			SkeletalMeshComponent = FCommonAnimationTrackEditor::AcquireSkeletalMeshFromObjectGuid(InExportContexts[Index].Binding, Sequencer);
		}
		if (!SkeletalMeshComponent)
		{
			continue;
		}

		UAnimSeqExportOption* const ExportOptions = NewObject<UAnimSeqExportOption>();
		ExportOptions->bUseCustomTimeRange = true;
		ExportOptions->CustomDisplayRate = FocusedDisplayRate;
		ExportOptions->CustomStartFrame = ConvertFrameTime(InMarkRange.GetStartFrame(), FocusedTickResolution, FocusedDisplayRate).FloorToFrame();
		ExportOptions->CustomEndFrame = ConvertFrameTime(InMarkRange.GetEndFrame(), FocusedTickResolution, FocusedDisplayRate).CeilToFrame();

		FAnimExportSequenceParameters AnimExportSequenceParameters;
		AnimExportSequenceParameters.Player = Sequencer.Get();
		AnimExportSequenceParameters.RootToLocalTransform = Sequencer->GetFocusedMovieSceneSequenceTransformUnwarped();
		AnimExportSequenceParameters.MovieSceneSequence = Sequencer->GetFocusedMovieSceneSequence();
		AnimExportSequenceParameters.RootMovieSceneSequence = Sequencer->GetRootMovieSceneSequence();
		const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
		AnimExportSequenceParameters.bForceUseOfMovieScenePlaybackRange = SequencerSettings && SequencerSettings->ShouldEvaluateSubSequencesInIsolation();

		{
			FSequencerBakingSetupRestore RestoreBaking(Sequencer);

			// Re-acquire after FSequencerBakingSetupRestore. The baking setup re-evaluates the sequence, which
			// can respawn spawnables and invalidate the component acquired for the early-out above.
			SkeletalMeshComponent = FCommonAnimationTrackEditor::AcquireSkeletalMeshFromObjectGuid(InExportContexts[Index].Binding, Sequencer);
			if (!SkeletalMeshComponent)
			{
				continue;
			}

			// Registered IMovieSceneAnimSequenceBakeScope features are notified around the export
			const TArray<IMovieSceneAnimSequenceBakeScope*> BakeScopes =
				IModularFeatures::Get().GetModularFeatureImplementations<IMovieSceneAnimSequenceBakeScope>(
					IMovieSceneAnimSequenceBakeScope::GetModularFeatureName());

			for (IMovieSceneAnimSequenceBakeScope* const Scope : BakeScopes)
			{
				if (Scope)
				{
					Scope->BeginBakeScope();
				}
			}

			const bool bExported = MovieSceneToolHelpers::ExportToAnimSequence(AnimSequence, ExportOptions, AnimExportSequenceParameters, SkeletalMeshComponent);

			for (IMovieSceneAnimSequenceBakeScope* const Scope : BakeScopes)
			{
				if (Scope)
				{
					Scope->EndBakeScope();
				}
			}

			if (bExported)
			{
				ExportedAssets.Add(AnimSequence);
			}

			bExportedAny |= bExported;
		}
	}

	Sequencer->ForceEvaluate();

	if (!ExportedAssets.IsEmpty())
	{
		FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
		ContentBrowserModule.Get().SyncBrowserToAssets(ExportedAssets);

		FText NotificationText;
		if (ExportedAssets.Num() == 1)
		{
			NotificationText = FText::Format(LOCTEXT("ExportAnimationSequenceFromMarkRangeSuccessOne", "Exported animation sequence: {0}")
				, FText::FromString(ExportedAssets[0]->GetName()));
		}
		else
		{
			NotificationText = FText::Format(LOCTEXT("ExportAnimationSequenceFromMarkRangeSuccessMany", "Exported {0} animation sequences.")
				, FText::AsNumber(ExportedAssets.Num()));
		}

		FNotificationInfo Info(NotificationText);
		Info.ExpireDuration = 8.0f;
		Info.bUseLargeFont = false;

		if (const TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info))
		{
			Notification->SetCompletionState(SNotificationItem::CS_Success);
		}
	}
	else
	{
		FNotificationInfo Info(LOCTEXT("ExportAnimationSequenceFromMarkRangeFailed", "Failed to export animation sequences."));
		Info.ExpireDuration = 8.0f;
		Info.bUseLargeFont = false;

		if (const TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info))
		{
			Notification->SetCompletionState(SNotificationItem::CS_Fail);
		}
	}

	return bExportedAny;
}

static void ExportAnimationSequencesForMarkRange(const TWeakPtr<ISequencer>& InWeakSequencer
	, const FMovieSceneMarkedFrame& InMarkRange
	, const TArray<FAnimationExportContext>& InExportContexts
	, const TArray<TSoftObjectPtr<UObject>>& InSkeletons)
{
	const TSharedPtr<ISequencer> Sequencer = InWeakSequencer.Pin();
	if (!Sequencer.IsValid() || !InMarkRange.IsRange())
	{
		return;
	}

	if (InExportContexts.IsEmpty())
	{
		return;
	}

	AnimationEditorUtils::ExecuteNewAnimAsset<UAnimSequenceFactory, UAnimSequence>(
		InSkeletons,
		TEXT("_Sequence"),
		FAnimAssetCreated::CreateStatic(&ExportCreatedAnimationSequencesForMarkRange, InWeakSequencer, InExportContexts, InMarkRange),
		/*bInContentBrowser=*/false,
		/*bAllowReplaceExisting=*/false);
}

static void AddBakeExportSubMenuForSelectedSkeleton(UToolMenu* const InMenu
	, const TWeakPtr<ISequencer>& InWeakSequencer
	, const FMovieSceneMarkedFrame& InMarkRange
	, const FSelectedSkeletonMarkRangeActionContext& InSelectedSkeleton)
{
	if (!InMenu)
	{
		return;
	}

	FToolMenuSection& Section = InMenu->FindOrAddSection(TEXT("BakeExport"));
	const bool bHasBakeBinding = !InSelectedSkeleton.BakeBindingProxies.IsEmpty();
	const bool bHasExportContext = !InSelectedSkeleton.ExportContexts.IsEmpty() && !InSelectedSkeleton.ExportSkeletons.IsEmpty();

	Section.AddMenuEntry(TEXT("BakeMarkRange"),
		LOCTEXT("BakeMarkRange", "Bake..."),
		LOCTEXT("BakeMarkRangeTooltip", "Open the bake dialog using this mark range as the bake range for this selected skeleton."),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([InWeakSequencer, InMarkRange, BakeBindingProxies = InSelectedSkeleton.BakeBindingProxies]
				{
					OpenBakeDialogForMarkRange(InWeakSequencer, InMarkRange, BakeBindingProxies);
				}),
			FCanExecuteAction::CreateLambda([bHasBakeBinding]
				{
					return bHasBakeBinding;
				})
		));

	Section.AddMenuEntry(TEXT("ExportAnimationSequencesFromMarkRange"),
		LOCTEXT("ExportAnimationSequencesFromMarkRange", "Export Animation Sequences..."),
		LOCTEXT("ExportAnimationSequencesFromMarkRangeTooltip", "Export an animation sequence for this selected skeleton using this mark range as the custom time range."),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([InWeakSequencer, InMarkRange, ExportContexts = InSelectedSkeleton.ExportContexts, ExportSkeletons = InSelectedSkeleton.ExportSkeletons]
				{
					ExportAnimationSequencesForMarkRange(InWeakSequencer, InMarkRange, ExportContexts, ExportSkeletons);
				}),
			FCanExecuteAction::CreateLambda([bHasExportContext]
				{
					return bHasExportContext;
				})
		));
}

static void AddEditMarkedFrameEntry(FToolMenuSection& InSection, const FName InEntryName, const FText& InLabel, const FText& InToolTip
	, const TWeakPtr<FSequencer>& InWeakSequencer, const int32 InMarkedFrameIndex)
{
	InSection.AddMenuEntry(InEntryName, InLabel, InToolTip, FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([InWeakSequencer, InMarkedFrameIndex]
				{
					const TSharedPtr<FSequencer> Sequencer = InWeakSequencer.Pin();
					if (Sequencer.IsValid() && InMarkedFrameIndex != INDEX_NONE)
					{
						const TSharedRef<FSequencer> SequencerRef = Sequencer.ToSharedRef();

						// Open before selecting, so an already open dialog closes instead of retargeting to the selection
						SMarkedFrameEdit::OpenDialog(SequencerRef, InMarkedFrameIndex);
						FSequencerMarkedFrameHelper::SelectMarkedFrame(*SequencerRef, InMarkedFrameIndex);
					}
				}),
			FCanExecuteAction::CreateLambda([InWeakSequencer]
				{
					// The marks lock only disables the dialog's frame rows (see SMarkedFrameDetails),
					// not opening it, so this only needs the read-only-aware check
					const TSharedPtr<FSequencer> Sequencer = InWeakSequencer.Pin();
					return Sequencer.IsValid() && FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(*Sequencer, /*bInShowError=*/false);
				})
		));
}

/** Returns the display mode from the time slider controller when available, else from the settings */
static EMarkedFrameDisplayMode GetEffectiveMarkedFrameDisplayMode(const TSharedPtr<FSequencerTimeSliderController>& InTimeSliderController, const USequencerSettings* const InSequencerSettings)
{
	if (InTimeSliderController.IsValid())
	{
		return InTimeSliderController->GetMarkedFrameDisplayMode();
	}

	return InSequencerSettings ? InSequencerSettings->GetMarkedFrameDisplayMode() : EMarkedFrameDisplayMode::SequencerDefault;
}

static void AddMarkedFrameContextSectionInternal(UToolMenu* const InMenu
	, const TSharedPtr<FSequencer>& InSequencer
	, const int32 InHitMarkedFrameIndex
	, const TOptional<FFrameNumber>& InMouseFrameNumber = TOptional<FFrameNumber>()
	, const bool bInIncludeDisplayModeSection = true)
{
	if (!InMenu || !InSequencer.IsValid())
	{
		return;
	}

	UMovieSceneSequence* const FocusedSequence = InSequencer->GetFocusedMovieSceneSequence();
	UMovieScene* const MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	if (!MarkedFrames.IsValidIndex(InHitMarkedFrameIndex))
	{
		return;
	}

	const TSharedRef<FSequencer> SequencerRef = InSequencer.ToSharedRef();

	// Right-clicking a mark makes it the selection. The entries below capture the hit mark directly,
	// but the menu's Delete Selected entries, the selected-mark-range commands and their key bindings,
	// and the sidebar all read the selection and should target the mark under the mouse.
	FSequencerMarkedFrameHelper::SelectMarkedFrame(*SequencerRef, InHitMarkedFrameIndex);

	const FMovieSceneMarkedFrame HitMarkedFrame = MarkedFrames[InHitMarkedFrameIndex];
	const bool bIsRange = HitMarkedFrame.IsRange();

	// Only mark ranges offer the bake/export submenus. Don't pay skeletal-mesh acquisition when
	// right-clicking a plain mark.
	const TArray<FSelectedSkeletonMarkRangeActionContext> SelectedSkeletons = bIsRange
		? GetSelectedSkeletonMarkRangeActionContexts(InSequencer)
		: TArray<FSelectedSkeletonMarkRangeActionContext>();
	const TWeakPtr<FSequencer> WeakSequencer = InSequencer;
	const TSharedPtr<ISequencer> SequencerInterface = InSequencer;
	const TWeakPtr<ISequencer> WeakSequencerInterface = SequencerInterface;

	const FText MarkRangeDisplayName = bIsRange
		? FSequencerMarkedFrameContextMenu::GetMarkRangeDisplayText(HitMarkedFrame, InHitMarkedFrameIndex
			, SequencerInterface.ToSharedRef(), /*bInShowFrameNumbers=*/false)
		: FText();

	const USequencerSettings* const SequencerSettings = InSequencer->GetSequencerSettings();
	const USequencerTimeSliderControllerMenuContext* const TimeSliderContext = InMenu->FindContext<USequencerTimeSliderControllerMenuContext>();
	const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = TimeSliderContext ? TimeSliderContext->WeakTimeSliderController.Pin() : nullptr;
	const EMarkedFrameDisplayMode MarkedFrameDisplayMode = GetEffectiveMarkedFrameDisplayMode(TimeSliderController, SequencerSettings);

	FToolMenuSection& DisplaySection = InMenu->FindOrAddSection(TEXT("Display"));

	const FUIAction ToggleLockedAction(
		FExecuteAction::CreateLambda([WeakSequencer]
			{
				if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
				{
					FSequencerMarkedFrameHelper::ToggleMarkedFramesLocked(*Sequencer);
				}
			}),
		FCanExecuteAction::CreateLambda([WeakSequencer]
			{
				const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
				return Sequencer.IsValid() && !Sequencer->IsReadOnly();
			}),
		FIsActionChecked::CreateLambda([WeakSequencer]
			{
				const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
				UMovieSceneSequence* const FocusedSequence = Sequencer.IsValid() ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
				const UMovieScene* const MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
				return MovieScene && MovieScene->AreMarkedFramesLocked();
			}));

	FSequencerMarkedFrameContextMenu::AddLockAllMarkedFramesEntry(DisplaySection, ToggleLockedAction);

	if (const TSharedPtr<FUICommandList> SequencerCommandBindings = InSequencer->GetCommandBindings())
	{
		DisplaySection.AddMenuEntryWithCommandList(FSequencerCommands::Get().ToggleSyncSelectionRangeToMarkRange, SequencerCommandBindings);
	}

	if (bIsRange)
	{
		AddOverlappingMarkRangesSection(*InMenu, SequencerRef, *MovieScene, InMouseFrameNumber, MarkedFrameDisplayMode);
	}

	const FText SectionHeaderText = bIsRange
		? FText::Format(LOCTEXT("MarkRangeContextHeaderFormat", "Mark Range: {0}"), MarkRangeDisplayName)
		: LOCTEXT("MarkContextHeader", "Mark");
	FToolMenuSection& Section = InMenu->FindOrAddSection(TEXT("MarkedFrameContext"), SectionHeaderText);

	const FText EditEntryLabel = bIsRange
		? LOCTEXT("EditMarkRangeContext", "Edit Mark Range...")
		: LOCTEXT("EditMarkContext", "Edit Mark...");
	const FText EditEntryTooltip = bIsRange
		? LOCTEXT("EditMarkRangeContextTooltip", "Edit this mark range's name, start frame, end frame, and color.")
		: LOCTEXT("EditMarkContextTooltip", "Edit this mark's name, frame, and color.");
	AddEditMarkedFrameEntry(Section, TEXT("EditMarkedFrame"), EditEntryLabel, EditEntryTooltip,
		WeakSequencer, InHitMarkedFrameIndex);

	const bool bMultipleMarksSelected = InSequencer->GetSelection().MarkedFrames.Num() > 1;

	FText DeleteEntryLabel;
	FText DeleteEntryTooltip;
	if (bMultipleMarksSelected)
	{
		DeleteEntryLabel = LOCTEXT("DeleteSelectedMarkedFramesContext", "Delete Selected Marks and Mark Ranges");
		DeleteEntryTooltip = LOCTEXT("DeleteSelectedMarkedFramesContextTooltip", "Delete all selected marks and mark ranges");
	}
	else if (bIsRange)
	{
		DeleteEntryLabel = LOCTEXT("DeleteMarkRangeContext", "Delete Mark Range");
		DeleteEntryTooltip = LOCTEXT("DeleteMarkRangeContextTooltip", "Delete the selected mark range");
	}
	else
	{
		DeleteEntryLabel = LOCTEXT("DeleteMarkContext", "Delete Mark");
		DeleteEntryTooltip = LOCTEXT("DeleteMarkContextTooltip", "Delete the selected mark");
	}

	Section.AddMenuEntry(TEXT("DeleteMarkedFrame"),
		DeleteEntryLabel,
		DeleteEntryTooltip,
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([WeakSequencer]
				{
					DeleteMarkedFrames(WeakSequencer.Pin(), EMarkedFrameType::All, /*bInSelectedOnly=*/true);
				}),
			FCanExecuteAction::CreateLambda([WeakSequencer]
				{
					const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
					return Sequencer.IsValid()
						&& FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(*Sequencer, /*bInShowError=*/false)
						&& Sequencer->GetSelection().MarkedFrames.Num() > 0;
				})
		));

	if (bIsRange)
	{
		Section.AddSeparator(NAME_None);

		const FSequencerCommands& SequencerCommands = FSequencerCommands::Get();
		const TSharedRef<FUICommandList> MarkRangeCommandList = MakeShared<FUICommandList>();

		MarkRangeCommandList->MapAction(
			SequencerCommands.SetViewRangeFromMarkRange,
			FExecuteAction::CreateLambda([WeakSequencerInterface, HitMarkedFrame]
				{
					if (const TSharedPtr<ISequencer> Sequencer = WeakSequencerInterface.Pin())
					{
						FSequencerMarkedFrameHelper::SetViewRangeFromMarkRange(*Sequencer, HitMarkedFrame);
					}
				}));

		MarkRangeCommandList->MapAction(
			SequencerCommands.SetSelectionRangeFromMarkRange,
			FExecuteAction::CreateLambda([WeakSequencer, HitMarkedFrame]
				{
					if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
					{
						FSequencerMarkedFrameHelper::SetSelectionRangeFromMarkRange(*Sequencer, HitMarkedFrame);
					}
				}),
			FCanExecuteAction::CreateLambda([WeakSequencer]
				{
					const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
					return Sequencer.IsValid() && !Sequencer->IsReadOnly();
				}));

		MarkRangeCommandList->MapAction(
			SequencerCommands.SelectAllKeysInMarkRange,
			FExecuteAction::CreateLambda([WeakSequencer, HitMarkedFrame]
				{
					if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
					{
						FSequencerMarkedFrameHelper::SelectAllKeysInMarkRange(*Sequencer, HitMarkedFrame);
					}
				}));

		Section.AddMenuEntryWithCommandList(SequencerCommands.SetViewRangeFromMarkRange, MarkRangeCommandList);
		Section.AddMenuEntryWithCommandList(SequencerCommands.SetSelectionRangeFromMarkRange, MarkRangeCommandList);
		Section.AddMenuEntryWithCommandList(SequencerCommands.SelectAllKeysInMarkRange, MarkRangeCommandList);

		if (!SelectedSkeletons.IsEmpty())
		{
			FToolMenuSection& SelectedSkeletonsSection = InMenu->FindOrAddSection(TEXT("SelectedSkeletons"), LOCTEXT("SelectedSkeletonsHeader", "Selected Skeletons"));
			if (SelectedSkeletons.Num() == 1)
			{
				const FSelectedSkeletonMarkRangeActionContext& SelectedSkeleton = SelectedSkeletons[0];
				SelectedSkeletonsSection.AddSubMenu(TEXT("SelectedSkeleton_0"),
					SelectedSkeleton.DisplayName,
					LOCTEXT("SelectedSkeletonBakeExportTooltip", "Bake or export this mark range for this selected skeleton."),
					FNewToolMenuDelegate::CreateLambda([WeakSequencerInterface, HitMarkedFrame, SelectedSkeleton](UToolMenu* const InSubMenu)
						{
							AddBakeExportSubMenuForSelectedSkeleton(InSubMenu, WeakSequencerInterface, HitMarkedFrame, SelectedSkeleton);
						}));
			}
			else
			{
				FSelectedSkeletonMarkRangeActionContext AllSelectedSkeletons;
				AllSelectedSkeletons.DisplayName = LOCTEXT("AllSelectedSkeletonsDisplayName", "All Selected");
				for (const FSelectedSkeletonMarkRangeActionContext& SelectedSkeleton : SelectedSkeletons)
				{
					AllSelectedSkeletons.BakeBindingProxies.Append(SelectedSkeleton.BakeBindingProxies);
					AllSelectedSkeletons.ExportContexts.Append(SelectedSkeleton.ExportContexts);
					AllSelectedSkeletons.ExportSkeletons.Append(SelectedSkeleton.ExportSkeletons);
				}

				SelectedSkeletonsSection.AddSubMenu(TEXT("AllSelectedSkeletons"),
					LOCTEXT("AllSelectedSkeletonsLabel", "All Selected"),
					LOCTEXT("AllSelectedSkeletonsBakeExportTooltip", "Bake or export this mark range for all selected skeletons."),
					FNewToolMenuDelegate::CreateLambda([WeakSequencerInterface, HitMarkedFrame, AllSelectedSkeletons](UToolMenu* const InSubMenu)
						{
							AddBakeExportSubMenuForSelectedSkeleton(InSubMenu, WeakSequencerInterface, HitMarkedFrame, AllSelectedSkeletons);
						}));

				SelectedSkeletonsSection.AddSeparator(TEXT("SelectedSkeletonsSeparator"));

				for (int32 SelectedSkeletonIndex = 0; SelectedSkeletonIndex < SelectedSkeletons.Num(); ++SelectedSkeletonIndex)
				{
					const FSelectedSkeletonMarkRangeActionContext& SelectedSkeleton = SelectedSkeletons[SelectedSkeletonIndex];
					const FName EntryName(*FString::Printf(TEXT("SelectedSkeleton_%d"), SelectedSkeletonIndex));
					SelectedSkeletonsSection.AddMenuEntry(EntryName,
						SelectedSkeleton.DisplayName,
						LOCTEXT("SelectedSkeletonDisabledTooltip", "Use All Selected to bake or export multiple selected skeletons."),
						FSlateIcon(),
						FUIAction(FExecuteAction(), FCanExecuteAction::CreateLambda([]
							{
								return false;
							})));
				}
			}
		}
	}

	if (bInIncludeDisplayModeSection)
	{
		FSequencerMarkedFrameContextMenu::AddMarkedFrameDisplayModeSection(InMenu);
	}
}

void FSequencerMarkedFrameContextMenu::AddMarkedFrameRangesSection(UToolMenu* const InMenu, const FArgs& InArgs
	, const bool bInSelectMarkRangeUnderMouse)
{
	if (!InMenu)
	{
		return;
	}

	const TSharedPtr<FSequencer> Sequencer = InArgs.WeakSequencer.Pin();
	const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = InArgs.WeakTimeSliderController.Pin();
	if (!Sequencer.IsValid() || !TimeSliderController.IsValid())
	{
		return;
	}

	// With no focused movie scene there is nothing for the section's entries to act on, so the whole
	// section is suppressed rather than shown with disabled entries
	const UMovieSceneSequence* const FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!FocusedSequence || !FocusedSequence->GetMovieScene())
	{
		return;
	}

	const TWeakPtr<FSequencer> WeakSequencer = Sequencer;
	const TWeakPtr<FSequencerTimeSliderController> WeakTimeSliderController = TimeSliderController;

	const FSequencerCommands& SequencerCommands = FSequencerCommands::Get();

	int32 HitMarkRangeIndex = INDEX_NONE;
	if (bInSelectMarkRangeUnderMouse)
	{
		SelectMarkedFrameRangeAtMousePosition(InArgs, &HitMarkRangeIndex);
	}
	else
	{
		// A single mark already holds this click's selection, so the mark range under the mouse only
		// fills the Edit entry
		HitMarkRangeIndex = HitTestMarkedFrameIndex(*TimeSliderController, InArgs, /*bInIncludeMarkLinesAndLabels=*/false);
	}

	FToolMenuSection& Section = InMenu->FindOrAddSection(TEXT("MarkRanges"), LOCTEXT("MarkRangesHeader", "Mark Ranges"));

	if (HitMarkRangeIndex != INDEX_NONE)
	{
		AddEditMarkedFrameEntry(Section, TEXT("EditMarkRange"),
			LOCTEXT("EditMarkRange", "Edit Mark Range..."),
			LOCTEXT("EditMarkRangeTooltip", "Edit the mark range under the mouse"),
			WeakSequencer, HitMarkRangeIndex);
	}

	AddAddDeleteMarksCommandEntry(Section, Sequencer.ToSharedRef(), SequencerCommands.ToggleMarkRangeAtPlayPosition,
		LOCTEXT("ToggleMarkRangeAtPlayhead", "Toggle Mark Range at Playhead"),
		LOCTEXT("ToggleMarkRangeAtPlayheadTooltip", "Create a new mark range starting at the current playhead position, or delete the only mark range already starting there"),
		FName(TEXT("AddMarkRangeAtPlayhead")));

	if (InArgs.GetToolRange)
	{
		const TFunction<TOptional<TRange<FFrameNumber>>()> GetToolRange = InArgs.GetToolRange;

		FToolMenuEntry& AddMarkRangeFromToolRangeEntry = Section.AddMenuEntry(TEXT("AddMarkRangeFromToolRange"),
			LOCTEXT("AddMarkRangeFromToolRange", "Add Mark Range from Tool Range"),
			LOCTEXT("AddMarkRangeFromToolRangeTooltip", "Create a mark range from the active tool range"),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([WeakSequencer, WeakTimeSliderController, GetToolRange]
					{
						const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
						const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = WeakTimeSliderController.Pin();
						const TOptional<TRange<FFrameNumber>> ToolRange = GetToolRange ? GetToolRange() : TOptional<TRange<FFrameNumber>>();
						if (!Sequencer.IsValid() || !TimeSliderController.IsValid() || !ToolRange.IsSet())
						{
							return;
						}

						const FFrameNumber StartFrame = ToolRange->GetLowerBoundValue();
						const FFrameNumber EndFrame = ToolRange->GetUpperBoundValue();
						TimeSliderController->GetTimeSliderArgs().OnAddMarkedFrameRange.ExecuteIfBound(StartFrame, EndFrame);
					}),
				FCanExecuteAction::CreateLambda([WeakSequencer, GetToolRange]
					{
						const TOptional<TRange<FFrameNumber>> ToolRange = GetToolRange ? GetToolRange() : TOptional<TRange<FFrameNumber>>();
						return ToolRange.IsSet()
							&& CanAddDeleteMarks(WeakSequencer);
					})
			));
		AddMarkRangeFromToolRangeEntry.InsertPosition = FToolMenuInsert(TEXT("AddMarkRangeAtPlayhead"), EToolMenuInsertType::After);
	}

	const TSharedPtr<FUICommandList> SequencerCommandBindings = Sequencer->GetCommandBindings();
	if (SequencerCommandBindings.IsValid()
		&& SequencerCommands.AddMarkedFrameFromSelection.IsValid()
		&& SequencerCommandBindings->CanExecuteAction(SequencerCommands.AddMarkedFrameFromSelection.ToSharedRef()))
	{
		FToolMenuEntry& AddMarkedFrameFromSelectionEntry = Section.AddMenuEntryWithCommandList(SequencerCommands.AddMarkedFrameFromSelection, SequencerCommandBindings);
		AddMarkedFrameFromSelectionEntry.InsertPosition = FToolMenuInsert(
			InArgs.GetToolRange ? TEXT("AddMarkRangeFromToolRange") : TEXT("AddMarkRangeAtPlayhead"),
			EToolMenuInsertType::After);
	}

	if (HasSelectedMarkedFrameType(Sequencer, EMarkedFrameType::FrameRange))
	{
		Section.AddMenuEntry(TEXT("DeleteMarkRange"),
			LOCTEXT("DeleteSelectedMarkRanges", "Delete Selected Mark Ranges"),
			LOCTEXT("DeleteSelectedMarkRangesTooltip", "Delete the selected mark ranges"),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([WeakSequencer]
					{
						DeleteMarkedFrames(WeakSequencer.Pin(), EMarkedFrameType::FrameRange, /*bInSelectedOnly=*/true);
					}),
				FCanExecuteAction::CreateLambda([WeakSequencer]
					{
						const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
						return Sequencer.IsValid()
							&& FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(*Sequencer, /*bInShowError=*/false)
							&& HasSelectedMarkedFrameType(Sequencer, EMarkedFrameType::FrameRange);
					})
			));
	}

	if (HasMarkedFrameType(Sequencer, EMarkedFrameType::FrameRange))
	{
		Section.AddMenuEntry(TEXT("DeleteAllMarkRanges"),
			LOCTEXT("DeleteAllMarkRanges", "Delete All Mark Ranges"),
			LOCTEXT("DeleteAllMarkRangeTooltip", "Delete all mark ranges in this sequence"),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([WeakSequencer]
					{
						DeleteMarkedFrames(WeakSequencer.Pin(), EMarkedFrameType::FrameRange, /*bInSelectedOnly=*/false);
					}),
				MakeCanAddDeleteMarksCanExecute(WeakSequencer)
			));
	}
}

void FSequencerMarkedFrameContextMenu::AddMarkedFrameDisplayModeSection(UToolMenu* const InMenu)
{
	if (!InMenu)
	{
		return;
	}

	const USequencerToolMenuContext* const SequencerContext = InMenu->FindContext<USequencerToolMenuContext>();
	const TSharedPtr<ISequencer> Sequencer = SequencerContext ? SequencerContext->WeakSequencer.Pin() : nullptr;
	if (!Sequencer.IsValid())
	{
		return;
	}

	USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return;
	}

	const FSequencerCommands& SequencerCommands = FSequencerCommands::Get();
	const USequencerTimeSliderControllerMenuContext* const TimeSliderContext = InMenu->FindContext<USequencerTimeSliderControllerMenuContext>();
	const TWeakPtr<FSequencerTimeSliderController> WeakTimeSliderController = TimeSliderContext ? TimeSliderContext->WeakTimeSliderController : TWeakPtr<FSequencerTimeSliderController>();

	FToolMenuSection& Section = InMenu->FindOrAddSection(TEXT("MarkedFramesDisplay"), LOCTEXT("MarkedFramesDisplayHeader", "Display Mode"));

	const TSharedRef<FUICommandList> DisplayCommandList = MakeShared<FUICommandList>();

	// Route through the time slider controller when the menu has one, falling back to the settings
	// object for menus opened without a controller context
	MapMarkedFrameDisplayModeCommands(*DisplayCommandList
		, [SequencerSettings, WeakTimeSliderController]() -> TOptional<EMarkedFrameDisplayMode>
			{
				return GetEffectiveMarkedFrameDisplayMode(WeakTimeSliderController.Pin(), SequencerSettings);
			}
		, [SequencerSettings, WeakTimeSliderController](const EMarkedFrameDisplayMode InDisplayMode)
			{
				if (const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = WeakTimeSliderController.Pin())
				{
					TimeSliderController->SetMarkedFrameDisplayMode(InDisplayMode);
				}
				else
				{
					SequencerSettings->SetMarkedFrameDisplayMode(InDisplayMode);
				}
			});

	Section.AddMenuEntryWithCommandList(SequencerCommands.CycleMarkedFrameDisplayMode, DisplayCommandList);
	Section.AddSeparator(NAME_None);

	Section.AddMenuEntryWithCommandList(SequencerCommands.SetMarkedFrameDisplayMode_Hidden, DisplayCommandList);
	Section.AddMenuEntryWithCommandList(SequencerCommands.SetMarkedFrameDisplayMode_Stack, DisplayCommandList);
	Section.AddMenuEntryWithCommandList(SequencerCommands.SetMarkedFrameDisplayMode_Compact, DisplayCommandList);
	Section.AddMenuEntryWithCommandList(SequencerCommands.SetMarkedFrameDisplayMode_Layer, DisplayCommandList);
}

void FSequencerMarkedFrameContextMenu::AddLockAllMarkedFramesEntry(FToolMenuSection& InSection
	, const TWeakPtr<FSequencer>& InWeakSequencer, const TWeakPtr<FSequencerTimeSliderController>& InWeakTimeSliderController)
{
	const FUIAction Action(
		FExecuteAction::CreateLambda([InWeakTimeSliderController]
			{
				if (const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = InWeakTimeSliderController.Pin())
				{
					TimeSliderController->GetTimeSliderArgs().OnToggleMarkedFramesLocked.ExecuteIfBound();
				}
			}),
		FCanExecuteAction::CreateLambda([InWeakSequencer]
			{
				const TSharedPtr<FSequencer> Sequencer = InWeakSequencer.Pin();
				return Sequencer.IsValid() && !Sequencer->IsReadOnly();
			}),
		FIsActionChecked::CreateLambda([InWeakTimeSliderController]
			{
				const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = InWeakTimeSliderController.Pin();
				return TimeSliderController.IsValid()
					&& TimeSliderController->GetTimeSliderArgs().AreMarkedFramesLocked.Get();
			}));

	AddLockAllMarkedFramesEntry(InSection, Action);
}

void FSequencerMarkedFrameContextMenu::AddLockAllMarkedFramesEntry(FToolMenuSection& InSection, const FUIAction& InAction)
{
	InSection.AddMenuEntry(
		TEXT("ToggleLockedMarkedFrames"),
		LOCTEXT("ToggleLockedMarkedFrames", "Lock All Marks and Mark Ranges"),
		LOCTEXT("ToggleLockedMarkedFramesTooltip", "Lock or unlock all marks and mark ranges in this sequence"),
		FSlateIcon(),
		InAction,
		EUserInterfaceActionType::ToggleButton);
}

void FSequencerMarkedFrameContextMenu::AddAddMarkAtPlayheadEntry(FToolMenuSection& InSection
	, const TWeakPtr<FSequencer>& InWeakSequencer)
{
	const TSharedPtr<FSequencer> Sequencer = InWeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	AddAddDeleteMarksCommandEntry(InSection, Sequencer.ToSharedRef(), FSequencerCommands::Get().ToggleMarkAtPlayPosition,
		LOCTEXT("ToggleMarkAtPlayhead", "Toggle Mark at Playhead"),
		LOCTEXT("ToggleMarkAtPlayheadTooltip", "Create a mark at the current playhead position, or delete the only mark already there"),
		FName(TEXT("AddMark")));
}

void FSequencerMarkedFrameContextMenu::AddDeleteMarkEntries(FToolMenuSection& InSection
	, const TWeakPtr<FSequencer>& InWeakSequencer)
{
	const TSharedPtr<FSequencer> Sequencer = InWeakSequencer.Pin();

	if (HasSelectedMarkedFrameType(Sequencer, EMarkedFrameType::SingleFrame))
	{
		InSection.AddMenuEntry(
			TEXT("DeleteMark"),
			LOCTEXT("DeleteSelectedMarks", "Delete Selected Marks"),
			LOCTEXT("DeleteSelectedMarksTooltip", "Delete the selected marks"),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([InWeakSequencer]
					{
						DeleteMarkedFrames(InWeakSequencer.Pin(), EMarkedFrameType::SingleFrame, /*bInSelectedOnly=*/true);
					}),
				FCanExecuteAction::CreateLambda([InWeakSequencer]
					{
						const TSharedPtr<FSequencer> PinnedSequencer = InWeakSequencer.Pin();
						return PinnedSequencer.IsValid()
							&& FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(*PinnedSequencer, /*bInShowError=*/false)
							&& HasSelectedMarkedFrameType(PinnedSequencer, EMarkedFrameType::SingleFrame);
					})));
	}

	if (HasMarkedFrameType(Sequencer, EMarkedFrameType::SingleFrame))
	{
		InSection.AddMenuEntry(
			TEXT("DeleteAllMarks"),
			LOCTEXT("DeleteAllMarks", "Delete All Marks"),
			LOCTEXT("DeleteAllMarksTooltip", "Delete all marks in this sequence"),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([InWeakSequencer]
					{
						DeleteMarkedFrames(InWeakSequencer.Pin(), EMarkedFrameType::SingleFrame, /*bInSelectedOnly=*/false);
					}),
				MakeCanAddDeleteMarksCanExecute(InWeakSequencer)));
	}
}

void FSequencerMarkedFrameContextMenu::AddTimelineMarkedFramesSections(UToolMenu* const InMenu, const FArgs& InArgs)
{
	if (!InMenu)
	{
		return;
	}

	const TSharedPtr<FSequencer> Sequencer = InArgs.WeakSequencer.Pin();
	const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = InArgs.WeakTimeSliderController.Pin();
	if (!Sequencer.IsValid() || !TimeSliderController.IsValid())
	{
		return;
	}

	FToolMenuSection& DisplaySection = InMenu->FindOrAddSection(TEXT("Display"));
	AddLockAllMarkedFramesEntry(DisplaySection, InArgs.WeakSequencer, InArgs.WeakTimeSliderController);

	if (const TSharedPtr<FUICommandList> SequencerCommandBindings = Sequencer->GetCommandBindings())
	{
		DisplaySection.AddMenuEntryWithCommandList(FSequencerCommands::Get().ToggleSyncSelectionRangeToMarkRange, SequencerCommandBindings);
	}

	int32 MarkedIndex = INDEX_NONE;
	bool bIsRange = false;
	if (!FindMarkedFrameAtMousePosition(InArgs, &MarkedIndex, &bIsRange) || bIsRange)
	{
		MarkedIndex = INDEX_NONE;
	}

	FToolMenuSection& MarksSection = InMenu->FindOrAddSection(TEXT("Marks"), LOCTEXT("MarksHeader", "Marks"));

	const bool bSelectedSingleMark = MarkedIndex != INDEX_NONE
		&& FSequencerMarkedFrameHelper::SelectMarkedFrame(*Sequencer, MarkedIndex);
	if (bSelectedSingleMark)
	{
		MarksSection.AddSubMenu(TEXT("MarkProperties"),
			LOCTEXT("MarkPropertiesLabel", "Properties"),
			LOCTEXT("MarkPropertiesTooltip", "Edit the selected mark's label and color"),
			FNewToolMenuDelegate::CreateLambda([WeakTimeSliderController = InArgs.WeakTimeSliderController, MarkedIndex, WeakSequencer = InArgs.WeakSequencer](UToolMenu* InMarkSubMenu)
				{
					const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = WeakTimeSliderController.Pin();
					if (!TimeSliderController.IsValid())
					{
						return;
					}

					const TSharedRef<SMarkedFrameDetails> Widget = SNew(SMarkedFrameDetails, MarkedIndex, WeakSequencer);
					InMarkSubMenu->AddMenuEntry(TEXT("MarkPropertiesSection"), FToolMenuEntry::InitWidget(NAME_None, Widget, FText::GetEmpty(), false));
				}));
	}

	AddAddMarkAtPlayheadEntry(MarksSection, InArgs.WeakSequencer);
	AddDeleteMarkEntries(MarksSection, InArgs.WeakSequencer);

	AddMarkedFrameRangesSection(InMenu, InArgs, /*bInSelectMarkRangeUnderMouse=*/!bSelectedSingleMark);

	AddMarkedFrameDisplayModeSection(InMenu);
}

void FSequencerMarkedFrameContextMenu::AddMarkedFrameContextSection(UToolMenu* const InMenu, const FArgs& InArgs)
{
	if (!InMenu)
	{
		return;
	}

	const TSharedPtr<FSequencer> Sequencer = InArgs.WeakSequencer.Pin();
	const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = InArgs.WeakTimeSliderController.Pin();
	if (!Sequencer.IsValid() || !TimeSliderController.IsValid())
	{
		return;
	}

	int32 HitMarkedFrameIndex = INDEX_NONE;
	if (!SelectMarkedFrameAtMousePosition(InArgs, &HitMarkedFrameIndex))
	{
		return;
	}

	AddMarkedFrameContextSectionInternal(InMenu, Sequencer, HitMarkedFrameIndex, InArgs.FrameNumber);
}

void FSequencerMarkedFrameContextMenu::AddMarkedFrameContextSection(UToolMenu* const InMenu
	, const TWeakPtr<ISequencer>& InWeakSequencer, const int32 InMarkedFrameIndex
	, const bool bInIncludeDisplayModeSection)
{
	const TSharedPtr<ISequencer> SequencerInterface = InWeakSequencer.Pin();
	const TSharedPtr<FSequencerEditorViewModel> ViewModel = SequencerInterface.IsValid() ? SequencerInterface->GetViewModel() : nullptr;
	const TSharedPtr<FSequencer> Sequencer = ViewModel.IsValid() ? ViewModel->GetSequencerImpl() : nullptr;
	AddMarkedFrameContextSectionInternal(InMenu, Sequencer, InMarkedFrameIndex, TOptional<FFrameNumber>(), bInIncludeDisplayModeSection);
}

FSequencerMarkedFrameContextMenu::FArgs::FArgs(const USequencerTimeSliderControllerMenuContext& InTimeSliderContext
	, const USequencerToolMenuContext& InSequencerContext)
	: WeakSequencer(StaticCastSharedPtr<FSequencer>(InSequencerContext.WeakSequencer.Pin()))
	, WeakTimeSliderController(InTimeSliderContext.WeakTimeSliderController)
	, Geometry(InTimeSliderContext.Geometry)
	, PointerEvent(InTimeSliderContext.PointerEvent)
	, FrameNumber(InTimeSliderContext.FrameNumber)
	, GetToolRange(InTimeSliderContext.GetToolRange)
	, bFromTimeSlider(InTimeSliderContext.bFromTimeSlider)
{
}

void FSequencerMarkedFrameContextMenu::FArgs::FillMenuContext(USequencerTimeSliderControllerMenuContext& OutContext) const
{
	OutContext.WeakTimeSliderController = WeakTimeSliderController;
	OutContext.Geometry = Geometry;
	OutContext.PointerEvent = PointerEvent;
	OutContext.FrameNumber = FrameNumber;
	OutContext.GetToolRange = GetToolRange;
	OutContext.bFromTimeSlider = bFromTimeSlider;
}

TSharedPtr<SWidget> FSequencerMarkedFrameContextMenu::GenerateMarkedFrameContextMenu(const FArgs& InArgs)
{
	UToolMenus* const ToolMenus = UToolMenus::Get();
	if (!ensure(ToolMenus))
	{
		return nullptr;
	}

	int32 HitMarkIndex = INDEX_NONE;
	bool bIsRange = false;
	if (!FindMarkedFrameAtMousePosition(InArgs, &HitMarkIndex, &bIsRange))
	{
		return nullptr;
	}

	if (!ToolMenus->IsMenuRegistered(MenuName))
	{
		UToolMenu* MarkedFrameMenu = ToolMenus->RegisterMenu(MenuName, NAME_None, EMultiBoxType::Menu);
		MarkedFrameMenu->bSearchable = false;
		MarkedFrameMenu->bShouldCloseWindowAfterMenuSelection = true;

		MarkedFrameMenu->AddDynamicSection(NAME_None, FNewToolMenuDelegate::CreateLambda([](UToolMenu* const InMenu)
			{
				USequencerTimeSliderControllerMenuContext* const TimeSliderContext = InMenu->FindContext<USequencerTimeSliderControllerMenuContext>();
				USequencerToolMenuContext* const SequencerContext = InMenu->FindContext<USequencerToolMenuContext>();
				if (!TimeSliderContext || !SequencerContext)
				{
					return;
				}

				AddMarkedFrameContextSection(InMenu, FArgs(*TimeSliderContext, *SequencerContext));
			}));
	}

	USequencerTimeSliderControllerMenuContext* TimeSliderContext = NewObject<USequencerTimeSliderControllerMenuContext>();
	InArgs.FillMenuContext(*TimeSliderContext);

	USequencerToolMenuContext* SequencerContext = NewObject<USequencerToolMenuContext>();
	SequencerContext->WeakSequencer = InArgs.WeakSequencer;

	FToolMenuContext MenuContext;
	MenuContext.AddObject(TimeSliderContext);
	MenuContext.AddObject(SequencerContext);
	return ToolMenus->GenerateWidget(MenuName, MenuContext);
}

/** Returns the marked frame index hit by the mouse (single mark lines and label boxes first, then range
 * edges, then range bodies, then a range's own start line or label), or INDEX_NONE. Single marks beat
 * range edges and bodies, matching how the hover and the drag rank the mark targets against each other.
 * The selection and playback range handles are not tested, they outrank every mark for a drag but have
 * no context menu of their own, so a right-click on one still targets the mark under it. */
static int32 HitTestMarkedFrameIndex(const FSequencerTimeSliderController& InTimeSliderController
	, const FSequencerMarkedFrameContextMenu::FArgs& InArgs
	, const bool bInIncludeMarkLinesAndLabels)
{
	const FGeometry& MarkGeometry = InArgs.Geometry;
	const FVector2D MarkLocalMousePosition = MarkGeometry.AbsoluteToLocal(InArgs.PointerEvent.GetScreenSpacePosition());
	const FSequencerTimeSliderController::FScrubRangeToScreen RangeToScreen(InTimeSliderController.GetViewRange(), MarkGeometry.Size);

	// Range bodies and label boxes are only hittable in the time slider band, while mark and mark
	// range lines stay hittable from the track area, matching the press and drag gates
	const TOptional<float> MarkHitPixelY = InArgs.bFromTimeSlider ? TOptional<float>(MarkLocalMousePosition.Y) : TOptional<float>();
	const FSequencerTimeSliderController::FMarkedFrameHitTestContext MarkedFrameContext(InTimeSliderController);
	int32 HitMarkedFrameIndex = INDEX_NONE;

	// A single mark draws on top of a range body and of a range's edges and wins the hover and the click,
	// so it must also win the double-click and the context menu. A range's own line or label is the last
	// resort, after the edges and the body, as the order above describes.
	int32 HitMarkIndex = INDEX_NONE;
	const bool bHitMark = bInIncludeMarkLinesAndLabels && InTimeSliderController.HitTestMark(MarkGeometry
		, RangeToScreen
		, MarkLocalMousePosition.X
		, /*bInTestLabelBox=*/InArgs.bFromTimeSlider
		, MarkedFrameContext
		, &HitMarkIndex
		, nullptr
		, MarkHitPixelY);
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MarkedFrameContext.MarkedFrames;
	if (bHitMark && MarkedFrames.IsValidIndex(HitMarkIndex) && !MarkedFrames[HitMarkIndex].IsRange())
	{
		return HitMarkIndex;
	}

	if (InTimeSliderController.HitTestMarkedFrameRangeEitherEdge(MarkGeometry, RangeToScreen, MarkLocalMousePosition.X, MarkedFrameContext, &HitMarkedFrameIndex, nullptr, /*bInIncludeTimelineArea=*/true, MarkHitPixelY))
	{
		return HitMarkedFrameIndex;
	}

	if (InArgs.bFromTimeSlider
		&& InTimeSliderController.HitTestMarkedFrameRange(MarkGeometry, RangeToScreen, MarkLocalMousePosition, MarkedFrameContext, &HitMarkedFrameIndex))
	{
		return HitMarkedFrameIndex;
	}

	// A range's line or label with no body under the cursor
	return bHitMark ? HitMarkIndex : INDEX_NONE;
}

static bool FindMarkedFrameAtMousePosition(const FSequencerMarkedFrameContextMenu::FArgs& InArgs, int32* OutMarkedFrameIndex, bool* bOutIsRange)
{
	if (OutMarkedFrameIndex)
	{
		*OutMarkedFrameIndex = INDEX_NONE;
	}
	if (bOutIsRange)
	{
		*bOutIsRange = false;
	}

	const TSharedPtr<FSequencer> Sequencer = InArgs.WeakSequencer.Pin();
	const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = InArgs.WeakTimeSliderController.Pin();
	if (!Sequencer.IsValid() || !TimeSliderController.IsValid())
	{
		return false;
	}

	const UMovieSceneSequence* const FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	const UMovieScene* const MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		return false;
	}

	const int32 HitMarkedFrameIndex = HitTestMarkedFrameIndex(*TimeSliderController, InArgs, /*bInIncludeMarkLinesAndLabels=*/true);

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	if (!MarkedFrames.IsValidIndex(HitMarkedFrameIndex))
	{
		return false;
	}

	const FMovieSceneMarkedFrame& MarkedFrame = MarkedFrames[HitMarkedFrameIndex];
	if (OutMarkedFrameIndex)
	{
		*OutMarkedFrameIndex = HitMarkedFrameIndex;
	}
	if (bOutIsRange)
	{
		*bOutIsRange = MarkedFrame.IsRange();
	}

	return true;
}

bool FSequencerMarkedFrameContextMenu::SelectMarkedFrameAtMousePosition(const FArgs& InArgs, int32* OutMarkedFrameIndex, bool* bOutIsRange)
{
	int32 HitMarkIndex = INDEX_NONE;
	bool bIsRange = false;
	if (!FindMarkedFrameAtMousePosition(InArgs, &HitMarkIndex, &bIsRange))
	{
		return false;
	}

	if (OutMarkedFrameIndex)
	{
		*OutMarkedFrameIndex = HitMarkIndex;
	}
	if (bOutIsRange)
	{
		*bOutIsRange = bIsRange;
	}

	const TSharedPtr<FSequencer> Sequencer = InArgs.WeakSequencer.Pin();
	return Sequencer.IsValid() && FSequencerMarkedFrameHelper::SelectMarkedFrame(*Sequencer, HitMarkIndex);
}

bool FSequencerMarkedFrameContextMenu::SelectMarkedFrameRangeAtMousePosition(const FArgs& InArgs, int32* OutMarkedFrameIndex)
{
	if (OutMarkedFrameIndex)
	{
		*OutMarkedFrameIndex = INDEX_NONE;
	}

	const TSharedPtr<FSequencer> Sequencer = InArgs.WeakSequencer.Pin();
	const TSharedPtr<FSequencerTimeSliderController> TimeSliderController = InArgs.WeakTimeSliderController.Pin();
	if (!Sequencer.IsValid() || !TimeSliderController.IsValid())
	{
		return false;
	}

	const int32 HitMarkRangeIndex = HitTestMarkedFrameIndex(*TimeSliderController, InArgs, /*bInIncludeMarkLinesAndLabels=*/false);
	if (HitMarkRangeIndex == INDEX_NONE)
	{
		return false;
	}

	if (OutMarkedFrameIndex)
	{
		*OutMarkedFrameIndex = HitMarkRangeIndex;
	}

	return FSequencerMarkedFrameHelper::SelectMarkedFrame(*Sequencer, HitMarkRangeIndex);
}

static bool HasMarkedFrameType(const TSharedPtr<FSequencer>& InSequencer, const EMarkedFrameType InMarkedFrameType)
{
	const UMovieSceneSequence* const FocusedSequence = InSequencer ? InSequencer->GetFocusedMovieSceneSequence() : nullptr;
	const UMovieScene* const MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		return false;
	}

	for (const FMovieSceneMarkedFrame& MarkedFrame : MovieScene->GetMarkedFrames())
	{
		if (FSequencerMarkedFrameHelper::DoesMarkedFrameMatchType(MarkedFrame, InMarkedFrameType))
		{
			return true;
		}
	}

	return false;
}

static bool HasSelectedMarkedFrameType(const TSharedPtr<FSequencer>& InSequencer, const EMarkedFrameType InMarkedFrameType)
{
	const UMovieSceneSequence* const FocusedSequence = InSequencer ? InSequencer->GetFocusedMovieSceneSequence() : nullptr;
	const UMovieScene* const MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		return false;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	for (const int32 MarkIndex : InSequencer->GetSelection().MarkedFrames.GetSelected())
	{
		if (MarkedFrames.IsValidIndex(MarkIndex)
			&& FSequencerMarkedFrameHelper::DoesMarkedFrameMatchType(MarkedFrames[MarkIndex], InMarkedFrameType))
		{
			return true;
		}
	}

	return false;
}

static void DeleteMarkedFrames(const TSharedPtr<FSequencer>& InSequencer, const EMarkedFrameType InMarkedFrameType, const bool bInSelectedOnly)
{
	const UMovieSceneSequence* const FocusedSequence = InSequencer ? InSequencer->GetFocusedMovieSceneSequence() : nullptr;
	UMovieScene* const MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		return;
	}

	FSequencerMarkedFrameHelper::DeleteMarkedFramesByType(*InSequencer, *MovieScene, InMarkedFrameType, bInSelectedOnly);
}

} // namespace UE::Sequencer::MarkedFrameContextMenu

#undef LOCTEXT_NAMESPACE
