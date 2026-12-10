// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCompositeEditorPanel.h"

#include "CompositeActor.h"
#include "CompositeEditorStyle.h"
#include "Components/CompositeViewProjectionComponent.h"
#include "Customizations/CompositeCustomizationHelpers.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailCustomization.h"
#include "LevelEditor.h"
#include "SCompositePanelLayerTree.h"
#include "SCompositeTransform2DGizmo.h"
#include "Passes/CompositePassTransform2D.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SCheckBox.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "Customizations/CompositeLayerCustomization.h"
#include "Customizations/CompositeLayerPlanarReflectionCustomization.h"
#include "Customizations/CompositePassBaseCustomization.h"
#include "Customizations/CompositeLayerPlateCustomization.h"
#include "Customizations/CompositeLayerSceneCaptureCustomization.h"
#include "Customizations/CompositeLayerShadowReflectionCustomization.h"
#include "Customizations/CompositeLayerSimplePassesCustomization.h"
#include "Customizations/CompositeLayerSingleLightShadowCustomization.h"
#include "Sequencer/CompositeDetailKeyframeHandler.h"
#include "Layers/CompositeLayerBase.h"
#include "Layers/CompositeLayerMainRender.h"
#include "Layers/CompositeLayerPlanarReflection.h"
#include "Layers/CompositeLayerPlate.h"
#include "Layers/CompositeLayerProcessing.h"
#include "Layers/CompositeLayerSceneCapture.h"
#include "Layers/CompositeLayerShadowReflection.h"
#include "Layers/CompositeLayerSingleLightShadow.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"

#define LOCTEXT_NAMESPACE "SCompositeEditorPanel"

namespace CompositingEditorPanel
{
	static const FName CompositeEditorTabName = "CompositeEditorTab";

	TSharedRef<SDockTab> CreateTab(const FSpawnTabArgs& InArgs)
	{
		return SNew(SDockTab)
			.Label(LOCTEXT("PanelTabLabel", "Composure"))
			.TabRole(ETabRole::PanelTab)
			[
				SNew(SCompositeEditorPanel)
			];
	}
}

class FCompositeActorPanelDetailCustomization : public IDetailCustomization
{
public:
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
	{
		DetailBuilder.GetObjectsBeingCustomized(ObjectsBeingCustomized);
		
		// Hide all categories besides the Composite category
		static const FName CompositeCategoryName = "Composite";
		
		TArray<FName> CategoryNames;
		DetailBuilder.GetCategoryNames(CategoryNames);

		for (const FName& CategoryName : CategoryNames)
		{
			if (CategoryName == CompositeCategoryName)
			{
				continue;
			}
			
			DetailBuilder.HideCategory(CategoryName);
		}

		// TransformCommon is a custom category that doesn't get returned by GetCategoryNames that also needs to be hidden
		DetailBuilder.HideCategory(TEXT("TransformCommon"));

		IDetailCategoryBuilder& CompositeCategory = DetailBuilder.EditCategory(CompositeCategoryName, LOCTEXT("CompositeActorCategoryName", "Composite Actor"));

		CompositeCategory.AddCustomRow(LOCTEXT("CompositeActorNameFilterText", "Name"))
			.NameContent()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("CompositeActorNameProperty", "Name"))
				.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"))
			]
			.ValueContent()
			[
				SNew(SEditableTextBox)
				.Text_Lambda([this]
				{
					if (ObjectsBeingCustomized.Num() == 1 && ObjectsBeingCustomized[0].IsValid() && ObjectsBeingCustomized[0]->IsA<AActor>())
					{
						return FText::FromString(Cast<AActor>(ObjectsBeingCustomized[0])->GetActorLabel());
					}
					if (ObjectsBeingCustomized.Num() > 1)
					{
						return LOCTEXT("MultipleValuesLabel", "Multiple Values");
					}

					return FText::GetEmpty();
				})
				.OnTextCommitted_Lambda([this](const FText& InText, ETextCommit::Type InCommitType)
				{
					if (ObjectsBeingCustomized.Num() == 1 && ObjectsBeingCustomized[0].IsValid() && ObjectsBeingCustomized[0]->IsA<AActor>())
					{
						FScopedTransaction RenameActorTransaction(LOCTEXT("RenameActorTransaction", "Rename Composite Actor"));
						FActorLabelUtilities::RenameExistingActor(Cast<AActor>(ObjectsBeingCustomized[0]), InText.ToString(), true);
					}
				})
				.IsEnabled_Lambda([this]
				{
					return ObjectsBeingCustomized.Num() == 1;
				})
			];
		
		DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(ACompositeActor, bIsActive));
		DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(ACompositeActor, CompositeLayers));

		TSharedPtr<IPropertyHandle> CameraActorHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(ACompositeActor, CameraActor));
		CompositeCustomizationHelpers::CustomizeCameraActorProperty(DetailBuilder, CameraActorHandle);

		// Surface the view projection component's bIsEnabled at the top of the Composite advanced section
		// so users can toggle it without drilling into the component.
		CompositeCategory.AddCustomRow(LOCTEXT("EnableCameraProjectionFilterText", "Enable Camera Projection"), /*bForAdvanced=*/ true)
			.NameContent()
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(LOCTEXT("EnableCameraProjectionLabel", "Enable Camera Projection"))
				.ToolTipText(LOCTEXT("EnableCameraProjectionTooltip", "Convenience toggle that drives the enabled state of the Composite Actor's Camera View Projection component.\nDisabling it detaches the projection source from the camera, freezing the Material Parameter Collection at its last value."))
			]
			.ValueContent()
			[
				SNew(SCheckBox)
				.IsChecked(this, &FCompositeActorPanelDetailCustomization::GetCameraProjectionEnabledState)
				.OnCheckStateChanged(this, &FCompositeActorPanelDetailCustomization::OnCameraProjectionEnabledChanged)
			];
	}

