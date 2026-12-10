// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenEditorControllerToolkit.h"

#include "AnimGenEditorControllerMode.h"
#include "SAnimGenEditorTraining.h"
#include "SAnimGenEditorControlObject.h"

#include "AnimDatabaseEditorPreviewScene.h"
#include "AnimDatabaseEditorViewportClient.h"
#include "AnimDatabaseEditorTimeline.h"
#include "SAnimDatabaseEditorTimeline.h"

#include "AnimGenLog.h"
#include "AnimGenControl.h"
#include "AnimGenController.h"
#include "AnimGenAutoEncoder.h"
#include "AnimGenBehavior.h"

#include "AnimDatabase.h"
#include "AnimDatabaseMath.h"
#include "AnimDatabaseFrameAttribute.h"

#include "LearningArray.h"

#include "GameFramework/WorldSettings.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "PropertyEditorModule.h"
#include "PropertyCustomizationHelpers.h"
#include "AdvancedPreviewSceneModule.h"
#include "Framework/Application/SlateApplication.h"
#include "SCommonEditorViewportToolbarBase.h"
#include "SEditorViewport.h"
#include "Viewports.h"
#include "PreviewProfileController.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailGroup.h"
#include "SWarningOrErrorBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Layout/SScrollBox.h"
#include "AssetTypeCategories.h"
#include "PipInstallHelpers.h"

#include "Animation/Skeleton.h"
#include "Animation/AnimSequence.h"

#include "Misc/Guid.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "AnimGenEditorControllerToolkit"


FText UAnimGenEditorControllerAssetDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("AnimGenEditorControllerAssetDefinitionName", "Controller");
}

FLinearColor UAnimGenEditorControllerAssetDefinition::GetAssetColor() const
{
	return FColor(181, 177, 165);
}

TSoftClassPtr<UObject> UAnimGenEditorControllerAssetDefinition::GetAssetClass() const
{
	return UAnimGenController::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAnimGenEditorControllerAssetDefinition::GetAssetCategories() const
{
	static const auto Categories = { FAssetCategoryPath(EAssetCategoryPaths::Animation, LOCTEXT("AnimGenControllerAssetDefinitionMenu", "AnimGen")) };
	return Categories;
}

EAssetCommandResult UAnimGenEditorControllerAssetDefinition::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	FPythonScriptInitHelper::InitPythonAndPipInstall(FSimpleDelegate::CreateLambda([
		OpenArgs = FAssetOpenArgs(OpenArgs),
		// Taking a copy of OpenArgs.Assets as it's a TArrayView and this callback outlives the view
		OpenAssetsData = TArray<FAssetData>(OpenArgs.Assets)]()
		{
			FAssetArgs WrappedArgs(OpenAssetsData);
			for (UAnimGenController* Asset : WrappedArgs.LoadObjects<UAnimGenController>())
			{
				TSharedRef<UE::AnimGen::Editor::FControllerToolkit> NewEditor(new UE::AnimGen::Editor::FControllerToolkit());
				NewEditor->InitAssetEditor(OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, Asset);
			}
		}),
		FSimpleDelegate::CreateLambda([]()
			{
				UE_LOGF(LogAnimGen, Warning, "AnimGen Controller toolkit may not function properly without Python enabled");
			}));

	return EAssetCommandResult::Handled;
}

UAnimGenControllerEditorFactory::UAnimGenControllerEditorFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UAnimGenController::StaticClass();
}

UObject* UAnimGenControllerEditorFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UAnimGenController>(InParent, Name, Flags | RF_Transactional);
}

bool UAnimGenControllerEditorFactory::ShouldShowInNewMenu() const
{
	return true;
}

bool UAnimGenControllerEditorFactory::ConfigureProperties()
{
	return true;
}

FText UAnimGenControllerEditorFactory::GetDisplayName() const
{
	return LOCTEXT("AnimGenControllerEditorAsset_DisplayName", "Controller");
}

uint32 UAnimGenControllerEditorFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Animation;
}

FText UAnimGenControllerEditorFactory::GetToolTip() const
{
	return LOCTEXT("AnimGenAControllerEditorAsset_Tooltip", "Asset for training a model which can create animation following a provided behavior.");
}

FString UAnimGenControllerEditorFactory::GetDefaultNewAssetName() const
{
	return FString(TEXT("AGC_NewAnimGenController"));
}

const TArray<FText>& UAnimGenControllerEditorFactory::GetMenuCategorySubMenus() const
{
	static TArray<FText> SubMenus{ LOCTEXT("SubMenuAnimGen", "AnimGen") };
	return SubMenus;
}

