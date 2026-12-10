// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenEditorAutoEncoderToolkit.h"

#include "AnimGenEditorAutoEncoderMode.h"
#include "SAnimGenEditorTraining.h"

#include "AnimDatabaseEditorPreviewScene.h"
#include "AnimDatabaseEditorTimeline.h"
#include "AnimDatabaseEditorViewportClient.h"
#include "SAnimDatabaseEditorViewport.h"
#include "SAnimDatabaseEditorTimeline.h"

#include "SEditorViewport.h"
#include "SCommonEditorViewportToolbarBase.h"
#include "Framework/Application/SlateApplication.h"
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

#include "AnimGenLog.h"
#include "AnimGenAutoEncoder.h"

#include "AnimDatabase.h"
#include "AnimDatabaseMath.h"
#include "AnimDatabaseFrameAttribute.h"
#include "AnimDatabasePose.h"

#include "LearningArray.h"

#include "GameFramework/WorldSettings.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "PropertyEditorModule.h"
#include "PropertyCustomizationHelpers.h"
#include "AdvancedPreviewSceneModule.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "AssetTypeCategories.h"
#include "PipInstallHelpers.h"

#include "Animation/Skeleton.h"
#include "Animation/AnimSequence.h"

#include "Misc/Guid.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "AnimGenEditorAutoEncoderToolkit"


FText UAnimGenEditorAutoEncoderAssetDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("AnimGenEditorAutoEncoderAssetDefinitionName", "Auto-Encoder");
}

FLinearColor UAnimGenEditorAutoEncoderAssetDefinition::GetAssetColor() const
{
	return FColor(30, 104, 122);
}

TSoftClassPtr<UObject> UAnimGenEditorAutoEncoderAssetDefinition::GetAssetClass() const
{
	return UAnimGenAutoEncoder::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAnimGenEditorAutoEncoderAssetDefinition::GetAssetCategories() const
{
	static const auto Categories = { FAssetCategoryPath(EAssetCategoryPaths::Animation, LOCTEXT("AnimGenAutoEncoderAssetDefinitionMenu", "AnimGen")) };
	return Categories;
}

EAssetCommandResult UAnimGenEditorAutoEncoderAssetDefinition::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	FPythonScriptInitHelper::InitPythonAndPipInstall(FSimpleDelegate::CreateLambda([
		OpenArgs = FAssetOpenArgs(OpenArgs),
		// Taking a copy of OpenArgs.Assets as it's a TArrayView and this callback outlives the view
		OpenAssetsData = TArray<FAssetData>(OpenArgs.Assets)]()
		{
			FAssetArgs WrappedArgs(OpenAssetsData);
			for (UAnimGenAutoEncoder* Asset : WrappedArgs.LoadObjects<UAnimGenAutoEncoder>())
			{
				TSharedRef<UE::AnimGen::Editor::FAutoEncoderToolkit> NewEditor(new UE::AnimGen::Editor::FAutoEncoderToolkit());
				NewEditor->InitAssetEditor(OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, Asset);
			}
		}),
		FSimpleDelegate::CreateLambda([]()
			{
				UE_LOGF(LogAnimGen, Warning, "AnimGen AutoEncoder toolkit may not function properly without Python enabled");
			}));

	return EAssetCommandResult::Handled;
}

UAnimGenAutoEncoderEditorFactory::UAnimGenAutoEncoderEditorFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UAnimGenAutoEncoder::StaticClass();
}

UObject* UAnimGenAutoEncoderEditorFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UAnimGenAutoEncoder>(InParent, Name, Flags | RF_Transactional);
}

bool UAnimGenAutoEncoderEditorFactory::ShouldShowInNewMenu() const
{
	return true;
}

bool UAnimGenAutoEncoderEditorFactory::ConfigureProperties()
{
	return true;
}

FText UAnimGenAutoEncoderEditorFactory::GetDisplayName() const
{
	return LOCTEXT("AnimGenAutoEncoderEditorAsset_DisplayName", "Auto-Encoder");
}

uint32 UAnimGenAutoEncoderEditorFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Animation;
}

FText UAnimGenAutoEncoderEditorFactory::GetToolTip() const
{
	return LOCTEXT("AnimGenAutoEncoderEditorAsset_Tooltip", "Asset for training a model which creates a compressed encoding of animation data suitable for machine learning tasks.");
}

FString UAnimGenAutoEncoderEditorFactory::GetDefaultNewAssetName() const
{
	return FString(TEXT("AGAE_NewAnimGenAutoEncoder"));
}

const TArray<FText>& UAnimGenAutoEncoderEditorFactory::GetMenuCategorySubMenus() const
{
	static TArray<FText> SubMenus{ LOCTEXT("SubMenuAnimGen", "AnimGen") };
	return SubMenus;
}

namespace UE::AnimGen::Editor
{
	TSharedRef<IDetailCustomization> FAutoEncoderTrainingSettingsDetails::MakeInstance()
	{
		return MakeShared<FAutoEncoderTrainingSettingsDetails>();
	}

	void FAutoEncoderTrainingSettingsDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
	{
		// Get the UAnimGenAutoEnco object we are associated with

		TArray<TWeakObjectPtr<UObject>> Objects;
		DetailBuilder.GetObjectsBeingCustomized(Objects);
		if (Objects.Num() != 1) { return; }

		UAnimGenAutoEncoderTrainingSettings* TrainingSettings = StaticCast<UAnimGenAutoEncoderTrainingSettings*>(Objects[0].Pin().Get());
		if (!TrainingSettings) { return; }

		// Reset the selected items since we are re-drawing the UI

		SelectedItems.Reset();

		// Put the Data category first

		IDetailCategoryBuilder& DataCategory = DetailBuilder.EditCategory("Data", LOCTEXT("DataCategory", "Data"), ECategoryPriority::Important);
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoderTrainingSettings, Database), UAnimGenAutoEncoderTrainingSettings::StaticClass());
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoderTrainingSettings, FrameRanges), UAnimGenAutoEncoderTrainingSettings::StaticClass());
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoderTrainingSettings, ExcludedBones), UAnimGenAutoEncoderTrainingSettings::StaticClass());
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoderTrainingSettings, bExcludeVirtualBones), UAnimGenAutoEncoderTrainingSettings::StaticClass());
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoderTrainingSettings, RootWeightMultiplier), UAnimGenAutoEncoderTrainingSettings::StaticClass());
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoderTrainingSettings, AttributeWeightMultiplier), UAnimGenAutoEncoderTrainingSettings::StaticClass());
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoderTrainingSettings, BaseWeightMultiplier), UAnimGenAutoEncoderTrainingSettings::StaticClass());
		DataCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoderTrainingSettings, FrameAttributes), UAnimGenAutoEncoderTrainingSettings::StaticClass());

		// Put the frame ranges returned by the query next

		IDetailCategoryBuilder& RangesCategory = DetailBuilder.EditCategory("Ranges", LOCTEXT("RangesCategory", "Ranges"), ECategoryPriority::Important);

		// Add the ListView 

		if (TrainingSettings->QueryEntries.Num() > 0)
		{
			// Make the ListView used to render the FQueryEntry array

			SAssignNew(ListView, SListView<TSharedPtr<AnimDatabase::Editor::FQueryEntry>>)
				.ListItemsSource(&TrainingSettings->QueryEntries)
				.OnGenerateRow(this, &FAutoEncoderTrainingSettingsDetails::OnGenerateRow)
				.OnSelectionChanged(this, &FAutoEncoderTrainingSettingsDetails::OnSelectionChanged)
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

			RangesCategory.AddCustomRow(LOCTEXT("RangesProperty", "Ranges"))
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

			RangesCategory.AddCustomRow(LOCTEXT("RangesProperty", "Ranges"))
				.WholeRowContent()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(
						TrainingSettings->Database.IsNull() ? LOCTEXT("NoDatabase", "No Training Database Provided") :
						!TrainingSettings->Database.Get() ? LOCTEXT("LoadingDatabase", "Loading Training Database...") :
						LOCTEXT("EmptyRanges", "No ranges returned by Query"))
				];
		}
	}

	void FAutoEncoderTrainingSettingsDetails::OnSelectionChanged(TSharedPtr<AnimDatabase::Editor::FQueryEntry> SelectedItem, ESelectInfo::Type SelectInfo)
	{
		ListView->GetSelectedItems(SelectedItems);
		for (const TSharedPtr<AnimDatabase::Editor::FQueryEntry>& Item : ListView->GetItems())
		{
			Item->bIsSelected = SelectedItems.Contains(Item);
		}
	}

	TSharedRef<ITableRow> FAutoEncoderTrainingSettingsDetails::OnGenerateRow(TSharedPtr<AnimDatabase::Editor::FQueryEntry> Item, const TSharedRef<STableViewBase>& OwnerTable)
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
							Item->Sequence ?
							SNew(SHyperlink).Text(FText::FromString(Item->Sequence->GetName())).OnNavigate_Lambda([this]()
								{
									GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Item->Sequence);
								}) :
							SNew(SHyperlink).Text(LOCTEXT("NullSequenceName", "null"))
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

	TSharedRef<IDetailCustomization> FAutoEncoderDetails::MakeInstance()
	{
		return MakeShared<FAutoEncoderDetails>();
	}

	void FAutoEncoderDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
	{
		// Get the UAnimGenAutoEncoder object we are associated with

		TArray<TWeakObjectPtr<UObject>> Objects;
		DetailBuilder.GetObjectsBeingCustomized(Objects);
		if (Objects.Num() != 1) { return; }

		UAnimGenAutoEncoder* AutoEncoder = StaticCast<UAnimGenAutoEncoder*>(Objects[0].Pin().Get());
		if (!AutoEncoder) { return; }

		// Add Categories

		IDetailCategoryBuilder& AutoEncoderCategory = DetailBuilder.EditCategory("AutoEncoder", LOCTEXT("AutoEncoder", "Auto Encoder"), ECategoryPriority::Important);
		AutoEncoderCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoder, TrainedBoneLocations), UAnimGenAutoEncoder::StaticClass());
		AutoEncoderCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoder, TrainedBoneRotations), UAnimGenAutoEncoder::StaticClass());
		AutoEncoderCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoder, TrainedBoneScales), UAnimGenAutoEncoder::StaticClass());
		AutoEncoderCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoder, TrainedFrameAttributes), UAnimGenAutoEncoder::StaticClass());

		// Check if Trained Database has been modified

		if (AutoEncoder->IsValid() && AutoEncoder->TrainingSettings->Database.Get() && 
			UAnimDatabaseFrameRangesLibrary::FrameRangesContentHash(
				AutoEncoder->TrainingSettings->Database.Get(),
				AutoEncoder->TrainingSettings->QueryRanges) != AutoEncoder->TrainedContentHash)
		{
			FDetailWidgetRow& NeedsReimportErrorRow = AutoEncoderCategory.AddCustomRow(LOCTEXT("ModifiedWarning", "Warning"))
				.WholeRowContent()
				[
					SNew(SBox)
						.Padding(FMargin(0.0f, 4.0f))
						[
							SNew(SWarningOrErrorBox)
								.MessageStyle(EMessageStyle::Warning)
								.Message(LOCTEXT("ModifiedWarningMessage", 
									"Training Data appears to have changed since AutoEncoder was last trained."))
						]
				];
		}

		IDetailCategoryBuilder& StatisticsCategory = DetailBuilder.EditCategory("Statistics", LOCTEXT("Statistics", "Statistics"), ECategoryPriority::Important);
		StatisticsCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoder, EncoderSize), UAnimGenAutoEncoder::StaticClass());
		StatisticsCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoder, DecoderSize), UAnimGenAutoEncoder::StaticClass());
		StatisticsCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoder, EncoderInferenceTime), UAnimGenAutoEncoder::StaticClass());
		StatisticsCategory.AddProperty(GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoder, DecoderInferenceTime), UAnimGenAutoEncoder::StaticClass());
	}

	class SAutoEncoderViewportToolBar;

	/** Custom AutoEncoder Viewport class. Contains a custom show menu at the top which contains some toggles for the ViewportSettings */
	class SAutoEncoderViewport : public SEditorViewport, public ICommonEditorViewportToolbarInfoProvider
	{
	public:

		SLATE_BEGIN_ARGS(SAutoEncoderViewport) {}
		SLATE_END_ARGS();

		void Construct(
			const FArguments& InArgs,
			const TSharedRef<FAutoEncoderToolkit>& InAssetEditorToolkit,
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

		/** AutoEncoder Toolkit */
		TWeakPtr<FAutoEncoderToolkit> AutoEncoderToolkit;

		/** Editor Mode */
		FEditorModeID ModeID;
	};

	/** Custom viewport toolbar which refers to some settings in database ViewportSettings */
	class SAutoEncoderViewportToolBar : public SCommonEditorViewportToolbarBase
	{
	public:
		SLATE_BEGIN_ARGS(SAutoEncoderViewportToolBar) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TSharedPtr<SAutoEncoderViewport> InViewport, TWeakPtr<FAutoEncoderToolkit> InAutoEncoderToolkit);
		virtual TSharedRef<SWidget> GenerateShowMenu() const override;

		TWeakPtr<FAutoEncoderToolkit> AutoEncoderToolkit;
	};

	void SAutoEncoderViewport::Construct(
		const FArguments& InArgs,
		const TSharedRef<FAutoEncoderToolkit>& InAssetEditorToolkit,
		const TSharedRef<AnimDatabase::Editor::FPreviewScene>& InPreviewScene,
		const FEditorModeID InModeID)
	{
		PreviewScenePtr = InPreviewScene;
		AutoEncoderToolkit = InAssetEditorToolkit.ToWeakPtr();
		ModeID = InModeID;

		SEditorViewport::Construct(
			SEditorViewport::FArguments()
			.IsEnabled(FSlateApplication::Get().GetNormalExecutionAttribute())
			.AddMetaData<FTagMetaData>(TEXT("AnimationTools.Viewport"))
		);
	}

	TSharedRef<SEditorViewport> SAutoEncoderViewport::GetViewportWidget()
	{
		return SharedThis(this);
	}

	TSharedPtr<FExtender> SAutoEncoderViewport::GetExtenders() const
	{
		TSharedPtr<FExtender> Result(MakeShareable(new FExtender));
		return Result;
	}

	TSharedRef<FEditorViewportClient> SAutoEncoderViewport::MakeEditorViewportClient()
	{
		ViewportClient = MakeShared<AnimDatabase::Editor::FViewportClient>(
			PreviewScenePtr,
			SharedThis(this),
			StaticCastWeakPtr<FAssetEditorToolkit>(AutoEncoderToolkit),
			ModeID);

		ViewportClient->ViewportType = LVT_Perspective;
		ViewportClient->bSetListenerPosition = false;
		ViewportClient->SetViewLocation(EditorViewportDefs::DefaultPerspectiveViewLocation);
		ViewportClient->SetViewRotation(EditorViewportDefs::DefaultPerspectiveViewRotation);

		return ViewportClient.ToSharedRef();
	}

	TSharedPtr<SWidget> SAutoEncoderViewport::BuildViewportToolbar()
	{
		return SNew(SAutoEncoderViewportToolBar, SharedThis(this), AutoEncoderToolkit);
	}

	void SAutoEncoderViewportToolBar::Construct(const FArguments& InArgs, TSharedPtr<SAutoEncoderViewport> InViewport, TWeakPtr<FAutoEncoderToolkit> InAutoEncoderToolkit)
	{
		SCommonEditorViewportToolbarBase::Construct(
			SCommonEditorViewportToolbarBase::FArguments()
			.AddRealtimeButton(false)
			.PreviewProfileController(MakeShared<FPreviewProfileController>()),
			InViewport);

		AutoEncoderToolkit = InAutoEncoderToolkit;
	}

	TSharedRef<SWidget> SAutoEncoderViewportToolBar::GenerateShowMenu() const
	{
		GetInfoProvider().OnFloatingButtonClicked();

		TSharedRef<SEditorViewport> ViewportRef = GetInfoProvider().GetViewportWidget();

		const bool bInShouldCloseWindowAfterMenuSelection = true;
		FMenuBuilder ShowMenuBuilder(bInShouldCloseWindowAfterMenuSelection, ViewportRef->GetCommandList());
		{
			//-------------------------------

			ShowMenuBuilder.BeginSection("Skeleton", LOCTEXT("ShowMenu_SkeletonLabel", "Skeleton"));

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_OriginalSkeletonLabelSkeleton", "Original Skeleton"),
				LOCTEXT("ShowMenu_OriginalSkeletonLabelSkeletonToolTip", "Draw the original character skeleton"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (AutoEncoderToolkit.IsValid()) {
				AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawOriginalSkeleton = !AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawOriginalSkeleton;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return AutoEncoderToolkit.IsValid() ? AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawOriginalSkeleton : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_ReconstructedSkeletonLabelSkeleton", "Reconstructed Skeleton"),
				LOCTEXT("ShowMenu_ReconstructedSkeletonLabelSkeletonToolTip", "Draw the reconstructed character skeleton"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (AutoEncoderToolkit.IsValid()) {
				AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawReconstructedSkeleton = !AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawReconstructedSkeleton;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return AutoEncoderToolkit.IsValid() ? AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawReconstructedSkeleton : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_SkeletonLabelLinearVelocities", "Linear Velocities"),
				LOCTEXT("ShowMenu_SkeletonLabelLinearVelocitiesToolTip", "Draw linear velocities"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (AutoEncoderToolkit.IsValid()) {
				AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawLinearVelocities = !AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawLinearVelocities;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return AutoEncoderToolkit.IsValid() ? AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawLinearVelocities : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_SkeletonLabelAngularVelocities", "Angular Velocities"),
				LOCTEXT("ShowMenu_SkeletonLabelAngularVelocitiesToolTip", "Draw Angular velocities"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (AutoEncoderToolkit.IsValid()) {
				AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawAngularVelocities = !AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawAngularVelocities;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return AutoEncoderToolkit.IsValid() ? AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawAngularVelocities : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.EndSection();

			//-------------------------------

			ShowMenuBuilder.BeginSection("Root", LOCTEXT("ShowMenu_RootLabel", "Root"));

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_RootLabelRoot", "Root"),
				LOCTEXT("ShowMenu_RootLabelRootToolTip", "Draw Root"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (AutoEncoderToolkit.IsValid()) {
				AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawRoot = !AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawRoot;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return AutoEncoderToolkit.IsValid() ? AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawRoot : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.EndSection();

			//-------------------------------

			ShowMenuBuilder.BeginSection("Trajectories", LOCTEXT("ShowMenu_TrajectoriesLabel", "Trajectories"));

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_TrajectoriesLabelTrajectories", "Trajectories"),
				LOCTEXT("ShowMenu_TrajectoriesLabelTrajectoriesToolTip", "Draw Trajectories"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (AutoEncoderToolkit.IsValid()) {
				AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawTrajectories = !AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawTrajectories;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return AutoEncoderToolkit.IsValid() ? AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawTrajectories : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_TrajectoriesLabelTrajectoriesOrientations", "Trajectories Orientations"),
				LOCTEXT("ShowMenu_TrajectoriesLabelTrajectoriesOrientationsToolTip", "Draw Trajectories Orientations"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (AutoEncoderToolkit.IsValid()) {
				AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawTrajectoryOrientations = !AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawTrajectoryOrientations;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return AutoEncoderToolkit.IsValid() ? AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawTrajectoryOrientations : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.EndSection();

			//-------------------------------

			ShowMenuBuilder.BeginSection("Ranges", LOCTEXT("ShowMenu_RangesLabel", "Ranges"));

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_RangesLabelRangeIdentifiers", "Range Identifiers"),
				LOCTEXT("ShowMenu_RangesLabelRangeIdentifiersToolTip", "Draw Range Identifiers"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (AutoEncoderToolkit.IsValid()) {
				AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawRangeIdentifier = !AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawRangeIdentifier;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return AutoEncoderToolkit.IsValid() ? AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawRangeIdentifier : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.EndSection();

			//-------------------------------

			ShowMenuBuilder.BeginSection("Origin", LOCTEXT("ShowMenu_OriginLabel", "Origin"));

			ShowMenuBuilder.AddMenuEntry(
				LOCTEXT("ShowMenu_OriginLabelOrigin", "Origin"),
				LOCTEXT("ShowMenu_OriginLabelOriginToolTip", "Draw Origin"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]() { if (AutoEncoderToolkit.IsValid()) {
				AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawOrigin = !AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawOrigin;
			} }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this]() { return AutoEncoderToolkit.IsValid() ? AutoEncoderToolkit.Pin()->AutoEncoder->ViewportSettings->bDrawOrigin : false; })),
				NAME_None,
				EUserInterfaceActionType::ToggleButton);

			ShowMenuBuilder.EndSection();

			//-------------------------------
		}

		return ShowMenuBuilder.MakeWidget();
	}

	static const FName AutoEncoderTabAssetDetails(TEXT("AnimGenEditorAutoEncoderAssetDetailsTabID"));
	static const FName AutoEncoderTabViewportSettings(TEXT("AnimGenEditorAutoEncoderViewportSettingsTabID"));
	static const FName AutoEncoderTabPreviewSettings(TEXT("AnimGenEditorAutoEncoderPreviewSettingsTabID"));
	static const FName AutoEncoderTabViewport(TEXT("AnimGenEditorAutoEncoderViewportTabID"));
	static const FName AutoEncoderTabTimeline(TEXT("AnimGenEditorAutoEncoderTimelineTabID"));
	static const FName AutoEncoderTabTrainingSettings(TEXT("AnimGenEditorAutoEncoderTrainingSettingsTabID"));
	static const FName AutoEncoderTabTraining(TEXT("AnimGenEditorAutoEncoderTrainingTabID"));

	void FAutoEncoderToolkit::InitAssetEditor(const EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& InitToolkitHost, UAnimGenAutoEncoder* InAutoEncoder)
	{
		AutoEncoder = InAutoEncoder;
		AutoEncoder->TrainingSettings->LoadDatabaseAsync();

		// Create Preview Scene
		PreviewScene = MakeShared<AnimDatabase::Editor::FPreviewScene>(AnimDatabase::Editor::FPreviewScene::ConstructionValues().ShouldSimulatePhysics(true).ForceUseMovementComponentInNonGameWorld(true));
		//Temporary fix for missing attached assets - MDW (Copied from FPersonaToolkit::CreatePreviewScene)
		PreviewScene->GetWorld()->GetWorldSettings()->SetIsTemporarilyHiddenInEditor(false);

		// Create Timeline Model
		TimelineModel = MakeShared<AnimDatabase::Editor::FTimelineModel>();

		// Create Tracks Model
		TracksModel = MakeShared<AnimDatabase::Editor::FTimelineTracksModel>();

		// Create Widgets
		ViewportWidget = SNew(SAutoEncoderViewport, StaticCastSharedRef<FAutoEncoderToolkit>(AsShared()), PreviewScene.ToSharedRef(), FAutoEncoderMode::EditorModeId);
		TimelineWidget = SNew(AnimDatabase::Editor::STimeline, TimelineModel.ToWeakPtr(), TracksModel);

		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

		FDetailsViewArgs Args;
		Args.bHideSelectionTip = true;

		EditingAssetWidget = PropertyModule.CreateDetailView(Args);
		EditingAssetWidget->SetObject(InAutoEncoder);

		ViewportSettingsWidget = PropertyModule.CreateDetailView(Args);
		ViewportSettingsWidget->SetObject(InAutoEncoder->ViewportSettings);

		FDetailsViewArgs TrainingSettingsArgs;
		TrainingSettingsArgs.bHideSelectionTip = true;
		TrainingSettingsArgs.bAllowSearch = false;

		FAdvancedPreviewSceneModule& AdvancedPreviewSceneModule = FModuleManager::LoadModuleChecked<FAdvancedPreviewSceneModule>("AdvancedPreviewScene");
		PreviewSettingsWidget = AdvancedPreviewSceneModule.CreateAdvancedPreviewSceneSettingsWidget(PreviewScene.ToSharedRef());

		TrainingSettingsWidget = PropertyModule.CreateDetailView(TrainingSettingsArgs);
		TrainingSettingsWidget->SetObject(InAutoEncoder->TrainingSettings);

		TrainingWidget = SNew(STraining, InAutoEncoder->GetTrainer());

		// Refresh the details panels once training has written the new training data to the asset
		InAutoEncoder->GetTrainer()->OnTrainingStarted.AddSPLambda(this, [this]()
			{
				TrainingSettingsWidget->ForceRefresh();
				EditingAssetWidget->ForceRefresh();
			});

		// Define Editor Layout
		const TSharedRef<FTabManager::FLayout> StandaloneDefaultLayout = FTabManager::NewLayout("Standalone_AnimGenEditorAutoEncoder_Layout_v0.07")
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
							->AddTab(AutoEncoderTabTrainingSettings, ETabState::OpenedTab)
							->SetForegroundTab(AutoEncoderTabTrainingSettings)
						)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.2f)
							->AddTab(AutoEncoderTabTraining, ETabState::OpenedTab)
							->SetForegroundTab(AutoEncoderTabTraining)
						)
					)
					->Split
					(
						FTabManager::NewSplitter()->SetOrientation(Orient_Vertical)->SetSizeCoefficient(0.6f)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.9f)
							->AddTab(AutoEncoderTabViewport, ETabState::OpenedTab)->SetHideTabWell(true)
						)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.1f)
							->AddTab(AutoEncoderTabTimeline, ETabState::OpenedTab)->SetHideTabWell(true)
						)
					)
					->Split(
						FTabManager::NewSplitter()->SetOrientation(Orient_Vertical)->SetSizeCoefficient(0.2f)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.5f)
							->AddTab(AutoEncoderTabAssetDetails, ETabState::OpenedTab)
							->AddTab(AutoEncoderTabPreviewSettings, ETabState::OpenedTab)
							->SetForegroundTab(AutoEncoderTabAssetDetails)
						)
						->Split
						(
							FTabManager::NewStack()
							->SetSizeCoefficient(0.5f)
							->AddTab(AutoEncoderTabViewportSettings, ETabState::OpenedTab)
							->SetForegroundTab(AutoEncoderTabViewportSettings)
						)
					)
				)
			);

		const bool bCreateDefaultStandaloneMenuParam = true;
		const bool bCreateDefaultToolbarParam = true;
		const bool bIsToolbarFocusableParam = false;
		FAssetEditorToolkit::InitAssetEditor(
			Mode, InitToolkitHost, 
			TEXT("AnimGenEditorAutoEncoderApp"),
			StandaloneDefaultLayout, 
			bCreateDefaultStandaloneMenuParam, 
			bCreateDefaultToolbarParam, 
			InAutoEncoder,
			bIsToolbarFocusableParam);
	}

	void FAutoEncoderToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
	{
		WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("WorkspaceMenu_AnimGenEditorAutoEncoder", "Animation Generation Auto Encoder Editor"));
		auto WorkspaceMenuCategoryRef = WorkspaceMenuCategory.ToSharedRef();

		FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

		InTabManager->RegisterTabSpawner(AutoEncoderTabViewport, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&){
			return SNew(SDockTab).Label(LOCTEXT("ViewportTab_Title", "Viewport"))[ ViewportWidget.ToSharedRef() ]; }))
			.SetDisplayName(LOCTEXT("ViewportTab", "Viewport"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.EventGraph_16x"));

		InTabManager->RegisterTabSpawner(AutoEncoderTabAssetDetails, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("AssetDetailsTab_Title", "Asset Details"))[EditingAssetWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("AssetDetailsTab", "Asset Details"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		InTabManager->RegisterTabSpawner(AutoEncoderTabViewportSettings, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("ViewportSettingsTab_Title", "Viewport Settings"))[ViewportSettingsWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("ViewportSettingsTab", "Viewport Settings"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		InTabManager->RegisterTabSpawner(AutoEncoderTabPreviewSettings, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("PreviewSettingsTab_Title", "Preview Settings"))[PreviewSettingsWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("PreviewSettingsTab", "Preview Settings"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		InTabManager->RegisterTabSpawner(AutoEncoderTabTimeline, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("TimelineTab_Title", "Timeline"))[TimelineWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("TimelineTab", "Timeline"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		InTabManager->RegisterTabSpawner(AutoEncoderTabTrainingSettings, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("TrainingSettingsTab_Title", "Training Settings"))[TrainingSettingsWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("TrainingSettingsTab", "Training Settings"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		InTabManager->RegisterTabSpawner(AutoEncoderTabTraining, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&) {
			return SNew(SDockTab).Label(LOCTEXT("TrainingTab_Title", "Training"))[TrainingWidget.ToSharedRef()]; }))
			.SetDisplayName(LOCTEXT("TrainingTab", "Training"))
			.SetGroup(WorkspaceMenuCategoryRef)
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.StatsViewer"));
	}

	void FAutoEncoderToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
	{
		FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);

		InTabManager->UnregisterTabSpawner(AutoEncoderTabViewport);
		InTabManager->UnregisterTabSpawner(AutoEncoderTabAssetDetails);
		InTabManager->UnregisterTabSpawner(AutoEncoderTabViewportSettings);
		InTabManager->UnregisterTabSpawner(AutoEncoderTabPreviewSettings);
		InTabManager->UnregisterTabSpawner(AutoEncoderTabTimeline);
		InTabManager->UnregisterTabSpawner(AutoEncoderTabTrainingSettings);
		InTabManager->UnregisterTabSpawner(AutoEncoderTabTraining);
	}

	FName FAutoEncoderToolkit::GetToolkitFName() const
	{
		return FName("AnimGenEditorAutoEncoder");
	}

	FText FAutoEncoderToolkit::GetBaseToolkitName() const
	{
		return LOCTEXT("AnimGenEditorAutoEncoderAppLabel", "AnimGen Auto-Encoder Editor");
	}

	FText FAutoEncoderToolkit::GetToolkitName() const
	{
		FFormatNamedArguments Args;
		Args.Add(TEXT("AssetName"), FText::FromString(AutoEncoder->GetName()));
		return FText::Format(LOCTEXT("AnimGenEditorAutoEncoderToolkitName", "{AssetName}"), Args);
	}

	FLinearColor FAutoEncoderToolkit::GetWorldCentricTabColorScale() const
	{
		return FLinearColor::White;
	}

	FString FAutoEncoderToolkit::GetWorldCentricTabPrefix() const
	{
		return TEXT("AnimGenEditorAutoEncoder");
	}

	void FAutoEncoderToolkit::ReconstructTimelineWidget()
	{
		// Re-create the timeline widget
		TimelineWidget = SNew(AnimDatabase::Editor::STimeline, TimelineModel.ToWeakPtr(), TracksModel);

		// Switch out the content of the timeline tab to the new widget
		if (TSharedPtr<SDockTab> Tab = TabManager->FindExistingLiveTab(AutoEncoderTabTimeline))
		{
			Tab->SetContent(TimelineWidget.ToSharedRef());
		}
	}
}

#undef LOCTEXT_NAMESPACE

