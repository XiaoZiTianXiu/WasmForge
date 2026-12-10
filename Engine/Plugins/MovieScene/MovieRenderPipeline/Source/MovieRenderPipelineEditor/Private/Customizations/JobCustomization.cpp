// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/JobCustomization.h"

#include "Customizations/MoviePipelineCustomizationUtils.h"
#include "Customizations/MoviePipelineBasicConfigCustomization.h"

// MovieRenderPipeline
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphCustomizationUtils.h"
#include "MoviePipelineBasicConfig.h"
#include "MoviePipelineEditorBlueprintLibrary.h"
#include "MoviePipelinePrimaryConfig.h"
#include "MoviePipelineQueue.h"
#include "Widgets/MoviePipelineQueuePanelUtils.h"
#include "Widgets/SMoviePipelineQueueEditor.h"

// Engine / PropertyEditor
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailPropertyRow.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyHandle.h"

// Framework
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

// Slate / Widgets
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MoviePipelineEditor"

TSharedRef<IDetailCustomization> FJobDetailsCustomization::MakeInstance()
{
	return MakeShared<FJobDetailsCustomization>();
}

void FJobDetailsCustomization::PendingDelete()
{
	// Unregister delegates. It's important to do this in PendingDelete() vs the destructor because the destructor is not called before the next
	// details panel is created (via ForceRefreshDetails()), leading to an exponential increase in the number of delegates registered.

	UPackage::PackageSavedWithContextEvent.RemoveAll(this);

	if (SelectedJob.IsValid())
	{
		SelectedJob->OnJobGraphPresetChanged.RemoveAll(this);
		SelectedJob->OnJobConfigModeChanged.RemoveAll(this);
	}

	if (SelectedShot.IsValid())
	{
		SelectedShot->OnShotGraphPresetChanged.RemoveAll(this);
	}
}

void FJobDetailsCustomization::CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& InDetailBuilder)
{
	DetailBuilder = InDetailBuilder.Get();
	CustomizeDetails(*InDetailBuilder);
}

void FJobDetailsCustomization::RefreshLayout(const FString&, UPackage*, FObjectPostSaveContext) const
{
	if (DetailBuilder) { DetailBuilder->ForceRefreshDetails(); }
}

void FJobDetailsCustomization::RefreshLayout(UMoviePipelineExecutorShot*, UMovieGraphConfig*) const
{
	if (DetailBuilder) { DetailBuilder->ForceRefreshDetails(); }
}

void FJobDetailsCustomization::RefreshLayout(UMoviePipelineExecutorJob*, UMovieGraphConfig*) const
{
	if (DetailBuilder) { DetailBuilder->ForceRefreshDetails(); }
}

void FJobDetailsCustomization::RefreshLayout(UMoviePipelineExecutorJob*, EMoviePipelineConfigMode) const
{
	if (DetailBuilder) { DetailBuilder->ForceRefreshDetails(); }
}