private:
	ECheckBoxState GetCameraProjectionEnabledState() const
	{
		TOptional<bool> Aggregate;
		for (const TWeakObjectPtr<UObject>& WeakObject : ObjectsBeingCustomized)
		{
			ACompositeActor* Actor = Cast<ACompositeActor>(WeakObject.Get());
			if (!Actor)
			{
				continue;
			}

			UCompositeViewProjectionComponent* Component = Actor->GetComponentByClass<UCompositeViewProjectionComponent>();
			if (!Component)
			{
				continue;
			}

			if (!Aggregate.IsSet())
			{
				Aggregate = Component->bIsEnabled;
			}
			else if (Aggregate.GetValue() != Component->bIsEnabled)
			{
				return ECheckBoxState::Undetermined;
			}
		}

		if (!Aggregate.IsSet())
		{
			return ECheckBoxState::Unchecked;
		}
		return Aggregate.GetValue() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	}

	void OnCameraProjectionEnabledChanged(ECheckBoxState NewState)
	{
		if (NewState == ECheckBoxState::Undetermined || GetCameraProjectionEnabledState() == NewState)
		{
			return;
		}

		const bool bNewValue = (NewState == ECheckBoxState::Checked);

		FProperty* Property = FindFProperty<FProperty>(UCompositeViewProjectionComponent::StaticClass(), GET_MEMBER_NAME_CHECKED(UCompositeViewProjectionComponent, bIsEnabled));
		FPropertyChangedEvent PropertyEvent(Property, EPropertyChangeType::ValueSet);

		FScopedTransaction Transaction(LOCTEXT("SetEnableCameraProjection", "Set Enable Camera Projection"));

		for (const TWeakObjectPtr<UObject>& WeakObject : ObjectsBeingCustomized)
		{
			ACompositeActor* Actor = Cast<ACompositeActor>(WeakObject.Get());
			if (!Actor)
			{
				continue;
			}

			UCompositeViewProjectionComponent* Component = Actor->GetComponentByClass<UCompositeViewProjectionComponent>();
			if (!Component || Component->bIsEnabled == bNewValue)
			{
				continue;
			}

			Component->PreEditChange(Property);
			Component->bIsEnabled = bNewValue;
			Component->PostEditChangeProperty(PropertyEvent);
		}
	}

private:
	TArray<TWeakObjectPtr<UObject>> ObjectsBeingCustomized;
};

