// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Customizations/MoviePipelineBasicConfigCustomization.h"
#include "Customizations/MoviePipelineCustomizationUtils.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieRenderGraphEditorSettings.h"
#include "Graph/MovieGraphQuickRenderEditorWorld.h"
#include "Graph/MovieGraphQuickRenderSettings.h"
#include "IDetailCustomization.h"
#include "IDetailGroup.h"
#include "ISettingsModule.h"
#include "Modules/ModuleManager.h"
#include "MovieGraphCustomizationUtils.h"
#include "MoviePipelineBasicConfig.h"
#include "MoviePipelineBasicConfigUtils.h"
#include "MoviePipelineQueue.h"
#include "MoviePipelineQuickRenderUIState.h"
#include "MoviePipelineUtils.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "UObject/Package.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MoviePipelineQuickRenderSettings"

/** Customize how properties for QuickRenderSettings appear in the details panel. */
class FMovieGraphQuickRenderSettingsCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShared<FMovieGraphQuickRenderSettingsCustomization>();
	}

	virtual ~FMovieGraphQuickRenderSettingsCustomization() override = default;

	virtual void PendingDelete() override
	{
		// Unregister delegates. It's important to do this in PendingDelete() vs the destructor because the destructor is not called before the next
		// details panel is created (via ForceRefreshDetails()), leading to an exponential increase in the number of delegates registered.
		
		UPackage::PackageSavedWithContextEvent.RemoveAll(this);

		if (QuickRenderModeSettings.IsValid())
		{
			QuickRenderModeSettings->OnGraphChangedDelegate.RemoveAll(this);
		}
	}