void FJobDetailsCustomization::CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder)
{
	DetailBuilder = &InDetailBuilder;

	// Refresh the customization every time a save happens. Use this opportunity to update the variables in the UI. We could update the UI before
	// a save occurs, but this would be very difficult to get right when multiple subgraphs are involved.
	UPackage::PackageSavedWithContextEvent.AddSP(this, &FJobDetailsCustomization::RefreshLayout);

	TArray<TWeakObjectPtr<UObject>> ObjectsBeingCustomized;
	InDetailBuilder.GetObjectsBeingCustomized(ObjectsBeingCustomized);

	TArray<UMoviePipelineExecutorJob*> SelectedJobs;
	TArray<UMoviePipelineExecutorShot*> SelectedShots;

	for (const TWeakObjectPtr<UObject>& SelectedObject : ObjectsBeingCustomized)
	{
		if (UMoviePipelineExecutorJob* SelectedJobTemp = Cast<UMoviePipelineExecutorJob>(SelectedObject.Get()))
		{
			SelectedJobs.Add(SelectedJobTemp);
		}
		else if (UMoviePipelineExecutorShot* SelectedShotTemp = Cast<UMoviePipelineExecutorShot>(SelectedObject.Get()))
		{
			SelectedShots.Add(SelectedShotTemp);
		}
	}

	// Hide the original assignments properties (since they present an asset picker by default) for both jobs and shots
	const TSharedRef<IPropertyHandle> JobAssignmentsProperty =
		InDetailBuilder.GetProperty(TEXT("GraphVariableAssignments"), UMoviePipelineExecutorJob::StaticClass());
	const TSharedRef<IPropertyHandle> ShotAssignmentsProperty =
		InDetailBuilder.GetProperty(TEXT("GraphVariableAssignments"), UMoviePipelineExecutorShot::StaticClass());
	const TSharedRef<IPropertyHandle> ShotPrimaryGraphAssignmentsProperty =
		InDetailBuilder.GetProperty(TEXT("PrimaryGraphVariableAssignments"), UMoviePipelineExecutorShot::StaticClass());
	InDetailBuilder.HideProperty(JobAssignmentsProperty);
	InDetailBuilder.HideProperty(ShotAssignmentsProperty);
	InDetailBuilder.HideProperty(ShotPrimaryGraphAssignmentsProperty);
	InDetailBuilder.HideProperty(
		InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMoviePipelineExecutorJob, JobName)));
	InDetailBuilder.HideProperty(
		InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMoviePipelineExecutorJob, Sequence)));

	if (!SelectedJobs.IsEmpty() && SelectedShots.IsEmpty())
	{
		const auto GetMapPath = [ObjectsBeingCustomized]()
		{
			FSoftObjectPath MapPath;
			for (int32 Index = 0; Index < ObjectsBeingCustomized.Num(); ++Index)
			{
				const UMoviePipelineExecutorJob* Job = Cast<UMoviePipelineExecutorJob>(ObjectsBeingCustomized[Index].Get());
				if (!Job || (Index > 0 && Job->Map != MapPath))
				{
					return FSoftObjectPath();
				}
				MapPath = Job->Map;
			}
			return MapPath;
		};

		// Customize the appearance of the "Job" property
		const TSharedRef<IPropertyHandle> MapProperty = InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMoviePipelineExecutorJob, Map));
		if (IDetailPropertyRow* MapRow = InDetailBuilder.EditDefaultProperty(MapProperty))
		{
			TSharedPtr<SWidget> NameWidget;
			TSharedPtr<SWidget> ValueWidget;
			FDetailWidgetRow DefaultRow;
			MapRow->GetDefaultWidgets(NameWidget, ValueWidget, DefaultRow);
			FDetailWidgetRow& CustomRow = MapRow->CustomWidget();
			CustomRow = DefaultRow;
			CustomRow
				.ValueContent()
				.MaxDesiredWidth(TOptional<float>())
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						ValueWidget.ToSharedRef()
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2.f, 0.f)
					[
						PropertyCustomizationHelpers::MakeEditButton(
							FSimpleDelegate::CreateLambda([GetMapPath]()
							{
								UE::MovieRenderPipelineEditor::Private::OpenMap(GetMapPath());
							}),
							LOCTEXT("EditJobMap", "Edit this map"),
							TAttribute<bool>::CreateLambda([GetMapPath]()
							{
								return UE::MovieRenderPipelineEditor::Private::CanOpenMap(GetMapPath());
							}))
					]
				];
		}
	}

	// Only display the customized variables UI if there is one job or shot selected
	const bool bIsPrimaryJob = (SelectedJobs.Num() == 1) && SelectedShots.IsEmpty();
	const bool bIsShot = (SelectedShots.Num() == 1) && SelectedJobs.IsEmpty();
	if (!bIsPrimaryJob && !bIsShot)
	{
		return;
	}

	// Refresh the UI if the graph preset changes (so the new variable assignments are displayed)
	if (bIsShot)
	{
		SelectedShot = SelectedShots[0];
		SelectedShot->OnShotGraphPresetChanged.AddSP(this, &FJobDetailsCustomization::RefreshLayout);

		// Also listen for changes to the primary job. Changes to the primary job can trigger an update to shot variable assignments.
		if (UMoviePipelineExecutorJob* PrimaryJob = SelectedShot->GetTypedOuter<UMoviePipelineExecutorJob>())
		{
			SelectedJob = PrimaryJob;
			SelectedJob->OnJobGraphPresetChanged.AddSP(this, &FJobDetailsCustomization::RefreshLayout);
			SelectedJob->OnJobConfigModeChanged.AddSP(this, &FJobDetailsCustomization::RefreshLayout);
		}
	}
	else
	{
		SelectedJob = SelectedJobs[0];
		SelectedJob->OnJobGraphPresetChanged.AddSP(this, &FJobDetailsCustomization::RefreshLayout);
		SelectedJob->OnJobConfigModeChanged.AddSP(this, &FJobDetailsCustomization::RefreshLayout);
	}

	// Get the Basic config (if active) so we can surface its properties later.
	UMoviePipelineBasicConfig* BasicConfig = nullptr;
	if (SelectedJob.IsValid() && SelectedJob->IsUsingBasicConfiguration())
	{
		BasicConfig = SelectedJob->GetBasicConfig();
	}

	// Set up the categories for variable assignments.
	IDetailCategoryBuilder& PrimaryGraphVariablesCategory = InDetailBuilder.EditCategory(
		"PrimaryGraphVariables", LOCTEXT("PrimaryGraphVariablesCategory", "Primary Graph Variables"));
	IDetailCategoryBuilder& PrimaryGraphVariablesShotOverridesCategory = InDetailBuilder.EditCategory(
		"PrimaryGraphVariablesShotOverrides", LOCTEXT("PrimaryGraphVariablesShotOverridesCategory", "Primary Graph Variables (shot overrides)"));
	IDetailCategoryBuilder& ShotGraphVariablesCategory = InDetailBuilder.EditCategory(
		"ShotGraphVariables", LOCTEXT("ShotGraphVariablesCategory", "Shot Graph Variables"));

	// Set all categories as hidden by default. Individual categories will be made visible if variables are added under them.
	PrimaryGraphVariablesCategory.SetCategoryVisibility(false);
	PrimaryGraphVariablesShotOverridesCategory.SetCategoryVisibility(false);
	ShotGraphVariablesCategory.SetCategoryVisibility(false);

	const bool bIsGraphMode = SelectedJob.IsValid() && SelectedJob->IsUsingGraphConfiguration();
	if (bIsGraphMode)
	{
		if (bIsShot)
		{
			UE::MovieRenderPipelineEditor::Private::AddVariableAssignments(SelectedShot->GetGraphVariableAssignments(), ShotGraphVariablesCategory, DetailBuilder);
			UE::MovieRenderPipelineEditor::Private::AddVariableAssignments(SelectedShot->GetPrimaryGraphVariableAssignments(), PrimaryGraphVariablesShotOverridesCategory, DetailBuilder);
		}
		else
		{
			UE::MovieRenderPipelineEditor::Private::AddVariableAssignments(SelectedJob->GetGraphVariableAssignments(), PrimaryGraphVariablesCategory, DetailBuilder);
		}
	}

	IDetailCategoryBuilder& MovieRenderPipelineCategory = InDetailBuilder.EditCategory("Movie Render Pipeline");

	// The Console Variable Overrides category should be collapsed by default. It's considered advanced, and most people won't need to use it.
	IDetailCategoryBuilder& ConsoleVariableOverridesCategory = InDetailBuilder.EditCategory("Console Variable Overrides");
	ConsoleVariableOverridesCategory.InitiallyCollapsed(true);

	// Add Configuration mode row (only for primary jobs, not shots).
	if (bIsPrimaryJob)
	{
		AddConfigurationModeRow(MovieRenderPipelineCategory);
	}

	// In Basic mode, surface Basic config properties organized into Output and Rendering categories.
	// For primary jobs: display the job's BasicConfig (always editable).
	// For shots: display the shot's BasicShotConfig with per-property override toggles.
	// Guard on BasicConfig pointer — the enum may indicate Basic before the object is ready.
	// ActiveConfig lifetime: held as a UPROPERTY on the job/shot, which the details panel references
	// via TWeakObjectPtr. The panel is rebuilt (ForceRefreshDetails) on any mode/preset change, so
	// these lambda captures are safe as long as the owning job/shot stays alive.
	UMoviePipelineBasicConfig* ActiveConfig = nullptr;
	if (BasicConfig && bIsPrimaryJob)
	{
		ActiveConfig = BasicConfig;
	}
	else if (BasicConfig && bIsShot && SelectedShot.IsValid())
	{
		ActiveConfig = SelectedShot->GetBasicShotConfig();
	}

	if (ActiveConfig)
	{
		UE::MovieRenderPipelineEditor::Private::AddBasicConfigProperties(InDetailBuilder, ActiveConfig, bIsShot);

		// Re-acquire categories created by the helpers above
		// (EditCategory returns the existing builder when called with the same ID).
		IDetailCategoryBuilder& OutputCategory = InDetailBuilder.EditCategory("Output");
		IDetailCategoryBuilder& RenderingCategory = InDetailBuilder.EditCategory("Rendering");

		// Give the categories a specific ordering for Basic mode.
		int32 SortOrder = 0;
		MovieRenderPipelineCategory.SetSortOrder(SortOrder);
		OutputCategory.SetSortOrder(++SortOrder);
		RenderingCategory.SetSortOrder(++SortOrder);
		ConsoleVariableOverridesCategory.SetSortOrder(++SortOrder);
	}
	else
	{
		// Give the categories a specific ordering for Graph/Legacy mode.
		int32 SortOrder = 0;
		MovieRenderPipelineCategory.SetSortOrder(SortOrder);
		PrimaryGraphVariablesCategory.SetSortOrder(++SortOrder);
		PrimaryGraphVariablesShotOverridesCategory.SetSortOrder(++SortOrder);
		ShotGraphVariablesCategory.SetSortOrder(++SortOrder);
		ConsoleVariableOverridesCategory.SetSortOrder(++SortOrder);
	}
}

