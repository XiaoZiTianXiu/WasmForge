// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenOfflineAddCharacterDialog.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineCharacterFavoriteStore.h"
#include "AnimGenOfflineCharacterFavoriteUsageStore.h"
#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "AnimGenOfflineCharacterRigSelection.h"
#include "Misc/PackageName.h"
#include "Misc/App.h"
#include "Math/UnrealMathUtility.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflineRetargeterWidgets.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "InputCoreTypes.h"
#include "Input/Events.h"
#include "Modules/ModuleManager.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/UICommandList.h"
#include "Misc/ITransaction.h"
#include "Misc/Guid.h"
#include "Misc/MessageDialog.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "AnimGenOfflineRetargeting.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "GameFramework/Actor.h"
#include "Widgets/SOverlay.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "ControlRigEditorAsset.h"
#include "ControlRigRuntimeAsset.h"
#include "MovieSceneTrack.h"
#include "Editor.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "ReferenceSkeleton.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Layout/SlateRect.h"
#include "Templates/UnrealTemplate.h"
#include "Types/SlateStructs.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "PropertyCustomizationHelpers.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineControlRigPickerProperty.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "ISequencer.h"
#include "DetailLayoutBuilder.h"
#include "ISinglePropertyView.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Retargeter/IKRetargeter.h"
#include "ObjectTools.h"
#include "Rendering/Texture2DResource.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateColor.h"
#include "Styling/StyleColors.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SSpinningImage.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineAddCharacterDialog"

namespace UE::AnimGenOffline
{
	static FAnimGenOfflineRegistry& GetCharacterFavoriteRegistry()
	{
		return FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
	}

	// A position saved on a monitor that is no longer connected would open the dialog out of reach,
	// so it is pulled back onto the work area of the nearest display.
	static FVector2D ClampWindowPositionToDisplays(const FVector2D& ScreenPosition, const FVector2D& ClientSize)
	{
		const FSlateRect WindowRect(
			static_cast<float>(ScreenPosition.X),
			static_cast<float>(ScreenPosition.Y),
			static_cast<float>(ScreenPosition.X + ClientSize.X),
			static_cast<float>(ScreenPosition.Y + ClientSize.Y));
		const FSlateRect WorkArea = FSlateApplication::Get().GetWorkArea(WindowRect);
		const double WorkAreaLeft = WorkArea.Left;
		const double WorkAreaTop = WorkArea.Top;
		return FVector2D(
			FMath::Clamp(ScreenPosition.X, WorkAreaLeft, FMath::Max(WorkAreaLeft, WorkArea.Right - ClientSize.X)),
			FMath::Clamp(ScreenPosition.Y, WorkAreaTop, FMath::Max(WorkAreaTop, WorkArea.Bottom - ClientSize.Y)));
	}

	// Built on demand because a favorite only needs its tooltip once the pointer rests on its card.
	static FText MakeFavoriteToolTipText(const FAnimGenOfflineCharacterFavoriteItem& Item)
	{
		const FText EnabledText = LOCTEXT("FeatureEnabled", "Enabled");
		const FText DisabledText = LOCTEXT("FeatureDisabled", "Disabled");
		const FText GeneratedRetargeterText = LOCTEXT("GeneratedRetargeter", "Generated automatically");
		const FAnimGenOfflineCharacterSettings& Settings = Item.Favorite.Settings;
		return FText::Format(
			LOCTEXT("FavoriteTooltip",
				"{0}\n\nPose Generator: {1}\nSkeletal Mesh: {2}\nControl Rig: {3}\nForward Retargeter: {4}\nReverse Retargeter: {5}"
				"\n\nSpline: {6}\nTransform Track: {7}\nControl Rig Setup: {8}\n\n{9}{10}{11}"),
			FText::FromString(Item.Favorite.Name),
			FText::FromString(Item.GeneratorDisplayName),
			Item.ThumbnailMeshPath.IsNull() ? LOCTEXT("DefaultMesh", "Generator default") : FText::FromString(Item.ThumbnailMeshPath.ToString()),
			Settings.ControlRigAssetPath.IsNull() ? LOCTEXT("DefaultRig", "FK Control Rig") : FText::FromString(Settings.ControlRigAssetPath.ToString()),
			Settings.ForwardRetargeterPath.IsNull()
				? GeneratedRetargeterText
				: FText::FromString(Settings.ForwardRetargeterPath.ToString()),
			Settings.ReverseRetargeterPath.IsNull()
				? GeneratedRetargeterText
				: FText::FromString(Settings.ReverseRetargeterPath.ToString()),
			Settings.bCreateSpline ? EnabledText : DisabledText,
			Settings.bAddTransformTrack ? EnabledText : DisabledText,
			Settings.bSetupLayeredControlRig ? EnabledText : DisabledText,
			Item.bIsPluginDefault ? LOCTEXT("PluginDefaultTooltip", "Plugin default. Cannot be deleted.") : LOCTEXT("UserFavoriteTooltip", "Project favorite. Press Delete in the grid to remove."),
			Item.bIsLocalOnly ? LOCTEXT("LocalFavoriteTooltip", "\nNot added to source control.") : FText::GetEmpty(),
			Item.bIsComplete ? FText::GetEmpty() : FText::Format(
				LOCTEXT("IncompleteFavoriteTooltip",
					"\n\nIncomplete favorite:\n{0}\n\nSelect this favorite to repair its settings, then click Update Favorite."),
				Item.IncompleteReason));
	}

	void SAnimGenOfflineAddCharacterDialog::Construct(const FArguments& InArgs)
	{
		OnAddCharacter = InArgs._OnAddCharacter;
		StartCharacterValidation();
		bInitializing = InArgs._AsyncInitialize;
		bAsyncInitialization = InArgs._AsyncInitialize;
		PendingInitialFavoriteId = InArgs._InitialFavoriteId;
		UndoCommands = MakeShared<FUICommandList>();
		const FCanExecuteAction CanUndoRedo = FCanExecuteAction::CreateLambda([]()
			{
				return GEditor && !GEditor->IsTransactionActive();
			});
		UndoCommands->MapAction(FGenericCommands::Get().Undo, FExecuteAction::CreateLambda([]()
			{
				GEditor->UndoTransaction();
			}), CanUndoRedo);
		UndoCommands->MapAction(FGenericCommands::Get().Redo, FExecuteAction::CreateLambda([]()
			{
				GEditor->RedoTransaction();
			}), CanUndoRedo);
		BuildItems();
		if (const UAnimGenOfflineEditorUserState* UserState = GetDefault<UAnimGenOfflineEditorUserState>())
		{
			bHideIncompleteFavorites = UserState->ShouldHideIncompleteCharacterFavorites();
			FavoriteSortMode = UserState->GetCharacterFavoriteSortMode();
			CharacterSourceMode = UserState->GetCharacterSourceMode() == EAnimGenOfflineCharacterSourceMode::LevelActor ?
				EAnimGenOfflineCharacterSourceMode::Blueprint : UserState->GetCharacterSourceMode();
		}
		FavoriteUsageStore = InArgs._FavoriteUsageStore.IsValid()
			? InArgs._FavoriteUsageStore
			: MakeShared<FAnimGenOfflineCharacterFavoriteUsageStore>();
		FavoriteUsageStore->Load();
		if (!bInitializing)
		{
			LoadFavoriteStore();
			BuildFavoriteItems();
		}
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		AssetRegistry.OnAssetAdded().AddSP(this, &SAnimGenOfflineAddCharacterDialog::OnAssetAvailabilityChanged);
		AssetRegistry.OnAssetRemoved().AddSP(this, &SAnimGenOfflineAddCharacterDialog::OnAssetAvailabilityChanged);
		AssetRegistry.OnAssetUpdatedOnDisk().AddSP(this, &SAnimGenOfflineAddCharacterDialog::OnAssetAvailabilityChanged);
		AssetRegistry.OnAssetRenamed().AddSPLambda(this, [this](const FAssetData& AssetData, const FString& OldPath)
		{
			OnAssetAvailabilityChanged(AssetData);
		});

		const EAnimGenOfflineCharacterSourceMode RememberedSourceMode = CharacterSourceMode;
		CharacterSourceMode = EAnimGenOfflineCharacterSourceMode::SkeletalMesh;
		TSharedPtr<FAnimGenOfflineGeneratorPickerItem> InitialSelection;
		int32 HighestPriority = TNumericLimits<int32>::Min();
		for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Item : Items)
		{
			if (Item->Priority > HighestPriority)
			{
				HighestPriority = Item->Priority;
				InitialSelection = Item;
			}
		}
		SelectedClass = InitialSelection.IsValid() ? InitialSelection->GeneratorClass : nullptr;
		ApplySettingsForItem(InitialSelection);
		InitialCharacterSettings = CaptureCharacterSettings();
		InitialSourceMode = RememberedSourceMode;