protected:
	//~ Begin IDetailCustomization interface
	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& InDetailBuilder) override
	{
		DetailBuilder = InDetailBuilder.Get();
		CustomizeDetails(*InDetailBuilder);
	}

	void RefreshLayout(const FString&, UPackage*, FObjectPostSaveContext) const
	{
		DetailBuilder->ForceRefreshDetails();

		// Refresh the variable assignments (since the variables within the graph may have changed, thus the variable assignments need to be updated)
		if (QuickRenderModeSettings.IsValid() && QuickRenderModeSettings->GetConfigurationType() == EMovieGraphQuickRenderConfigurationType::Graph)
		{
			MoviePipeline::RefreshVariableAssignments(QuickRenderModeSettings->GraphPreset.LoadSynchronous(), QuickRenderModeSettings->GraphVariableAssignments, QuickRenderModeSettings.Get());
		}
	}

	void RefreshLayout() const
	{
		// Note: The settings object will take care of refreshing variable assignments on itself in the case where the graph preset asset is updated to be a different asset
		DetailBuilder->ForceRefreshDetails();
	}

	void AddConfigurationTypeRow(IDetailLayoutBuilder& InDetailBuilder) const
	{
		IDetailLayoutBuilder* CachedBuilder = DetailBuilder;
		const TWeakObjectPtr<UMovieGraphQuickRenderModeSettings> WeakQuickRenderSettings = QuickRenderModeSettings;

		const TSharedRef<SWidget> ConfigButtonBox =
			SNew(SSegmentedControl<EMovieGraphQuickRenderConfigurationType>)
			.Style(&UE::MovieRenderPipelineEditor::Private::GetConfigModeSegmentedControlStyle())
			.Value_Lambda([this]()
			{
				return QuickRenderModeSettings.IsValid()
					? QuickRenderModeSettings->GetConfigurationType()
					: EMovieGraphQuickRenderConfigurationType::Basic;
			})
			.OnValueChanged_Lambda([this](const EMovieGraphQuickRenderConfigurationType NewType)
			{
				if (QuickRenderModeSettings.IsValid())
				{
					FScopedTransaction Transaction(LOCTEXT("SetQuickRenderConfigurationType_Transaction", "Set Quick Render Configuration Type"));
					QuickRenderModeSettings->SetConfigurationType(NewType);
					DetailBuilder->ForceRefreshDetails();
				}
			})
			+ SSegmentedControl<EMovieGraphQuickRenderConfigurationType>::Slot(EMovieGraphQuickRenderConfigurationType::Basic)
				.Text(LOCTEXT("ConfigType_Basic", "Basic"))
			+ SSegmentedControl<EMovieGraphQuickRenderConfigurationType>::Slot(EMovieGraphQuickRenderConfigurationType::Graph)
				.Text(LOCTEXT("ConfigType_Graph", "Graph"));

		const TSharedRef<SWidget> BasicSaveMenu = SNew(SComboButton)
			.Visibility_Lambda([WeakQuickRenderSettings]()
			{
				return WeakQuickRenderSettings.IsValid() && WeakQuickRenderSettings->GetConfigurationType() == EMovieGraphQuickRenderConfigurationType::Basic
					? EVisibility::Visible
					: EVisibility::Collapsed;
			})
			.OnGetMenuContent_Lambda([WeakQuickRenderSettings, CachedBuilder]() -> TSharedRef<SWidget>
			{
				FMenuBuilder MenuBuilder(true, nullptr);

				MenuBuilder.BeginSection(NAME_None, LOCTEXT("SaveGraphSection", "Save Movie Render Graph"));
				{
					MenuBuilder.AddMenuEntry(
						LOCTEXT("SaveAsGraphConfig", "Save As Movie Render Graph Config..."),
						FText(),
						FSlateIcon(),
						FUIAction(FExecuteAction::CreateLambda([WeakQuickRenderSettings, CachedBuilder]()
						{
							UMovieGraphQuickRenderModeSettings* Settings = WeakQuickRenderSettings.Get();
							if (!Settings)
							{
								return;
							}

							const UMoviePipelineBasicConfig* BasicConfig = Settings->GetBasicConfig();
							if (!BasicConfig)
							{
								return;
							}

							UMoviePipelineBasicConfig* BasicConfigCopy = DuplicateObject(BasicConfig, GetTransientPackage());

							UMovieGraphConfig* SavedGraph = nullptr;
							if (UE::MovieRenderPipelineEditor::Private::SaveBasicConfigAsGraphConfig(BasicConfigCopy, SavedGraph))
							{
								FScopedTransaction Transaction(LOCTEXT("SaveQuickRenderBasicAsGraph_Transaction", "Save Quick Render Basic Config as Graph Config"));
								Settings->Modify();
								Settings->GraphPreset = SavedGraph;
								Settings->SetConfigurationType(EMovieGraphQuickRenderConfigurationType::Graph);
								Settings->OnGraphChangedDelegate.Broadcast();
								CachedBuilder->ForceRefreshDetails();
							}
						}))
					);
				}
				MenuBuilder.EndSection();

				return MenuBuilder.MakeWidget();
			})
			.ButtonContent()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0, 0, 4, 0)
				[
					SNew(SImage)
					.Image(FAppStyle::Get().GetBrush("AssetEditor.SaveAsset"))
					.DesiredSizeOverride(FVector2D(16.f, 16.f))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.TextStyle(FAppStyle::Get(), "SmallText")
					.Text(LOCTEXT("SaveBasicButton", "Save..."))
				]
			];

		const TSharedRef<SWidget> GraphConfigPicker = SNew(SObjectPropertyEntryBox)
			.Visibility_Lambda([WeakQuickRenderSettings]()
			{
				return WeakQuickRenderSettings.IsValid() && WeakQuickRenderSettings->GetConfigurationType() == EMovieGraphQuickRenderConfigurationType::Graph
					? EVisibility::Visible
					: EVisibility::Collapsed;
			})
			.AllowedClass(UMovieGraphConfig::StaticClass())
			.ObjectPath_Lambda([WeakQuickRenderSettings]() -> FString
			{
				if (WeakQuickRenderSettings.IsValid() && !WeakQuickRenderSettings->GraphPreset.IsNull())
				{
					return WeakQuickRenderSettings->GraphPreset.ToSoftObjectPath().ToString();
				}

				return FString();
			})
			.OnObjectChanged_Lambda([WeakQuickRenderSettings](const FAssetData& AssetData)
			{
				UMovieGraphQuickRenderModeSettings* Settings = WeakQuickRenderSettings.Get();
				if (!Settings)
				{
					return;
				}

				FScopedTransaction Transaction(LOCTEXT("SetQuickRenderGraphPreset_Transaction", "Set Quick Render Graph Preset"));
				Settings->Modify();
				Settings->GraphPreset = Cast<UMovieGraphConfig>(AssetData.GetAsset());
				Settings->PostEditChange();
				UMovieGraphQuickRenderModeSettings::RefreshVariableAssignments(Settings);
				Settings->OnGraphChangedDelegate.Broadcast();
			})
			.AllowClear(true)
			.DisplayThumbnail(false);

		IDetailCategoryBuilder& ConfigurationCategory = InDetailBuilder.EditCategory("Configuration");
		ConfigurationCategory.AddCustomRow(LOCTEXT("ConfigurationTypeFilter", "Configuration"))
			.NameContent()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("ConfigurationTypeLabel", "Configuration"))
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
			.ValueContent()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 2, 0, 4)
				[
					ConfigButtonBox
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					BasicSaveMenu
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					GraphConfigPicker
				]
			];
	}

	void AddConfigurationPropertyRows(IDetailLayoutBuilder& InDetailBuilder) const
	{
		IDetailCategoryBuilder& ConfigurationCategory = InDetailBuilder.EditCategory("Configuration");
		const UMovieRenderGraphEditorSettings* EditorSettings = GetDefault<UMovieRenderGraphEditorSettings>();

		const TSharedRef<IPropertyHandle> AuthorProperty =
			InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphQuickRenderModeSettings, Author), UMovieGraphQuickRenderModeSettings::StaticClass());
		InDetailBuilder.HideProperty(AuthorProperty);
		if (EditorSettings->bShowQuickRenderAuthor)
		{
			ConfigurationCategory.AddProperty(AuthorProperty);
		}

		const TSharedRef<IPropertyHandle> CommentProperty =
			InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphQuickRenderModeSettings, Comment), UMovieGraphQuickRenderModeSettings::StaticClass());
		InDetailBuilder.HideProperty(CommentProperty);
		if (EditorSettings->bShowQuickRenderComment)
		{
			ConfigurationCategory.AddProperty(CommentProperty);
		}

		const TSharedRef<IPropertyHandle> GraphPresetProperty =
			InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphQuickRenderModeSettings, GraphPreset), UMovieGraphQuickRenderModeSettings::StaticClass());
		InDetailBuilder.HideProperty(GraphPresetProperty);

		const TSharedRef<IPropertyHandle> PostRenderBehaviorProperty =
			InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphQuickRenderModeSettings, PostRenderBehavior), UMovieGraphQuickRenderModeSettings::StaticClass());
		InDetailBuilder.HideProperty(PostRenderBehaviorProperty);
		IDetailPropertyRow& PostRenderBehaviorRow = ConfigurationCategory.AddProperty(PostRenderBehaviorProperty);
		AddPostRenderPlayOptionsButton(&PostRenderBehaviorRow);
	}

	TAttribute<bool> GetFrameRangePropertiesEnabledAttribute() const
	{
		return TAttribute<bool>::CreateLambda([]() -> bool
		{
			const EMovieGraphQuickRenderMode CurrentWindowRenderMode = FMoviePipelineQuickRenderUIState::GetWindowQuickRenderMode();
			
			// Enabling the frame range properties only makes sense for modes that can render more than one frame.
			const bool bNewEnableState =
				(CurrentWindowRenderMode == EMovieGraphQuickRenderMode::CurrentSequence)
				|| (CurrentWindowRenderMode == EMovieGraphQuickRenderMode::UseViewportCameraInSequence);

			return bNewEnableState;
		});
	}

	TAttribute<EVisibility> GetCustomFrameRangeRowVisibilityAttribute() const
	{
		return TAttribute<EVisibility>::CreateLambda([this]() -> EVisibility
		{
			return QuickRenderModeSettings.IsValid() && QuickRenderModeSettings->FrameRangeType == EMovieGraphQuickRenderFrameRangeType::Custom
				? EVisibility::Visible
				: EVisibility::Collapsed;
		});
	}

	void UpdateFrameRangePropertyEnableState() const
	{
		const TAttribute<bool> IsEnabledAttr = GetFrameRangePropertiesEnabledAttribute();

		const TSharedRef<IPropertyHandle> FrameRangeTypeProperty =
			DetailBuilder->GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphQuickRenderModeSettings, FrameRangeType), UMovieGraphQuickRenderModeSettings::StaticClass());

		DetailBuilder->EditDefaultProperty(FrameRangeTypeProperty)->IsEnabled(IsEnabledAttr);
	}

	void AddCustomFrameRangePropertyRow(
		IDetailLayoutBuilder& InDetailBuilder,
		const FName ValuePropertyName) const
	{
		const TSharedRef<IPropertyHandle> ValueProperty =
			InDetailBuilder.GetProperty(ValuePropertyName, UMovieGraphQuickRenderModeSettings::StaticClass());

		IDetailPropertyRow* ValueRow = InDetailBuilder.EditDefaultProperty(ValueProperty);
		if (!ValueRow)
		{
			return;
		}

		ValueRow->Visibility(GetCustomFrameRangeRowVisibilityAttribute());
		ValueRow->IsEnabled(GetFrameRangePropertiesEnabledAttribute());
	}

	void AddCustomFrameRangePropertyRows(IDetailLayoutBuilder& InDetailBuilder) const
	{
		AddCustomFrameRangePropertyRow(
			InDetailBuilder,
			GET_MEMBER_NAME_CHECKED(UMovieGraphQuickRenderModeSettings, CustomStartFrame));

		AddCustomFrameRangePropertyRow(
			InDetailBuilder,
			GET_MEMBER_NAME_CHECKED(UMovieGraphQuickRenderModeSettings, CustomEndFrame));
	}

	// Adds a button next to the post-render behavior drop-down to open the editor preferences that dictate how media is played back.
	void AddPostRenderPlayOptionsButton(IDetailPropertyRow* PostRenderBehaviorRow) const
	{
		if (!PostRenderBehaviorRow)
		{
			return;
		}

		TSharedPtr<SWidget> NameWidget;
		TSharedPtr<SWidget> ValueWidget;
		PostRenderBehaviorRow->GetDefaultWidgets(NameWidget, ValueWidget);

		PostRenderBehaviorRow->CustomWidget()
		.NameContent()
		[
			NameWidget.ToSharedRef()
		]
		.ValueContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				ValueWidget.ToSharedRef()
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Center)
			.Padding(5.f, 0, 0, 0)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
				.ContentPadding(0)
				.OnClicked_Lambda([]()
				{
					FModuleManager::LoadModuleChecked<ISettingsModule>("Settings").ShowViewer("Editor", "Plugins", "MovieRenderGraphEditorSettings");
					
					return FReply::Handled();
				})
				.ToolTipText(LOCTEXT("OpenPlaybackPrefs_Tooltip", "Open up the playback preferences which apply to the 'Play Render Output' option."))
				[
					SNew(SImage)
					.ColorAndOpacity(FSlateColor::UseForeground())
					.Image(FAppStyle::Get().GetBrush("EditorPreferences.TabIcon"))
					.DesiredSizeOverride(FVector2D(16.f, 16.f))
				]
			]
		];
	}

	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override
	{
		// Refresh the customization every time a save happens. Use this opportunity to update the variables in the UI. We could update the UI before
		// a save occurs, but this would be very difficult to get right when multiple subgraphs are involved.
		UPackage::PackageSavedWithContextEvent.AddSP(this, &FMovieGraphQuickRenderSettingsCustomization::RefreshLayout);
		
		TArray<TWeakObjectPtr<UObject>> ObjectsBeingCustomized;
		InDetailBuilder.GetObjectsBeingCustomized(ObjectsBeingCustomized);

		if (ObjectsBeingCustomized.IsEmpty() || (ObjectsBeingCustomized.Num() > 1))
		{
			return;
		}

		QuickRenderModeSettings = Cast<UMovieGraphQuickRenderModeSettings>(ObjectsBeingCustomized[0]);
		if (!QuickRenderModeSettings.IsValid())
		{
			return;
		}

		// Hide the original assignments property (since it presents an asset picker).
		const TSharedRef<IPropertyHandle> GraphVariableAssignmentsProperty =
			InDetailBuilder.GetProperty(TEXT("GraphVariableAssignments"), UMovieGraphQuickRenderModeSettings::StaticClass());
		InDetailBuilder.HideProperty(GraphVariableAssignmentsProperty);

		AddConfigurationTypeRow(InDetailBuilder);
		AddConfigurationPropertyRows(InDetailBuilder);
		AddApplyViewportLookProperties(InDetailBuilder);
		AddCustomFrameRangePropertyRows(InDetailBuilder);

		// Update the enable state of the frame range properties to react to changes in the quick render mode setting
		UpdateFrameRangePropertyEnableState();

		// Refresh the UI if the graph preset changes (so the new variable assignments are displayed).
		QuickRenderModeSettings->OnGraphChangedDelegate.AddSP(this, &FMovieGraphQuickRenderSettingsCustomization::RefreshLayout);

		// Set up the category for variable assignments.
		IDetailCategoryBuilder& PrimaryGraphVariablesCategory = InDetailBuilder.EditCategory(
			"PrimaryGraphVariables", LOCTEXT("PrimaryGraphVariablesCategory", "Primary Graph Variables"));

		// Get the other categories for sort-order purposes.
		IDetailCategoryBuilder& ConfigurationCategory = InDetailBuilder.EditCategory("Configuration");
		IDetailCategoryBuilder& QuickRenderCategory = InDetailBuilder.EditCategory("Quick Render");

		// Set the variable assignments category as hidden by default, and add the variable assignments. Individual categories will be made visible if variables are added under them.
		PrimaryGraphVariablesCategory.SetCategoryVisibility(false);
		const UMovieRenderGraphEditorSettings* EditorSettings = GetDefault<UMovieRenderGraphEditorSettings>();
		if (QuickRenderModeSettings->GetConfigurationType() == EMovieGraphQuickRenderConfigurationType::Graph)
		{
			UE::MovieRenderPipelineEditor::Private::AddVariableAssignments(QuickRenderModeSettings->GraphVariableAssignments, PrimaryGraphVariablesCategory, DetailBuilder);
		}
		else if (UMoviePipelineBasicConfig* BasicConfig = QuickRenderModeSettings->GetBasicConfig())
		{
			if (EditorSettings->bShowQuickRenderBasicConfigOutput)
			{
				UE::MovieRenderPipelineEditor::Private::AddBasicConfigOutputTypeProperties(
					InDetailBuilder,
					BasicConfig,
					/*bIsShot=*/false,
					/*bShowFrameRangeProperties=*/false,
					UE::MovieRenderPipelineEditor::Private::EMoviePipelineBasicConfigCustomizationContext::QuickRender);
			}

			if (EditorSettings->bShowQuickRenderBasicConfigRendering)
			{
				UE::MovieRenderPipelineEditor::Private::AddBasicConfigRenderingProperties(InDetailBuilder, BasicConfig, /*bIsShot=*/false);
			}
		}

		// Give the categories a specific ordering.
		int32 SortOrder = 0;
		ConfigurationCategory.SetSortOrder(SortOrder);
		QuickRenderCategory.SetSortOrder(++SortOrder);
		if (QuickRenderModeSettings->GetConfigurationType() == EMovieGraphQuickRenderConfigurationType::Basic)
		{
			if (EditorSettings->bShowQuickRenderBasicConfigOutput)
			{
				InDetailBuilder.EditCategory("Output").SetSortOrder(++SortOrder);
			}

			if (EditorSettings->bShowQuickRenderBasicConfigRendering)
			{
				InDetailBuilder.EditCategory("Rendering").SetSortOrder(++SortOrder);
			}
		}
		else
		{
			PrimaryGraphVariablesCategory.SetSortOrder(++SortOrder);
		}
	}
	//~ End IDetailCustomization interface

	void AddApplyViewportLookProperties(IDetailLayoutBuilder& InDetailBuilder) const
	{
		IDetailCategoryBuilder& QuickRenderCategory = InDetailBuilder.EditCategory("Quick Render", LOCTEXT("QuickRenderCategory", "Quick Render"));
		const TSharedRef<IPropertyHandle> ExecutionModeProperty = InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphQuickRenderModeSettings, ExecutionMode));
		if (UE::MovieRenderPipeline::Private::IsQuickRenderEditorWorldModeEnabled())
		{
			QuickRenderCategory.AddProperty(ExecutionModeProperty);
		}
		else
		{
			InDetailBuilder.HideProperty(ExecutionModeProperty);
		}

		const TSharedRef<IPropertyHandle> FlagsProperty =
			InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphQuickRenderModeSettings, ViewportLookFlags), UMovieGraphQuickRenderModeSettings::StaticClass());
		InDetailBuilder.HideProperty(FlagsProperty);

		const TSharedRef<SWrapBox> ButtonBox = SNew(SWrapBox)
			// Avoid an over-wrapped first prepass before UseAllottedSize has ticked in virtualized details views.
			.PreferredSize(2000.f)
			.UseAllottedSize(true);

		const TArray<TPair<FText, EMovieGraphQuickRenderViewportLookFlags>> Options = {
			{ LOCTEXT("OcioPill", "OCIO"), EMovieGraphQuickRenderViewportLookFlags::Ocio },
			{ LOCTEXT("ShowFlagsPill", "Show Flags"), EMovieGraphQuickRenderViewportLookFlags::ShowFlags },
			{ LOCTEXT("ViewModePill", "View Mode"), EMovieGraphQuickRenderViewportLookFlags::ViewMode },
			{ LOCTEXT("VisibilityPill", "Visibility"), EMovieGraphQuickRenderViewportLookFlags::Visibility },
			{ LOCTEXT("EditorOnlyPill", "Editor Only Actors"), EMovieGraphQuickRenderViewportLookFlags::EditorOnlyActors },
		};

		for (const TPair<FText, EMovieGraphQuickRenderViewportLookFlags>& Option : Options)
		{
			const EMovieGraphQuickRenderViewportLookFlags Flag = Option.Value;
			ButtonBox->AddSlot()
			.Padding(0, 0, 5, 2)
			[
				SNew(SCheckBox)
				.Style(FAppStyle::Get(), "DetailsView.SectionButton")
				.IsChecked_Lambda([this, Flag]()
				{
					if (!QuickRenderModeSettings.IsValid())
					{
						return ECheckBoxState::Unchecked;
					}
					return EnumHasAnyFlags(static_cast<EMovieGraphQuickRenderViewportLookFlags>(QuickRenderModeSettings->ViewportLookFlags), Flag)
						? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([this, Flag](ECheckBoxState NewState)
				{
					if (UMovieGraphQuickRenderModeSettings* Settings = QuickRenderModeSettings.Get())
					{
						FScopedTransaction Transaction(LOCTEXT("ChangeViewportLookFlags", "Change Apply Viewport Look Flags"));
						Settings->Modify();
						
						if (NewState == ECheckBoxState::Checked)
						{
							Settings->ViewportLookFlags |= static_cast<int32>(Flag);
						}
						else
						{
							Settings->ViewportLookFlags &= ~static_cast<int32>(Flag);
						}
						
						// Zero active options is allowed
						Settings->PostEditChange();
					}
				})
				[
					SNew(STextBlock)
					.Text(Option.Key)
					.TextStyle(FAppStyle::Get(), "SmallText")
				]
			];
		}

		QuickRenderCategory.AddCustomRow(LOCTEXT("ApplyViewportLookFilter", "Apply Viewport Look"))
		.NameContent()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ApplyViewportLookLabel", "Apply Viewport Look"))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		.ValueContent()
		.HAlign(HAlign_Fill)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				ButtonBox
			]
		];
	}

private:
	/** The details builder associated with the customization. */
	IDetailLayoutBuilder* DetailBuilder = nullptr;

	/** The quick render mode settings being displayed. */
	TWeakObjectPtr<UMovieGraphQuickRenderModeSettings> QuickRenderModeSettings = nullptr;
};


#undef LOCTEXT_NAMESPACE