void FJobDetailsCustomization::AddConfigurationModeRow(IDetailCategoryBuilder& InCategory)
{
	IDetailLayoutBuilder* CachedBuilder = DetailBuilder;
	TWeakObjectPtr<UMoviePipelineExecutorJob> WeakJob = SelectedJob;

	// Lambda to switch config mode on the selected job.
	// The OnJobConfigModeChanged delegate triggers a details panel refresh automatically.
	auto SwitchConfigMode = [WeakJob](const EMoviePipelineConfigMode NewMode)
	{
		FScopedTransaction Transaction(LOCTEXT("SetConfigMode_Transaction", "Set Configuration Mode"));
		if (UMoviePipelineExecutorJob* Job = WeakJob.Get())
		{
			if (!Job->SetConfigMode(NewMode))
			{
				// SetConfigMode fails for Graph when no graph is assigned; assign the default
				// from project settings. AssignDefaultGraphPresetToJob calls SetGraphPreset,
				// which internally switches ConfigMode to Graph.
				SMoviePipelineQueueEditor::AssignDefaultGraphPresetToJob(Job);
			}
			else if (NewMode == EMoviePipelineConfigMode::Preset)
			{
				UMoviePipelineEditorBlueprintLibrary::EnsureJobHasDefaultSettings(Job);
			}
		}
	};

	// Configuration mode segmented control.
	const TSharedRef<SWidget> ConfigButtonBox =
		SNew(SSegmentedControl<EMoviePipelineConfigMode>)
		.Style(&UE::MovieRenderPipelineEditor::Private::GetConfigModeSegmentedControlStyle())
		.Value_Lambda([WeakJob]()
		{
			if (const UMoviePipelineExecutorJob* Job = WeakJob.Get())
			{
				return Job->GetConfigMode();
			}
			return EMoviePipelineConfigMode::Preset;
		})
		.OnValueChanged_Lambda([SwitchConfigMode](const EMoviePipelineConfigMode NewMode)
		{
			SwitchConfigMode(NewMode);
		})
		+ SSegmentedControl<EMoviePipelineConfigMode>::Slot(EMoviePipelineConfigMode::Basic)
			.Text(LOCTEXT("ConfigMode_Basic", "Basic"))
		+ SSegmentedControl<EMoviePipelineConfigMode>::Slot(EMoviePipelineConfigMode::Graph)
			.Text(LOCTEXT("ConfigMode_Graph", "Graph"))
		+ SSegmentedControl<EMoviePipelineConfigMode>::Slot(EMoviePipelineConfigMode::Preset)
			.Text(LOCTEXT("ConfigMode_Preset", "Preset"));

	// Build the mode-dependent sub-widget.
	TSharedRef<SWidget> SubWidget = SNullWidget::NullWidget;

	if (SelectedJob.IsValid() && SelectedJob->GetConfigMode() == EMoviePipelineConfigMode::Basic)
	{
		// Save... combo button with menu.
		SubWidget = SNew(SComboButton)
			.OnGetMenuContent_Lambda([WeakJob, CachedBuilder]() -> TSharedRef<SWidget>
			{
				FMenuBuilder MenuBuilder(true, nullptr);

				MenuBuilder.BeginSection(NAME_None, LOCTEXT("SaveGraphSection", "Save Movie Render Graph"));
				{
					MenuBuilder.AddMenuEntry(
						LOCTEXT("SaveAsGraphConfig", "Save As Movie Render Graph Config..."),
						FText(),
						FSlateIcon(),
						FUIAction(FExecuteAction::CreateLambda([WeakJob, CachedBuilder]()
						{
							if (WeakJob.IsValid() && UMoviePipelineEditorBlueprintLibrary::SaveBasicConfigAsGraphConfig(WeakJob.Get()))
							{
								// SaveBasicConfigAsGraphConfig sets the graph preset on the job,
								// which switches the config mode to Graph.
								CachedBuilder->ForceRefreshDetails();
							}
						}))
					);
				}
				MenuBuilder.EndSection();

				MenuBuilder.BeginSection(NAME_None, LOCTEXT("SaveBasicSection", "Save Basic Config"));
				{
					MenuBuilder.AddMenuEntry(
						LOCTEXT("SaveBasicAsDefault", "Save Basic Config As Default"),
						LOCTEXT("SaveBasicAsDefaultTooltip", "Save the current Basic configuration as the default for new jobs."),
						FSlateIcon(),
						FUIAction(FExecuteAction::CreateLambda([WeakJob]()
						{
							if (const UMoviePipelineExecutorJob* Job = WeakJob.Get())
							{
								if (const UMoviePipelineBasicConfig* Config = Job->GetBasicConfig())
								{
									UMoviePipelineBasicConfig::SaveAsDefault(Config);
								}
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
	}
	else if (SelectedJob.IsValid() && SelectedJob->GetConfigMode() == EMoviePipelineConfigMode::Graph)
	{
		// Graph asset picker.
		SubWidget = SNew(SObjectPropertyEntryBox)
			.AllowedClass(UMovieGraphConfig::StaticClass())
			.ObjectPath_Lambda([WeakJob]() -> FString
			{
				if (WeakJob.IsValid())
				{
					if (const UMovieGraphConfig* Graph = WeakJob->GetGraphPreset())
					{
						return Graph->GetPathName();
					}
				}
				return FString();
			})
			.OnObjectChanged_Lambda([WeakJob, CachedBuilder](const FAssetData& AssetData)
			{
				if (WeakJob.IsValid())
				{
					WeakJob->Modify();
					WeakJob->SetGraphPreset(Cast<UMovieGraphConfig>(AssetData.GetAsset()));
					CachedBuilder->ForceRefreshDetails();
				}
			})
			.AllowClear(true)
			.DisplayThumbnail(false);
	}
	else // Preset
	{
		// Preset asset picker.
		SubWidget = SNew(SObjectPropertyEntryBox)
			.AllowedClass(UMoviePipelinePrimaryConfig::StaticClass())
			.ObjectPath_Lambda([WeakJob]() -> FString
			{
				if (WeakJob.IsValid())
				{
					if (const UMoviePipelinePrimaryConfig* Preset = WeakJob->GetPresetOrigin())
					{
						return Preset->GetPathName();
					}
				}
				return FString();
			})
			.OnObjectChanged_Lambda([WeakJob, CachedBuilder](const FAssetData& AssetData)
			{
				if (WeakJob.IsValid())
				{
					WeakJob->Modify();
					WeakJob->SetPresetOrigin(Cast<UMoviePipelinePrimaryConfig>(AssetData.GetAsset()));
					CachedBuilder->ForceRefreshDetails();
				}
			})
			.AllowClear(true)
			.DisplayThumbnail(false);
	}

	// Single "Configuration" row: buttons on top, sub-widget below.
	InCategory.AddCustomRow(LOCTEXT("ConfigTypeFilter", "Configuration"))
		.NameContent()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ConfigTypeLabel", "Configuration"))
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
				SubWidget
			]
		];
}

#undef LOCTEXT_NAMESPACE