void SCompositeEditorPanel::RegisterTabSpawner()
{
	FLevelEditorModule& LevelEditorModule = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor");
	if (TSharedPtr<FTabManager> LevelEditorTabManager = LevelEditorModule.GetLevelEditorTabManager())
	{
		LevelEditorTabManager->RegisterTabSpawner(CompositingEditorPanel::CompositeEditorTabName, FOnSpawnTab::CreateStatic(&CompositingEditorPanel::CreateTab))
			.SetDisplayName(LOCTEXT("PanelDisplayName", "Composure"))
			.SetTooltipText(LOCTEXT("PanelTooltipText", "Panel for viewing and editing compositing actors in the current level"))
			.SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorVirtualProductionCategory())
			.SetIcon(FSlateIcon(FCompositeEditorStyle::Get().GetStyleSetName(), "CompositeEditor.Composure"));
	}
}

void SCompositeEditorPanel::UnregisterTabSpawner()
{
	FLevelEditorModule& LevelEditorModule = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor");
	if (TSharedPtr<FTabManager> LevelEditorTabManager = LevelEditorModule.GetLevelEditorTabManager())
	{
		LevelEditorTabManager->UnregisterTabSpawner(CompositingEditorPanel::CompositeEditorTabName);
	}
}

void SCompositeEditorPanel::UpdateActivePanelSelection(const TArray<UObject*>& InSelection)
{
	FLevelEditorModule& LevelEditorModule = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor");
	if (TSharedPtr<FTabManager> LevelEditorTabManager = LevelEditorModule.GetLevelEditorTabManager())
	{
		if (TSharedPtr<SDockTab> Tab = LevelEditorTabManager->FindExistingLiveTab(CompositingEditorPanel::CompositeEditorTabName))
		{
			if (TSharedPtr<SCompositeEditorPanel> CompositePanel = StaticCastSharedPtr<SCompositeEditorPanel>(Tab->GetContent().ToSharedPtr()))
			{
				CompositePanel->SelectObjects(InSelection);

				// If the composure panel has a valid selection after selecting the objects, draw attention to the panel so it gets put into view
				if (CompositePanel->GetSelectedObjects().Num() > 0)
				{
					LevelEditorTabManager->DrawAttention(Tab.ToSharedRef());
				}
			}
		}
	}
}

TArray<UObject*> SCompositeEditorPanel::GetActivePanelSelection()
{
	FLevelEditorModule& LevelEditorModule = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor");
	if (TSharedPtr<FTabManager> LevelEditorTabManager = LevelEditorModule.GetLevelEditorTabManager())
	{
		if (TSharedPtr<SDockTab> Tab = LevelEditorTabManager->FindExistingLiveTab(CompositingEditorPanel::CompositeEditorTabName))
		{
			if (TSharedPtr<SCompositeEditorPanel> CompositePanel = StaticCastSharedPtr<SCompositeEditorPanel>(Tab->GetContent().ToSharedPtr()))
			{
				return CompositePanel->GetSelectedObjects();
			}
		}
	}

	return { };
}

void SCompositeEditorPanel::Construct(const FArguments& InArgs)
{
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewArgs.bAllowMultipleTopLevelObjects = true;
	DetailsViewArgs.bShowPropertyMatrixButton = false;

	DetailsView = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(DetailsViewArgs);
	DetailsView->SetKeyframeHandler(MakeShared<FCompositeDetailKeyframeHandler>());
	DetailsView->RegisterInstancedCustomPropertyLayout(ACompositeActor::StaticClass(), FOnGetDetailCustomizationInstance::CreateLambda([]
	{
		return MakeShared<FCompositeActorPanelDetailCustomization>();
	}));

	// Register layer property layouts for this panel. Pass selection is managed by the main tree.
	DetailsView->RegisterInstancedCustomPropertyLayout(UCompositeLayerPlate::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FCompositeLayerPlateCustomization::MakeInstance));
	DetailsView->RegisterInstancedCustomPropertyLayout(UCompositeLayerSceneCapture::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FCompositeLayerSceneCaptureCustomization::MakeInstance));
	DetailsView->RegisterInstancedCustomPropertyLayout(UCompositeLayerPlanarReflection::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FCompositeLayerPlanarReflectionCustomization::MakeInstance));
	DetailsView->RegisterInstancedCustomPropertyLayout(UCompositeLayerShadowReflection::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FCompositeLayerShadowReflectionCustomization::MakeInstance));
	DetailsView->RegisterInstancedCustomPropertyLayout(UCompositeLayerSingleLightShadow::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FCompositeLayerSingleLightShadowCustomization::MakeInstance));
	DetailsView->RegisterInstancedCustomPropertyLayout(UCompositeLayerMainRender::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FCompositeLayerSimplePassesCustomization::MakeInstance));
	DetailsView->RegisterInstancedCustomPropertyLayout(UCompositeLayerProcessing::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FCompositeLayerSimplePassesCustomization::MakeInstance));

	// Pass rows display their properties directly. The base pass customization skips layers,
	// whose property layouts are supplied by the registrations above.
	DetailsView->RegisterInstancedCustomPropertyLayout(UCompositePassBase::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FCompositePassBaseCustomization::MakeInstance));

	ChildSlot
	[
		SNew(SSplitter)
		.Orientation(EOrientation::Orient_Vertical)

		+SSplitter::Slot()
		.Value(0.25f)
		.MinSize(this, &SCompositeEditorPanel::GetLayerTreeMinHeight)
		[
			SAssignNew(LayerTree, SCompositePanelLayerTree)
			.OnSelectionChanged(this, &SCompositeEditorPanel::OnLayerSelectionChanged)
			.OnLayerStateChanged(this, &SCompositeEditorPanel::OnLayerStateChanged)
		]

		+SSplitter::Slot()
		.Value(0.75f)
		[
			DetailsView.ToSharedRef()
		]
	];
}

