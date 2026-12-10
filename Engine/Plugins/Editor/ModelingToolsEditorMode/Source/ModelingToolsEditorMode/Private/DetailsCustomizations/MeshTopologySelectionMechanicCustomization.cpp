// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DetailsCustomizations/MeshTopologySelectionMechanicCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "EditorViewportCommands.h"
#include "Framework/MultiBox/MultiBoxBuilder.h" // FSlimHorizontalToolBarBuilder
#include "ModelingToolsEditorModeStyle.h"
#include "ModelingWidgets/ModelingCustomizationUtil.h"
#include "Selection/MeshTopologySelectionMechanic.h"

#define LOCTEXT_NAMESPACE "MeshTopologySelectionMechanicCustomizations"

using namespace UE::ModelingUI;

TSharedRef<IDetailCustomization> FMeshTopologySelectionMechanicPropertiesDetails::MakeInstance()
{
	return MakeShareable(new FMeshTopologySelectionMechanicPropertiesDetails);
}

void FMeshTopologySelectionMechanicPropertiesDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	// Get the property object that we're customizing
	TArray<TWeakObjectPtr<UObject>> ObjectsBeingCustomized;
	DetailBuilder.GetObjectsBeingCustomized(ObjectsBeingCustomized);
	if (!ensure(ObjectsBeingCustomized.Num() > 0))
	{
		return;
	}
	UMeshTopologySelectionMechanicProperties* Properties = CastChecked<UMeshTopologySelectionMechanicProperties>(ObjectsBeingCustomized[0]);
	
	// Create a toolbar for the selection filter
	TSharedPtr<FUICommandList> CommandList = MakeShared<FUICommandList>();
	FSlimHorizontalToolBarBuilder ToolbarBuilder(CommandList, FMultiBoxCustomization::None);

	FName ToolBarStyle = "PolyEd.SelectionToolbar";
	ToolbarBuilder.SetStyle(FModelingToolsEditorModeStyle::Get().Get(), ToolBarStyle);
	ToolbarBuilder.SetLabelVisibility(EVisibility::Collapsed);

	// Given bool property and the icon name, adds the button to the builder
	auto AddToggleButtonForBool = [&ToolbarBuilder, Properties](TSharedPtr<IPropertyHandle> BoolPropertyHandle, FName IconName)
	{
		ToolbarBuilder.AddToolBarButton(FUIAction(
			FExecuteAction::CreateWeakLambda(Properties, [BoolPropertyHandle]()
			{
				bool bCurrentValue = false;
				BoolPropertyHandle->GetValue(bCurrentValue);
				BoolPropertyHandle->SetValue(!bCurrentValue);
			}),
			FCanExecuteAction::CreateWeakLambda(Properties, [BoolPropertyHandle]() { 
				return BoolPropertyHandle->IsEditable();
			}),
			FIsActionChecked::CreateWeakLambda(Properties, [BoolPropertyHandle]()
			{
				bool bValue = false;
				BoolPropertyHandle->GetValue(bValue);
				return bValue;
			})),
			NAME_None, // Extension hook
			TAttribute<FText>(BoolPropertyHandle->GetPropertyDisplayName()), // Label
			TAttribute<FText>(BoolPropertyHandle->GetToolTipText()), // Tooltip
			TAttribute<FSlateIcon>(FSlateIcon(FModelingToolsEditorModeStyle::Get()->GetStyleSetName(), IconName)), 
			EUserInterfaceActionType::ToggleButton);
	};

	if (Properties->bDisplaySelectionDragToolsControls)
	{
		auto AddToggleButtonForSelectionDragToolEnum = [&ToolbarBuilder, Properties](TSharedPtr<IPropertyHandle> EnumPropertyHandle, EMeshTopologySelectionMechanicDragTool EnumValue, FSlateIcon Icon)
			{
				ToolbarBuilder.AddToolBarButton(FUIAction(
					FExecuteAction::CreateWeakLambda(Properties, [EnumPropertyHandle, EnumValue]()
						{
							EnumPropertyHandle->SetValue((uint8)EnumValue);
						}),
					FCanExecuteAction::CreateWeakLambda(Properties, [EnumPropertyHandle]() {
						return EnumPropertyHandle->IsEditable();
						}),
					FIsActionChecked::CreateWeakLambda(Properties, [EnumPropertyHandle, EnumValue]()
						{
							uint8 Value = 0;
							EnumPropertyHandle->GetValue(Value);
							return (Value == (uint8)EnumValue);
						})),
					NAME_None, // Extension hook
					TAttribute<FText>(EnumPropertyHandle->GetPropertyDisplayName()), // Label
					TAttribute<FText>(EnumPropertyHandle->GetToolTipText()), // Tooltip
					TAttribute<FSlateIcon>(Icon),
					EUserInterfaceActionType::ToggleButton);
			};

		TSharedPtr<IPropertyHandle> SelectionDragToolHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMeshTopologySelectionMechanicProperties, SelectionDragTool),
			UMeshTopologySelectionMechanicProperties::StaticClass());
		SelectionDragToolHandle->MarkHiddenByCustomization();

		ToolbarBuilder.BeginSection("SelectionDragTools");
		ToolbarBuilder.BeginBlockGroup();

		AddToggleButtonForSelectionDragToolEnum(SelectionDragToolHandle, EMeshTopologySelectionMechanicDragTool::Marquee, FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.StrictBoxSelect"));
		AddToggleButtonForSelectionDragToolEnum(SelectionDragToolHandle, EMeshTopologySelectionMechanicDragTool::Lasso, FSlateIcon(FModelingToolsEditorModeStyle::Get()->GetStyleSetName(), "PolyEd.SelectByLasso"));

		ToolbarBuilder.EndBlockGroup();
		ToolbarBuilder.EndSection();
	}

	ToolbarBuilder.BeginSection("SelectionFilter");
	ToolbarBuilder.BeginBlockGroup();

	// This first bool we're not going to hide. Instead we're going to end up replacing it with the selection filter below
	TSharedPtr<IPropertyHandle> FirstHandle = nullptr;

	// Hide or add a toggle button for the given property based on bCanSelect
	auto ProcessButtonForBool = [&FirstHandle, AddToggleButtonForBool](TSharedPtr<IPropertyHandle> PropertyHandle, bool bCanSelect, FName IconName, bool& bCurrentlySelecting)
	{
		if (bCanSelect)
		{
			if (FirstHandle == nullptr)
			{
				FirstHandle = PropertyHandle;
			}
			else
			{
				PropertyHandle->MarkHiddenByCustomization();
			}
			AddToggleButtonForBool(PropertyHandle, IconName);
		}
		else
		{
			bCurrentlySelecting = false;
			PropertyHandle->MarkHiddenByCustomization();
		}
	};

	ProcessButtonForBool(DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMeshTopologySelectionMechanicProperties, bSelectVertices), UMeshTopologySelectionMechanicProperties::StaticClass()),
		Properties->bCanSelectVertices,
		"PolyEd.SelectCorners",
		Properties->bSelectVertices);

	ProcessButtonForBool(DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMeshTopologySelectionMechanicProperties, bSelectEdges), UMeshTopologySelectionMechanicProperties::StaticClass()),
		Properties->bCanSelectEdges,
		"PolyEd.SelectEdges",
		Properties->bSelectEdges);

	ProcessButtonForBool(DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMeshTopologySelectionMechanicProperties, bSelectFaces), UMeshTopologySelectionMechanicProperties::StaticClass()),
		Properties->bCanSelectFaces,
		"PolyEd.SelectFaces",
		Properties->bSelectFaces);


	ToolbarBuilder.EndBlockGroup();
	ToolbarBuilder.EndSection();

	TSharedPtr<IPropertyHandle> SelectEdgeLoopsHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMeshTopologySelectionMechanicProperties, bSelectEdgeLoops),
		UMeshTopologySelectionMechanicProperties::StaticClass());
	SelectEdgeLoopsHandle->MarkHiddenByCustomization();
	
	TSharedPtr<IPropertyHandle> SelectEdgeRingsHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMeshTopologySelectionMechanicProperties, bSelectEdgeRings),
		UMeshTopologySelectionMechanicProperties::StaticClass());
	SelectEdgeRingsHandle->MarkHiddenByCustomization();

	if (Properties->bDisplayPolygroupReliantControls)
	{
		ToolbarBuilder.BeginSection("ExtraSelectionModes");
		ToolbarBuilder.BeginBlockGroup();

		AddToggleButtonForBool(SelectEdgeLoopsHandle, "PolyEd.SelectEdgeLoops");
		AddToggleButtonForBool(SelectEdgeRingsHandle, "PolyEd.SelectEdgeRings");

		ToolbarBuilder.EndBlockGroup();
		ToolbarBuilder.EndSection();
	}

	// Now we're going to take one of the old checkboxes and replace it with our seleciton filter. Doing this instead
	// of creating a custom row allows us to use the original splitter, which will then align with the other splitters.
	if (FirstHandle)
	{
		IDetailPropertyRow* SelectionFilterRow = DetailBuilder.EditDefaultProperty(FirstHandle);

		const FText SelectionFilterLabel = LOCTEXT("SelectionFilterLabel", "Selection Filter");

		SelectionFilterRow->CustomWidget()
			.NameContent()
			[
				FirstHandle->CreatePropertyNameWidget(SelectionFilterLabel, SelectionFilterLabel)
			]
			.ValueContent()
			[
				SNew(SBox)
				.Padding(FMargin(0, ModelingUIConstants::DetailRowVertPadding))
				[
					ToolbarBuilder.MakeWidget()
				]
			];
	}
}

#undef LOCTEXT_NAMESPACE