		const FVector2D DefaultClientSize(1000.0f, 620.0f);
		const TOptional<FAnimGenOfflineAddCharacterWindowPlacement>& SavedWindowPlacement = FavoriteUsageStore->GetAddCharacterWindowPlacement();
		const float ConfigurationPanelFraction = SavedWindowPlacement.IsSet()
			? SavedWindowPlacement->ConfigurationPanelFraction : FAnimGenOfflineAddCharacterWindowPlacement().ConfigurationPanelFraction;
		SWindow::FArguments WindowArguments = SWindow::FArguments()
			.Title(LOCTEXT("WindowTitle", "Add Character"))
			.ClientSize(SavedWindowPlacement.IsSet() ? SavedWindowPlacement->ClientSize : DefaultClientSize)
			.MinWidth(850.0f)
			.MinHeight(540.0f)
			.SizingRule(ESizingRule::UserSized)
			.SupportsMaximize(true)
			.SupportsMinimize(false);
		if (SavedWindowPlacement.IsSet())
		{
			WindowArguments.ScreenPosition(
				ClampWindowPositionToDisplays(SavedWindowPlacement->ScreenPosition, SavedWindowPlacement->ClientSize));
			WindowArguments.AutoCenter(EAutoCenter::None);
			WindowArguments.AdjustInitialSizeAndPositionForDPIScale(false);
			WindowArguments.IsInitiallyMaximized(SavedWindowPlacement->bIsMaximized);
		}
		WindowArguments
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
				.Padding(20.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().FillHeight(1.0f)
					[
						SAssignNew(CharacterPanelSplitter, SSplitter)
						.IsEnabled_Lambda([this]()
						{
							return !bClosing;
						})
						.Orientation(Orient_Horizontal)
						.PhysicalSplitterHandleSize(4.0f)
						.HitDetectionSplitterHandleSize(10.0f)
						.OnSplitterFinishedResizing(this, &SAnimGenOfflineAddCharacterDialog::SaveWindowPlacement)
						+ SSplitter::Slot().Value(ConfigurationPanelFraction).MinSize(320.0f)
						[
							SNew(SBox)
							.IsEnabled_Lambda([this]()
							{
								return !bClosing;
							})
							.Padding(FMargin(0.0f, 0.0f, 20.0f, 0.0f))
							[
								MakeConfigurationPanel()
							]
						]
						+ SSplitter::Slot().Value(1.0f - ConfigurationPanelFraction).MinSize(200.0f)
						[
							SNew(SBox)
							.Visibility_Lambda([this]()
							{
								return EVisibility::Visible;
							})
							.Padding(FMargin(20.0f, 0.0f, 0.0f, 0.0f))
							[
								MakeFavoritePanel()
							]
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 20.0f, 0.0f, 14.0f)
					[
						SNew(SSeparator)
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton)
							.ContentPadding(FMargin(16.0f, 7.0f))
							.Text(LOCTEXT("SaveFavorite", "Save Favorite..."))
							.ToolTipText(LOCTEXT("SaveFavoriteTip", "Save the current configuration as a new shared character favorite."))
							.IsEnabled(this, &SAnimGenOfflineAddCharacterDialog::CanSaveNewFavorite)
							.OnClicked(this, &SAnimGenOfflineAddCharacterDialog::OnSaveFavoriteClicked)
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(8.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(SButton)
							.ContentPadding(FMargin(16.0f, 7.0f))
							.Text(LOCTEXT("UpdateFavorite", "Update Favorite"))
							.ToolTipText(LOCTEXT("UpdateFavoriteTip", "Push the current settings to the currently selected character favorite."))
							.IsEnabled(this, &SAnimGenOfflineAddCharacterDialog::CanUpdateFavorite)
							.OnClicked(this, &SAnimGenOfflineAddCharacterDialog::OnUpdateFavoriteClicked)
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f)
						[
							SNew(SSpacer)
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 8.0f, 0.0f)
						[
							SNew(SButton)
							.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
							.ContentPadding(FMargin(20.0f, 7.0f))
							.Text(LOCTEXT("AddCharacter", "Add Character"))
							.IsEnabled(this, &SAnimGenOfflineAddCharacterDialog::IsOkEnabled)
							.OnClicked(this, &SAnimGenOfflineAddCharacterDialog::OnOkClicked)
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton)
							.ContentPadding(FMargin(16.0f, 7.0f))
							.Text(LOCTEXT("CancelButtonText", "Cancel"))
							.OnClicked(this, &SAnimGenOfflineAddCharacterDialog::OnCancelClicked)
						]
					]
				]
			];
		SWindow::Construct(WindowArguments);
		GetOnWindowClosedEvent().AddSPLambda(this, [this](const TSharedRef<SWindow>& ClosedWindow)
			{
				CancelInitialization();
				SaveWindowPlacement();
			});

		if (bInitializing)
		{
			const UAnimGenOfflineEditorUserState* UserState = GetDefault<UAnimGenOfflineEditorUserState>();
			if (UserState)
			{
				const FAnimGenOfflineCharacterSettings& SavedSettings = UserState->GetLastCharacterSettings();
				const EAnimGenOfflineCharacterSourceMode SavedMode = SavedSettings.Source == EAnimGenOfflineCharacterSource::SkeletalMesh ?
					EAnimGenOfflineCharacterSourceMode::SkeletalMesh : EAnimGenOfflineCharacterSourceMode::Blueprint;
				if (SavedMode == RememberedSourceMode && (!SavedSettings.PoseGeneratorClass.IsNull() || !SavedSettings.SkeletalMeshPath.IsNull() || !SavedSettings.ActorClassPath.IsNull()))
				{
					InitialCharacterSettings = SavedSettings;
					InitialSettingsFavoriteId = UserState->GetLastCharacterFavoriteId();
				}
			}
			RememberedCharacterSettings = InitialCharacterSettings;
			RememberedFavoriteId = InitialSettingsFavoriteId;
			RememberedCharacterSourceMode = InitialSourceMode;
			{
				TGuardValue<bool> AdvanceGuard(bAdvancingInitialization, true);
				Options.CharacterFavoriteId = InitialSettingsFavoriteId;
				ApplyCharacterSettings(InitialCharacterSettings);
				CharacterSourceMode = InitialSourceMode;
				EnsureBlueprintSourcePicker();
			}
			return;
		}

		const UAnimGenOfflineEditorUserState* LastUserState = GetDefault<UAnimGenOfflineEditorUserState>();
		const FAnimGenOfflineCharacterSettings* LastSettings = LastUserState ? &LastUserState->GetLastCharacterSettings() : nullptr;
		if (LastSettings && (!LastSettings->PoseGeneratorClass.IsNull() || !LastSettings->SkeletalMeshPath.IsNull() || !LastSettings->ActorClassPath.IsNull()))
		{
			const EAnimGenOfflineCharacterSourceMode SavedSourceMode = LastSettings->Source == EAnimGenOfflineCharacterSource::SkeletalMesh ?
				EAnimGenOfflineCharacterSourceMode::SkeletalMesh : EAnimGenOfflineCharacterSourceMode::Blueprint;
			if (SavedSourceMode == RememberedSourceMode)
			{
				Options.CharacterFavoriteId = LastUserState ? LastUserState->GetLastCharacterFavoriteId() : NAME_None;
				ApplyCharacterSettings(*LastSettings);
			}
			else
			{
				ListView->SetSelection(InitialSelection, ESelectInfo::Direct);
			}
		}
		else
		{
			ListView->SetSelection(InitialSelection, ESelectInfo::Direct);
		}
		SetCharacterSourceMode(RememberedSourceMode);
		SelectInitialFavorite(InArgs._InitialFavoriteId);
	}

	bool SAnimGenOfflineAddCharacterDialog::SelectInitialFavorite(FName FavoriteId)
	{
		if (FavoriteId.IsNone())
		{
			return false;
		}
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>* MatchingItem = FavoriteItems.FindByPredicate(
			[FavoriteId](const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item)
			{
				return Item->Favorite.FavoriteId == FavoriteId;
			});
		if (!MatchingItem)
		{
			return false;
		}
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = *MatchingItem;
		if (!Item->bIsComplete)
		{
			bHideIncompleteFavorites = false;
		}
		FavoriteSearchBox->SetText(FText::GetEmpty());
		FilterFavorites(FText::GetEmpty());
		FavoriteTileView->SetSelection(Item);
		FavoriteTileView->RequestScrollIntoView(Item);
		return true;
	}

	bool SAnimGenOfflineAddCharacterDialog::MatchesContext(
		const FTransactionContext& Context, const TArray<TPair<UObject*, FTransactionObjectEvent>>& ObjectContexts) const
	{
		return Context.PrimaryObject && Context.PrimaryObject->IsA<UAnimGenOfflineCharacterFavoriteAsset>();
	}

	void SAnimGenOfflineAddCharacterDialog::PostUndo(bool bSuccess)
	{
		if (bSuccess && !bInitializing && !bClosing && FavoriteTileView.IsValid())
		{
			const FName FavoriteId = SelectedFavorite.IsValid() ? SelectedFavorite->Favorite.FavoriteId : NAME_None;
			LoadFavoriteStore();
			RefreshFavoriteSelection(FavoriteId, false, false);
		}
	}

	void SAnimGenOfflineAddCharacterDialog::PostRedo(bool bSuccess)
	{
		PostUndo(bSuccess);
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeConfigurationPanel()
	{
		return SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeDetailsCategory(LOCTEXT("HeaderText", "Pose Generator"),
						SNew(SBox).MinDesiredHeight(70.0f).MaxDesiredHeight(110.0f)
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::Get().GetBrush("Brushes.Recessed"))
							.Padding(2.0f)
							[
								SAssignNew(ListView, SListView<TSharedPtr<FAnimGenOfflineGeneratorPickerItem>>)
								.ListItemsSource(&Items)
								.SelectionMode(ESelectionMode::Single)
								.ClearSelectionOnClick(false)
								.OnGenerateRow(this, &SAnimGenOfflineAddCharacterDialog::OnGenerateRow)
								.OnSelectionChanged(this, &SAnimGenOfflineAddCharacterDialog::OnSelectionChanged)
								.OnMouseButtonDoubleClick(this, &SAnimGenOfflineAddCharacterDialog::OnItemDoubleClicked)
							]
						])
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 10.0f, 0.0f, 0.0f)
				[
					MakeCharacterSourcePicker()
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)
				[
					MakeDetailsCategory(LOCTEXT("FeaturesHeaderText", "Features"),
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeFeatureCheckBox(LOCTEXT("SplineFeature", "Spline"),
								LOCTEXT("SplineFeatureToolTip", "Adds a spline actor and attaches the character to it."), Options.bCreateSpline)
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeFeatureCheckBox(LOCTEXT("TransformTrackFeature", "Transform Track"),
								LOCTEXT("TransformTrackFeatureToolTip", "Adds a transform track to the character."), Options.bAddTransformTrack)
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeControlRigPicker()
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeDetailsCategory(LOCTEXT("RetargetingSetup", "Retargeting Setup"),
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeRetargeterPicker(LOCTEXT("ForwardRetargeterLabel", "Forward Retargeter"),
								LOCTEXT("ForwardRetargeterToolTip", "Retargets generated animation onto the character. Leave empty to generate automatically."), &FAnimGenOfflineAddCharacterOptions::ForwardRetargeterPath)
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeRetargeterPicker(LOCTEXT("ReverseRetargeterLabel", "Reverse Retargeter"),
								LOCTEXT("ReverseRetargeterToolTip", "Retargets authored constraints onto the generator skeleton. Leave empty to generate automatically."), &FAnimGenOfflineAddCharacterOptions::ReverseRetargeterPath)
						], true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)
				[
					MakeCharacterIssuesPanel()
				]
			];
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeDetailsRow(const FText& Label, const TSharedRef<SWidget>& Value)
	{
		return SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Brushes.Recessed"))
			.Padding(FMargin(8.0f, 5.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(130.0f)
					[
						SNew(STextBlock).Text(Label)
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SSeparator).Orientation(Orient_Vertical)
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					Value
				]
			];
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeDetailsCategory(const FText& Label, const TSharedRef<SWidget>& Content, bool bCollapsed)
	{
		return SNew(SExpandableArea)
			.InitiallyCollapsed(bCollapsed)
			.BorderImage(FAppStyle::GetBrush("Brushes.Header"))
			.HeaderPadding(FMargin(8.0f, 5.0f))
			.Padding(0.0f)
			.HeaderContent()
			[
				SNew(STextBlock).Text(Label).Font(FAppStyle::GetFontStyle("DetailsView.CategoryFontStyle"))
			]
			.BodyContent()
			[
				Content
			];
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeCharacterIssuesPanel()
	{
		const TSharedRef<SWidget> Errors = SNew(SMultiLineEditableTextBox)
			.IsReadOnly(true).AutoWrapText(true)
			.Text(this, &SAnimGenOfflineAddCharacterDialog::GetCharacterValidationError)
			.ForegroundColor(FStyleColors::Error).ReadOnlyForegroundColor(FStyleColors::Error)
			.Visibility_Lambda([this]()
			{
				return GetCharacterValidationError().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
			});
		const TSharedRef<SWidget> Warnings = SNew(SMultiLineEditableTextBox)
			.IsReadOnly(true).AutoWrapText(true)
			.Text(this, &SAnimGenOfflineAddCharacterDialog::GetCharacterWarningText)
			.ForegroundColor(FStyleColors::Warning).ReadOnlyForegroundColor(FStyleColors::Warning)
			.Visibility_Lambda([this]()
			{
				return GetCharacterWarningText().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
			});
		return MakeDetailsCategory(LOCTEXT("CharacterIssues", "Character Validation"),
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
			[
				MakeCharacterValidationChecklist()
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
			[
				SNew(SHorizontalBox)
				.Visibility(this, &SAnimGenOfflineAddCharacterDialog::GetInitializationProgressVisibility)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SSpinningImage).Image(FAppStyle::GetBrush("Icons.Refresh"))
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(this, &SAnimGenOfflineAddCharacterDialog::GetInitializationStageText)
					.AutoWrapText(true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
			[
				SNew(SHorizontalBox)
				.Visibility(this, &SAnimGenOfflineAddCharacterDialog::GetValidationSuccessVisibility)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SImage).Image(FAppStyle::GetBrush("Icons.SuccessWithColor"))
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(LOCTEXT("CharacterReadyToAdd", "Character fully verified"))
					.ColorAndOpacity(FStyleColors::Success)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
			[
				Errors
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
			[
				Warnings
			]);
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeFavoritePanel()
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 14.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("LibraryTitle", "Character Favorites"))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f)
				[
					SNew(SBox).WidthOverride(16.0f).HeightOverride(16.0f)
					.Visibility(this, &SAnimGenOfflineAddCharacterDialog::GetFavoriteProgressVisibility)
					[
						SNew(SSpinningImage)
						.Image(FAppStyle::GetBrush("Icons.Refresh"))
						.ToolTipText(LOCTEXT("LoadingFavoriteThumbnails", "Loading character favorites and thumbnails..."))
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
					{
						return FavoriteLoadError;
					})
				.ColorAndOpacity(FLinearColor(1.0f, 0.25f, 0.2f))
				.AutoWrapText(true)
				.Visibility_Lambda([this]()
					{
						return FavoriteLoadError.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
					})
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[
					SAssignNew(FavoriteSearchBox, SSearchBox)
					.HintText(LOCTEXT("SearchFavorites", "Search characters, generators, meshes or rigs"))
					.OnTextChanged_Lambda([this](const FText& SearchText)
					{
						FilterFavorites(SearchText);
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(6.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SComboButton)
					.ComboButtonStyle(FAppStyle::Get(), "SimpleComboButton")
					.ContentPadding(5.0f)
					.HasDownArrow(false)
					.ToolTipText(LOCTEXT("FavoriteFilterMenu", "Sort character favorites and show or hide incomplete favorites. These choices are remembered for your user."))
					.OnGetMenuContent(this, &SAnimGenOfflineAddCharacterDialog::MakeFavoriteFilterMenu)
					.ButtonContent()
					[
						SNew(SImage).Image(FAppStyle::GetBrush("Icons.Filter"))
					]
				]
			]
			+ SVerticalBox::Slot().FillHeight(1.0f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SAssignNew(FavoriteTileView, STileView<TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>>)
					.ListItemsSource(&FilteredFavoriteItems)
					.ItemWidth(160.0f)
					.ItemHeight(184.0f)
					.ItemAlignment(EListItemAlignment::LeftAligned)
					.SelectionMode(ESelectionMode::Single)
					.ClearSelectionOnClick(true)
					.OnGenerateTile(this, &SAnimGenOfflineAddCharacterDialog::OnGenerateFavoriteTile)
					.OnContextMenuOpening(this, &SAnimGenOfflineAddCharacterDialog::MakeFavoriteContextMenu)
					.OnSelectionChanged(this, &SAnimGenOfflineAddCharacterDialog::SelectFavorite)
					.OnMouseButtonDoubleClick(this, &SAnimGenOfflineAddCharacterDialog::OnFavoriteDoubleClicked)
				]
				+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(20.0f)
				[
					SNew(STextBlock)
					.Justification(ETextJustify::Center)
					.AutoWrapText(true)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Visibility_Lambda([this]()
						{
							return FavoriteStore && FavoriteStore->IsLoaded() && FilteredFavoriteItems.IsEmpty() && FavoriteLoadError.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
						})
					.Text_Lambda([this]()
						{
							return FavoriteItems.IsEmpty()
								? LOCTEXT("NoFavorites", "Create your first character favorite.\nChoose your settings, then click Save Favorite.")
								: LOCTEXT("NoFavoriteMatches", "No matching characters.\nChange the search or enable Show Incomplete Favorites in the Filter menu.");
						})
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.TextStyle(FAppStyle::Get(), "SmallText")
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text_Lambda([this]()
					{
						return FText::Format(LOCTEXT("FavoriteCount", "Showing {0} of {1} favorites"),
							FText::AsNumber(FilteredFavoriteItems.Num()), FText::AsNumber(FavoriteItems.Num()));
					})
			];
	}

	void SAnimGenOfflineAddCharacterDialog::LoadFavoriteStore(TConstArrayView<FSoftObjectPath> DeferredAssets)
	{
		FavoriteStore = MakeShared<FAnimGenOfflineCharacterFavoriteStore>(GetCharacterFavoriteRegistry());
		FavoriteStore->Load(FavoriteLoadError, !bInitializing, DeferredAssets);
	}

	bool SAnimGenOfflineAddCharacterDialog::CanModifyFavorites() const
	{
		return !bInitializing && !bClosing && FavoriteStore.IsValid() && FavoriteStore->IsLoaded();
	}

	bool SAnimGenOfflineAddCharacterDialog::CanSaveNewFavorite() const
	{
		return CanModifyFavorites();
	}

	bool SAnimGenOfflineAddCharacterDialog::HandleFavoriteSaveResult(const FAnimGenOfflineCharacterFavoriteSaveResult& Result)
	{
		if (!Result.Error.IsEmpty())
		{
			FMessageDialog::Open(EAppMsgType::Ok, Result.Error, LOCTEXT("SharedFavoriteErrorTitle", "Character Favorite Configuration"));
		}
		return Result.bSaved;
	}

	void SAnimGenOfflineAddCharacterDialog::BuildFavoriteEnvironment()
	{
		TMap<FSoftClassPath, FSoftObjectPath> GeneratorMeshes;
		GeneratorMeshes.Reserve(Items.Num());
		for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Generator : Items)
		{
			GeneratorMeshes.Add(FSoftClassPath(Generator->GeneratorClass.Get()), Generator->SkeletalMeshPath);
		}
		FavoriteEnvironment = FAnimGenOfflineCharacterFavoriteEnvironment::MakeFromAssetRegistry(
			MoveTemp(GeneratorMeshes), FavoriteStore->GetFavorites().Num());
	}

	void SAnimGenOfflineAddCharacterDialog::BuildFavoriteItems()
	{
		BuildFavoriteEnvironment();
		const TArray<FAnimGenOfflineStoredCharacterFavorite>& Favorites = FavoriteStore->GetFavorites();
		TSet<FName> LocalFavoriteIds;
		FavoriteStore->GetLocalFavoriteIds(LocalFavoriteIds, EStateCacheUsage::Use);
		CancelFavoriteThumbnails();
		FavoriteItems.Reset(Favorites.Num());
		for (const FAnimGenOfflineStoredCharacterFavorite& Entry : Favorites)
		{
			const FAnimGenOfflineCharacterFavorite& Favorite = Entry.Favorite;
			TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = MakeShared<FAnimGenOfflineCharacterFavoriteItem>();
			Item->Favorite = Favorite;
			Item->IncompleteReason = FavoriteEnvironment->GetIncompleteReason(Favorite.Settings);
			Item->bIsComplete = Item->IncompleteReason.IsEmpty();
			Item->bIsLocalOnly = LocalFavoriteIds.Contains(Favorite.FavoriteId);
			Item->ThumbnailMeshPath = Favorite.Settings.SkeletalMeshPath;
			Item->ThumbnailAssetPath = Entry.DefaultThumbnailAssetPath;
			Item->FavoriteAssetPath = Entry.Asset.ToSoftObjectPath();
			Item->bIsPluginDefault = Entry.bIsPluginDefault;
			Item->bUseCachedThumbnailsOnly = Entry.bHasRegistryMetadata;
			Item->GeneratorDisplayName = Favorite.Settings.PoseGeneratorClass.IsNull()
				? LOCTEXT("NoPoseGenerator", "No Pose Generator").ToString()
				: Favorite.Settings.PoseGeneratorClass.GetAssetName();
			for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& GeneratorItem : Items)
			{
				if (FSoftClassPath(GeneratorItem->GeneratorClass.Get()) == Favorite.Settings.PoseGeneratorClass)
				{
					Item->GeneratorDisplayName = GeneratorItem->DisplayName;
					if (Item->ThumbnailMeshPath.IsNull())
					{
						Item->ThumbnailMeshPath = GeneratorItem->SkeletalMeshPath;
					}
					break;
				}
			}
			if (!bAsyncInitialization && !Entry.Asset.IsNull() && Entry.bHasRegistryMetadata)
			{
				IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
				const FAssetData FavoriteData = AssetRegistry.GetAssetByObjectPath(Entry.Asset.ToSoftObjectPath());
				FObjectThumbnail Thumbnail;
				if (FavoriteData.IsValid() && ThumbnailTools::AssetHasCustomThumbnail(FavoriteData.GetFullName(), Thumbnail))
				{
					CreateCapturedThumbnailBrush(*Item, Thumbnail);
				}
			}
			if (!bAsyncInitialization && !Entry.bIsPluginDefault)
			{
				if (UAnimGenOfflineCharacterFavoriteAsset* FavoriteAsset = Entry.Asset.Get())
				{
					FObjectThumbnail ExistingThumbnail;
					const FAssetData FavoriteAssetData(FavoriteAsset);
					if (ThumbnailTools::AssetHasCustomThumbnail(FavoriteAssetData.GetFullName(), ExistingThumbnail))
					{
						CreateCapturedThumbnailBrush(*Item, ExistingThumbnail);
					}
				}
			}
			Item->SearchText = Favorite.Name + TEXT("\n") + Item->GeneratorDisplayName + TEXT("\n") +
				Favorite.Settings.PoseGeneratorClass.ToString() + TEXT("\n") +
				Item->ThumbnailMeshPath.ToString() + TEXT("\n") +
				(Favorite.Settings.ControlRigAssetPath.IsNull() ? TEXT("FK Control Rig") : Favorite.Settings.ControlRigAssetPath.ToString()) + TEXT("\n") +
				Favorite.Settings.ForwardRetargeterPath.ToString() + TEXT("\n") +
				Favorite.Settings.ReverseRetargeterPath.ToString();
			FavoriteItems.Add(MoveTemp(Item));
		}
		SortFavorites();
		FilterFavorites(FavoriteSearchBox.IsValid() ? FavoriteSearchBox->GetText() : FText::GetEmpty());
	}

	void SAnimGenOfflineAddCharacterDialog::OnAssetAvailabilityChanged(const FAssetData& AssetData)
	{
		if (bInitializing || bClosing)
		{
			return;
		}
		// An import raises one event per asset, and a rebuild would rescan and rebuild every card each time.
		if (FavoriteRefreshTimer.IsValid())
		{
			return;
		}

		const FSoftObjectPath AssetPath = AssetData.GetSoftObjectPath();
		const bool bAffectsOptions = AssetPath == Options.SkeletalMeshPath ||
			AssetPath == Options.ControlRigAssetPath || AssetPath == ResolvedControlRigAssetPath ||
			IsControlRigAsset(AssetData) ||
			AssetPath == Options.ForwardRetargeterPath ||
			AssetPath == Options.ReverseRetargeterPath;
		const bool bAffectsFavorite = FavoriteItems.ContainsByPredicate([&AssetPath](const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item)
			{
				return Item.IsValid() &&
					(AssetPath == Item->ThumbnailMeshPath ||
						AssetPath == Item->Favorite.Settings.ControlRigAssetPath ||
						AssetPath == Item->Favorite.Settings.ForwardRetargeterPath ||
						AssetPath == Item->Favorite.Settings.ReverseRetargeterPath);
			});
		if (!bAffectsOptions && !bAffectsFavorite)
		{
			return;
		}

		FavoriteRefreshTimer = RegisterActiveTimer(
			0.0f, FWidgetActiveTimerDelegate::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::RefreshFavoritesOnTick));
	}

	EActiveTimerReturnType SAnimGenOfflineAddCharacterDialog::RefreshFavoritesOnTick(double CurrentTime, float DeltaTime)
	{
		FavoriteRefreshTimer.Reset();
		const FName SelectedFavoriteId = SelectedFavorite.IsValid() ? SelectedFavorite->Favorite.FavoriteId : NAME_None;
		RefreshFavoriteSelection(SelectedFavoriteId, false, false);
		RefreshCharacterRigSelection();
		return EActiveTimerReturnType::Stop;
	}

	UTexture2D* SAnimGenOfflineAddCharacterDialog::CreateCapturedThumbnailBrush(
		FAnimGenOfflineCharacterFavoriteItem& Item,
		const FObjectThumbnail& Thumbnail)
	{
		const int32 ThumbnailWidth = Thumbnail.GetImageWidth();
		const int32 ThumbnailHeight = Thumbnail.GetImageHeight();
		const TArray<uint8>& ImageData = Thumbnail.GetUncompressedImageData();
		if (ThumbnailWidth <= 0 || ThumbnailHeight <= 0 ||
			ImageData.Num() != static_cast<int64>(ThumbnailWidth) * ThumbnailHeight * sizeof(FColor))
		{
			return nullptr;
		}

		UTexture2D* ThumbnailTexture = UTexture2D::CreateTransient(
			ThumbnailWidth, ThumbnailHeight, PF_B8G8R8A8);
		if (!ThumbnailTexture)
		{
			return nullptr;
		}
		FTexturePlatformData* PlatformData = ThumbnailTexture->GetPlatformData();
		if (!PlatformData || !PlatformData->Mips.IsValidIndex(0))
		{
			return nullptr;
		}

		Item.CapturedThumbnailTexture.Reset(ThumbnailTexture);
		ThumbnailTexture->SRGB = true;
		ThumbnailTexture->NeverStream = true;
		FTexture2DMipMap& Mip = PlatformData->Mips[0];
		if (void* TextureData = Mip.BulkData.Lock(LOCK_READ_WRITE))
		{
			FMemory::Memcpy(TextureData, ImageData.GetData(), ImageData.Num());
		}
		Mip.BulkData.Unlock();
		ThumbnailTexture->UpdateResource();
		Item.CapturedThumbnailBrush = MakeShared<FSlateBrush>();
		Item.CapturedThumbnailBrush->SetResourceObject(ThumbnailTexture);
		Item.CapturedThumbnailBrush->ImageSize = FVector2f(static_cast<float>(ThumbnailWidth), static_cast<float>(ThumbnailHeight));
		return ThumbnailTexture;
	}

	bool SAnimGenOfflineAddCharacterDialog::CreateThumbnailBrushFromAsset(
		FAnimGenOfflineCharacterFavoriteItem& Item,
		const FSoftObjectPath& AssetPath,
		bool bLoadTexture)
	{
		if (AssetPath.IsNull())
		{
			return false;
		}

		const FAssetRegistryModule& AssetRegistryModule =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		const FAssetData AssetData = AssetRegistryModule.Get().GetAssetByObjectPath(AssetPath);
		if (!AssetData.IsValid())
		{
			return false;
		}

		// Only a texture is worth loading here. Every other asset can serve its thumbnail straight off disk.
		if (AssetData.IsInstanceOf(UTexture2D::StaticClass()))
		{
			if (UTexture2D* ThumbnailTexture = Cast<UTexture2D>(bLoadTexture ? AssetData.GetAsset() : AssetPath.ResolveObject()))
			{
				Item.CapturedThumbnailTexture.Reset(ThumbnailTexture);
				if (!Item.CapturedThumbnailBrush.IsValid())
				{
					Item.CapturedThumbnailBrush = MakeShared<FSlateBrush>();
				}
				Item.CapturedThumbnailBrush->SetResourceObject(ThumbnailTexture);
				Item.CapturedThumbnailBrush->ImageSize = FVector2D(
					ThumbnailTexture->GetSizeX(), ThumbnailTexture->GetSizeY());
				return true;
			}
		}

		FObjectThumbnail AssetThumbnail;
		if (ThumbnailTools::AssetHasCustomThumbnail(AssetData.GetFullName(), AssetThumbnail))
		{
			CreateCapturedThumbnailBrush(Item, AssetThumbnail);
		}
		return Item.CapturedThumbnailBrush.IsValid();
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeFavoriteFilterMenu()
	{
		FMenuBuilder MenuBuilder(true, nullptr);
		MenuBuilder.AddSubMenu(
			LOCTEXT("SortFavoritesBy", "Sort By"),
			LOCTEXT("SortFavoritesByTooltip", "Choose how character favorites are ordered."),
			FNewMenuDelegate::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::PopulateFavoriteSortMenu));
		MenuBuilder.AddMenuSeparator();
		MenuBuilder.AddMenuEntry(
			LOCTEXT("ShowIncompleteFavorites", "Show Incomplete Favorites"),
			LOCTEXT("ShowIncompleteFavoritesTooltip",
				"Show favorites with missing pose generators, skeletal meshes, Control Rig assets, or retargeters so their settings can be repaired."),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::ToggleIncompleteFavorites),
				FCanExecuteAction(),
				FIsActionChecked::CreateSPLambda(this, [this]()
					{
						return !bHideIncompleteFavorites;
					})),
			NAME_None,
			EUserInterfaceActionType::ToggleButton);
		return MenuBuilder.MakeWidget();
	}

	void SAnimGenOfflineAddCharacterDialog::PopulateFavoriteSortMenu(FMenuBuilder& MenuBuilder)
	{
		const auto AddSortOption = [this, &MenuBuilder](EAnimGenOfflineCharacterFavoriteSortMode SortMode, const FText& Label, const FText& ToolTip)
			{
				MenuBuilder.AddMenuEntry(
					Label,
					ToolTip,
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::SetFavoriteSortMode, SortMode),
						FCanExecuteAction(),
						FIsActionChecked::CreateSPLambda(this, [this, SortMode]()
							{
								return FavoriteSortMode == SortMode;
							})),
					NAME_None,
					EUserInterfaceActionType::RadioButton);
			};
		AddSortOption(EAnimGenOfflineCharacterFavoriteSortMode::Name,
			LOCTEXT("SortFavoritesByName", "Name"),
			LOCTEXT("SortFavoritesByNameTooltip", "Sort alphabetically by favorite name."));
		AddSortOption(EAnimGenOfflineCharacterFavoriteSortMode::PoseGenerator,
			LOCTEXT("SortFavoritesByGenerator", "Pose Generator"),
			LOCTEXT("SortFavoritesByGeneratorTooltip", "Sort alphabetically by pose generator, then favorite name."));
		AddSortOption(EAnimGenOfflineCharacterFavoriteSortMode::MostRecentlyUsed,
			LOCTEXT("SortFavoritesByRecentUse", "Most Recently Used"),
			LOCTEXT("SortFavoritesByRecentUseTooltip", "Show favorites used to successfully add a character most recently first, then unused favorites by name."));
	}

	void SAnimGenOfflineAddCharacterDialog::SetFavoriteSortMode(EAnimGenOfflineCharacterFavoriteSortMode SortMode)
	{
		if (!CanModifyFavorites())
		{
			return;
		}
		FavoriteSortMode = SortMode;
		if (UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>())
		{
			UserState->SetCharacterFavoriteSortMode(SortMode);
			UserState->SaveConfig();
		}
		SortFavorites();
		FilterFavorites(FavoriteSearchBox->GetText());
	}

	void SAnimGenOfflineAddCharacterDialog::SortFavorites()
	{
		TMap<FName, int32> RecentUseIndices;
		if (FavoriteSortMode == EAnimGenOfflineCharacterFavoriteSortMode::MostRecentlyUsed)
		{
			const TArray<FAnimGenOfflineCharacterFavoriteUsage>& RecentFavorites = FavoriteUsageStore->GetEntries();
			RecentUseIndices.Reserve(RecentFavorites.Num());
			for (int32 FavoriteIndex = 0; FavoriteIndex < RecentFavorites.Num(); ++FavoriteIndex)
			{
				RecentUseIndices.Add(RecentFavorites[FavoriteIndex].FavoriteId, FavoriteIndex);
			}
		}
		FavoriteItems.Sort([this, &RecentUseIndices](const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& First, const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Second)
			{
				if (FavoriteSortMode == EAnimGenOfflineCharacterFavoriteSortMode::PoseGenerator)
				{
					const int32 GeneratorComparison = First->GeneratorDisplayName.Compare(Second->GeneratorDisplayName, ESearchCase::IgnoreCase);
					if (GeneratorComparison != 0)
					{
						return GeneratorComparison < 0;
					}
				}
				else if (FavoriteSortMode == EAnimGenOfflineCharacterFavoriteSortMode::MostRecentlyUsed)
				{
					const int32* FirstRecentIndex = RecentUseIndices.Find(First->Favorite.FavoriteId);
					const int32* SecondRecentIndex = RecentUseIndices.Find(Second->Favorite.FavoriteId);
					const int32 FirstIndex = FirstRecentIndex ? *FirstRecentIndex : MAX_int32;
					const int32 SecondIndex = SecondRecentIndex ? *SecondRecentIndex : MAX_int32;
					if (FirstIndex != SecondIndex)
					{
						return FirstIndex < SecondIndex;
					}
				}
				const int32 NameComparison = First->Favorite.Name.Compare(Second->Favorite.Name, ESearchCase::IgnoreCase);
				return NameComparison != 0 ? NameComparison < 0 : First->Favorite.FavoriteId.LexicalLess(Second->Favorite.FavoriteId);
			});
	}

	void SAnimGenOfflineAddCharacterDialog::ToggleIncompleteFavorites()
	{
		if (!CanModifyFavorites())
		{
			return;
		}
		bHideIncompleteFavorites = !bHideIncompleteFavorites;
		if (UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>())
		{
			UserState->SetHideIncompleteCharacterFavorites(bHideIncompleteFavorites);
			UserState->SaveConfig();
		}
		FilterFavorites(FavoriteSearchBox->GetText());
	}

	void SAnimGenOfflineAddCharacterDialog::FilterFavorites(const FText& SearchText)
	{
		const FString Filter = SearchText.ToString().TrimStartAndEnd();
		FilteredFavoriteItems.Reset(FavoriteItems.Num());
		for (const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item : FavoriteItems)
		{
			if ((!bHideIncompleteFavorites || Item->bIsComplete) &&
				(Filter.IsEmpty() || Item->SearchText.Contains(Filter, ESearchCase::IgnoreCase)))
			{
				FilteredFavoriteItems.Add(Item);
			}
		}
		if (bAsyncInitialization)
		{
			PendingThumbnailItems.Reset();
			const int32 NumPreloadItems = FMath::Min(12, FilteredFavoriteItems.Num());
			for (int32 ItemIndex = 0; ItemIndex < NumPreloadItems; ++ItemIndex)
			{
				QueueFavoriteThumbnail(FilteredFavoriteItems[ItemIndex]);
			}
		}
		if (FavoriteTileView.IsValid())
		{
			if (!bInitializing && SelectedFavorite.IsValid() && !FilteredFavoriteItems.Contains(SelectedFavorite))
			{
				SelectedFavorite.Reset();
				FavoriteTileView->ClearSelection();
			}
			FavoriteTileView->RequestListRefresh();
		}
	}

	TSharedRef<ITableRow> SAnimGenOfflineAddCharacterDialog::OnGenerateFavoriteTile(
		TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item,
		const TSharedRef<STableViewBase>& OwnerTable)
	{
		if (!Item)
		{
			return SNew(STableRow<TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>>, OwnerTable);
		}
		if (bAsyncInitialization)
		{
			QueueFavoriteThumbnail(Item);
		}
		else if (!Item->CapturedThumbnailBrush.IsValid() && !Item->bUseCachedThumbnailsOnly)
		{
			if (!Item->ThumbnailAssetPath.IsNull())
			{
				CreateThumbnailBrushFromAsset(*Item, Item->ThumbnailAssetPath);
			}
			if (!Item->CapturedThumbnailBrush.IsValid() &&
				Item->ThumbnailMeshPath != Item->ThumbnailAssetPath)
			{
				CreateThumbnailBrushFromAsset(*Item, Item->ThumbnailMeshPath);
			}
		}
		static const FSlateRoundedBoxBrush CardBrush(FLinearColor::White, 8.0f);
		static const FSlateRoundedBoxBrush SelectedOutlineBrush(FLinearColor::Transparent, 8.0f, FLinearColor(0.08f, 0.8f, 0.3f), 3.0f);
		static const FSlateRoundedBoxBrush UnselectedOutlineBrush(FLinearColor::Transparent, 8.0f, FLinearColor(0.12f, 0.12f, 0.12f), 3.0f);
		const TSharedRef<SWidget> ThumbnailPlaceholder = StaticCastSharedRef<SWidget>(
				SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.055f, 0.055f, 0.055f))
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					.Padding(12.0f)
					[
						SNew(STextBlock)
							.Text(FText::FromString(Item->Favorite.Name))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
							.ColorAndOpacity(FLinearColor(0.28f, 0.28f, 0.28f))
							.Justification(ETextJustify::Center)
							.AutoWrapText(true)
					]);

		const TSharedRef<SWidget> ThumbnailWidget = SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SImage)
				.Image_Lambda([Item]()
				{
					return Item->CapturedThumbnailBrush.Get();
				})
			]
			+ SOverlay::Slot()
			[
				SNew(SBox)
				.Visibility_Lambda([Item]()
				{
					return Item->CapturedThumbnailBrush ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
				})
				[
					ThumbnailPlaceholder
				]
			];

		return SNew(STableRow<TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>>, OwnerTable)
			.ShowSelection(false)
			.Padding(4.0f)
			.ToolTipText_Lambda([Item]()
				{
					if (Item->ToolTipText.IsEmpty())
					{
						Item->ToolTipText = MakeFavoriteToolTipText(*Item);
					}
					return Item->ToolTipText;
				})
			[
				SNew(SOverlay)
				.Visibility(EVisibility::HitTestInvisible)
				+ SOverlay::Slot()
				[
					SNew(SBorder)
					.BorderImage(&CardBrush)
					.BorderBackgroundColor(FLinearColor(0.12f, 0.12f, 0.12f))
					.Padding(3.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().FillHeight(1.0f)
						[
							SNew(SOverlay)
							+ SOverlay::Slot()
							[
								ThumbnailWidget
							]
							+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(5.0f)
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot().AutoHeight()
								[
									SNew(SBorder)
									.BorderImage(&CardBrush)
									.BorderBackgroundColor(FLinearColor(0.18f, 0.07f, 0.015f, 0.95f))
									.Padding(FMargin(5.0f, 3.0f))
									.Visibility(Item->bIsComplete ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
										[
											SNew(SBox).WidthOverride(12.0f).HeightOverride(12.0f)
											[
												SNew(SImage).Image(FAppStyle::GetBrush("Icons.WarningWithColor"))
											]
										]
										+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
										[
											SNew(STextBlock)
											.Text(LOCTEXT("IncompleteBadge", "INCOMPLETE"))
											.Font(FCoreStyle::GetDefaultFontStyle("Bold", 7))
											.ColorAndOpacity(FLinearColor(1.0f, 0.75f, 0.25f))
										]
									]
								]
								+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.0f, 4.0f, 0.0f, 0.0f)
								[
									SNew(SBorder)
									.BorderImage(&CardBrush)
									.BorderBackgroundColor(FLinearColor(0.02f, 0.12f, 0.24f, 0.95f))
									.Padding(FMargin(6.0f, 3.0f))
									.Visibility_Lambda([this, Item]()
										{
											return Item->bIsLocalOnly && FavoriteStore->IsSourceControlAvailable()
												? EVisibility::HitTestInvisible
												: EVisibility::Collapsed;
										})
									[
										SNew(STextBlock)
										.Text(LOCTEXT("LocalBadge", "LOCAL"))
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 7))
										.ColorAndOpacity(FLinearColor(0.45f, 0.75f, 1.0f))
									]
								]
							]
							+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(5.0f)
							[
								SNew(SBorder)
								.BorderImage(&CardBrush)
								.BorderBackgroundColor(FLinearColor(0.025f, 0.025f, 0.025f, 0.9f))
								.Padding(FMargin(6.0f, 3.0f))
								.Visibility(Item->bIsPluginDefault ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
								[
									SNew(STextBlock)
									.Text(LOCTEXT("DefaultBadge", "DEFAULT"))
									.Font(FCoreStyle::GetDefaultFontStyle("Bold", 7))
									.ColorAndOpacity(FLinearColor(0.75f, 0.85f, 0.78f))
								]
							]
							+ SOverlay::Slot().VAlign(VAlign_Bottom)
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
								.BorderBackgroundColor(FLinearColor(0.015f, 0.015f, 0.015f, 0.88f))
								.Padding(FMargin(8.0f, 7.0f))
								[
									SNew(STextBlock)
									.Text(FText::FromString(Item->Favorite.Name))
									.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
									.ColorAndOpacity(FLinearColor::White)
									.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
								]
							]
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
							.BorderBackgroundColor(FLinearColor(0.035f, 0.035f, 0.035f))
							.Padding(FMargin(8.0f, 5.0f))
							[
								SNew(STextBlock)
								.Text(FText::FromString(Item->GeneratorDisplayName))
								.TextStyle(FAppStyle::Get(), "SmallText")
								.ColorAndOpacity(FSlateColor::UseSubduedForeground())
								.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
							]
						]
					]
				]
				+ SOverlay::Slot()
				[
					SNew(SImage)
					.Visibility(EVisibility::HitTestInvisible)
					.Image_Lambda([this, Item]() -> const FSlateBrush*
						{
							return SelectedFavorite == Item ? &SelectedOutlineBrush : &UnselectedOutlineBrush;
						})
				]
			];
	}

	void SAnimGenOfflineAddCharacterDialog::SelectFavorite(TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item, ESelectInfo::Type SelectInfo)
	{
		if (bClosing || bApplyingCharacterSettings)
		{
			return;
		}
		if (!Item.IsValid())
		{
			SelectedFavorite.Reset();
			Options.CharacterFavoriteId = NAME_None;
			return;
		}
		if (SelectedFavorite == Item)
		{
			return;
		}
		SelectedFavorite = Item;
		Options.CharacterFavoriteId = Item->Favorite.FavoriteId;
		if (bAsyncInitialization)
		{
			RestartCharacterInitialization(Item->Favorite.Settings, Item->Favorite.FavoriteId);
			return;
		}
		ApplyCharacterSettings(Item->Favorite.Settings);
	}

	void SAnimGenOfflineAddCharacterDialog::OnFavoriteDoubleClicked(TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item)
	{
		if (!Item.IsValid() || bClosing || bAddingCharacter || bConfirmed)
		{
			return;
		}
		FavoriteTileView->SetSelection(Item, ESelectInfo::OnMouseClick);
		OnOkClicked();
	}

	TSharedPtr<FAnimGenOfflineGeneratorPickerItem> SAnimGenOfflineAddCharacterDialog::NormalizePoseGeneratorSettings(FAnimGenOfflineCharacterSettings& Settings) const
	{
		TSharedPtr<FAnimGenOfflineGeneratorPickerItem> GeneratorSelection;
		for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& GeneratorItem : Items)
		{
			if (!GeneratorItem.IsValid() || !GeneratorItem->GeneratorClass.IsValid())
			{
				continue;
			}
			if (FSoftClassPath(GeneratorItem->GeneratorClass.Get()) == Settings.PoseGeneratorClass)
			{
				GeneratorSelection = GeneratorItem;
				break;
			}
			if (!GeneratorSelection.IsValid() || GeneratorItem->Priority > GeneratorSelection->Priority)
			{
				GeneratorSelection = GeneratorItem;
			}
		}
		if (!GeneratorSelection)
		{
			return nullptr;
		}
		const FSoftClassPath SelectedGeneratorPath(GeneratorSelection->GeneratorClass.Get());
		if (Settings.PoseGeneratorClass != SelectedGeneratorPath)
		{
			Settings.ForwardRetargeterPath.Reset();
			Settings.ReverseRetargeterPath.Reset();
		}
		Settings.PoseGeneratorClass = SelectedGeneratorPath;
		return GeneratorSelection;
	}

	void SAnimGenOfflineAddCharacterDialog::ApplyCharacterSettings(const FAnimGenOfflineCharacterSettings& SavedSettings)
	{
		FAnimGenOfflineCharacterSettings Settings = SavedSettings;
		{
			TGuardValue<bool> ApplyingGuard(bApplyingCharacterSettings, true);
			const TSharedPtr<FAnimGenOfflineGeneratorPickerItem> GeneratorSelection = NormalizePoseGeneratorSettings(Settings);
			SelectedClass.Reset();
			ListView->ClearSelection();
			if (GeneratorSelection.IsValid())
			{
				ListView->SetSelection(GeneratorSelection, ESelectInfo::Direct);
				ListView->RequestScrollIntoView(GeneratorSelection);
			}
			Options.Source = Settings.Source;
			Options.ActorClassPath = Settings.ActorClassPath;
			Options.MainMesh = Settings.MainMesh;
			Options.RigSelection = Settings.RigSelection;
			Options.SkeletalMeshPath = Settings.SkeletalMeshPath;
			Options.ControlRigAssetPath = Settings.ControlRigAssetPath;
			Options.ForwardRetargeterPath = Settings.ForwardRetargeterPath;
			Options.ReverseRetargeterPath = Settings.ReverseRetargeterPath;
			Options.bCreateSpline = Settings.bCreateSpline;
			Options.bAddTransformTrack = Settings.bAddTransformTrack;
			Options.bSetupLayeredControlRig = Settings.bSetupLayeredControlRig;
			ConfiguredGeneratorClass = Settings.PoseGeneratorClass;
			SynchronizeCharacterSourceMode();
		}
		if (!bAsyncInitialization)
		{
			PrepareCharacterSource();
		}
	}

	FAnimGenOfflineCharacterSettings SAnimGenOfflineAddCharacterDialog::CaptureCharacterSettings() const
	{
		FAnimGenOfflineCharacterSettings Settings;
		Settings.Source = Options.Source;
		Settings.ActorClassPath = Options.ActorClassPath;
		Settings.MainMesh = Options.MainMesh;
		Settings.RigSelection = Options.RigSelection;
		Settings.PoseGeneratorClass = ConfiguredGeneratorClass;
		Settings.SkeletalMeshPath = Options.SkeletalMeshPath;
		Settings.ControlRigAssetPath = Options.ControlRigAssetPath;
		Settings.ForwardRetargeterPath = Options.ForwardRetargeterPath;
		Settings.ReverseRetargeterPath = Options.ReverseRetargeterPath;
		Settings.bCreateSpline = Options.bCreateSpline;
		Settings.bAddTransformTrack = Options.bAddTransformTrack;
		Settings.bSetupLayeredControlRig = Options.bSetupLayeredControlRig;
		return Settings;
	}

	TOptional<FString> SAnimGenOfflineAddCharacterDialog::ShowFavoriteNameDialog(
		const FText& DialogTitle,
		const FString& InitialName,
		bool bOfferAddToSourceControl,
		bool& bOutAddToSourceControl,
		FName FavoriteIdToIgnore)
	{
		bool bNameConfirmed = false;
		bOutAddToSourceControl = bOfferAddToSourceControl;
		const TSharedRef<SWindow> NameWindow = SNew(SWindow)
			.Title(DialogTitle)
			.ClientSize(FVector2D(420.0f, bOfferAddToSourceControl ? 205.0f : 175.0f))
			.SizingRule(ESizingRule::FixedSize)
			.SupportsMaximize(false)
			.SupportsMinimize(false);
		const TWeakPtr<SWindow> WeakNameWindow = NameWindow;
		const TSharedRef<SEditableTextBox> NameEntry = SNew(SEditableTextBox)
			.HintText(LOCTEXT("FavoriteNameHint", "Give your character a name"))
			.Text(FText::FromString(InitialName))
			.SelectAllTextWhenFocused(true)
			.OnKeyDownHandler_Lambda([WeakNameWindow](const FGeometry& Geometry, const FKeyEvent& KeyEvent)
				{
					if (KeyEvent.GetKey() == EKeys::Escape)
					{
						if (const TSharedPtr<SWindow> Window = WeakNameWindow.Pin())
						{
							Window->RequestDestroyWindow();
						}
						return FReply::Handled();
					}
					return FReply::Unhandled();
				})
			.OnTextCommitted_Lambda([this, WeakNameWindow, &bNameConfirmed, FavoriteIdToIgnore](
				const FText& Name,
				ETextCommit::Type CommitType)
				{
					if (CommitType == ETextCommit::OnEnter &&
						FavoriteStore->IsFavoriteNameAvailable(Name.ToString(), FavoriteIdToIgnore))
					{
						if (const TSharedPtr<SWindow> Window = WeakNameWindow.Pin())
						{
							bNameConfirmed = true;
							Window->RequestDestroyWindow();
						}
					}
				});
		NameWindow->SetContent(
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
			.Padding(20.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("FavoriteNameLabel", "Character name"))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					NameEntry
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("DuplicateFavoriteNameError", "A character favorite with this name already exists."))
					.ColorAndOpacity(FStyleColors::Error)
					.Visibility_Lambda([this, NameEntry, FavoriteIdToIgnore]()
						{
							const FString Name = NameEntry->GetText().ToString().TrimStartAndEnd();
							return !Name.IsEmpty() && !FavoriteStore->IsFavoriteNameAvailable(Name, FavoriteIdToIgnore)
								? EVisibility::HitTestInvisible
								: EVisibility::Collapsed;
						})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)
				[
					SNew(SCheckBox)
					.Visibility(bOfferAddToSourceControl ? EVisibility::Visible : EVisibility::Collapsed)
					.IsChecked(ECheckBoxState::Checked)
					.OnCheckStateChanged_Lambda([&bOutAddToSourceControl](ECheckBoxState CheckState)
						{
							bOutAddToSourceControl = CheckState == ECheckBoxState::Checked;
						})
					[
						SNew(STextBlock)
						.Text(LOCTEXT("AddFavoriteToSourceControl", "Add to source control"))
					]
				]
				+ SVerticalBox::Slot().FillHeight(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Bottom)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 8.0f, 0.0f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
						.ContentPadding(FMargin(18.0f, 5.0f))
						.Text(LOCTEXT("ConfirmFavoriteName", "Save"))
						.IsEnabled_Lambda([this, NameEntry, FavoriteIdToIgnore]()
							{
								return FavoriteStore->IsFavoriteNameAvailable(
									NameEntry->GetText().ToString(), FavoriteIdToIgnore);
							})
						.OnClicked_Lambda([WeakNameWindow, &bNameConfirmed]()
							{
								if (const TSharedPtr<SWindow> Window = WeakNameWindow.Pin())
								{
									bNameConfirmed = true;
									Window->RequestDestroyWindow();
								}
								return FReply::Handled();
							})
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton)
						.ContentPadding(FMargin(18.0f, 5.0f))
						.Text(LOCTEXT("CancelButtonText", "Cancel"))
						.OnClicked_Lambda([WeakNameWindow]()
							{
								if (const TSharedPtr<SWindow> Window = WeakNameWindow.Pin())
								{
									Window->RequestDestroyWindow();
								}
								return FReply::Handled();
							})
					]
				]
			]);
		NameWindow->SetWidgetToFocusOnActivate(NameEntry);
		FSlateApplication::Get().AddModalWindow(NameWindow, SharedThis(this));
		if (!bNameConfirmed)
		{
			return {};
		}
		return NameEntry->GetText().ToString().TrimStartAndEnd();
	}

	bool SAnimGenOfflineAddCharacterDialog::CanUpdateFavorite() const
	{
		return CanModifyFavorites() && SelectedFavorite.IsValid() && CaptureCharacterSettings() != SelectedFavorite->Favorite.Settings;
	}

	FReply SAnimGenOfflineAddCharacterDialog::OnUpdateFavoriteClicked()
	{
		if (!CanUpdateFavorite())
		{
			return FReply::Handled();
		}
		FAnimGenOfflineCharacterFavorite Favorite = SelectedFavorite->Favorite;
		Favorite.Settings = CaptureCharacterSettings();
		const FAnimGenOfflineCharacterFavoriteSaveResult Result = FavoriteStore->SaveFavorite(Favorite);
		if (HandleFavoriteSaveResult(Result))
		{
			SynchronizeSavedFavoriteSettings(Favorite.FavoriteId);
			RefreshFavoriteSelection(Favorite.FavoriteId, false);
		}
		return FReply::Handled();
	}

	FReply SAnimGenOfflineAddCharacterDialog::OnSaveFavoriteClicked()
	{
		if (CanSaveNewFavorite())
		{
			SaveNewFavorite(CaptureCharacterSettings(), FString(), LOCTEXT("NameFavoriteTitle", "Save Character Favorite"));
		}
		return FReply::Handled();
	}

	void SAnimGenOfflineAddCharacterDialog::SaveNewFavorite(
		const FAnimGenOfflineCharacterSettings& Settings,
		const FString& InitialName,
		const FText& DialogTitle,
		FName ThumbnailSourceFavoriteId)
	{
		if (!CanModifyFavorites())
		{
			return;
		}
		bool bAddToSourceControl = false;
		const TOptional<FString> Name = ShowFavoriteNameDialog(
			DialogTitle,
			InitialName,
			FavoriteStore->IsSourceControlAvailable(),
			bAddToSourceControl);
		if (!Name.IsSet())
		{
			return;
		}
		FAnimGenOfflineCharacterFavorite Favorite;
		Favorite.FavoriteId = FName(*FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
		Favorite.Name = Name.GetValue();
		Favorite.Settings = Settings;
		const FAnimGenOfflineCharacterFavoriteSaveResult Result = !ThumbnailSourceFavoriteId.IsNone()
			? FavoriteStore->DuplicateFavorite(ThumbnailSourceFavoriteId, Favorite, bAddToSourceControl)
			: FavoriteStore->SaveFavorite(Favorite, bAddToSourceControl);
		if (HandleFavoriteSaveResult(Result))
		{
			RefreshFavoriteSelection(Favorite.FavoriteId, true);
		}
	}

	void SAnimGenOfflineAddCharacterDialog::RestoreFavoriteTileSelection(const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& PreviousSelection)
	{
		if (!PreviousSelection || !FavoriteTileView || FavoriteItems.Contains(PreviousSelection))
		{
			return;
		}
		const FName FavoriteId = PreviousSelection->Favorite.FavoriteId;
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>* FoundItem = FavoriteItems.FindByPredicate(
			[FavoriteId](const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Candidate)
			{
				return Candidate && Candidate->Favorite.FavoriteId == FavoriteId;
			});
		const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = FoundItem ? *FoundItem : nullptr;
		if (!Item)
		{
			SelectedFavorite.Reset();
			FavoriteTileView->ClearSelection();
			Options.CharacterFavoriteId = NAME_None;
			return;
		}
		FavoriteTileView->RequestScrollIntoView(Item);
		// Without a pending user request the initial favorite of a reopen decides the character, so only the highlight moves.
		if (bUserRequestedInitialization && !(Item->Favorite.Settings == PreviousSelection->Favorite.Settings))
		{
			// A project override replaced the card the user clicked, so select it normally to prepare the settings it shows.
			SelectedFavorite.Reset();
			FavoriteTileView->SetSelection(Item);
			return;
		}
		TGuardValue<bool> ApplyingGuard(bApplyingCharacterSettings, true);
		SelectedFavorite = Item;
		FavoriteTileView->SetSelection(Item);
	}

	void SAnimGenOfflineAddCharacterDialog::RefreshFavoriteSelection(FName FavoriteId, bool bApplySettings, bool bClearSearch)
	{
		if (bClearSearch)
		{
			FavoriteSearchBox->SetText(FText::GetEmpty());
		}
		BuildFavoriteItems();
		SelectedFavorite.Reset();
		FavoriteTileView->ClearSelection();
		for (const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item : FavoriteItems)
		{
			if (Item->Favorite.FavoriteId == FavoriteId)
			{
				if (!bApplySettings)
				{
					SelectedFavorite = Item;
					Options.CharacterFavoriteId = Item->Favorite.FavoriteId;
				}
				FavoriteTileView->SetSelection(Item);
				FavoriteTileView->RequestScrollIntoView(Item);
				break;
			}
		}
	}

	bool SAnimGenOfflineAddCharacterDialog::HasSelectedFavorite() const
	{
		return SelectedFavorite.IsValid() && FilteredFavoriteItems.Contains(SelectedFavorite);
	}

	TSharedPtr<SWidget> SAnimGenOfflineAddCharacterDialog::MakeFavoriteContextMenu()
	{
		if (!CanModifyFavorites() || !HasSelectedFavorite())
		{
			return nullptr;
		}
		FMenuBuilder MenuBuilder(true, nullptr);
		if (!SelectedFavorite->bIsPluginDefault)
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("CaptureThumbnail", "Capture Thumbnail"),
				LOCTEXT("CaptureThumbnailTip", "Capture the current level viewport into this favorite's thumbnail. Supports undo and redo."),
				FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::OnCaptureThumbnail),
					FCanExecuteAction::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::CanCaptureThumbnail)));
			MenuBuilder.AddMenuSeparator();
		}
		MenuBuilder.AddMenuEntry(
			LOCTEXT("RenameFavorite", "Rename..."),
			LOCTEXT("RenameFavoriteTip", "Change this shared character favorite's name."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::OnRenameFavorite)));
		MenuBuilder.AddMenuEntry(
			LOCTEXT("DuplicateFavorite", "Duplicate..."),
			LOCTEXT("DuplicateFavoriteTip", "Create an independent shared favorite from this favorite's saved configuration."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::OnDuplicateFavorite)));
		if (FavoriteStore->CanAddFavoriteToSourceControl(SelectedFavorite->Favorite.FavoriteId))
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("MarkFavoriteForAdd", "Mark for Add"),
				LOCTEXT("MarkFavoriteForAddTip", "Add this character favorite asset to source control."),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::OnAddFavoriteToSourceControl)));
		}
		MenuBuilder.AddMenuSeparator();
		MenuBuilder.AddMenuEntry(
			LOCTEXT("DeleteFavoriteMenu", "Delete"),
			LOCTEXT("DeleteFavoriteTip", "Delete the selected user favorite, or press Delete in the grid.\nPlugin defaults cannot be deleted."),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::OnDeleteFavorite),
				FCanExecuteAction::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::CanDeleteFavorite)));
		return MenuBuilder.MakeWidget();
	}

	void SAnimGenOfflineAddCharacterDialog::OnRenameFavorite()
	{
		if (!CanModifyFavorites() || !HasSelectedFavorite())
		{
			return;
		}
		FAnimGenOfflineCharacterFavorite Favorite = SelectedFavorite->Favorite;
		bool bAddToSourceControl = false;
		const TOptional<FString> Name = ShowFavoriteNameDialog(
			LOCTEXT("RenameFavoriteTitle", "Rename Character Favorite"),
			Favorite.Name,
			false,
			bAddToSourceControl,
			Favorite.FavoriteId);
		if (!Name.IsSet())
		{
			return;
		}
		Favorite.Name = Name.GetValue();
		if (HandleFavoriteSaveResult(FavoriteStore->SaveFavorite(Favorite)))
		{
			RefreshFavoriteSelection(Favorite.FavoriteId, false);
		}
	}

	void SAnimGenOfflineAddCharacterDialog::OnDuplicateFavorite()
	{
		if (!CanModifyFavorites() || !HasSelectedFavorite())
		{
			return;
		}
		const FAnimGenOfflineCharacterFavorite Favorite = SelectedFavorite->Favorite;
		FString CopyName = FText::Format(
			LOCTEXT("FavoriteCopyName", "{0} Copy"), FText::FromString(Favorite.Name)).ToString();
		for (int32 CopyNumber = 2; !FavoriteStore->IsFavoriteNameAvailable(CopyName); ++CopyNumber)
		{
			CopyName = FText::Format(
				LOCTEXT("NumberedFavoriteCopyName", "{0} Copy {1}"),
				FText::FromString(Favorite.Name),
				FText::AsNumber(CopyNumber)).ToString();
		}
		SaveNewFavorite(
			Favorite.Settings,
			CopyName,
			LOCTEXT("DuplicateFavoriteTitle", "Duplicate Character Favorite"),
			Favorite.FavoriteId);
	}

	void SAnimGenOfflineAddCharacterDialog::OnAddFavoriteToSourceControl()
	{
		if (!CanModifyFavorites() || !HasSelectedFavorite())
		{
			return;
		}

		FText Error;
		if (!FavoriteStore->AddFavoriteToSourceControl(SelectedFavorite->Favorite.FavoriteId, Error))
		{
			FMessageDialog::Open(EAppMsgType::Ok, Error, LOCTEXT("SourceControlErrorTitle", "Character Favorite Source Control"));
			return;
		}

		FNotificationInfo Info(FText::Format(
			LOCTEXT("FavoriteMarkedForAdd", "Marked \"{0}\" for add."),
			FText::FromString(SelectedFavorite->Favorite.Name)));
		Info.ExpireDuration = 5.0f;
		FSlateNotificationManager::Get().AddNotification(Info);
		SelectedFavorite->bIsLocalOnly = false;
		FavoriteTileView->RequestListRefresh();
	}

	bool SAnimGenOfflineAddCharacterDialog::CanCaptureThumbnail() const
	{
		return CanModifyFavorites() && HasSelectedFavorite() && !SelectedFavorite->bIsPluginDefault;
	}

	void SAnimGenOfflineAddCharacterDialog::OnCaptureThumbnail()
	{
		if (!CanCaptureThumbnail())
		{
			return;
		}

		const FName FavoriteId = SelectedFavorite->Favorite.FavoriteId;
		TArray<FColor> Bitmap;
		FText Error;
		if (!FAnimGenOfflineMenuActions::CaptureCharacterThumbnail(Bitmap, Error))
		{
			HandleFavoriteSaveResult({false, Error});
			return;
		}
		if (HandleFavoriteSaveResult(FavoriteStore->SaveThumbnail(FavoriteId, Bitmap)))
		{
			RefreshFavoriteSelection(FavoriteId, false, false);
		}
	}

	void SAnimGenOfflineAddCharacterDialog::OnDeleteFavorite()
	{
		OnDeleteFavoriteClicked();
	}

	bool SAnimGenOfflineAddCharacterDialog::CanDeleteFavorite() const
	{
		return CanModifyFavorites() && HasSelectedFavorite() && !SelectedFavorite->bIsPluginDefault;
	}

	FReply SAnimGenOfflineAddCharacterDialog::OnDeleteFavoriteClicked()
	{
		if (!CanDeleteFavorite())
		{
			return FReply::Handled();
		}
		const FText DialogTitle = LOCTEXT("DeleteFavoriteTitle", "Delete Character Favorite");
		const FText Message = FText::Format(LOCTEXT("DeleteFavoriteConfirm", "Delete the character favorite \"{0}\"?\nThis cannot be undone."),
			FText::FromString(SelectedFavorite->Favorite.Name));
		if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, Message, DialogTitle) != EAppReturnType::Yes)
		{
			return FReply::Handled();
		}
		if (HandleFavoriteSaveResult(FavoriteStore->RemoveFavorite(SelectedFavorite->Favorite.FavoriteId)))
		{
			SelectedFavorite.Reset();
			FavoriteTileView->ClearSelection();
			BuildFavoriteItems();
		}
		return FReply::Handled();
	}

	FReply SAnimGenOfflineAddCharacterDialog::OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& KeyEvent)
	{
		if (bClosing)
		{
			return FReply::Handled();
		}
		return SWindow::OnPreviewKeyDown(MyGeometry, KeyEvent);
	}

	FReply SAnimGenOfflineAddCharacterDialog::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& KeyEvent)
	{
		if (bClosing)
		{
			return FReply::Handled();
		}
		if (!bInitializing && UndoCommands.IsValid() && UndoCommands->ProcessCommandBindings(KeyEvent))
		{
			return FReply::Handled();
		}
		if (KeyEvent.GetKey() == EKeys::Delete && FavoriteTileView.IsValid() &&
			(FavoriteTileView->HasKeyboardFocus() || FavoriteTileView->HasFocusedDescendants()))
		{
			return OnDeleteFavoriteClicked();
		}
		return SWindow::OnKeyDown(MyGeometry, KeyEvent);
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeFeatureCheckBox(const FText& Label, const FText& ToolTipText, bool& FeatureFlag)
	{
		return MakeDetailsRow(Label, SNew(SCheckBox)
			.ToolTipText(ToolTipText)
			.IsChecked_Lambda([&FeatureFlag]()
			{
				return FeatureFlag ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			})
			.OnCheckStateChanged_Lambda([this, &FeatureFlag](ECheckBoxState NewState)
			{
				FeatureFlag = NewState == ECheckBoxState::Checked;
				if (&FeatureFlag == &Options.bSetupLayeredControlRig)
				{
					RefreshCharacterRigSelection();
				}
			}));
	}

	void SAnimGenOfflineAddCharacterDialog::RefreshCharacterRigSelection(bool bAllowSynchronousLoads)
	{
		if (bClosing || bApplyingCharacterSettings)
		{
			return;
		}
		if (bAsyncInitialization)
		{
			QueueCharacterInitialization(EInitializationStage::LoadRigs);
			return;
		}
		RefreshRetargeterValidation();
		ResolvedControlRigAssetPath.Reset();
		CompatibleControlRigAssets.Reset();
		CharacterRigStatus = FText::GetEmpty();
		bCharacterRigResolved = false;
		if (!Options.bSetupLayeredControlRig)
		{
			return;
		}
		if (!IsCharacterSourceReady())
		{
			CharacterRigStatus = LOCTEXT("RigWaitingForMesh", "Select a valid Main Mesh to resolve its Control Rig.");
			return;
		}
		FText ResolutionError;
		bCharacterRigResolved = ResolveCharacterControlRig(CaptureCharacterSettings(), GetPreparedCharacterActor(),
			ResolvedControlRigAssetPath, ResolutionError, &CompatibleControlRigAssets, bAllowSynchronousLoads);
		if (!bCharacterRigResolved)
		{
			CharacterRigStatus = ResolutionError;
			return;
		}
		if (!ResolvedControlRigAssetPath.IsNull())
		{
			CharacterRigStatus = FText::Format(LOCTEXT("ResolvedCharacterRig", "Control Rig: {0}. Backwards Solve is supported."),
				FText::FromString(ResolvedControlRigAssetPath.GetAssetName()));
		}
		else
		{
			CharacterRigStatus = Options.RigSelection == EAnimGenOfflineRigSelection::Auto
				? LOCTEXT("AutomaticFKFallback", "No compatible character Control Rig was found. Auto will use FK bone controls. FK supports Backwards Solve. Select Manual Asset for a character rig with IK controls.")
				: LOCTEXT("ExplicitFKControls", "FK bone controls support Backwards Solve. Select Manual Asset for a character rig with IK controls.");
		}
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		ApplyControlRigReferenceRules(Sequencer.IsValid() ? Sequencer->GetFocusedMovieSceneSequence() : nullptr);
	}

	void SAnimGenOfflineAddCharacterDialog::ApplyControlRigReferenceRules(const UMovieSceneSequence* Sequence)
	{
		RefusedControlRigWarning = FText::GetEmpty();
		FText ReferenceError;
		if (!bCharacterRigResolved || ResolvedControlRigAssetPath.IsNull() ||
			FAnimGenOfflineControlRigAuthoring::IsRigReferenceAllowed(Sequence, ResolvedControlRigAssetPath, ReferenceError))
		{
			return;
		}
		if (Options.RigSelection == EAnimGenOfflineRigSelection::Auto)
		{
			ResolvedControlRigAssetPath.Reset();
			CharacterRigStatus = FText::Format(LOCTEXT("RefusedRigFKFallback", "{0} Auto will use FK bone controls. Select Manual Asset for a rig this sequence may reference."), ReferenceError);
			RefusedControlRigWarning = FText::Format(LOCTEXT("RefusedRigWarning", "Warning: {0}"), CharacterRigStatus);
			return;
		}
		bCharacterRigResolved = false;
		CharacterRigStatus = FText::Format(LOCTEXT("RefusedRigError", "{0} Select another Control Rig or FK Bone Controls."), ReferenceError);
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeRigSelectionMenu()
	{
		FMenuBuilder Menu(true, nullptr);
		const EAnimGenOfflineRigSelection Modes[] = {EAnimGenOfflineRigSelection::Auto, EAnimGenOfflineRigSelection::FK, EAnimGenOfflineRigSelection::Explicit};
		const FText Labels[] = {LOCTEXT("AutoRigMode", "Auto"), LOCTEXT("FKRigMode", "FK Bone Controls"), LOCTEXT("ExplicitRigMode", "Manual Asset")};
		const FText ToolTips[] =
		{
			LOCTEXT("AutoRigModeToolTip", "Automatically choose a compatible character rig with Backwards Solve. If none is found, use FK bone controls. Multiple matches require a choice."),
			LOCTEXT("FKRigModeToolTip", "Use basic FK bone controls instead of a character rig, even when a compatible rig is available."),
			LOCTEXT("ExplicitRigModeToolTip", "Use the Control Rig asset you select. It must be compatible with Main Mesh and support Backwards Solve.")
		};
		for (int32 ModeIndex = 0; ModeIndex < UE_ARRAY_COUNT(Modes); ++ModeIndex)
		{
			const EAnimGenOfflineRigSelection Mode = Modes[ModeIndex];
			Menu.AddMenuEntry(Labels[ModeIndex], ToolTips[ModeIndex], FSlateIcon(), FUIAction(FExecuteAction::CreateSPLambda(this, [this, Mode]()
			{
				Options.RigSelection = Mode;
				if (Mode != EAnimGenOfflineRigSelection::Explicit)
				{
					Options.ControlRigAssetPath.Reset();
				}
				RefreshCharacterRigSelection();
			})));
		}
		if (!CompatibleControlRigAssets.IsEmpty())
		{
			Menu.BeginSection("CompatibleRigs", LOCTEXT("CompatibleRigs", "Compatible Character Rigs"));
			for (const FSoftObjectPath& RigPath : CompatibleControlRigAssets)
			{
				Menu.AddMenuEntry(FText::FromString(RigPath.GetAssetName()), FText::FromString(RigPath.ToString()), FSlateIcon(),
					FUIAction(FExecuteAction::CreateSPLambda(this, [this, RigPath]()
					{
						Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
						Options.ControlRigAssetPath = RigPath;
						RefreshCharacterRigSelection();
					})));
			}
			Menu.EndSection();
		}
		return Menu.MakeWidget();
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeControlRigPicker()
	{
		const FText ToolTipText = LOCTEXT("ControlRigAssetToolTip", "Auto prefers a compatible character rig with Backwards Solve. Multiple matches require a choice. FK Bone Controls provide a basic fallback.");

		// Default rigs live in plugin and engine content, which the asset picker hides unless the Content Browser
		// shows it. Only property metadata can force both into view, so the picker edits a transient property.
		TSharedPtr<IPropertyHandle> ControlRigPropertyHandle;
		UAnimGenOfflineControlRigPickerProperty* PickerProperty = NewObject<UAnimGenOfflineControlRigPickerProperty>(GetTransientPackage());
		if (PickerProperty != nullptr)
		{
			ControlRigPickerProperty.Reset(PickerProperty);
			FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
			ControlRigPickerPropertyView = PropertyEditorModule.CreateSingleProperty(PickerProperty,
				UAnimGenOfflineControlRigPickerProperty::GetControlRigAssetPropertyName(), FSinglePropertyParams());
			if (ControlRigPickerPropertyView.IsValid())
			{
				ControlRigPropertyHandle = ControlRigPickerPropertyView->GetPropertyHandle();
			}
		}
		return MakeDetailsRow(LOCTEXT("ControlRigAssetLabel", "Control Rig"), SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(SCheckBox)
				.ToolTipText(LOCTEXT("LayeredControlRigFeatureToolTip", "Adds a persistent Control Rig for editing poses, initially muted to show generated animation. Only generators supporting target poses use these poses during generation."))
				.IsChecked_Lambda([this]()
				{
					return Options.bSetupLayeredControlRig ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					Options.bSetupLayeredControlRig = NewState == ECheckBoxState::Checked;
					RefreshCharacterRigSelection();
				})
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				SNew(SHorizontalBox)
				.IsEnabled_Lambda([this]()
				{
					return Options.bSetupLayeredControlRig;
				})
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SComboButton)
					.ToolTipText(ToolTipText)
					.OnGetMenuContent(this, &SAnimGenOfflineAddCharacterDialog::MakeRigSelectionMenu)
					.ButtonContent()
					[
						SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text_Lambda([this]()
						{
							if (Options.RigSelection == EAnimGenOfflineRigSelection::Auto)
							{
								return LOCTEXT("AutoRigMode", "Auto");
							}
							const bool bFK = Options.RigSelection == EAnimGenOfflineRigSelection::FK ||
								(Options.RigSelection == EAnimGenOfflineRigSelection::Legacy && Options.ControlRigAssetPath.IsNull());
							return bFK ? LOCTEXT("FKRigMode", "FK Bone Controls") : LOCTEXT("ExplicitRigMode", "Manual Asset");
						})
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[
					SNew(SObjectPropertyEntryBox)
					.PropertyHandle(ControlRigPropertyHandle)
					.AllowedClass(UObject::StaticClass())
					.AllowClear(true)
					.DisplayBrowse(true)
					.DisplayUseSelected(true)
					.IsEnabled_Lambda([this]()
					{
						return Options.RigSelection == EAnimGenOfflineRigSelection::Explicit || Options.RigSelection == EAnimGenOfflineRigSelection::Legacy;
					})
					.ToolTipText(ToolTipText)
					.ObjectPath_Lambda([this]()
					{
						return Options.RigSelection == EAnimGenOfflineRigSelection::Auto ? ResolvedControlRigAssetPath.ToString() : Options.ControlRigAssetPath.ToString();
					})
					.OnShouldFilterAsset_Lambda([](const FAssetData& AssetData)
					{
						return !IsControlRigAsset(AssetData);
					})
					// The dialog options own the selection and ObjectPath displays it. The property only lends its
					// metadata and stays empty, as a value stored in it would win over ObjectPath and go stale.
					.OnShouldSetAsset_Lambda([](const FAssetData& AssetData)
					{
						return false;
					})
					.OnObjectChanged_Lambda([this](const FAssetData& AssetData)
					{
						if (AssetData.IsValid() && !IsControlRigAsset(AssetData))
						{
							return;
						}
						Options.ControlRigAssetPath = AssetData.GetSoftObjectPath();
						Options.RigSelection = Options.ControlRigAssetPath.IsNull() ? EAnimGenOfflineRigSelection::FK : EAnimGenOfflineRigSelection::Explicit;
						RefreshCharacterRigSelection();
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "SimpleButton")
					.ToolTipText(LOCTEXT("ResetControlRigToolTip", "Reset the Control Rig to the default of the selected generator."))
					.IsEnabled(this, &SAnimGenOfflineAddCharacterDialog::IsResetControlRigEnabled)
					.OnClicked(this, &SAnimGenOfflineAddCharacterDialog::OnResetControlRigClicked)
					[
						SNew(SImage).Image(FAppStyle::GetBrush("PropertyWindow.DiffersFromDefault")).ColorAndOpacity(FSlateColor::UseForeground())
					]
				]
			]);
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeSkeletalMeshPicker()
	{
		const FText ToolTipText = LOCTEXT("SkeletalMeshToolTip",
			"The skeletal mesh to give the character.\n"
			"Starts from the settings last confirmed, follows the selected character favorite, and resets to the mesh of\n"
			"the generator you pick. Choose any other mesh and IK Retargeters are generated automatically so the\n"
			"generator can still drive it.");

		return MakeDetailsRow(LOCTEXT("SkeletalMeshLabel", "Skeletal Mesh"), SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SObjectPropertyEntryBox)
				.AllowedClass(USkeletalMesh::StaticClass())
				.AllowClear(true)
				.DisplayBrowse(true)
				.DisplayUseSelected(true)
				.ToolTipText(ToolTipText)
				.ObjectPath_Lambda([this]()
					{
						return Options.SkeletalMeshPath.ToString();
					})
				.OnObjectChanged_Lambda([this](const FAssetData& AssetData)
					{
						SelectCharacterAsset(AssetData);
					})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(LOCTEXT("ResetSkeletalMeshToolTip", "Reset the Skeletal Mesh to the default of the selected generator."))
				.IsEnabled(this, &SAnimGenOfflineAddCharacterDialog::IsResetSkeletalMeshEnabled)
				.OnClicked(this, &SAnimGenOfflineAddCharacterDialog::OnResetSkeletalMeshClicked)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("PropertyWindow.DiffersFromDefault"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]);
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeRetargeterPicker(
		const FText& Label,
		const FText& ToolTipText,
		FSoftObjectPath FAnimGenOfflineAddCharacterOptions::* RetargeterPathMember)
	{
		const TSharedRef<SWidget> AssetPicker =
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(UIKRetargeter::StaticClass())
			.AllowClear(true)
			.DisplayBrowse(true)
			.DisplayUseSelected(true)
			.ToolTipText(ToolTipText)
			.ObjectPath_Lambda([this, RetargeterPathMember]()
				{
					return (Options.*RetargeterPathMember).ToString();
				})
			.OnObjectChanged_Lambda([this, RetargeterPathMember](const FAssetData& AssetData)
				{
					Options.*RetargeterPathMember = AssetData.GetSoftObjectPath();
					RefreshRetargeterValidation();
				});

		return MakeDetailsRow(Label, MakeOptionalRetargeterWidget(AssetPicker,
			TAttribute<EVisibility>::CreateLambda([this, RetargeterPathMember]()
			{
				return (Options.*RetargeterPathMember).IsNull() ? EVisibility::Visible : EVisibility::Collapsed;
			})));
	}

	void SAnimGenOfflineAddCharacterDialog::BuildItems()
	{
		GatherPoseGeneratorPickerItems(Items);
	}

	void GatherPoseGeneratorPickerItems(TArray<TSharedPtr<FAnimGenOfflineGeneratorPickerItem>>& Items)
	{
		Items.Reset();
		const FAnimGenOfflineRegistry& Registry = GetCharacterFavoriteRegistry();

		// The concrete generator list is tiny, so a small fixed reserve avoids reallocations.
		Items.Reserve(16);

		for (TObjectIterator<UClass> It; It; ++It)
		{
			UClass* CandidateClass = *It;
			if (!CandidateClass || !CandidateClass->IsChildOf(UAnimGenOfflinePoseGenerator::StaticClass()))
			{
				continue;
			}
			if (CandidateClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Hidden | CLASS_Deprecated | CLASS_NewerVersionExists) ||
				!Registry.HasPoseGeneratorFactory(CandidateClass))
			{
				continue;
			}

			const UAnimGenOfflinePoseGenerator* CDO = Cast<UAnimGenOfflinePoseGenerator>(CandidateClass->GetDefaultObject());
			if (!CDO)
			{
				continue;
			}

			TSharedPtr<FAnimGenOfflineGeneratorPickerItem> Item = MakeShared<FAnimGenOfflineGeneratorPickerItem>();
			Item->GeneratorClass = CandidateClass;
			Item->Priority = CDO->GetPriority();
			Item->ControlRigAssetPath = CDO->GetControlRigAssetPath();
			Item->SkeletalMeshPath = CDO->GetGenerationSkeletalMeshPath();

			// Prefer the UCLASS DisplayName metadata. Fall back to the bare class name so we never
			// show an empty row.
			const FString DisplayNameMeta = CandidateClass->GetMetaData(TEXT("DisplayName"));
			Item->DisplayName = DisplayNameMeta.IsEmpty() ? CandidateClass->GetName() : DisplayNameMeta;

			Items.Add(MoveTemp(Item));
		}

		Items.Sort([](const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& First, const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Second)
			{
				return First->DisplayName.Compare(Second->DisplayName, ESearchCase::IgnoreCase) < 0;
			});
	}

	TSharedRef<ITableRow> SAnimGenOfflineAddCharacterDialog::OnGenerateRow(TSharedPtr<FAnimGenOfflineGeneratorPickerItem> Item,
	                                                                      const TSharedRef<STableViewBase>& OwnerTable)
	{
		const FText RowText = Item.IsValid() ? FText::FromString(Item->DisplayName) : FText::GetEmpty();
		return SNew(STableRow<TSharedPtr<FAnimGenOfflineGeneratorPickerItem>>, OwnerTable)
			.Padding(FMargin(4.0f, 2.0f))
			[
				SNew(STextBlock).Text(RowText)
			];
	}

	void SAnimGenOfflineAddCharacterDialog::OnSelectionChanged(TSharedPtr<FAnimGenOfflineGeneratorPickerItem> Item, ESelectInfo::Type SelectInfo)
	{
		if (!Item.IsValid() && !bApplyingCharacterSettings && !Items.IsEmpty() && ListView.IsValid())
		{
			const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>* PreviousSelection = Items.FindByPredicate(
				[this](const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Candidate)
				{
					return Candidate.IsValid() && Candidate->GeneratorClass == SelectedClass;
				});
			ListView->SetSelection(PreviousSelection ? *PreviousSelection : Items[0], ESelectInfo::Direct);
			return;
		}
		SelectedClass = Item.IsValid() ? Item->GeneratorClass : nullptr;
		if (bApplyingCharacterSettings)
		{
			return;
		}
		if (Item.IsValid() || SelectInfo != ESelectInfo::Direct)
		{
			ConfiguredGeneratorClass = FSoftClassPath(SelectedClass.Get());
		}

		if (SelectInfo != ESelectInfo::Direct && !SelectedFavorite.IsValid())
		{
			ApplySettingsForItem(Item);
		}
		if (bAsyncInitialization && !bApplyingCharacterSettings && Options.PreparedCharacter &&
			Options.PreparedCharacter->GetMeshChoices().Num() > 1)
		{
			QueueCharacterInitialization(EInitializationStage::LoadMeshRecommendation);
			return;
		}
		RefreshCharacterMeshChoices();
	}

	void SAnimGenOfflineAddCharacterDialog::OnItemDoubleClicked(TSharedPtr<FAnimGenOfflineGeneratorPickerItem> Item)
	{
		if (Item.IsValid())
		{
			// Preserve in-dialog edits when confirming with a double click.
			if (SelectedClass != Item->GeneratorClass)
			{
				SelectedClass = Item->GeneratorClass;
				ConfiguredGeneratorClass = FSoftClassPath(SelectedClass.Get());
			}
			OnOkClicked();
		}
	}

	TSharedPtr<FAnimGenOfflineGeneratorPickerItem> SAnimGenOfflineAddCharacterDialog::GetSelectedItem() const
	{
		for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Item : Items)
		{
			if (Item.IsValid() && Item->GeneratorClass == SelectedClass)
			{
				return Item;
			}
		}
		return nullptr;
	}

	void SAnimGenOfflineAddCharacterDialog::ApplySettingsForItem(const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Item)
	{
		ConfiguredGeneratorClass = Item.IsValid() ? FSoftClassPath(Item->GeneratorClass.Get()) : FSoftClassPath();
		const UAnimGenOfflineEditorSettings* Settings = GetDefault<UAnimGenOfflineEditorSettings>();

		// The feature defaults live in the editor settings, where they stay editable as project defaults.
		if (Settings)
		{
			Options.bCreateSpline = Settings->GetCreateSplineForNewCharacter();
			Options.bAddTransformTrack = Settings->GetAddTransformTrackForNewCharacter();
			Options.bSetupLayeredControlRig = Settings->GetSetupLayeredControlRigForNewCharacter();
		}
		Options.ForwardRetargeterPath.Reset();
		Options.ReverseRetargeterPath.Reset();

		if (!Item.IsValid())
		{
			Options.ControlRigAssetPath = FSoftObjectPath();
			Options.SkeletalMeshPath = FSoftObjectPath();
			return;
		}

		if (Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh)
		{
			Options.ControlRigAssetPath = Item->ControlRigAssetPath;
			Options.SkeletalMeshPath = Item->SkeletalMeshPath;
		}
	}

	bool SAnimGenOfflineAddCharacterDialog::IsResetSkeletalMeshEnabled() const
	{
		const TSharedPtr<FAnimGenOfflineGeneratorPickerItem> SelectedItem = GetSelectedItem();
		return Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh && SelectedItem.IsValid() && Options.SkeletalMeshPath != SelectedItem->SkeletalMeshPath;
	}

	FReply SAnimGenOfflineAddCharacterDialog::OnResetSkeletalMeshClicked()
	{
		const TSharedPtr<FAnimGenOfflineGeneratorPickerItem> SelectedItem = GetSelectedItem();
		if (Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh && SelectedItem.IsValid())
		{
			Options.SkeletalMeshPath = SelectedItem->SkeletalMeshPath;
			RefreshCharacterRigSelection();
		}
		return FReply::Handled();
	}

	bool SAnimGenOfflineAddCharacterDialog::IsResetControlRigEnabled() const
	{
		const TSharedPtr<FAnimGenOfflineGeneratorPickerItem> SelectedItem = GetSelectedItem();
		return SelectedItem.IsValid() && Options.ControlRigAssetPath != SelectedItem->ControlRigAssetPath;
	}

	FReply SAnimGenOfflineAddCharacterDialog::OnResetControlRigClicked()
	{
		const TSharedPtr<FAnimGenOfflineGeneratorPickerItem> SelectedItem = GetSelectedItem();
		if (SelectedItem.IsValid())
		{
			Options.ControlRigAssetPath = SelectedItem->ControlRigAssetPath;
			Options.RigSelection = Options.ControlRigAssetPath.IsNull() ? EAnimGenOfflineRigSelection::FK : EAnimGenOfflineRigSelection::Explicit;
			RefreshCharacterRigSelection();
		}
		return FReply::Handled();
	}

	EVisibility SAnimGenOfflineAddCharacterDialog::GetValidationSuccessVisibility() const
	{
		if (!FavoriteEnvironment)
		{
			return EVisibility::Collapsed;
		}
		return !bInitializing && IsOkEnabled() && Options.IsValid() && IsCharacterSourceReady() &&
			GetCharacterValidationError().IsEmpty() && GetCharacterWarningText().IsEmpty() &&
			bRetargetersValidated &&
			(!Options.bSetupLayeredControlRig || bCharacterRigResolved) &&
			(Options.ForwardRetargeterPath.IsNull() || FavoriteEnvironment->IsRetargeterAvailable(Options.ForwardRetargeterPath)) &&
			(Options.ReverseRetargeterPath.IsNull() || FavoriteEnvironment->IsRetargeterAvailable(Options.ReverseRetargeterPath))
			? EVisibility::Visible : EVisibility::Collapsed;
	}

	bool SAnimGenOfflineAddCharacterDialog::IsOkEnabled() const
	{
		if (bClosing || bAddingCharacter || bConfirmed || HasMissingAnimationTarget())
		{
			return false;
		}
		return HasCharacterSourceSelection();
	}

	FReply SAnimGenOfflineAddCharacterDialog::OnOkClicked()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_AddCharacterClick);
		TRACE_BOOKMARK(TEXT("AnimGenOffline AddCharacter clicked Dialog=%p"), this);
		if (!IsOkEnabled() || !OnAddCharacter.IsBound())
		{
			return FReply::Handled();
		}

		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SharedThis(this);
		TGuardValue<bool> AddingCharacterGuard(bAddingCharacter, true);
		const FAnimGenOfflineCharacterSettings ConfirmedSettings = CaptureCharacterSettings();
		FAnimGenOfflineAddCharacterOptions ConfirmedOptions = Options;
		ConfirmedOptions.PoseGeneratorClass = GetSelectedClass();
		ConfirmedOptions.bDeferControlRigSetup = true;
		ConfirmedOptions.bDeferCharacterCreation = true;
		if (bInitializationRestartQueued || !ConfirmedOptions.PreparedCharacter ||
			ConfirmedOptions.PreparedCharacter->GetState() != EAnimGenOfflinePreparationState::Ready)
		{
			ConfirmedOptions.PreparedCharacter.Reset();
		}
		if (ConfirmedOptions.bSetupLayeredControlRig && !bInitializationRestartQueued &&
			!bValidationRefreshQueued && !bValidationSourceRefreshQueued)
		{
			const TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedForRig = RigPreparedCharacter.Pin();
			if (PreparedForRig == ConfirmedOptions.PreparedCharacter &&
				(!PreparedForRig || PreparedForRig->GetPreparationRevision() == RigPreparationRevision))
			{
				ConfirmedOptions.ControlRigResolver = InitializationRigResolver;

				// A refused Auto rig is left to the deferred setup, which checks it against the sequence that
				// receives the character. That sequence can differ from the one focused during rig resolution.
				if (bCharacterRigResolved && RefusedControlRigWarning.IsEmpty())
				{
					ConfirmedOptions.ResolvedControlRigAssetPath = ResolvedControlRigAssetPath;
					ConfirmedOptions.PreparedControlRigAsset.Reset(ResolvedControlRigAssetPath.ResolveObject());
				}
			}
		}
		const FOnAddCharacter AddCharacterHandler = OnAddCharacter;
		if (!AddCharacterHandler.Execute(ConfirmedOptions))
		{
			TRACE_BOOKMARK(TEXT("AnimGenOffline AddCharacter rejected Dialog=%p"), this);
			return FReply::Handled();
		}
		TRACE_BOOKMARK(TEXT("AnimGenOffline AddCharacter accepted Dialog=%p"), this);
		if (ConfirmedOptions.ControlRigResolver == InitializationRigResolver)
		{
			InitializationRigResolver.Reset();
		}

		if (UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>())
		{
			UserState->SetLastCharacterSettings(ConfirmedSettings, ConfirmedOptions.CharacterFavoriteId);
			UserState->SaveConfig();
		}
		FavoriteUsageStore->RecordUse(ConfirmedOptions.CharacterFavoriteId);

		Options.PreparedCharacter.Reset();
		bConfirmed = true;
		Dialog->CloseWindow();
		return FReply::Handled();
	}

	FReply SAnimGenOfflineAddCharacterDialog::OnCancelClicked()
	{
		bConfirmed = false;
		CloseWindow();
		return FReply::Handled();
	}

	void SAnimGenOfflineAddCharacterDialog::CloseWindow()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CloseCharacterDialog);
		CancelInitialization();
		OnAddCharacter.Unbind();
		FSlateApplication::Get().RequestDestroyWindow(StaticCastSharedRef<SWindow>(AsShared()));
	}

	void SAnimGenOfflineAddCharacterDialog::SaveWindowPlacement()
	{
		if (!FavoriteUsageStore.IsValid() || !GetNativeWindow().IsValid() || !FApp::CanEverRender())
		{
			return;
		}
		FAnimGenOfflineAddCharacterWindowPlacement Placement;
		Placement.bIsMaximized = IsWindowMaximized();
		if (Placement.bIsMaximized || IsWindowMinimized())
		{
			FSlateRect RestoredRect = GetNonMaximizedRectInScreen();
			Placement.ScreenPosition = FVector2D(RestoredRect.Left, RestoredRect.Top);
			if (!HasOSWindowBorder())
			{
				const float DPIScale = GetDPIScaleFactor();
				const FOptionalSize RestoredTitleBarSize = GetTitleBarSize();
				RestoredRect = RestoredRect.InsetBy(GetNonMaximizedWindowBorderSize() * DPIScale)
					.InsetBy(FMargin(0.0f, (RestoredTitleBarSize.IsSet() ? RestoredTitleBarSize.Get() : 0.0f) * DPIScale, 0.0f, 0.0f));
			}
			Placement.ClientSize = FVector2D(RestoredRect.GetSize());
		}
		else
		{
			Placement.ScreenPosition = GetPositionInScreen();
			Placement.ClientSize = GetClientSizeInScreen();
		}
		if (CharacterPanelSplitter.IsValid() && CharacterPanelSplitter->NumSlots() == 2)
		{
			const float ConfigurationPanelSize = CharacterPanelSplitter->SlotAt(0).GetSizeValue();
			const float TotalPanelSize = ConfigurationPanelSize + CharacterPanelSplitter->SlotAt(1).GetSizeValue();
			if (FMath::IsFinite(TotalPanelSize) && TotalPanelSize > 0.0f)
			{
				Placement.ConfigurationPanelFraction = ConfigurationPanelSize / TotalPanelSize;
			}
		}
		FavoriteUsageStore->SetAddCharacterWindowPlacement(Placement);
	}

	TSubclassOf<UAnimGenOfflinePoseGenerator> SAnimGenOfflineAddCharacterDialog::GetSelectedClass() const
	{
		if (Items.IsEmpty())
		{
			return nullptr;
		}
		UClass* GeneratorClass = SelectedClass.Get();
		if (!GeneratorClass || GeneratorClass->HasAnyClassFlags(CLASS_NewerVersionExists))
		{
			GeneratorClass = ConfiguredGeneratorClass.ResolveClass();
		}
		if (!GeneratorClass || !GeneratorClass->IsChildOf(UAnimGenOfflinePoseGenerator::StaticClass()) ||
			GeneratorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists) ||
			!GetCharacterFavoriteRegistry().HasPoseGeneratorFactory(GeneratorClass))
		{
			return nullptr;
		}
		return TSubclassOf<UAnimGenOfflinePoseGenerator>(GeneratorClass);
	}

	bool FAnimGenOfflineAddCharacterOptions::IsValid() const
	{
		if (bSetupLayeredControlRig && RigSelection == EAnimGenOfflineRigSelection::Explicit && ControlRigAssetPath.IsNull())
		{
			return false;
		}
		return Source == EAnimGenOfflineCharacterSource::SkeletalMesh ? !SkeletalMeshPath.IsNull() :
			!ActorClassPath.IsNull() && !MainMesh.IsEmpty() && PreparedCharacter && PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Ready;
	}

	TSharedRef<SAnimGenOfflineAddCharacterDialog> SAnimGenOfflineAddCharacterDialog::ShowAddCharacterDialog(FOnAddCharacter InOnAddCharacter, FName InitialFavoriteId)
	{
		static TWeakPtr<SAnimGenOfflineAddCharacterDialog> ActiveDialog;
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		const TSharedPtr<SAnimGenOfflineAddCharacterDialog> ExistingDialog = ActiveDialog.Pin();
		if (ExistingDialog.IsValid() && !SlateApplication.IsWindowInDestroyQueue(ExistingDialog.ToSharedRef()))
		{
			ExistingDialog->OnAddCharacter = MoveTemp(InOnAddCharacter);
			if (!InitialFavoriteId.IsNone())
			{
				if (ExistingDialog->bInitializing && ExistingDialog->InitializationStage <= EInitializationStage::BuildFavorites)
				{
					ExistingDialog->PendingInitialFavoriteId = InitialFavoriteId;
					ExistingDialog->bUserRequestedInitialization = false;
					ExistingDialog->bInitializationRestartQueued = false;
					++ExistingDialog->InitializationRevision;
				}
				else
				{
					ExistingDialog->SelectInitialFavorite(InitialFavoriteId);
				}
			}
			if (InitialFavoriteId.IsNone())
			{
				ExistingDialog->SelectedFavorite.Reset();
				ExistingDialog->Options.CharacterFavoriteId = NAME_None;
				ExistingDialog->RememberedFavoriteId = NAME_None;
				ExistingDialog->InitialSettingsFavoriteId = NAME_None;
				ExistingDialog->PendingInitialFavoriteId = NAME_None;
				if (ExistingDialog->FavoriteTileView)
				{
					ExistingDialog->FavoriteTileView->ClearSelection();
				}
			}
			ExistingDialog->BringToFront();
			return ExistingDialog.ToSharedRef();
		}

		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.InitialFavoriteId(InitialFavoriteId)
			.AsyncInitialize(true)
			.OnAddCharacter(MoveTemp(InOnAddCharacter));
		ActiveDialog = Dialog;
		Dialog->SetOnWindowClosed(FOnWindowClosed::CreateLambda([](const TSharedRef<SWindow>& ClosedWindow)
			{
				const TSharedRef<SAnimGenOfflineAddCharacterDialog> ClosedDialog = StaticCastSharedRef<SAnimGenOfflineAddCharacterDialog>(ClosedWindow);
				ClosedDialog->OnAddCharacter.Unbind();
				if (ActiveDialog.Pin() == ClosedWindow)
				{
					ActiveDialog.Reset();
				}
			}));
		const TSharedPtr<SWindow> ParentWindow = FGlobalTabmanager::Get()->GetRootWindow();
		if (ParentWindow.IsValid())
		{
			SlateApplication.AddWindowAsNativeChild(Dialog, ParentWindow.ToSharedRef());
		}
		else
		{
			SlateApplication.AddWindow(Dialog);
		}
		Dialog->StartInitialization();
		return Dialog;
	}
} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