namespace UE::AnimGen::Editor
{
	TSharedRef<IDetailCustomization> FControllerTrainingSettingsDetails::MakeInstance()
	{
		return MakeShared<FControllerTrainingSettingsDetails>();
	}

	void FControllerTrainingSettingsDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
	{
		// Get the UAnimGenControllerTrainingSettings object we are associated with

		TArray<TWeakObjectPtr<UObject>> Objects;
		DetailBuilder.GetObjectsBeingCustomized(Objects);
		if (Objects.Num() != 1) { return; }

		UAnimGenControllerTrainingSettings* TrainingSettings = StaticCast<UAnimGenControllerTrainingSettings*>(Objects[0].Pin().Get());
		if (!TrainingSettings) { return; }

		// Reset the selected items since we are re-drawing the UI

		SelectedItems.Reset();

		// Data Category

		IDetailCategoryBuilder& DataCategory = DetailBuilder.EditCategory("Data", LOCTEXT("DataCategory", "Data"), ECategoryPriority::Important);
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenControllerTrainingSettings, Database), UAnimGenControllerTrainingSettings::StaticClass());
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenControllerTrainingSettings, FrameRanges), UAnimGenControllerTrainingSettings::StaticClass());
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenControllerTrainingSettings, AutoEncoder), UAnimGenControllerTrainingSettings::StaticClass());
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenControllerTrainingSettings, Behavior), UAnimGenControllerTrainingSettings::StaticClass());

		if (TrainingSettings->Database.Get() &&
			TrainingSettings->Behavior && (
			!TrainingSettings->ControlSchema.IsValid() || 
			!TrainingSettings->ControlSchema.IsElementValid(TrainingSettings->ControlSchemaElement)))
		{
			FDetailWidgetRow& NeedsReimportErrorRow = DataCategory.AddCustomRow(LOCTEXT("InvalidBehaviorWarning", "Error"))
				.WholeRowContent()
				[
					SNew(SBox)
						.Padding(FMargin(0.0f, 4.0f))
						[
							SNew(SWarningOrErrorBox)
								.MessageStyle(EMessageStyle::Error)
								.Message(LOCTEXT("InvalidBehaviorErrorMessage",
									"Behavior is invalid."))
						]
				];
		}

		IDetailCategoryBuilder& ControlSetsCategory = DetailBuilder.EditCategory("ControlSets", LOCTEXT("ControlSetsCategory", "Control Sets"), ECategoryPriority::Important);

		// Add the ListView 

		if (TrainingSettings->QueryEntries.Num() > 0)
		{
			// Make the ListView used to render the FQueryEntry array

			SAssignNew(ListView, SListView<TSharedPtr<AnimDatabase::Editor::FQueryEntry>>)
				.ListItemsSource(&TrainingSettings->QueryEntries)
				.OnGenerateRow(this, &FControllerTrainingSettingsDetails::OnGenerateRow)
				.OnSelectionChanged(this, &FControllerTrainingSettingsDetails::OnSelectionChanged)
				.HeaderRow(
					SNew(SHeaderRow)
					+ SHeaderRow::Column("Icon")
					.DefaultLabel(FText::GetEmpty())
					.FixedWidth(42.0f)
					.HAlignCell(EHorizontalAlignment::HAlign_Center)
					+ SHeaderRow::Column("Sequence")
					.DefaultLabel(LOCTEXT("ColumnLabelAnimSequence", "Anim Sequence"))
					.FillWidth(0.7f)
					+ SHeaderRow::Column("Start")
					.DefaultLabel(LOCTEXT("ColumnLabelStart", "Start"))
					.FillWidth(0.1f)
					+ SHeaderRow::Column("Stop")
					.DefaultLabel(LOCTEXT("ColumnLabelStop", "Stop"))
					.FillWidth(0.1f)
					+ SHeaderRow::Column("Mirrored")
					.DefaultLabel(LOCTEXT("ColumnLabelMirrored", "Mirrored"))
					.FillWidth(0.05f)
				);

			// Select first entry if we are re-drawing the UI

			ListView->SetSelection(TrainingSettings->QueryEntries[0]);

			// Add to UI

			ControlSetsCategory.AddCustomRow(LOCTEXT("CategoryRanges", "Ranges"))
				.WholeRowContent()
				[
					SNew(SBox)
					// We need to set the list view to a fixed maximum height otherwise it will fill the whole details panel. Unfortunately the 
					// scroll bar of the details panel will get messed up if we make this too large and this is a wont-fix right now (UE-40387)
					// we therefore try to limit the size a bit even if this is annoying for users.
					.MaxDesiredHeight(500.0f)
					[
						ListView.ToSharedRef()
					]
				];

			// Re-set selection

			TArray<TSharedPtr<AnimDatabase::Editor::FQueryEntry>, TInlineAllocator<16>> ResetSelectedItems;
			for (const TSharedPtr<AnimDatabase::Editor::FQueryEntry>& Item : ListView->GetItems())
			{
				if (Item->bIsSelected)
				{
					ResetSelectedItems.Add(Item);
				}
			}
			ListView->SetItemSelection(ResetSelectedItems, true);
		}
		else
		{
			// Write out message instead of query returned no ranges

			ControlSetsCategory.AddCustomRow(LOCTEXT("CategoryRanges", "Ranges"))
				.WholeRowContent()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(
						TrainingSettings->Database.IsNull() ? LOCTEXT("NoDatabase", "No Training Database Provided") :
						!TrainingSettings->Database.Get() ? LOCTEXT("LoadingDatabase", "Loading Training Database...") :
						!TrainingSettings->AutoEncoder.Get() ? LOCTEXT("LoadingAutoEncoder", "Loading Training AutoEncoder...") :
						LOCTEXT("EmptyRanges", "No Control Sets returned by Behavior"))
				];
		}
	}

	void FControllerTrainingSettingsDetails::OnSelectionChanged(TSharedPtr<AnimDatabase::Editor::FQueryEntry> SelectedItem, ESelectInfo::Type SelectInfo)
	{
		ListView->GetSelectedItems(SelectedItems);
		for (const TSharedPtr<AnimDatabase::Editor::FQueryEntry>& Item : ListView->GetItems())
		{
			Item->bIsSelected = SelectedItems.Contains(Item);
		}
	}

	TSharedRef<ITableRow> FControllerTrainingSettingsDetails::OnGenerateRow(TSharedPtr<AnimDatabase::Editor::FQueryEntry> Item, const TSharedRef<STableViewBase>& OwnerTable)
	{
		class SFilterMultiColumnRow : public SMultiColumnTableRow<TSharedPtr<AnimDatabase::Editor::FQueryEntry>>
		{
		public:
			SLATE_BEGIN_ARGS(SFilterMultiColumnRow) {}
				SLATE_ARGUMENT(TSharedPtr<AnimDatabase::Editor::FQueryEntry>, Item)
			SLATE_END_ARGS()

			void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView)
			{
				Item = InArgs._Item;
				SMultiColumnTableRow<TSharedPtr<AnimDatabase::Editor::FQueryEntry>>::Construct(FSuperRowType::FArguments(), InOwnerTableView);
			}

			virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
			{
				if (ColumnName == "Icon")
				{
					// Draw colored circle icon a.k.a "Range Identifier" followed by a button to browse to the sequence in the content browser
					return SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.HAlign(EHorizontalAlignment::HAlign_Center)
						.VAlign(EVerticalAlignment::VAlign_Center)
						[
							SNew(SBox)
								.MaxDesiredWidth(10.0f)
								.MaxDesiredHeight(10.0f)
								.MaxAspectRatio(1.0f)
								.MinAspectRatio(1.0f)
								[
									SNew(SImage)
										.ColorAndOpacity(Item->Color)
										.Image(FCoreStyle::Get().GetBrush("GraphEditor.PinIcon"))
								]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.HAlign(EHorizontalAlignment::HAlign_Center)
						.VAlign(EVerticalAlignment::VAlign_Center)
						.Padding(4.0f, 0.0f, 0.0f, 0.0f)
						[
							PropertyCustomizationHelpers::MakeBrowseButton(
								FSimpleDelegate::CreateSP(this, &SFilterMultiColumnRow::OnBrowseToSequence),
								LOCTEXT("BrowseToSequenceToolTip", "Browse to Anim Sequence in Content Browser"),
								Item->Sequence != nullptr)
						];
				}
				else if (ColumnName == "Sequence")
				{
					return SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.HAlign(EHorizontalAlignment::HAlign_Left)
						.VAlign(EVerticalAlignment::VAlign_Center)
						.Padding(0.0f, 1.0f, 0.0f, 1.0f)
						[
							SNew(SHyperlink).Text(FText::FromString(Item->Sequence->GetName())).OnNavigate_Lambda([this]()
								{
									GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Item->Sequence);
								})
						]
						+SHorizontalBox::Slot()
						.AutoWidth()
						.HAlign(EHorizontalAlignment::HAlign_Left)
						.VAlign(EVerticalAlignment::VAlign_Center)
						.Padding(0.0f, 1.0f, 0.0f, 1.0f)
						[
							SNew(STextBlock).Text(Item->bIsMirrored ? LOCTEXT("MirroredAddition", " (mirrored)") : FText::GetEmpty())
						];
				}
				else if (ColumnName == "Start")
				{
					return SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						//.AutoWidth()
						.HAlign(EHorizontalAlignment::HAlign_Right)
						.VAlign(EVerticalAlignment::VAlign_Center)
						.Padding(0.0f, 1.0f, 0.0f, 1.0f)
						[
							SNew(STextBlock).Text(FText::AsNumber(Item->StartFrame))
						];
				}
				else if (ColumnName == "Stop")
				{
					return SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						//.AutoWidth()
						.HAlign(EHorizontalAlignment::HAlign_Right)
						.VAlign(EVerticalAlignment::VAlign_Center)
						.Padding(0.0f, 1.0f, 0.0f, 1.0f)
						[
							SNew(STextBlock).Text(FText::AsNumber(Item->StopFrame))
						];
				}
				else if (ColumnName == "Mirrored")
				{
					return SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						//.AutoWidth()
						.HAlign(EHorizontalAlignment::HAlign_Center)
						.VAlign(EVerticalAlignment::VAlign_Center)
						.Padding(0.0f, 1.0f, 0.0f, 1.0f)
						[
							SNew(SImage).Image(FCoreStyle::Get().GetBrush("GraphEditor.AlignNodesCenter")).RenderOpacity(Item->bIsMirrored ? 1.0f : 0.0f)
						];
				}

				return SNullWidget::NullWidget;
			}

		private:
			void OnBrowseToSequence()
			{
				if (Item->Sequence)
				{
					TArray<FAssetData> Assets;
					Assets.Add(FAssetData(Item->Sequence));
					GEditor->SyncBrowserToObjects(Assets);
				}
			}

			TSharedPtr<AnimDatabase::Editor::FQueryEntry> Item;
		};

		return SNew(SFilterMultiColumnRow, OwnerTable).Item(Item);
	}


	TSharedRef<IDetailCustomization> FControllerDetails::MakeInstance()
	{
		return MakeShared<FControllerDetails>();
	}

	void FControllerDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
	{
		// Get the UAnimGenController object we are associated with

		TArray<TWeakObjectPtr<UObject>> Objects;
		DetailBuilder.GetObjectsBeingCustomized(Objects);
		if (Objects.Num() != 1) { return; }

		UAnimGenController* Controller = StaticCast<UAnimGenController*>(Objects[0].Pin().Get());
		if (!Controller) { return; }

		// Add Categories

		IDetailCategoryBuilder& ControllerCategory = DetailBuilder.EditCategory("Controller", LOCTEXT("ControllerCategory", "Controller"), ECategoryPriority::Important);
		ControllerCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenController, AutoEncoder), UAnimGenController::StaticClass());
		ControllerCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenController, FrameRate), UAnimGenController::StaticClass());

		// Check if Trained Database has been modified

		if (Controller->IsValid() && Controller->TrainingSettings->Database.Get())
		{
			const UAnimDatabase* TrainingDatabase = Controller->TrainingSettings->Database.Get();

			const FAnimDatabaseFrameRanges TrainingFrameRanges = Controller->TrainingSettings->FrameRanges ?
				UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromFunction(TrainingDatabase, UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(TrainingDatabase), Controller->TrainingSettings->FrameRanges) :
				UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(TrainingDatabase);

			if (UAnimDatabaseFrameRangesLibrary::FrameRangesContentHash(TrainingDatabase, TrainingFrameRanges) != Controller->TrainedFrameRangesContentHash)
			{
				FDetailWidgetRow& NeedsReimportErrorRow = ControllerCategory.AddCustomRow(LOCTEXT("ModifiedWarning", "Warning"))
					.WholeRowContent()
					[
						SNew(SBox)
							.Padding(FMargin(0.0f, 4.0f))
							[
								SNew(SWarningOrErrorBox)
									.MessageStyle(EMessageStyle::Warning)
									.Message(LOCTEXT("DatabaseModifiedWarningMessage",
										"Training Data appears to have changed since Controller was last trained."))
							]
					];
			}
		}

		if (Controller->IsValid() && Controller->AutoEncoder && Controller->AutoEncoder->GetContentHash() != Controller->TrainedAutoEncoderContentHash)
		{
			FDetailWidgetRow& NeedsReimportErrorRow = ControllerCategory.AddCustomRow(LOCTEXT("ModifiedWarning", "Warning"))
				.WholeRowContent()
				[
					SNew(SBox)
						.Padding(FMargin(0.0f, 4.0f))
						[
							SNew(SWarningOrErrorBox)
								.MessageStyle(EMessageStyle::Error)
								.Message(LOCTEXT("AutoEncoderModifiedWarningMessage",
									"Auto-Encoder appears to have changed since Controller was last trained. Controller may no longer function correctly."))
						]
				];
		}

		if (Controller->IsValid() && Controller->TrainingSettings->Behavior)
		{
			FAnimGenControlSchema ControllerSchema = UAnimGenControls::MakeControlSchema();
			const FAnimGenControlSchemaElement SchemaElement = Controller->TrainingSettings->Behavior->SpecifyControl(ControllerSchema);

			if (Learning::Observation::GetSchemaObjectsCompatibilityHash(ControllerSchema.ObservationSchema->Schema, SchemaElement.SchemaElement) != Controller->TrainedSchemaCompatibilityHash)
			{
				FDetailWidgetRow& NeedsReimportErrorRow = ControllerCategory.AddCustomRow(LOCTEXT("ModifiedWarning", "Warning"))
					.WholeRowContent()
					[
						SNew(SBox)
							.Padding(FMargin(0.0f, 4.0f))
							[
								SNew(SWarningOrErrorBox)
									.MessageStyle(EMessageStyle::Error)
									.Message(LOCTEXT("BehaviorModifiedWarningMessage",
										"Behavior appears to have changed since Controller was last trained."))
							]
					];
			}
		}

		IDetailCategoryBuilder& StatisticsCategory = DetailBuilder.EditCategory("Statistics", LOCTEXT("Statistics", "Statistics"), ECategoryPriority::Important);
		StatisticsCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenController, ControlEncoderSize), UAnimGenController::StaticClass());
		StatisticsCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenController, DenoiserSize), UAnimGenController::StaticClass());
	}

	class SControllerViewportToolBar;

	/** Custom Controller Viewport class. Contains a custom show menu at the top which contains some toggles for the ViewportSettings */
	class SControllerViewport : public SEditorViewport, public ICommonEditorViewportToolbarInfoProvider
	{
	public:

		SLATE_BEGIN_ARGS(SControllerViewport) {}
		SLATE_END_ARGS();

		void Construct(
			const FArguments& InArgs,
			const TSharedRef<FControllerToolkit>& InAssetEditorToolkit,
			const TSharedRef<AnimDatabase::Editor::FPreviewScene>& InPreviewScene,
			const FEditorModeID InModeID);

		// ~ICommonEditorViewportToolbarInfoProvider interface
		virtual TSharedRef<SEditorViewport> GetViewportWidget() override;
		virtual TSharedPtr<FExtender> GetExtenders() const override;
		virtual void OnFloatingButtonClicked() override {}
		// ~End of ICommonEditorViewportToolbarInfoProvider interface

	protected:

		// ~SEditorViewport interface
		virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override;
		virtual TSharedPtr<SWidget> BuildViewportToolbar() override;
		// ~End of SEditorViewport interface

		/** Viewport client */
		TSharedPtr<AnimDatabase::Editor::FViewportClient> ViewportClient;

		/** The preview scene that we are viewing */
		TWeakPtr<AnimDatabase::Editor::FPreviewScene> PreviewScenePtr;

		/** Controller Toolkit */
		TWeakPtr<FControllerToolkit> ControllerToolkit;

		/** Editor Mode */
		FEditorModeID ModeID;
	};

	/** Custom viewport toolbar which refers to some settings in database ViewportSettings */
	class SControllerViewportToolBar : public SCommonEditorViewportToolbarBase
	{
	public:
		SLATE_BEGIN_ARGS(SControllerViewportToolBar) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TSharedPtr<SControllerViewport> InViewport, TWeakPtr<FControllerToolkit> InControllerToolkit);
		virtual TSharedRef<SWidget> GenerateShowMenu() const override;

		TWeakPtr<FControllerToolkit> ControllerToolkit;
	};

	void SControllerViewport::Construct(
		const FArguments& InArgs,
		const TSharedRef<FControllerToolkit>& InAssetEditorToolkit,
		const TSharedRef<AnimDatabase::Editor::FPreviewScene>& InPreviewScene,
		const FEditorModeID InModeID)
	{
		PreviewScenePtr = InPreviewScene;
		ControllerToolkit = InAssetEditorToolkit.ToWeakPtr();
		ModeID = InModeID;

		SEditorViewport::Construct(
			SEditorViewport::FArguments()
			.IsEnabled(FSlateApplication::Get().GetNormalExecutionAttribute())
			.AddMetaData<FTagMetaData>(TEXT("AnimationTools.Viewport"))
		);
	}

	TSharedRef<SEditorViewport> SControllerViewport::GetViewportWidget()
	{
		return SharedThis(this);
	}

	TSharedPtr<FExtender> SControllerViewport::GetExtenders() const
	{
		TSharedPtr<FExtender> Result(MakeShareable(new FExtender));
		return Result;
	}

	TSharedRef<FEditorViewportClient> SControllerViewport::MakeEditorViewportClient()
	{
		ViewportClient = MakeShared<AnimDatabase::Editor::FViewportClient>(
			PreviewScenePtr,
			SharedThis(this),
			StaticCastWeakPtr<FAssetEditorToolkit>(ControllerToolkit),
			ModeID);

		ViewportClient->ViewportType = LVT_Perspective;
		ViewportClient->bSetListenerPosition = false;
		ViewportClient->SetViewLocation(EditorViewportDefs::DefaultPerspectiveViewLocation);
		ViewportClient->SetViewRotation(EditorViewportDefs::DefaultPerspectiveViewRotation);

		return ViewportClient.ToSharedRef();
	}

	TSharedPtr<SWidget> SControllerViewport::BuildViewportToolbar()
	{
		return SNew(SControllerViewportToolBar, SharedThis(this), ControllerToolkit);
	}

	void SControllerViewportToolBar::Construct(const FArguments& InArgs, TSharedPtr<SControllerViewport> InViewport, TWeakPtr<FControllerToolkit> InControllerToolkit)
	{
		SCommonEditorViewportToolbarBase::Construct(
			SCommonEditorViewportToolbarBase::FArguments()
			.AddRealtimeButton(false)
			.PreviewProfileController(MakeShared<FPreviewProfileController>()),
			InViewport);

		ControllerToolkit = InControllerToolkit;
	}

	TSharedRef<SWidget> SControllerViewportToolBar::GenerateShowMenu() const
	{
		GetInfoProvider().OnFloatingButtonClicked();

		TSharedRef<SEditorViewport> ViewportRef = GetInfoProvider().GetViewportWidget();

		const bool bInShouldCloseWindowAfterMenuSelection = true;
		FMenuBuilder ShowMenuBuilder(bInShouldCloseWindowAfterMenuSelection, ViewportRef->GetCommandList());
		{
			//-------------------------------

			ShowMenuBuilder.BeginSection("Skeleton", LOCTEXT("ShowMenu_SkeletonLabel", "Skeleton"));

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_SkeletonLabelSkeleton", "Skeleton"),
				LOCTEXT("ShowMenu_SkeletonLabelSkeletonToolTip", "Draw the character skeleton"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (ControllerToolkit.IsValid()) {
				ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawSkeleton = !ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawSkeleton;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return ControllerToolkit.IsValid() ? ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawSkeleton : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_SkeletonLabelLinearVelocities", "Linear Velocities"),
				LOCTEXT("ShowMenu_SkeletonLabelLinearVelocitiesToolTip", "Draw linear velocities"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (ControllerToolkit.IsValid()) {
				ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawLinearVelocities = !ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawLinearVelocities;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return ControllerToolkit.IsValid() ? ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawLinearVelocities : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_SkeletonLabelAngularVelocities", "Angular Velocities"),
				LOCTEXT("ShowMenu_SkeletonLabelAngularVelocitiesToolTip", "Draw Angular velocities"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (ControllerToolkit.IsValid()) {
				ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawAngularVelocities = !ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawAngularVelocities;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return ControllerToolkit.IsValid() ? ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawAngularVelocities : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.EndSection();

			//-------------------------------

			ShowMenuBuilder.BeginSection("Root", LOCTEXT("ShowMenu_RootLabel", "Root"));

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_RootLabelRoot", "Root"),
				LOCTEXT("ShowMenu_RootLabelRootToolTip", "Draw Root"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (ControllerToolkit.IsValid()) {
				ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawRoot = !ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawRoot;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return ControllerToolkit.IsValid() ? ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawRoot : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.EndSection();

			//-------------------------------

			ShowMenuBuilder.BeginSection("Origin", LOCTEXT("ShowMenu_OriginLabel", "Origin"));

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_OriginLabelOrigin", "Origin"),
				LOCTEXT("ShowMenu_OriginLabelOriginToolTip", "Draw Origin"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (ControllerToolkit.IsValid()) {
				ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawOrigin = !ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawOrigin;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return ControllerToolkit.IsValid() ? ControllerToolkit.Pin()->Controller->ViewportSettings->bDrawOrigin : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.EndSection();

			//-------------------------------
		}

		return ShowMenuBuilder.MakeWidget();
	}

	static const FName ControllerTabAssetDetails(TEXT("AnimGenEditorControllerAssetDetailsTabID"));
	static const FName ControllerTabViewportSettings(TEXT("AnimGenEditorControllerViewportSettingsTabID"));
	static const FName ControllerTabPreviewSettings(TEXT("AnimGenEditorControllerPreviewSettingsTabID"));
	static const FName ControllerTabViewport(TEXT("AnimGenEditorControllerViewportTabID"));
	static const FName ControllerTabTimeline(TEXT("AnimGenEditorControllerTimelineTabID"));
	static const FName ControllerTabTrainingSettings(TEXT("AnimGenEditorControllerTrainingSettingsTabID"));
	static const FName ControllerTabTraining(TEXT("AnimGenEditorControllerTrainingTabID"));
	static const FName ControllerTabControlObject(TEXT("AnimGenEditorControllerControlObjectTabID"));

	void FControllerToolkit::InitAssetEditor(const EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& InitToolkitHost, UAnimGenController* InController)
	{
		Controller = InController;
		Controller->TrainingSettings->LoadDatabaseAsync();
		Controller->TrainingSettings->LoadAutoEncoderAsync();

		PreviewScene = MakeShared<AnimDatabase::Editor::FPreviewScene>(AnimDatabase::Editor::FPreviewScene::ConstructionValues().ShouldSimulatePhysics(true).ForceUseMovementComponentInNonGameWorld(true));
		//Temporary fix for missing attached assets - MDW (Copied from FPersonaToolkit::CreatePreviewScene)
		PreviewScene->GetWorld()->GetWorldSettings()->SetIsTemporarilyHiddenInEditor(false);

		// Create Timeline Model
		TimelineModel = MakeShared<AnimDatabase::Editor::FTimelineModel>();
		TimelineModel->SetTimelineSnapOnFrames(true); // By default we want to snap on frames when examining data with the controller

		// Create Timeline Tracks Model
		TracksModel = MakeShared<AnimDatabase::Editor::FTimelineTracksModel>();

		// Create viewport widget
		ViewportWidget = SNew(SControllerViewport, StaticCastSharedRef<FControllerToolkit>(AsShared()), PreviewScene.ToSharedRef(), FControllerMode::EditorModeId);
		TimelineWidget = SNew(AnimDatabase::Editor::STimeline, TimelineModel.ToWeakPtr(), TracksModel.ToWeakPtr());

		// Create Asset Details widget
		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

		FDetailsViewArgs Args;
		Args.bHideSelectionTip = true;

		EditingAssetWidget = PropertyModule.CreateDetailView(Args);
		EditingAssetWidget->SetObject(InController);

		ViewportSettingsWidget = PropertyModule.CreateDetailView(Args);
		ViewportSettingsWidget->SetObject(InController->ViewportSettings);

		FAdvancedPreviewSceneModule& AdvancedPreviewSceneModule = FModuleManager::LoadModuleChecked<FAdvancedPreviewSceneModule>("AdvancedPreviewScene");
		PreviewSettingsWidget = AdvancedPreviewSceneModule.CreateAdvancedPreviewSceneSettingsWidget(PreviewScene.ToSharedRef());

		TrainingSettingsWidget = PropertyModule.CreateDetailView(Args);
		TrainingSettingsWidget->SetObject(InController->TrainingSettings);

		TrainingWidget = SNew(STraining, InController->GetTrainer());

		// Refresh the details panels once training has written the new training data to the asset
		InController->GetTrainer()->OnTrainingStarted.AddSPLambda(this, [this]()
			{
				TrainingSettingsWidget->ForceRefresh();
				EditingAssetWidget->ForceRefresh();
			});
		ControlObjectWidget = SNew(SControlObject);

		// Define Editor Layout
		const TSharedRef<FTabManager::FLayout> StandaloneDefaultLayout = FTabManager::NewLayout("Standalone_AnimGenEditorController_Layout_v0.08")
			->AddArea
			(
				FTabManager::NewPrimaryArea()->SetOrientation(Orient_Vertical)
				->Split
				(
					FTabManager::NewSplitter()->SetOrientation(Orient_Horizontal)
					->Split
					(
						FTabManager::NewSplitter()->SetOrientation(Orient_Vertical)->SetSizeCoefficient(0.2f)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.8f)
							->AddTab(ControllerTabTrainingSettings, ETabState::OpenedTab)
							->SetForegroundTab(ControllerTabTrainingSettings)
						)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.2f)
							->AddTab(ControllerTabTraining, ETabState::OpenedTab)
							->AddTab(ControllerTabControlObject, ETabState::OpenedTab)
							->SetForegroundTab(ControllerTabTraining)
						)
					)
					->Split
					(
						FTabManager::NewSplitter()->SetOrientation(Orient_Vertical)->SetSizeCoefficient(0.6f)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.9f)
							->AddTab(ControllerTabViewport, ETabState::OpenedTab)->SetHideTabWell(true)
						)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.1f)
							->AddTab(ControllerTabTimeline, ETabState::OpenedTab)->SetHideTabWell(true)
						)
					)
					->Split(
						FTabManager::NewSplitter()->SetOrientation(Orient_Vertical)->SetSizeCoefficient(0.2f)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.5f)
							->AddTab(ControllerTabAssetDetails, ETabState::OpenedTab)
							->AddTab(ControllerTabPreviewSettings, ETabState::OpenedTab)
							->SetForegroundTab(ControllerTabAssetDetails)
						)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.5f)
							->AddTab(ControllerTabViewportSettings, ETabState::OpenedTab)
							->SetForegroundTab(ControllerTabViewportSettings)
						)
					)
				)
			);

		const bool bCreateDefaultStandaloneMenuParam = true;
		const bool bCreateDefaultToolbarParam = true;
		const bool bIsToolbarFocusableParam = false;
		FAssetEditorToolkit::InitAssetEditor(
			Mode, InitToolkitHost, 
			TEXT("AnimGenEditorControllerApp"),
			StandaloneDefaultLayout, 
			bCreateDefaultStandaloneMenuParam, 
			bCreateDefaultToolbarParam, 
			InController,
			bIsToolbarFocusableParam);
	}

	void FControllerToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
	{
		WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("WorkspaceMenu_AnimGenEditorController", "Animation Generation Controller Editor"));
		auto WorkspaceMenuCategoryRef = WorkspaceMenuCategory.ToSharedRef();

		FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

		InTabManager->RegisterTabSpawner(ControllerTabViewport, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("ViewportTab_Title", "Viewport"))[ViewportWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("ViewportTab", "Viewport"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.EventGraph_16x"));

		InTabManager->RegisterTabSpawner(ControllerTabAssetDetails, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("AssetDetailsTab_Title", "Asset Details"))[EditingAssetWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("AssetDetailsTab", "Controller Details"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		InTabManager->RegisterTabSpawner(ControllerTabViewportSettings, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("ViewportSettingsTab_Title", "Viewport Settings"))[ViewportSettingsWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("ViewportSettingsTab", "Viewport Settings"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		InTabManager->RegisterTabSpawner(ControllerTabPreviewSettings, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("PreviewSettingsTab_Title", "Preview Settings"))[PreviewSettingsWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("PreviewSettingsTab", "Preview Settings"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		InTabManager->RegisterTabSpawner(ControllerTabTimeline, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("TimelineTab_Title", "Timeline"))[TimelineWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("TimelineTab", "Timeline"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		InTabManager->RegisterTabSpawner(ControllerTabTrainingSettings, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("TrainingSettingsTab_Title", "Training Settings"))[TrainingSettingsWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("TrainingSettingsTab", "Training Settings"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		InTabManager->RegisterTabSpawner(ControllerTabTraining, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("TrainingTab_Title", "Training"))[TrainingWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("TrainingTab", "Training"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.StatsViewer"));

		InTabManager->RegisterTabSpawner(ControllerTabControlObject, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("ControlObjectTab_Title", "Control Object"))[ControlObjectWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("ControlObjectTab", "Control Object"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));
	}

	void FControllerToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
	{
		FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);

		InTabManager->UnregisterTabSpawner(ControllerTabViewport);
		InTabManager->UnregisterTabSpawner(ControllerTabAssetDetails);
		InTabManager->UnregisterTabSpawner(ControllerTabViewportSettings);
		InTabManager->UnregisterTabSpawner(ControllerTabPreviewSettings);
		InTabManager->UnregisterTabSpawner(ControllerTabTimeline);
		InTabManager->UnregisterTabSpawner(ControllerTabTrainingSettings);
		InTabManager->UnregisterTabSpawner(ControllerTabTraining);
		InTabManager->UnregisterTabSpawner(ControllerTabControlObject);
	}

	FName FControllerToolkit::GetToolkitFName() const
	{
		return FName("AnimGenEditorController");
	}

	FText FControllerToolkit::GetBaseToolkitName() const
	{
		return LOCTEXT("AnimGenEditorControllerAppLabel", "AnimGen Controller Editor");
	}

	FText FControllerToolkit::GetToolkitName() const
	{
		FFormatNamedArguments Args;
		Args.Add(TEXT("AssetName"), FText::FromString(Controller->GetName()));
		return FText::Format(LOCTEXT("AnimGenEditorControllerToolkitName", "{AssetName}"), Args);
	}

	FLinearColor FControllerToolkit::GetWorldCentricTabColorScale() const
	{
		return FLinearColor::White;
	}

	FString FControllerToolkit::GetWorldCentricTabPrefix() const
	{
		return TEXT("AnimGenEditorController");
	}
}

#undef LOCTEXT_NAMESPACE