void SCompositeEditorPanel::SelectCompositeActors(const TArray<TWeakObjectPtr<ACompositeActor>>& InCompositeActors)
{
	if (LayerTree.IsValid())
	{
		LayerTree->SelectCompositeActors(InCompositeActors);
	}
}

void SCompositeEditorPanel::SelectObjects(const TArray<UObject*>& InSelection)
{
	// Selections made elsewhere (e.g. the Color Grading mixer) are revealed, so a search hiding them can't drop them
	if (LayerTree.IsValid()) { LayerTree->RevealObjects(InSelection); }
}

TArray<UObject*> SCompositeEditorPanel::GetSelectedObjects() const
{
	return LayerTree.IsValid() ? LayerTree->GetSelectedObjects() : TArray<UObject*>();
}

SCompositeEditorPanel::~SCompositeEditorPanel()
{
	// If this panel's selection put the Transform 2D gizmo up, take it down with the panel
	if (UCompositePassTransform2D* ActiveTransformPass = SCompositeTransform2DGizmo::GetActivePass())
	{
		if (GetSelectedObjects().Contains(ActiveTransformPass))
		{
			SCompositeTransform2DGizmo::Hide();
		}
	}
}

void SCompositeEditorPanel::OnLayerSelectionChanged(const TArray<UObject*>& SelectedLayers)
{
	// The same pass can show on two rows, so work with distinct objects
	TArray<UObject*> DistinctObjects;
	for (UObject* Object : SelectedLayers) { DistinctObjects.AddUnique(Object); }

	if (DetailsView.IsValid()) { DetailsView->SetObjects(DistinctObjects); }

	// Show the Transform 2D viewport gizmo while a single Transform 2D pass is selected
	UCompositePassTransform2D* Transform2DPass = DistinctObjects.Num() == 1 ? Cast<UCompositePassTransform2D>(DistinctObjects[0]) : nullptr;
	if (Transform2DPass)
	{
		SCompositeTransform2DGizmo::ShowForPass(Transform2DPass);
	}
	else
	{
		SCompositeTransform2DGizmo::Hide();
	}

	GetOnSelectionChanged().Broadcast();
}

void SCompositeEditorPanel::OnLayerStateChanged()
{
	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}
}

float SCompositeEditorPanel::GetLayerTreeMinHeight() const
{
	if (LayerTree.IsValid())
	{
		const float PanelHeight = GetCachedGeometry().GetLocalSize().Y;
		const float LayerTreeHeight = LayerTree->GetMinimumHeight();

		// Splitter panels get confused if a slot has a minimum size larger than the splitter, so only
		// return a non-zero minimum when whole panel is larger than the minimum
		if (PanelHeight > LayerTreeHeight)
		{
			return FMath::Min(LayerTreeHeight, PanelHeight * 0.6f);
		}
	}

	return 0.0f;
}

#undef LOCTEXT_NAMESPACE
