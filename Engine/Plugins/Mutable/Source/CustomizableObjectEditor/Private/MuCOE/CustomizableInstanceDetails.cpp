// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CustomizableInstanceDetails.h"

#include "Animation/AnimInstance.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "CustomizableObjectInstanceEditor.h"
#include "ContentBrowserModule.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Editor.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IDetailsView.h"
#include "IDetailGroup.h"
#include "IDetailPropertyRow.h"
#include "IStructureDataProvider.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "PropertyHandle.h"
#include "Misc/TransactionObjectEvent.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Toolkits/ToolkitManager.h"
#include "Math/Transform.h"
#include "PropertyCustomizationHelpers.h"
#include "MuCO/CustomizableObjectInstancePrivate.h"
#include "MuCO/CustomizableObject.h"
#include "MuCO/CustomizableObjectInstance.h"
#include "MuCOE/CustomizableObjectEditor.h"
#include "MuCOE/UnrealEditorPortabilityHelpers.h"
#include "AssetThumbnail.h"
#include "Slate/DeferredCleanupSlateBrush.h"
#include "Widgets/Input/SSearchableComboBox.h"
#include "MuCO/LoadUtils.h"
#include "Types/SlateEnums.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Colors/SColorPicker.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/STextComboBox.h"
#include "Widgets/Input/SRotatorInputBox.h"
#include "Widgets/Input/SVectorInputBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Engine/Blueprint.h"
#include "Engine/Texture.h"
#include "Engine/SkeletalMesh.h"
#include "Nodes/ExternalTypeCustomization.h"
#include "MuCOE/MutableInstancedStructParameterValue.h"
#include "StructUtilsMetadata.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

class UObject;

#define LOCTEXT_NAMESPACE "CustomizableInstanceDetails"

// Define here metadata keywords used in the properties details
namespace UIMetadataKeyWords
{
	// Key name for float slider decorators
	constexpr TCHAR const* FloatDecoratorName = TEXT("SliderImage");
}


TSharedRef<IDetailCustomization> FCustomizableInstanceDetails::MakeInstance()
{
	return MakeShareable(new FCustomizableInstanceDetails);
}


void FCustomizableInstanceDetails::CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder)
{
	LayoutBuilder = DetailBuilder;

	TSharedPtr<const IDetailsView> DetailsView = DetailBuilder->GetDetailsViewSharedPtr();
	check(DetailsView.IsValid());
	check(DetailsView->GetSelectedObjects().Num());

	CustomInstance = Cast<UCustomizableObjectInstance>(DetailsView->GetSelectedObjects()[0].Get());
	check(CustomInstance.IsValid());

	TSharedPtr<IToolkit> FoundAssetEditor = FToolkitManager::Get().FindEditorForAsset(CustomInstance.Get());
	TSharedPtr<ICustomizableObjectInstanceEditor> EditorPtr;

	// Tab spawned in a COEInstanceEditor
	if (FoundAssetEditor.IsValid()) 
	{
		if (TSharedPtr<FCustomizableObjectInstanceEditor> InstanceEditor = StaticCastSharedPtr<FCustomizableObjectInstanceEditor>(FoundAssetEditor))
		{
			EditorPtr = StaticCastSharedPtr<ICustomizableObjectInstanceEditor>(InstanceEditor);
		}
	}

	if (!FoundAssetEditor.IsValid())
	{
		FoundAssetEditor = FToolkitManager::Get().FindEditorForAsset(CustomInstance->GetCustomizableObject());

		// Tab spawned in a COEditor
		if (FoundAssetEditor.IsValid())
		{
			if (TSharedPtr<FCustomizableObjectEditor> ObjectEditor = StaticCastSharedPtr<FCustomizableObjectEditor>(FoundAssetEditor))
			{
				EditorPtr = StaticCastSharedPtr<ICustomizableObjectInstanceEditor>(ObjectEditor);
			}
		}
	}
	check(EditorPtr.IsValid());

	WeakEditor = EditorPtr.ToWeakPtr();
	
	// Delegate to refresh the details when the instance has finished the Update
	CustomInstance->UpdatedNativeDelegate.AddSP(this, &FCustomizableInstanceDetails::InstanceUpdated);
	CustomInstance->GetPrivate()->OnInstanceTransactedDelegate.AddSP(this, &FCustomizableInstanceDetails::OnInstanceTransacted);

	// New Category that will store all properties widgets
	IDetailCategoryBuilder& ResourcesCategory = DetailBuilder->EditCategory("Generated Resources");
	IDetailCategoryBuilder& VisibilitySettingsCategory = DetailBuilder->EditCategory("ParametersVisibility");
	IDetailCategoryBuilder& ParametersCategory = DetailBuilder->EditCategory("Instance Parameters");

	// Showing warning message in case that the instance has not been compiled
	UCustomizableObject* CustomizableObject = CustomInstance->GetCustomizableObject();
	if (!CustomizableObject)
	{
		VisibilitySettingsCategory.AddCustomRow(LOCTEXT("CustomizableInstanceDetails_NoCOMessage", "Instance Parameters"))
		[
			SNew(STextBlock).Text(LOCTEXT("Model not compiled", "Model not compiled"))
		];

		return;
	}

	CustomizableObject->GetPostCompileDelegate().AddSP(this, &FCustomizableInstanceDetails::ObjectCompiled);

	// States and parameters are defined by the compiled Customizable Object. The details are refreshed once the instance is updated.
	if (!CustomizableObject->IsCompiled())
	{
		VisibilitySettingsCategory.AddCustomRow(LOCTEXT("CustomizableInstanceDetails_NotCompiledMessage", "Instance Parameters"))
		[
			SNew(STextBlock).Text(LOCTEXT("Model not compiled", "Model not compiled"))
		];

		return;
	}

	TArray<UObject*> Private;
	Private.Add(CustomInstance->GetPrivate());

	FAddPropertyParams PrivatePropertyParams;
	PrivatePropertyParams.HideRootObjectNode(true);

	ResourcesCategory.InitiallyCollapsed(true);
	IDetailPropertyRow* PrivateDataRow = ResourcesCategory.AddExternalObjects(Private, EPropertyLocation::Default, PrivatePropertyParams);

	// State Selector Widget
	VisibilitySettingsCategory.AddCustomRow(LOCTEXT("CustomizableInstanceDetails_StateSelector", "State"))
	.NameContent()
	[
		SNew(STextBlock)
		.Text(LOCTEXT("StateSelector_Text","State"))
		.ToolTipText(LOCTEXT("StateSelector_Tooltip","Select a state."))
	]
	.ValueContent()
	.HAlign(EHorizontalAlignment::HAlign_Fill)
	[
		GenerateStateSelector()
	];

	// Only Runtime FParameters Option
	VisibilitySettingsCategory.AddCustomRow( LOCTEXT("CustomizableInstanceDetails_RuntimeParm", "Only Runtime") )
	.NameContent()
	[
		SNew(STextBlock)
		.Text(FText::FromString("Only Runtime"))
	]
	.ValueContent()
	.HAlign(EHorizontalAlignment::HAlign_Fill)
	[
		SNew(SCheckBox)
		.IsChecked(CustomInstance->GetPrivate()->bShowOnlyRuntimeParameters ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
		.OnCheckStateChanged(this, &FCustomizableInstanceDetails::OnShowOnlyRuntimeSelectionChanged)
	];
	
	// Only Relevant FParameters Option
	VisibilitySettingsCategory.AddCustomRow( LOCTEXT("CustomizableInstanceDetails_RelevantParam", "Only Relevant") )
	.NameContent()
	[
		SNew(STextBlock)
		.Text(FText::FromString("Only Relevant"))
	]
	.ValueContent()
	.HAlign(EHorizontalAlignment::HAlign_Fill)
	[
		SNew(SCheckBox)
		.IsChecked(CustomInstance->GetPrivate()->bShowOnlyRelevantParameters ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
		.OnCheckStateChanged(this, &FCustomizableInstanceDetails::OnShowOnlyRelevantSelectionChanged)
	];
	
	// Show UI sections Option
	VisibilitySettingsCategory.AddCustomRow( LOCTEXT("CustomizableInstanceDetails_UISections", "UI Sections") )
	.NameContent()
	[
		SNew(STextBlock)
		.Text(FText::FromString("UI Sections"))
	]
	.ValueContent()
	.HAlign(EHorizontalAlignment::HAlign_Fill)
	[
		SNew(SCheckBox)
		.IsChecked(CustomInstance->GetPrivate()->bShowUISections ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
		.OnCheckStateChanged(this, &FCustomizableInstanceDetails::OnUseUISectionsSelectionChanged)
	];

	
	// Show UI thumbnails Option
	VisibilitySettingsCategory.AddCustomRow( LOCTEXT("CustomizableInstanceDetails_UIThumbnails", "UI Thumbnails") )
	.NameContent()
	[
		SNew(STextBlock)
		.Text(FText::FromString("UI Thumbnails"))
	]
	.ValueContent()
	.HAlign(EHorizontalAlignment::HAlign_Fill)
	[
		SNew(SCheckBox)
		.IsChecked(CustomInstance->GetPrivate()->bShowUIThumbnails ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
		.OnCheckStateChanged(this, &FCustomizableInstanceDetails::OnUseUIThumbnailsSelectionChanged)
	];

	// Gameplay filters property
	{
		TSharedPtr<ICustomizableObjectInstanceEditor> Editor = GetEditorChecked();
		if (UCustomizableObjectEditorProperties* EditorProperties = Editor->GetEditorProperties())
		{
			IDetailPropertyRow* FilterPropertyRow = VisibilitySettingsCategory.AddExternalObjectProperty({ EditorProperties }, GET_MEMBER_NAME_CHECKED(UCustomizableObjectEditorProperties, Filter));
			check(FilterPropertyRow);
			FilterPropertyRow->GetPropertyHandle()->SetOnChildPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FCustomizableInstanceDetails::Refresh));
		
			Filter = EditorProperties->Filter.GameplayTagsFilter;
			FilterType = EditorProperties->Filter.GameplayTagsFilterType;
		}
	}


	// Copy, Paste and Reset FParameters
	ParametersCategory.AddCustomRow(LOCTEXT("CustomizableInstanceDetails_CopyPasteResetButtons", "Copy Paste Reset"))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(2.0f)
		.Padding(0.0f, 5.0f, 0.0f, 5.0f)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.Text(LOCTEXT("Copy_Parameters", "Copy Parameters"))
			.OnClicked(this, &FCustomizableInstanceDetails::OnCopyAllParameters)
			.IsEnabled(CustomInstance->HasAnyParameters())
			.ToolTipText(FText::FromString(FString("Copy the preview Instance parameters")))
		]
		+ SHorizontalBox::Slot()
		.FillWidth(2.0f)
		.Padding(0.0f, 5.0f, 0.0f, 5.0f)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.Text(LOCTEXT("Paste_Parameters", "Paste Parameters"))
			.OnClicked(this, &FCustomizableInstanceDetails::OnPasteAllParameters)
			.IsEnabled(CustomInstance->HasAnyParameters())
			.ToolTipText(FText::FromString(FString("Paste the preview Instance parameters")))
		]
		+ SHorizontalBox::Slot()
		.FillWidth(2.0f)
		.Padding(0.0f, 5.0f, 0.0f, 5.0f)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.Text(LOCTEXT("Reset_Integer_Parameters", "Reset parameters"))
			.OnClicked(this, &FCustomizableInstanceDetails::OnResetAllParameters)
			.IsEnabled(CustomInstance->HasAnyParameters())
			.ToolTipText(FText::FromString(FString("Clear the preview Instance parameters")))
		]
	];

	// FParameters Widgets
	if (bool bHiddenParamsRuntime = GenerateParametersView(ParametersCategory))
	{
		FText HiddenParamsRuntimeMessage = LOCTEXT("CustomizableInstanceDetails_HiddenParamsRuntime", "Parameters are hidden due to their Runtime type. \nUncheck the Only Runtime checkbox to see them.");

		ParametersCategory.AddCustomRow(LOCTEXT("CustomizableInstanceDetails_HiddenParamsRuntimeRow", "Parameters are hidden"))
		[
			SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(2.0f)
				.Padding(0.0f, 15.0f, 0.0f, 5.0f)
				[
					SNew(STextBlock)
						.Text(HiddenParamsRuntimeMessage)
						.ToolTipText(HiddenParamsRuntimeMessage)
						.AutoWrapText(true)
				]
		];
	}
}


void FCustomizableInstanceDetails::Refresh() const
{
	if (IDetailLayoutBuilder* Layout = LayoutBuilder.Pin().Get()) // Raw because we don't want to keep alive the details builder when calling the force refresh details
	{
		Layout->ForceRefreshDetails();
	}
}


void FCustomizableInstanceDetails::UpdateInstance()
{
	if (CustomInstance->GetPrivate()->UpdateLogger)
	{
		// Clear the States tab before loging all the messages
		CustomInstance->GetPrivate()->UpdateLogger->ClearLogMessageList();
	}

	CustomInstance->UpdateSkeletalMeshAsync(true, true);
	CustomInstance->PostEditChange();
}


void FCustomizableInstanceDetails::InstanceUpdated(UCustomizableObjectInstance* Instance) const
{
	// Check the instance update context to aboid unecessary UI updates.
	if (!bUpdatingSlider)
	{
		Refresh();
	}
}


void FCustomizableInstanceDetails::ObjectCompiled()
{
	if (!bUpdatingSlider)
	{
		Refresh();
	}
}


// STATE SELECTOR -----------------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> FCustomizableInstanceDetails::GenerateStateSelector()
{
	UCustomizableObject* CustomizableObject = CustomInstance->GetCustomizableObject();

	// States selector options
	const int NumStates = CustomizableObject->GetStateCount();
	const int32 CurrentState = CustomizableObject->GetPrivate()->FindState(CustomInstance->GetCurrentState());
	TSharedPtr<FString> CurrentStateName = nullptr;
	
	//I think that this is not necessary. There is always a "Default" state
	if (NumStates == 0)
	{
		StateNames.Add(MakeShareable(new FString("Default")));
		CurrentStateName = StateNames.Last();
	}

	for (int StateIndex = 0; StateIndex < NumStates; ++StateIndex)
	{
		if (StateIndex == CurrentState)
		{
			CurrentStateName = MakeShareable(new FString(CustomizableObject->GetPrivate()->GetStateName(StateIndex)));
			StateNames.Add(CurrentStateName);
		}
		else
		{
			StateNames.Add(MakeShareable(new FString(CustomizableObject->GetPrivate()->GetStateName(StateIndex))));
		}
	}

	StateNames.Sort([](const TSharedPtr<FString>& LHS, const TSharedPtr<FString>& RHS)
	{
		return *LHS < *RHS;
	});

	return SNew(STextComboBox)
		.OptionsSource(&StateNames)
		.InitiallySelectedItem(CurrentStateName.IsValid() ? CurrentStateName : StateNames[0])
		.OnSelectionChanged(this, &FCustomizableInstanceDetails::OnStateComboBoxSelectionChanged);
}


void FCustomizableInstanceDetails::OnStateComboBoxSelectionChanged(TSharedPtr<FString> Selection, ESelectInfo::Type SelectInfo)
{
	if (Selection.IsValid())
	{
		{
			FScopedTransaction LocalTransaction(LOCTEXT("OnStateSelectionChanged", "Change State"));
			CustomInstance->Modify();
			CustomInstance->SetCurrentState(*Selection);
		}

		UpdateInstance();
	}
}


void FCustomizableInstanceDetails::OnShowOnlyRuntimeSelectionChanged(ECheckBoxState InCheckboxState)
{
	CustomInstance->GetPrivate()->bShowOnlyRuntimeParameters = InCheckboxState == ECheckBoxState::Checked;
	Refresh();
}


void FCustomizableInstanceDetails::OnShowOnlyRelevantSelectionChanged(ECheckBoxState InCheckboxState)
{
	CustomInstance->GetPrivate()->bShowOnlyRelevantParameters = InCheckboxState == ECheckBoxState::Checked;
	Refresh();
}


void FCustomizableInstanceDetails::OnUseUISectionsSelectionChanged(ECheckBoxState InCheckboxState)
{
	CustomInstance->GetPrivate()->bShowUISections = InCheckboxState == ECheckBoxState::Checked;
	Refresh();
}

void FCustomizableInstanceDetails::OnUseUIThumbnailsSelectionChanged(ECheckBoxState InCheckboxState)
{
	CustomInstance->GetPrivate()->bShowUIThumbnails = InCheckboxState == ECheckBoxState::Checked;
	Refresh();
}


// PARAMETER INFO STRUCT -----------------------------------------------------------------------------------------------------------------

struct FParameterInfo
{
	int32 ParamIndexInObject = -1;
	int32 ParamUIOrder = 0;
	FString ParamName = "";

	bool operator==(const FParameterInfo& Other)
	{
		return ParamName == Other.ParamName;
	}

	friend bool operator<(const FParameterInfo& A, const FParameterInfo& B)
	{
		if (A.ParamUIOrder != B.ParamUIOrder)
		{
			return A.ParamUIOrder < B.ParamUIOrder;
		}
		else
		{
			return A.ParamName < B.ParamName;
		}
	}
};


// PARAMETERS WIDGET GENERATION -----------------------------------------------------------------------------------------------------------------

void FCustomizableInstanceDetails::SortParametersAndUISections(const UCustomizableObject& CustomizableObject, TArray<FParameterInfo>& ParametersToSort) const
{
	// Sort the parameter tree not based in the type defined sorting behaviour but using for it the name of the section that the parameters are part of
	ParametersToSort.Sort([&CustomizableObject, DefaultSectionName = this->DefaultSectionName](const FParameterInfo& A,const FParameterInfo& B)
	{
		const FMutableParamUIMetadata AParamIMetadata = CustomizableObject.GetParameterUIMetadata(A.ParamName);
		const FMutableParamUIMetadata BParamIMetadata = CustomizableObject.GetParameterUIMetadata(B.ParamName);

		const FString AParameterSectionName = !AParamIMetadata.UISectionName.IsEmpty() ? AParamIMetadata.UISectionName : DefaultSectionName;
		const FString BParameterSectionName = !BParamIMetadata.UISectionName.IsEmpty() ? BParamIMetadata.UISectionName : DefaultSectionName;
		
		return AParameterSectionName < BParameterSectionName;
	});

	// Now that the parameters are sorted by section make sure each section has its parameters sorted
	
	// Key is section name and the amount of parameters of this section
	TMap<FString, uint32> SectionParameterMap;
	for (const FParameterInfo& ParameterInfo : ParametersToSort)
	{
		FString ParamSectionName = CustomizableObject.GetParameterUIMetadata(ParameterInfo.ParamName).UISectionName;
		
		// Sections with no name should use the default Section Name.
		if (ParamSectionName.IsEmpty())
		{
			ParamSectionName = DefaultSectionName;
		}
		
		if (SectionParameterMap.Contains(ParamSectionName))
		{
			SectionParameterMap[ParamSectionName] ++;
		}
		else
		{
			SectionParameterMap.Add(ParamSectionName, 1);
		}
	}

	// Locate the section of parameters that need to be sorted from the ones found in the actual UI section
	uint32 SectionStartIndex = 0;
	for (const TPair<FString, uint32>& SectionAndParamIndex : SectionParameterMap)
	{
		const uint32 SectionParametersCount = SectionAndParamIndex.Value;

		// Capture the parameters of the section so we can sort them
		TArray<FParameterInfo> SectionParameters;
		for (uint32 ParamIndex = SectionStartIndex; ParamIndex < SectionStartIndex + SectionParametersCount; ++ParamIndex)
		{
			SectionParameters.Add(ParametersToSort[ParamIndex]);
		}

		// Sort the section parameters
		SectionParameters.Sort();

		// Replace the unsorted (ParametersToSort) parameters with the sorted ones (SectionParameters)
		int32 SectionParametersIndex = 0;
		for (uint32 ParamIndex = SectionStartIndex; ParamIndex < SectionStartIndex + SectionParametersCount; ++ParamIndex)
		{
			ParametersToSort[ParamIndex] = SectionParameters[SectionParametersIndex++];
		}
		
		// Move the starting index forward for the next section
		SectionStartIndex += SectionParametersCount;
	}
}


bool FCustomizableInstanceDetails::GenerateParametersView(IDetailCategoryBuilder& DetailsCategory)
{
	ParamChildren.Empty();
	ParamHasParent.Empty();
	GeneratedSections.Empty();
	DynamicBrushes.Empty();

	TArray<FParameterInfo> ParametersTree;
	UCustomizableObject* CustomizableObject = CustomInstance->GetCustomizableObject();

	if (!CustomizableObject)
	{
		return false;
	}

	bool bParametersHiddenRuntime = false;

	if (CustomInstance->GetPrivate()->bShowOnlyRuntimeParameters)
	{
		const FString CurrentStateName = CustomInstance->GetCurrentState();
		const int32 NumStateParameters = CustomizableObject->GetStateParameterCount(CurrentStateName);

		if (NumStateParameters < CustomizableObject->GetParameterCount())
		{
			bParametersHiddenRuntime = true;
		}

		for (int32 ParamIndexInState = 0; ParamIndexInState < NumStateParameters; ++ParamIndexInState)
		{
			FParameterInfo ParameterSortInfo;
			ParameterSortInfo.ParamIndexInObject = CustomizableObject->GetPrivate()->FindParameter(CustomizableObject->GetStateParameterName(CurrentStateName, ParamIndexInState));

			if (CustomInstance->GetPrivate()->IsParameterRelevant(ParameterSortInfo.ParamIndexInObject) && IsVisible(ParameterSortInfo.ParamIndexInObject))
			{
				ParameterSortInfo.ParamName = CustomizableObject->GetParameterName(ParameterSortInfo.ParamIndexInObject);
				ParameterSortInfo.ParamUIOrder = CustomizableObject->GetParameterUIMetadata(ParameterSortInfo.ParamName).UIOrder;
				ParametersTree.Add(ParameterSortInfo);
			}
		}

		if (CustomInstance->GetPrivate()->bShowUISections)
		{
			// Sort the parameter tree using for it the name of the section that the parameters are part of
			SortParametersAndUISections(*CustomizableObject, ParametersTree);
		}
		else
		{
			// Sort the parameters using for it the UIOrder and the name of them.
			ParametersTree.Sort();
		}

		for (int32 ParamIndex = 0; ParamIndex < ParametersTree.Num(); ++ParamIndex)
		{
			const FParameterInfo& ParamInfo = ParametersTree[ParamIndex];

			if (CustomInstance->GetPrivate()->bShowUISections)
			{
				IDetailGroup* CurrentSection = GenerateParameterSection(DetailsCategory, *CustomizableObject, ParamInfo.ParamName);
				check(CurrentSection);

				GenerateWidgetRow(CurrentSection->AddWidgetRow(), *CustomizableObject, ParamInfo.ParamName, ParamInfo.ParamIndexInObject);
			}
			else
			{
				GenerateWidgetRow(DetailsCategory.AddCustomRow(FText::FromString(ParamInfo.ParamName)), *CustomizableObject, ParamInfo.ParamName, ParamInfo.ParamIndexInObject);
			}
		}
	}
	else
	{
		const int32 NumObjectParameter = CustomizableObject->GetParameterCount();

		//TODO: get all parameters and sort, then make the next "for" use that sorted list as source of indexes
		for (int32 ParamIndexInObject = 0; ParamIndexInObject < NumObjectParameter; ++ParamIndexInObject)
		{
			FParameterInfo ParameterSortInfo;
			ParameterSortInfo.ParamIndexInObject = ParamIndexInObject;
			if ((!CustomInstance->GetPrivate()->bShowOnlyRelevantParameters || CustomInstance->GetPrivate()->IsParameterRelevant(ParameterSortInfo.ParamIndexInObject)) && IsVisible(ParameterSortInfo.ParamIndexInObject))
			{
				ParameterSortInfo.ParamName = CustomizableObject->GetParameterName(ParameterSortInfo.ParamIndexInObject);
				ParameterSortInfo.ParamUIOrder = CustomizableObject->GetParameterUIMetadata(ParameterSortInfo.ParamName).UIOrder;
				ParametersTree.Add(ParameterSortInfo);
			}
		}
		
		if (CustomInstance->GetPrivate()->bShowUISections)
		{
			// Sort the parameter tree using for it the name of the section that the parameters are part of
			SortParametersAndUISections(*CustomizableObject, ParametersTree);
		}
		else
		{
			// Sort the parameters using for it the UIOrder and the name of them.
			ParametersTree.Sort();
		}
		
		for (int32 ParamIndexInObject = 0; ParamIndexInObject < ParametersTree.Num(); ++ParamIndexInObject)
		{
			FillChildrenMap(ParametersTree[ParamIndexInObject].ParamIndexInObject);
		}

		for (int32 ParamIndexInObject = 0; ParamIndexInObject < ParametersTree.Num(); ++ParamIndexInObject)
		{
			if (!ParamHasParent.Find(ParametersTree[ParamIndexInObject].ParamIndexInObject))
			{
				RecursivelyAddParamAndChildren(*CustomizableObject, ParametersTree[ParamIndexInObject].ParamIndexInObject, "", DetailsCategory);
			}
		}
	}

	return bParametersHiddenRuntime;
}


void FCustomizableInstanceDetails::RecursivelyAddParamAndChildren(const UCustomizableObject& CustomizableObject, const int32 ParamIndexInObject, const FString ParentName, IDetailCategoryBuilder& DetailsCategory)
{
	const FString ParamName = CustomizableObject.GetParameterName(ParamIndexInObject);	
	TArray<int32> Children;
	
	ParamChildren.MultiFind(ParamName, Children, true);

	if (ParentName.IsEmpty())
	{
		if (CustomInstance->GetPrivate()->bShowUISections)
		{
			IDetailGroup* CurrentSection = GenerateParameterSection(DetailsCategory, CustomizableObject, ParamName);
			check(CurrentSection);

			if (Children.Num() == 0 && !IsInstancedStructParameter(ParamIndexInObject))
			{
				GenerateWidgetRow(CurrentSection->AddWidgetRow(), CustomizableObject, ParamName, ParamIndexInObject);
			}
			else
			{
				IDetailGroup* ParentGroup = &CurrentSection->AddGroup(FName(*ParamName), FText::GetEmpty());

				// Call Order between the following lines maters.
				ParentsGroups.Add(ParamName, ParentGroup);
				GenerateWidgetRow(ParentGroup->HeaderRow(), CustomizableObject, ParamName, ParamIndexInObject);
				GenerateInstancedStructValueRow(*ParentGroup, ParamName, ParamIndexInObject);
			}
		}
		else
		{
			if (Children.Num() == 0 && !IsInstancedStructParameter(ParamIndexInObject))
			{
				GenerateWidgetRow(DetailsCategory.AddCustomRow(FText::FromString(ParamName)), CustomizableObject, ParamName, ParamIndexInObject);
			}
			else
			{
				IDetailGroup* ParentGroup = &DetailsCategory.AddGroup(FName(*ParamName), FText::GetEmpty());

				// Call Order between the following lines maters.
				ParentsGroups.Add(ParamName, ParentGroup);
				GenerateWidgetRow(ParentGroup->HeaderRow(), CustomizableObject, ParamName, ParamIndexInObject);
				GenerateInstancedStructValueRow(*ParentGroup, ParamName, ParamIndexInObject);
			}
		}
	}
	else
	{
		IDetailGroup* ParentGroup = *ParentsGroups.Find(ParentName);

		if (Children.Num() == 0 && !IsInstancedStructParameter(ParamIndexInObject))
		{
			GenerateWidgetRow(ParentGroup->AddWidgetRow(), CustomizableObject, ParamName, ParamIndexInObject);
		}
		else
		{
			IDetailGroup* ChildGroup = &ParentGroup->AddGroup(FName(*ParamName), FText::GetEmpty());

			// Call Order between the following lines maters
			ParentsGroups.Add(ParamName, ChildGroup);
			GenerateWidgetRow(ChildGroup->HeaderRow(), CustomizableObject, ParamName, ParamIndexInObject);
			GenerateInstancedStructValueRow(*ChildGroup, ParamName, ParamIndexInObject);
		}
	}

	for (const int32 ChildIndexInObject : Children)
	{
		RecursivelyAddParamAndChildren(CustomizableObject, ChildIndexInObject, ParamName, DetailsCategory);
	}
}


void FCustomizableInstanceDetails::FillChildrenMap(int32 ParamIndexInObject)
{
	const UCustomizableObject* CustomizableObject = CustomInstance->GetCustomizableObject();
	const FString& ParamName = CustomizableObject->GetParameterName(ParamIndexInObject);
	FMutableParamUIMetadata UIMetadata = CustomizableObject->GetParameterUIMetadata(ParamName);

	if (const FString* ParentName = UIMetadata.ExtraInformation.Find(FString("__ParentParamName")))
	{
		if (CustomizableObject->ContainsParameter(*ParentName))
		{
			ParamChildren.Add(*ParentName, ParamIndexInObject);
			ParamHasParent.Add(ParamIndexInObject, true);
		}
	}
}


bool FCustomizableInstanceDetails::IsVisible(int32 ParamIndexInObject)
{
	const UCustomizableObject* CustomizableObject = CustomInstance->GetCustomizableObject();
	const FString& ParamName = CustomizableObject->GetParameterName(ParamIndexInObject);
	FMutableParamUIMetadata UIMetadata = CustomizableObject->GetParameterUIMetadata(ParamName);
	const FString* ParentName = UIMetadata.ExtraInformation.Find(FString("__ParentParamName"));

	if (ParentName)
	{
		if (!CustomizableObject->ContainsParameter(*ParentName))
		{
			return true; // Visible since Parent parameter got optimized out (Always Enabled)
		}

		if (CustomInstance->GetPrivate()->bShowOnlyRelevantParameters)
		{
			const FString* Value = UIMetadata.ExtraInformation.Find(FString("__DisplayWhenParentValueEquals"));

			bool bParentIsBoolParam = CustomizableObject->GetParameterTypeByName(*ParentName) == EMutableParameterType::Bool;

			FString SelectedOption = bParentIsBoolParam ?
				(CustomInstance->GetBoolParameterSelectedOption(*ParentName) ? FString("1") : FString("0")) :
				CustomInstance->GetEnumParameterSelectedOption(*ParentName);

			if (Value && CustomizableObject->GetPrivate()->FindParameter(*ParentName) != INDEX_NONE && SelectedOption != *Value)
			{
				return false;
			}
		}
	}

	return true;
}


bool FCustomizableInstanceDetails::IsIntParameterFilteredOut(const UCustomizableObject& CustomizableObject, const FString& ParamName, const FString& ParamOption) const
{
	if (Filter.IsEmpty())
	{
		return false;
	}

	FMutableParamUIMetadata Metadata = CustomizableObject.GetEnumParameterValueUIMetadata(ParamName, ParamOption);

	switch (FilterType)
	{
	case EGameplayContainerMatchType::Any:
	{
		return !Metadata.GameplayTags.HasAny(Filter);
	}
	case EGameplayContainerMatchType::All:
	{
		return !Metadata.GameplayTags.HasAll(Filter);
	}
	default:
		unimplemented();
		return false;
	}
}



bool FCustomizableInstanceDetails::IsInstancedStructParameter(int32 ParamIndexInObject) const
{
	const UCustomizableObject* CustomizableObject = CustomInstance->GetCustomizableObject();

	const EMutableParameterType ParameterType = CustomizableObject->GetPrivate()->GetParameterType(ParamIndexInObject);

	return ParameterType == EMutableParameterType::Primitive || ParameterType == EMutableParameterType::InstancedStruct;
}


const UScriptStruct* FCustomizableInstanceDetails::GetInstancedStructParameterBaseStruct(const FString& ParamName, int32 ParamIndexInObject, bool& bOutExcludeBaseStruct) const
{
	const UCustomizableObject* CustomizableObject = CustomInstance->GetCustomizableObject();

	bOutExcludeBaseStruct = false;

	switch (CustomizableObject->GetPrivate()->GetParameterType(ParamIndexInObject))
	{
	case EMutableParameterType::Primitive:
	{
		// The base only exists to give the primitives a common parent, so it is not a primitive a user can pick.
		bOutExcludeBaseStruct = true;

		return FCustomizableObjectPrimitive::StaticStruct();
	}
	case EMutableParameterType::InstancedStruct:
	{
		// The descriptor rejects any value that is not a child of the compiled default's struct, and that struct
		// itself passes, so it stays in the list.
		return CustomizableObject->GetExternalTypeParameterDefaultValue(ParamName).GetScriptStruct();
	}
	default:
	{
		return nullptr;
	}
	}
}


const FProperty* FCustomizableInstanceDetails::GetInstancedStructParameterSourceProperty(int32 ParamIndexInObject) const
{
	const UCustomizableObject* CustomizableObject = CustomInstance->GetCustomizableObject();

	switch (CustomizableObject->GetPrivate()->GetParameterType(ParamIndexInObject))
	{
	case EMutableParameterType::Primitive:
	{
		return FCustomizableObjectPrimitiveParameterValue::StaticStruct()->FindPropertyByName(
			GET_MEMBER_NAME_CHECKED(FCustomizableObjectPrimitiveParameterValue, ParameterValue));
	}
	case EMutableParameterType::InstancedStruct:
	{
		return FCustomizableObjectExternalTypeParameterValue::StaticStruct()->FindPropertyByName(
			GET_MEMBER_NAME_CHECKED(FCustomizableObjectExternalTypeParameterValue, ParameterValue));
	}
	default:
	{
		return nullptr;
	}
	}
}


FInstancedStruct FCustomizableInstanceDetails::GetInstancedStructParameterValue(const FString& ParamName, int32 ParamIndexInObject) const
{
	const UCustomizableObject* CustomizableObject = CustomInstance->GetCustomizableObject();

	switch (CustomizableObject->GetPrivate()->GetParameterType(ParamIndexInObject))
	{
	case EMutableParameterType::Primitive:
	{
		// Named, because the conversion to FInstancedStruct is deleted for rvalues.
		const TInstancedStruct<FCustomizableObjectPrimitive> Value = CustomInstance->GetPrimitiveParameterSelectedOption(ParamName);

		return static_cast<const FInstancedStruct&>(Value);
	}
	case EMutableParameterType::InstancedStruct:
	{
		return CustomInstance->GetExternalTypeParameterSelectedOption(ParamName);
	}
	default:
	{
		return FInstancedStruct();
	}
	}
}


void FCustomizableInstanceDetails::SetInstancedStructParameterValue(const FString& ParamName, int32 ParamIndexInObject, const FInstancedStruct& Value)
{
	const UCustomizableObject* CustomizableObject = CustomInstance->GetCustomizableObject();

	switch (CustomizableObject->GetPrivate()->GetParameterType(ParamIndexInObject))
	{
	case EMutableParameterType::Primitive:
	{
		TInstancedStruct<FCustomizableObjectPrimitive> TypedValue;
		if (Value.GetScriptStruct())
		{
			TypedValue.InitializeAsScriptStruct(Value.GetScriptStruct(), Value.GetMemory());
		}

		CustomInstance->SetPrimitiveParameterSelectedOption(ParamName, TypedValue);
		break;
	}
	case EMutableParameterType::InstancedStruct:
	{
		CustomInstance->SetExternalTypeParameterSelectedOption(ParamName, Value);
		break;
	}
	default:
	{
		break;
	}
	}
}


void FCustomizableInstanceDetails::GenerateInstancedStructValueRow(IDetailGroup& ParameterGroup, const FString& ParamName, int32 ParamIndexInObject)
{
	if (!IsInstancedStructParameter(ParamIndexInObject))
	{
		return;
	}

	// A standalone copy of the parameter value, so the row is rooted at an editable struct. Going through the
	// descriptor instead would produce a read only row, because Descriptor and the parameter arrays are not
	// EditAnywhere, and a child property inherits that from its owners. The row keeps the copy alive through
	// the provider.
	TSharedPtr<FStructOnScope> StructOnScope = MakeShared<FStructOnScope>(FMutableInstancedStructParameterValue::StaticStruct());

	FMutableInstancedStructParameterValue* Value = reinterpret_cast<FMutableInstancedStructParameterValue*>(StructOnScope->GetStructMemory());
	Value->ParameterValue = GetInstancedStructParameterValue(ParamName, ParamIndexInObject);

	const TSharedPtr<IStructureDataProvider> StructProvider = MakeShared<FStructOnScopeStructureDataProvider>(StructOnScope);

	IDetailPropertyRow& ValueRow = ParameterGroup.AddExternalStructureProperty(
		StructProvider,
		GET_MEMBER_NAME_CHECKED(FMutableInstancedStructParameterValue, ParameterValue),
		EPropertyLocation::Default,
		FAddPropertyParams());

	const FProperty* SourceProperty = GetInstancedStructParameterSourceProperty(ParamIndexInObject);

	ValueRow.DisplayName(SourceProperty ? SourceProperty->GetDisplayNameText() : LOCTEXT("InstancedStructParameterValue", "Value"))
		.ShouldAutoExpand(true);

	// The instance only regenerates when told to, so both swapping the struct type and editing one of its
	// properties have to write the copy back and request an update.
	if (const TSharedPtr<IPropertyHandle> ValueHandle = ValueRow.GetPropertyHandle())
	{
		// Which types the picker may offer cannot be declared on the wrapper, because it varies per parameter.
		// The picker reads this through the property handle, which prefers instance metadata over the property's.
		bool bExcludeBaseStruct = false;
		if (const UScriptStruct* BaseStruct = GetInstancedStructParameterBaseStruct(ParamName, ParamIndexInObject, bExcludeBaseStruct))
		{
			ValueHandle->SetInstanceMetaData(UE::StructUtils::Metadata::BaseStructName, BaseStruct->GetPathName());

			if (bExcludeBaseStruct)
			{
				// Presence is what the picker tests, so the value is irrelevant.
				ValueHandle->SetInstanceMetaData(TEXT("ExcludeBaseStruct"), FString());
			}
		}

		// The WithData variants are needed to tell an interactive edit, such as a slider being dragged, from a
		// committed one.
		const TDelegate<void(const FPropertyChangedEvent&)> OnChanged = TDelegate<void(const FPropertyChangedEvent&)>::CreateSP(
			this, &FCustomizableInstanceDetails::OnInstancedStructParameterValueChanged, StructOnScope, ParamName, ParamIndexInObject);

		ValueHandle->SetOnPropertyValueChangedWithData(OnChanged);
		ValueHandle->SetOnChildPropertyValueChangedWithData(OnChanged);
	}
}


void FCustomizableInstanceDetails::OnInstancedStructParameterValueChanged(const FPropertyChangedEvent& PropertyChangedEvent, TSharedPtr<FStructOnScope> StructOnScope, FString ParamName, int32 ParamIndexInObject)
{
	if (!StructOnScope.IsValid() || !StructOnScope->GetStructMemory())
	{
		return;
	}

	const FMutableInstancedStructParameterValue* Value = reinterpret_cast<const FMutableInstancedStructParameterValue*>(StructOnScope->GetStructMemory());

	if ((PropertyChangedEvent.ChangeType & EPropertyChangeType::Interactive) != 0)
	{
		// A slider being dragged. Letting the instance update refresh the panel would destroy the widget holding
		// the mouse capture, so flag the drag and keep it out of the undo buffer until it is committed.
		if (!bUpdatingSlider)
		{
			bUpdatingSlider = true;
			InstancedStructSliderStartValue = GetInstancedStructParameterValue(ParamName, ParamIndexInObject);
		}

		SetInstancedStructParameterValue(ParamName, ParamIndexInObject, Value->ParameterValue);
		UpdateInstance();

		return;
	}

	if (bUpdatingSlider)
	{
		// Put the value back to where the drag started, so the transaction below records the whole drag as one step.
		SetInstancedStructParameterValue(ParamName, ParamIndexInObject, InstancedStructSliderStartValue);
	}

	{
		// The row edits a standalone copy, so the property editor's own transaction covers that copy and not the
		// instance. Without opening one here Modify() has nothing to record and the edit cannot be undone.
		FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("SetInstancedStructParameter", "Set Parameter: {0}"), FText::FromString(ParamName)));

		CustomInstance->Modify();
		SetInstancedStructParameterValue(ParamName, ParamIndexInObject, Value->ParameterValue);
	}

	UpdateInstance();

	bUpdatingSlider = false;
}


IDetailGroup* FCustomizableInstanceDetails::GenerateParameterSection(IDetailCategoryBuilder& DetailsCategory, const UCustomizableObject& CustomizableObject, const FString& ParamName)
{
	const FMutableParamUIMetadata UIMetadata = CustomizableObject.GetParameterUIMetadata(ParamName);
	const FString SectionName = UIMetadata.UISectionName.IsEmpty() ? DefaultSectionName : UIMetadata.UISectionName;
	IDetailGroup* CurrentSection = nullptr;

	if (GeneratedSections.Contains(SectionName))
	{
		CurrentSection = *GeneratedSections.Find(SectionName);
	}

	if (!CurrentSection)
	{
		CurrentSection = &DetailsCategory.AddGroup(FName(SectionName), FText::FromString(SectionName));

		GeneratedSections.Add(SectionName, CurrentSection);
	}

	return CurrentSection;
}


void FCustomizableInstanceDetails::GenerateWidgetRow(FDetailWidgetRow& WidgetRow, const UCustomizableObject& CustomizableObject, const FString& ParamName, const int32 ParamIndexInObject)
{
	WidgetRow.NameContent()
	[
		SNew(STextBlock)
		.Text(FText::FromString(ParamName))
	]
	.ValueContent()
	.HAlign(EHorizontalAlignment::HAlign_Fill)
	.VAlign(EVerticalAlignment::VAlign_Fill)
	[
		SNew(SHorizontalBox)
		+SHorizontalBox::Slot()
		.HAlign(HAlign_Fill)
		.Padding(0.0f, 5.0f, 0.0f, 5.0f)
		[
			GenerateParameterWidget(CustomizableObject, ParamName, ParamIndexInObject)
		]
	]
	.OverrideResetToDefault(FResetToDefaultOverride::Create(FSimpleDelegate::CreateSP(this, &FCustomizableInstanceDetails::OnResetParameterButtonClicked, ParamIndexInObject)))
	.FilterString(FText::FromString(ParamName));

	if (CustomizableObject.GetPrivate()->GetParameterType(ParamIndexInObject) == EMutableParameterType::AnimClass)
	{
		WidgetRow.CopyAction(FUIAction(FExecuteAction::CreateSP(this, &FCustomizableInstanceDetails::OnCopyAnimClassParameter, ParamName)))
			.PasteAction(FUIAction(FExecuteAction::CreateSP(this, &FCustomizableInstanceDetails::OnPasteAnimClassParameter, ParamName),
				FCanExecuteAction::CreateSP(this, &FCustomizableInstanceDetails::CanPasteAnimClassParameter)));
	}
}


TSharedRef<SWidget> FCustomizableInstanceDetails::GenerateParameterWidget(const UCustomizableObject& CustomizableObject, const FString& ParamName, const int32 ParamIndexInObject)
{
	switch (CustomizableObject.GetPrivate()->GetParameterType(ParamIndexInObject))
	{
		case EMutableParameterType::Bool:
		{
			return GenerateBoolWidget(ParamName);
		}
		case EMutableParameterType::Float:
		{
			return GenerateFloatWidget(CustomizableObject, ParamName);
		}
		case EMutableParameterType::Color:
		{
			return GenerateColorWidget(ParamName);
		}
		case EMutableParameterType::Texture:
		{
			UTexture* Texture = CustomInstance->GetTextureParameterSelectedOption(ParamName);
			const FString ObjectPath = Texture ? Texture->GetPathName() : TEXT("");

			return SNew(SObjectPropertyEntryBox)
				.AllowedClass(UTexture2D::StaticClass())
				.OnObjectChanged(this, &FCustomizableInstanceDetails::OnTextureParameterSelected, ParamName)
				.ObjectPath(ObjectPath);
		}
		case EMutableParameterType::SkeletalMesh:
		{
			USkeletalMesh* SkeletalMesh = CustomInstance->GetSkeletalMeshParameterSelectedOption(ParamName);
			const FString ObjectPath = SkeletalMesh ? SkeletalMesh->GetPathName() : TEXT("");

			return SNew(SObjectPropertyEntryBox)
				.AllowedClass(USkeletalMesh::StaticClass())
				.OnObjectChanged(this, &FCustomizableInstanceDetails::OnSkeletalMeshParameterSelected, ParamName)
				.ObjectPath(ObjectPath);
		}
		case EMutableParameterType::AnimClass:
		{
			return GenerateAnimClassWidget(ParamName);
		}
		case EMutableParameterType::Material:
		{
			UMaterialInterface* Material = CustomInstance->GetMaterialParameterSelectedOption(ParamName);
			const FString ObjectPath = Material ? Material->GetPathName() : TEXT("");

			return SNew(SObjectPropertyEntryBox)
				.AllowedClass(UMaterialInterface::StaticClass())
				.OnObjectChanged(this, &FCustomizableInstanceDetails::OnMaterialParameterSelected, ParamName)
				.ObjectPath(ObjectPath);
		}
		case EMutableParameterType::InstancedStruct:
		case EMutableParameterType::Primitive:
		{
			// The value is a property row under this parameter's group, added by GenerateInstancedStructValueRow,
			// so that the type picker and the selected struct's properties come from the stock instanced struct
			// widget. Nothing to put beside the parameter name.
			return SNullWidget::NullWidget;
		}
		case EMutableParameterType::Transform:
		{
			return GenerateTransformWidget(ParamName);
		}
		case EMutableParameterType::Projector:
		{
			return GenerateSimpleProjector(ParamName);
		}
		case EMutableParameterType::Enum:
		{
			return GenerateIntWidget(CustomizableObject, ParamName, ParamIndexInObject);
		}
		case EMutableParameterType::None:
		{
			return SNew(STextBlock).Text(LOCTEXT("ParameterTypeNotSupported_Text", "Parameter Type not supported"));
		}
	}

	return SNew(STextBlock);
}


// INT PARAMETERS -----------------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> FCustomizableInstanceDetails::GenerateIntWidget(const UCustomizableObject& CustomizableObject, const FString& ParamName, const int32 ParamIndexInObject)
{
	const int32 NumValues = CustomizableObject.GetPrivate()->GetEnumParameterNumValues(ParamIndexInObject);
	if (!NumValues)
	{
		return SNew(STextBlock).Text(LOCTEXT("NoAvailableOptions", "No Available Options"));
	}
	
	TSharedPtr<TArray<TSharedPtr<FString>>>* FoundOptions = IntParameterOptions.Find(ParamIndexInObject);
	TArray<TSharedPtr<FString>>& OptionNamesAttribute = FoundOptions && FoundOptions->IsValid() ? 
														*FoundOptions->Get() :
														*(IntParameterOptions.Add(ParamIndexInObject, MakeShared<TArray<TSharedPtr<FString>>>()).Get());

	OptionNamesAttribute.Empty();

	const FString SelectedOption = CustomInstance->GetEnumParameterSelectedOption(ParamName, INDEX_NONE);

	// Tooltip for the selected option
	FString ToolTipText = FString("None");
	if (const UModelResources* ModelResources = CustomizableObject.GetPrivate()->GetModelResources())
	{
		if (const FString* Identifier = ModelResources->GroupNodeMap.FindKey(FCustomizableObjectIdPair(ParamName, SelectedOption)))
		{
			if (const FString* CustomizableObjectPath = ModelResources->CustomizableObjectPathMap.Find(*Identifier))
			{
				ToolTipText = *CustomizableObjectPath;
			}
		}
	}

	TSharedPtr<FString> SelectedOptionString;
	for (int32 i = 0; i < NumValues; ++i)
	{
		const FString PossibleValue = CustomizableObject.GetPrivate()->GetIntParameterAvailableOption(ParamIndexInObject, i);

		if (PossibleValue == SelectedOption) // Always add the selected option, even if it should be filtered.
		{
			SelectedOptionString = TSharedPtr<FString>(new FString(PossibleValue));
			OptionNamesAttribute.Add(SelectedOptionString);
		}

		else if (!IsIntParameterFilteredOut(CustomizableObject, ParamName, PossibleValue))
		{
			OptionNamesAttribute.Add(TSharedPtr<FString>(new FString(PossibleValue)));
		}
	}

	return SNew(SSearchableComboBox)
		.ToolTipText(FText::FromString(ToolTipText))
		.OptionsSource(&OptionNamesAttribute)
		.InitiallySelectedItem(SelectedOptionString)
		.Method(EPopupMethod::UseCurrentWindow)
		.OnSelectionChanged(this, &FCustomizableInstanceDetails::OnIntParameterComboBoxChanged, ParamName)
		.OnGenerateWidget(this, &FCustomizableInstanceDetails::OnGenerateWidgetIntParameter, ParamName)
		.Content()
		[
			SNew(STextBlock)
				.Text(FText::FromString(*SelectedOption))
		];
}


TSharedRef<SWidget> FCustomizableInstanceDetails::OnGenerateWidgetIntParameter(TSharedPtr<FString> OptionName, const FString ParameterName)
{
	// Final widget
	TSharedPtr<SHorizontalBox> IntWidgetBox = SNew(SHorizontalBox);

	if (CustomInstance->GetPrivate()->bShowUIThumbnails)
	{
		bool bUsesCustomThumbnail = false;

		// Asset with the thumbnail info
		FAssetData AssetData;
		FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");

		// Metadata of the represented int option
		const FMutableParamUIMetadata ParameterMetadata = CustomInstance->GetCustomizableObject()->GetEnumParameterValueUIMetadata(ParameterName, *OptionName);

		// Custom thumbnail has preference
		if (!ParameterMetadata.UIThumbnail.IsNull())
		{
			// Custom Thumbnail
			AssetData = AssetRegistryModule.Get().GetAssetByObjectPath(ParameterMetadata.UIThumbnail.ToSoftObjectPath());

			if (AssetData.IsValid())
			{
				if (UTexture2D* UIThumbnail = Cast<UTexture2D>(UE::Mutable::Private::LoadObject(AssetData)))
				{
					// We need to store the generated texture.
					TSharedRef<FDeferredCleanupSlateBrush> Brush = FDeferredCleanupSlateBrush::CreateBrush(UIThumbnail, FVector2D(68.f, 68.0f), /* Texture size (64) + padding (4) */
						FLinearColor(1.0f, 1.0f, 1.0f, 1.0f), ESlateBrushTileType::NoTile, ESlateBrushImageType::Linear);
					DynamicBrushes.Add(Brush);

					IntWidgetBox->AddSlot().AutoWidth()
					[
						SNew(SImage).Image(Brush->GetSlateBrush())
					];

					bUsesCustomThumbnail = true;
				}
			}
		}

		if (!bUsesCustomThumbnail)
		{
			// Asset thumbnail
			AssetData = AssetRegistryModule.Get().GetAssetByObjectPath(ParameterMetadata.EditorUIThumbnailObject.ToSoftObjectPath());

			// We don't need to check if the asset data is valid here. We want to use the default thumbnail if there is no asset data.
			TSharedPtr<FAssetThumbnail> Thumbnail = MakeShareable(new FAssetThumbnail(AssetData, 64, 64, UThumbnailManager::Get().GetSharedThumbnailPool()));
			FAssetThumbnailConfig ThumbnailConfig;

			ThumbnailConfig.ColorStripOrientation = EThumbnailColorStripOrientation::VerticalRightEdge;
			ThumbnailConfig.BorderPadding = FMargin(2.0f); // Prevents overlap with rounded corners; this matches what the Content Browser tiles do

			IntWidgetBox->AddSlot().AutoWidth()
			[
				Thumbnail->MakeThumbnailWidget(ThumbnailConfig)
			];

			if (!AssetData.IsValid())
			{
				IntWidgetBox->GetSlot(0).SetFillWidth(2.0f);
				IntWidgetBox->GetSlot(0).SetMaxSize(68.0f);
			}
		}
	}

	IntWidgetBox->AddSlot().VAlign(EVerticalAlignment::VAlign_Center).Padding(10.0f, 0.0f, 0.0f, 0.0f)
	[
		SNew(STextBlock).Text(FText::FromString(*OptionName.Get()))
	];

	return IntWidgetBox.ToSharedRef();
}


void FCustomizableInstanceDetails::OnIntParameterComboBoxChanged(TSharedPtr<FString> Selection, ESelectInfo::Type SelectInfo, FString ParamName)
{
	if (Selection.IsValid())
	{
		{
			FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("OnIntParameterSet", "Set Int Parameter: {0}"), FText::FromString(ParamName)));
			CustomInstance->Modify();
			CustomInstance->SetEnumParameterSelectedOption(ParamName, *Selection);
		}

		UpdateInstance();
	}
}


// FLOAT PARAMETERS -----------------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> FCustomizableInstanceDetails::GenerateFloatWidget(const UCustomizableObject& CustomizableObject, const FString& ParamName)
{
	const FMutableParamUIMetadata& UIMetadata = CustomizableObject.GetParameterUIMetadata(ParamName);

	if (const TSoftObjectPtr<UObject>* FloatDecoratorAsset = UIMetadata.ExtraAssets.Find(UIMetadataKeyWords::FloatDecoratorName))
	{
		// Checking if there is an image decorator for the float slider:
		if (UTexture2D* DecoratorTexture = Cast<UTexture2D>(UE::Mutable::Private::LoadObject(*FloatDecoratorAsset)))
		{
			TSharedRef<FDeferredCleanupSlateBrush> Brush = FDeferredCleanupSlateBrush::CreateBrush(DecoratorTexture, FVector2D(DecoratorTexture->GetSizeX(), 1.0f), FLinearColor(1.0f, 1.0f, 1.0f, 1.0f), ESlateBrushTileType::NoTile, ESlateBrushImageType::Linear);
			DynamicBrushes.Add(Brush);

			// Add slider with the decorator as background
			return SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SBox)
				.Padding(0.0f, 8.0f) //Helps to shrinks the image from the borders
				[
					SNew(SImage)
					.Image(Brush->GetSlateBrush())
				]
			]

			+ SOverlay::Slot()
			[
				SNew(SSlider)
				.Value(this, &FCustomizableInstanceDetails::GetFloatParameterValue, ParamName)
				.MinValue(UIMetadata.MinimumValue)
				.MaxValue(UIMetadata.MaximumValue)
				.OnValueChanged(this, &FCustomizableInstanceDetails::OnFloatParameterChanged, ParamName)
				.OnMouseCaptureBegin(this, &FCustomizableInstanceDetails::OnFloatParameterSliderBegin, ParamName)
				.OnMouseCaptureEnd(this, &FCustomizableInstanceDetails::OnFloatParameterSliderEnd, ParamName)
				.Style(&FAppStyle::Get().GetWidgetStyle<FSliderStyle>("ColorPicker.Slider"))
				.IndentHandle(false)
				.SliderBarColor(FLinearColor::Transparent)
			];
		}
	}

	return SNew(SSpinBox<float>)
		.Value(this, &FCustomizableInstanceDetails::GetFloatParameterValue, ParamName)
		.MinValue(UIMetadata.MinimumValue)
		.MaxValue(UIMetadata.MaximumValue)
		.OnValueChanged(this, &FCustomizableInstanceDetails::OnFloatParameterChanged, ParamName)
		.OnValueCommitted(this, &FCustomizableInstanceDetails::OnFloatParameterCommited, ParamName)
		.OnBeginSliderMovement(this, &FCustomizableInstanceDetails::OnFloatParameterSliderBegin, ParamName);
}


float FCustomizableInstanceDetails::GetFloatParameterValue(FString ParamName) const
{
	if (CustomInstance->GetCustomizableObject()->GetPrivate()->IsLocked()) // TODO Move, if necessary, to GetFloatParameterSelectedOption. UE-224815
	{
		// Prevent crashing if polling the float value during CO compilation
		return -1.f;
	}

	return CustomInstance->GetFloatParameterSelectedOption(ParamName);
}


void FCustomizableInstanceDetails::OnFloatParameterChanged(float Value, FString ParamName)
{
	float OldValue = CustomInstance->GetFloatParameterSelectedOption(ParamName);

	if (OldValue != Value)
	{
		CustomInstance->SetFloatParameterSelectedOption(ParamName, Value);
		UpdateInstance();
	}
}


void FCustomizableInstanceDetails::OnFloatParameterSliderBegin(const FString ParamName)
{
	bUpdatingSlider = true;
	SliderStartValue = CustomInstance->GetFloatParameterSelectedOption(ParamName);
}


void FCustomizableInstanceDetails::OnFloatParameterSliderEnd(const FString ParamName)
{
	float Value = CustomInstance->GetFloatParameterSelectedOption(ParamName);
	
	if (bUpdatingSlider)
	{
		CustomInstance->SetFloatParameterSelectedOption(ParamName, SliderStartValue); // To be able to undo before the slide movement, before doing the transaction set the value to that original slider position.
	}
	
	{
		FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("OnFloatParameterCommited", "Set Float Parameter: {0}"), FText::FromString(ParamName)));
		CustomInstance->Modify();
		CustomInstance->SetFloatParameterSelectedOption(ParamName, Value);
	}

	UpdateInstance();
	
	bUpdatingSlider = false;
}


void FCustomizableInstanceDetails::OnFloatParameterCommited(float Value, ETextCommit::Type Type, const FString ParamName)
{
	float OldValue = CustomInstance->GetFloatParameterSelectedOption(ParamName);

	if (OldValue != Value)
	{
		if (bUpdatingSlider)
		{
			CustomInstance->SetFloatParameterSelectedOption(ParamName, SliderStartValue); // To be able to undo before the slide movement, before doing the transaction set the value to that original slider position.
		}
	
		{
			FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("OnFloatParameterCommited", "Set Float Parameter: {0}"), FText::FromString(ParamName)));
			CustomInstance->Modify();
			CustomInstance->SetFloatParameterSelectedOption(ParamName, Value);
		}

		UpdateInstance();
	}
	
	bUpdatingSlider = false;
}

// TEXTURE PARAMETERS -----------------------------------------------------------------------------------------------------------------

void FCustomizableInstanceDetails::OnTextureParameterSelected(const FAssetData& AssetData, const FString ParamName)
{
	{
		FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("SetParameterTexture", "Set Texture Parameter: {0}"), FText::FromString(ParamName)));
		CustomInstance->Modify();
		CustomInstance->SetTextureParameterSelectedOption(ParamName, Cast<UTexture2D>(AssetData.GetAsset()));
	}

	UpdateInstance();
}


// SKELETAL MESH PARAMETERS -----------------------------------------------------------------------------------------------------------------

void FCustomizableInstanceDetails::OnSkeletalMeshParameterSelected(const FAssetData& AssetData, const FString ParamName)
{
	{
		FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("SetParameterSkeletalMesh", "Set Skeletal Mesh Parameter: {0}"), FText::FromString(ParamName)));
		CustomInstance->Modify();
		CustomInstance->SetSkeletalMeshParameterSelectedOption(ParamName, Cast<USkeletalMesh>(AssetData.GetAsset()));
	}

	UpdateInstance();
}


// ANIM CLASS PARAMETERS ---------------------------------------------------------------------------------------------------

/** Matches the class picker's own filter, which Use Selected and Paste bypass. */
static bool IsAllowedAnimClass(const UClass* Class)
{
	return Class && Class->IsChildOf(UAnimInstance::StaticClass()) && !Class->HasAnyClassFlags(CLASS_Abstract);
}


TSharedRef<SWidget> FCustomizableInstanceDetails::GenerateAnimClassWidget(const FString& ParamName)
{
	const TSubclassOf<UAnimInstance> AnimClass = CustomInstance->GetAnimClassParameterSelectedOption(ParamName);

	// The class picker is only the combo box, so the buttons that a TSubclassOf property gets in the graph nodes
	// are added here, in the same order. Copy and paste come from the row actions.
	TSharedRef<SHorizontalBox> AnimClassWidgetBox = SNew(SHorizontalBox);

	AnimClassWidgetBox->AddSlot()
	.FillWidth(1.0f)
	.VAlign(VAlign_Center)
	[
		SNew(SClassPropertyEntryBox)
			.MetaClass(UAnimInstance::StaticClass())
			.AllowAbstract(false)
			.SelectedClass(AnimClass.Get())
			.OnSetClass(FOnSetClass::CreateSP(this, &FCustomizableInstanceDetails::OnAnimClassParameterSelected, ParamName))
	];

	AnimClassWidgetBox->AddSlot().AutoWidth().VAlign(VAlign_Center)
	[
		PropertyCustomizationHelpers::MakeUseSelectedButton(
			FSimpleDelegate::CreateSP(this, &FCustomizableInstanceDetails::OnAnimClassParameterUseSelected, ParamName))
	];

	AnimClassWidgetBox->AddSlot().AutoWidth().VAlign(VAlign_Center)
	[
		PropertyCustomizationHelpers::MakeBrowseButton(
			FSimpleDelegate::CreateSP(this, &FCustomizableInstanceDetails::OnAnimClassParameterBrowse, ParamName),
			FText::GetEmpty(),
			TAttribute<bool>::CreateSP(this, &FCustomizableInstanceDetails::CanBrowseToAnimClassParameter, ParamName))
	];

	if (FKismetEditorUtilities::CanCreateBlueprintOfClass(UAnimInstance::StaticClass()))
	{
		AnimClassWidgetBox->AddSlot().AutoWidth().VAlign(VAlign_Center)
		[
			PropertyCustomizationHelpers::MakeNewBlueprintButton(
				FSimpleDelegate::CreateSP(this, &FCustomizableInstanceDetails::OnAnimClassParameterNewBlueprint, ParamName))
		];
	}

	AnimClassWidgetBox->AddSlot().AutoWidth().VAlign(VAlign_Center)
	[
		PropertyCustomizationHelpers::MakeClearButton(
			FSimpleDelegate::CreateSP(this, &FCustomizableInstanceDetails::OnAnimClassParameterCleared, ParamName))
	];

	return AnimClassWidgetBox;
}


void FCustomizableInstanceDetails::OnAnimClassParameterSelected(const UClass* SelectedClass, const FString ParamName)
{
	{
		FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("SetParameterAnimClass", "Set Anim Class Parameter: {0}"), FText::FromString(ParamName)));
		CustomInstance->Modify();
		CustomInstance->SetAnimClassParameterSelectedOption(ParamName, const_cast<UClass*>(SelectedClass));
	}

	UpdateInstance();
}


UObject* FCustomizableInstanceDetails::GetAnimClassParameterBrowseTarget(const FString& ParamName) const
{
	const TSubclassOf<UAnimInstance> AnimClass = CustomInstance->GetAnimClassParameterSelectedOption(ParamName);
	if (!AnimClass)
	{
		return nullptr;
	}

	// A Blueprint class is browsable through the asset that generated it, a native one through the class itself.
	return AnimClass->ClassGeneratedBy ? ToRawPtr(AnimClass->ClassGeneratedBy) : AnimClass.Get();
}


bool FCustomizableInstanceDetails::CanBrowseToAnimClassParameter(const FString ParamName) const
{
	return GetAnimClassParameterBrowseTarget(ParamName) != nullptr;
}


void FCustomizableInstanceDetails::OnAnimClassParameterUseSelected(const FString ParamName)
{
	FEditorDelegates::LoadSelectedAssetsIfNeeded.Broadcast();

	const UClass* SelectedClass = GEditor->GetFirstSelectedClass(UAnimInstance::StaticClass());
	if (IsAllowedAnimClass(SelectedClass))
	{
		OnAnimClassParameterSelected(SelectedClass, ParamName);
	}
}


void FCustomizableInstanceDetails::OnAnimClassParameterBrowse(const FString ParamName)
{
	if (UObject* BrowseTarget = GetAnimClassParameterBrowseTarget(ParamName))
	{
		GEditor->SyncBrowserToObjects(TArray<UObject*>{ BrowseTarget });
	}
}


void FCustomizableInstanceDetails::OnAnimClassParameterNewBlueprint(const FString ParamName)
{
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprintFromClass(
		LOCTEXT("CreateNewAnimBlueprint", "Create New Anim Blueprint"), UAnimInstance::StaticClass(), TEXT("NewAnimBlueprint"));

	if (!Blueprint || !Blueprint->GeneratedClass)
	{
		return;
	}

	OnAnimClassParameterSelected(Blueprint->GeneratedClass, ParamName);

	GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Blueprint);
}


void FCustomizableInstanceDetails::OnAnimClassParameterCleared(const FString ParamName)
{
	OnAnimClassParameterSelected(nullptr, ParamName);
}


void FCustomizableInstanceDetails::OnCopyAnimClassParameter(const FString ParamName)
{
	const TSubclassOf<UAnimInstance> AnimClass = CustomInstance->GetAnimClassParameterSelectedOption(ParamName);

	// Exported in the same Type'Path' form the property editor uses, so the value can also be pasted into the
	// rows in the graph nodes.
	const FString ExportedText = AnimClass ? FObjectPropertyBase::GetExportPath(AnimClass.Get()) : TEXT("None");
	FPlatformApplicationMisc::ClipboardCopy(*ExportedText);
}


bool FCustomizableInstanceDetails::CanPasteAnimClassParameter() const
{
	FString ClipboardText;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
	ClipboardText.TrimStartAndEndInline();

	// Resolving the class here would load the asset just to enable a menu entry, so only the shape of the path
	// is checked. OnPasteAnimClassParameter still validates the class before assigning it.
	return ClipboardText.IsEmpty() || ClipboardText == TEXT("None") || !FSoftClassPath(ClipboardText).IsNull();
}


void FCustomizableInstanceDetails::OnPasteAnimClassParameter(const FString ParamName)
{
	FString ClipboardText;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
	ClipboardText.TrimStartAndEndInline();

	if (ClipboardText.IsEmpty() || ClipboardText == TEXT("None"))
	{
		OnAnimClassParameterSelected(nullptr, ParamName);
		return;
	}

	// FSoftClassPath strips the Type'Path' form the property editor exports, so both that and a plain path are
	// accepted and this interoperates with the rows in the graph nodes.
	UClass* PastedClass = FSoftClassPath(ClipboardText).TryLoadClass<UAnimInstance>();
	if (!IsAllowedAnimClass(PastedClass))
	{
		// Unrelated clipboard contents. Clearing the parameter would be a destructive way to report that.
		return;
	}

	OnAnimClassParameterSelected(PastedClass, ParamName);
}


// MATERIAL PARAMETERS -----------------------------------------------------------------------------------------------------------------

void FCustomizableInstanceDetails::OnMaterialParameterSelected(const FAssetData& AssetData, const FString ParamName)
{
	{
		FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("SetParameterMaterial", "Set Material Parameter: {0}"), FText::FromString(ParamName)));
		CustomInstance->Modify();
		CustomInstance->SetMaterialParameterSelectedOption(ParamName, Cast<UMaterialInterface>(AssetData.GetAsset()));
	}

	UpdateInstance();
}


// COLOR PARAMETERS -----------------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> FCustomizableInstanceDetails::GenerateColorWidget(const FString& ParamName)
{
	return SNew(SColorBlock)
		.Color(this, &FCustomizableInstanceDetails::GetColorParameterValue, ParamName)
		.ShowBackgroundForAlpha(false)
		.AlphaDisplayMode(EColorBlockAlphaDisplayMode::Ignore)
		.UseSRGB(true)
		.OnMouseButtonDown(this, &FCustomizableInstanceDetails::OnColorBlockMouseButtonDown, ParamName)
		.CornerRadius(FVector4(4.0f, 4.0f, 4.0f, 4.0f));
}


FLinearColor FCustomizableInstanceDetails::GetColorParameterValue(FString ParamName) const
{
	return CustomInstance->GetVectorParameterSelectedOption(ParamName);
}


FReply FCustomizableInstanceDetails::OnColorBlockMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, FString ParamName)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	FLinearColor Col = GetColorParameterValue(ParamName);

	FColorPickerArgs args;
	args.bIsModal = true;
	args.bUseAlpha = true;
	args.bOnlyRefreshOnMouseUp = false;
	args.InitialColor = Col;
	args.OnColorCommitted = FOnLinearColorValueChanged::CreateSP(this, &FCustomizableInstanceDetails::OnSetColorFromColorPicker, ParamName);
	OpenColorPicker(args);

	return FReply::Handled();
}


void FCustomizableInstanceDetails::OnSetColorFromColorPicker(FLinearColor NewColor, FString PickerParamName)
{
	{
		FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("SetColorParameter", "Set Color Parameter: {0}"), FText::FromString(PickerParamName)));
		CustomInstance->Modify();
		CustomInstance->SetVectorParameterSelectedOption(PickerParamName, NewColor);
	}

	UpdateInstance();
}

// TRANSFORM PARAMETERS -----------------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> FCustomizableInstanceDetails::GenerateTransformWidget(const FString& ParamName)
{
	auto OnLocationChanged = [WeakThis = SharedThis(this).ToWeakPtr(), ParamName](double Value, EAxis::Type Axis)
	{
		if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
		{
			FTransform Transform = SharedThis->GetTransformParameterValue(ParamName);
			FVector Location = Transform.GetLocation();
			if (!FMath::IsNearlyEqualByULP(Value, Location.GetComponentForAxis(Axis)))
			{
				Location.SetComponentForAxis(Axis, Value);
				Transform.SetLocation(Location);
				SharedThis->OnTransformParameterChanged(Transform, ParamName);
			}
		}
	};
	auto OnLocationCommitted = [WeakThis = SharedThis(this).ToWeakPtr(), ParamName](double Value, ETextCommit::Type Type, EAxis::Type Axis)
	{
		if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
		{
			FTransform Transform = SharedThis->GetTransformParameterValue(ParamName);
			FVector Location = Transform.GetLocation();
			if (!FMath::IsNearlyEqualByULP(Value, Location.GetComponentForAxis(Axis)))
			{
				Location.SetComponentForAxis(Axis, Value);
				Transform.SetLocation(Location);
				SharedThis->OnTransformParameterCommitted(Transform, Type, ParamName);
			}
		}
	};

	auto OnRotationChanged = [WeakThis = SharedThis(this).ToWeakPtr(), ParamName](double Value, EAxis::Type Axis)
	{
		if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
		{
			FTransform Transform = SharedThis->GetTransformParameterValue(ParamName);
			FRotator Rotation = Transform.Rotator();
			Rotation.SetComponentForAxis(Axis, Value);
		
			if (!Transform.Rotator().Equals(Rotation))
			{
				Transform.SetRotation(Rotation.Quaternion());
				SharedThis->OnTransformParameterChanged(Transform, ParamName);
			}
		}
	};
	auto OnRotationCommitted = [WeakThis = SharedThis(this).ToWeakPtr(), ParamName](double Value, ETextCommit::Type Type, EAxis::Type Axis)
	{
		if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
		{
			FTransform Transform = SharedThis->GetTransformParameterValue(ParamName);
			FRotator Rotation = Transform.Rotator();
			Rotation.SetComponentForAxis(Axis, Value);
		
			if (!Transform.Rotator().Equals(Rotation))
			{
				Transform.SetRotation(Rotation.Quaternion());
				SharedThis->OnTransformParameterCommitted(Transform, Type, ParamName);
			}
		}
	};
	
	auto OnScaleChanged = [WeakThis = SharedThis(this).ToWeakPtr(), ParamName](double Value, EAxis::Type Axis)
	{
		if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
		{
			FTransform Transform = SharedThis->GetTransformParameterValue(ParamName);
			FVector Scale = Transform.GetScale3D();
			if (!FMath::IsNearlyEqualByULP(Value, Scale.GetComponentForAxis(Axis)))
			{
				Scale.SetComponentForAxis(Axis, Value);
				Transform.SetScale3D(Scale);
				SharedThis->OnTransformParameterChanged(Transform, ParamName);
			}
		}
	};
	auto OnScaleCommitted = [WeakThis = SharedThis(this).ToWeakPtr(), ParamName](double Value, ETextCommit::Type Type, EAxis::Type Axis)
	{
		if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
		{
			FTransform Transform = SharedThis->GetTransformParameterValue(ParamName);
			FVector Scale = Transform.GetScale3D();
			if (!FMath::IsNearlyEqualByULP(Value, Scale.GetComponentForAxis(Axis)))
			{
				Scale.SetComponentForAxis(Axis, Value);
				Transform.SetScale3D(Scale);
				SharedThis->OnTransformParameterCommitted(Transform, Type, ParamName);
			}
		}
	};
	
	auto BeginSliderMovement = [WeakThis = SharedThis(this).ToWeakPtr()]()
	{
		if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin()) 
		{ 
			SharedThis->bUpdatingSlider = true; 
		}
	};

	auto EndSliderMovement = [WeakThis = SharedThis(this).ToWeakPtr()](float NewValue)
	{
		if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
		{
			SharedThis->bUpdatingSlider = false;
		}
	};
	
	return SNew(SGridPanel)
		.FillColumn(1, 1)
		+ SGridPanel::Slot(0, 0)
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("Transform_Location", "Location"))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		+ SGridPanel::Slot(1, 0)
		.Padding(4.0f, 0.0f, 0.0f, 0.0f)
		.HAlign(HAlign_Fill)
		[
			SNew(SNumericVectorInputBox<double>)
			.bColorAxisLabels(true)
			.AllowSpin(true)
			.X_Lambda([WeakThis = SharedThis(this).ToWeakPtr(), ParamName]()
			{
				if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
				{
					return SharedThis->GetTransformParameterValue(ParamName).GetLocation().X;
				}

				return 0.0;
			})
			.Y_Lambda([WeakThis = SharedThis(this).ToWeakPtr(), ParamName]()
			{
				if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
				{
					return SharedThis->GetTransformParameterValue(ParamName).GetLocation().Y;
				}

				return 0.0;
			})
			.Z_Lambda([WeakThis = SharedThis(this).ToWeakPtr(), ParamName]()
			{
				if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
				{
					return SharedThis->GetTransformParameterValue(ParamName).GetLocation().Z;
				}

				return 0.0;
			})
			.OnXChanged_Lambda([OnLocationChanged](float Value) { OnLocationChanged(Value, EAxis::X); })
			.OnYChanged_Lambda([OnLocationChanged](float Value) { OnLocationChanged(Value, EAxis::Y); })
			.OnZChanged_Lambda([OnLocationChanged](float Value) { OnLocationChanged(Value, EAxis::Z); })
			.OnXCommitted_Lambda([OnLocationCommitted](float Value, ETextCommit::Type Type) { OnLocationCommitted(Value, Type, EAxis::X); })
			.OnYCommitted_Lambda([OnLocationCommitted](float Value, ETextCommit::Type Type) { OnLocationCommitted(Value, Type, EAxis::Y); })
			.OnZCommitted_Lambda([OnLocationCommitted](float Value, ETextCommit::Type Type) { OnLocationCommitted(Value, Type, EAxis::Z); })
			.Font(IDetailLayoutBuilder::GetDetailFont())

			.OnXBeginSliderMovement_Lambda([BeginSliderMovement]() { BeginSliderMovement(); })
			.OnXEndSliderMovement_Lambda([EndSliderMovement](float NewValue) { EndSliderMovement(NewValue); })
			.OnYBeginSliderMovement_Lambda([BeginSliderMovement]() { BeginSliderMovement(); })
			.OnYEndSliderMovement_Lambda([EndSliderMovement](float NewValue) { EndSliderMovement(NewValue); })
			.OnZBeginSliderMovement_Lambda([BeginSliderMovement]() { BeginSliderMovement(); })
			.OnZEndSliderMovement_Lambda([EndSliderMovement](float NewValue) { EndSliderMovement(NewValue); })
		]
		
		+ SGridPanel::Slot(0, 1)
		.HAlign(EHorizontalAlignment::HAlign_Right)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("Transform_Rotation", "Rotation"))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		+ SGridPanel::Slot(1, 1)
		.HAlign(HAlign_Fill)
		.Padding(4.0f, 0.0f, 0.0f, 0.0f)
		[
			SNew(SNumericRotatorInputBox<double>)
			.bColorAxisLabels(true)
			.AllowSpin(true)
			.Roll_Lambda([WeakThis = SharedThis(this).ToWeakPtr(), ParamName]()
			{
				if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
				{
					return SharedThis->GetTransformParameterValue(ParamName).Rotator().Roll;
				}
				
				return 0.0;
			})
			.Pitch_Lambda([WeakThis = SharedThis(this).ToWeakPtr(), ParamName]()
			{
				if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
				{
					return SharedThis->GetTransformParameterValue(ParamName).Rotator().Pitch;
				}
				
				return 0.0;
			})
			.Yaw_Lambda([WeakThis = SharedThis(this).ToWeakPtr(), ParamName]()
			{
				if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
				{
					return SharedThis->GetTransformParameterValue(ParamName).Rotator().Yaw;
				}

				return 0.0;
			})
			.OnRollChanged_Lambda([OnRotationChanged](float Value) { OnRotationChanged(Value, EAxis::X); })
			.OnPitchChanged_Lambda([OnRotationChanged](float Value) { OnRotationChanged(Value, EAxis::Y); })
			.OnYawChanged_Lambda([OnRotationChanged](float Value) { OnRotationChanged(Value, EAxis::Z); })
			.OnRollCommitted_Lambda([OnRotationCommitted](float Value, ETextCommit::Type Type) { OnRotationCommitted(Value, Type, EAxis::X); })
			.OnPitchCommitted_Lambda([OnRotationCommitted](float Value, ETextCommit::Type Type) { OnRotationCommitted(Value, Type, EAxis::Y); })
			.OnYawCommitted_Lambda([OnRotationCommitted](float Value, ETextCommit::Type Type) { OnRotationCommitted(Value, Type, EAxis::Z); })
			.Font(IDetailLayoutBuilder::GetDetailFont())

			.OnRollBeginSliderMovement_Lambda([BeginSliderMovement]() { BeginSliderMovement(); })
			.OnRollEndSliderMovement_Lambda([EndSliderMovement](float NewValue) { EndSliderMovement(NewValue); })
			.OnPitchBeginSliderMovement_Lambda([BeginSliderMovement]() { BeginSliderMovement(); })
			.OnPitchEndSliderMovement_Lambda([EndSliderMovement](float NewValue) { EndSliderMovement(NewValue); })
			.OnYawBeginSliderMovement_Lambda([BeginSliderMovement]() { BeginSliderMovement(); })
			.OnYawEndSliderMovement_Lambda([EndSliderMovement](float NewValue) { EndSliderMovement(NewValue); })
		]

		+ SGridPanel::Slot(0, 2)
		.HAlign(EHorizontalAlignment::HAlign_Right)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("Transform_Scale", "Scale"))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		+ SGridPanel::Slot(1, 2)
		.HAlign(HAlign_Fill)
		.Padding(4.0f, 0.0f, 0.0f, 0.0f)
		[
			SNew(SNumericVectorInputBox<double>)
			.bColorAxisLabels(true)
			.AllowSpin(false)
			.X_Lambda([WeakThis = SharedThis(this).ToWeakPtr(), ParamName]()
			{
				if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
				{
					return SharedThis->GetTransformParameterValue(ParamName).GetScale3D().X;
				}
				
				return 0.0;
			})
			.Y_Lambda([WeakThis = SharedThis(this).ToWeakPtr(), ParamName]()
			{
				if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
				{
					return SharedThis->GetTransformParameterValue(ParamName).GetScale3D().Y;
				}
				
				return 0.0;
			})
			.Z_Lambda([WeakThis = SharedThis(this).ToWeakPtr(), ParamName]()
			{
				if (TSharedPtr<FCustomizableInstanceDetails> SharedThis = WeakThis.Pin())
				{
					return SharedThis->GetTransformParameterValue(ParamName).GetScale3D().Z;
				}
				
				return 0.0;
			})

			.OnXChanged_Lambda([OnScaleChanged](float Value) { OnScaleChanged(Value, EAxis::X); })
			.OnYChanged_Lambda([OnScaleChanged](float Value) { OnScaleChanged(Value, EAxis::Y); })
			.OnZChanged_Lambda([OnScaleChanged](float Value) { OnScaleChanged(Value, EAxis::Z); })
			.OnXCommitted_Lambda([OnScaleCommitted](float Value, ETextCommit::Type Type) { OnScaleCommitted(Value, Type, EAxis::X); })
			.OnYCommitted_Lambda([OnScaleCommitted](float Value, ETextCommit::Type Type) { OnScaleCommitted(Value, Type, EAxis::Y); })
			.OnZCommitted_Lambda([OnScaleCommitted](float Value, ETextCommit::Type Type) { OnScaleCommitted(Value, Type, EAxis::Z); })
			.Font(IDetailLayoutBuilder::GetDetailFont())

			.OnXBeginSliderMovement_Lambda([BeginSliderMovement]() { BeginSliderMovement(); })
			.OnXEndSliderMovement_Lambda([EndSliderMovement](float NewValue) { EndSliderMovement(NewValue); })
			.OnYBeginSliderMovement_Lambda([BeginSliderMovement]() { BeginSliderMovement(); })
			.OnYEndSliderMovement_Lambda([EndSliderMovement](float NewValue) { EndSliderMovement(NewValue); })
			.OnZBeginSliderMovement_Lambda([BeginSliderMovement]() { BeginSliderMovement(); })
			.OnZEndSliderMovement_Lambda([EndSliderMovement](float NewValue) { EndSliderMovement(NewValue); })
		];
}

FTransform FCustomizableInstanceDetails::GetTransformParameterValue(const FString ParamName) const
{
	// Polled every frame by the widgets. During compilation the default value of the parameter is not available.
	if (CustomInstance->GetCustomizableObject()->GetPrivate()->IsLocked())
	{
		return FTransform::Identity;
	}

	return CustomInstance->GetTransformParameterSelectedOption(ParamName);
}

void FCustomizableInstanceDetails::OnTransformParameterChanged(FTransform NewValue, const FString ParamName)
{
	FTransform OldValue = CustomInstance->GetTransformParameterSelectedOption(ParamName);

	if (!OldValue.Equals(NewValue))
	{
		CustomInstance->SetTransformParameterSelectedOption(ParamName, NewValue);
		UpdateInstance();
	}
}

void FCustomizableInstanceDetails::OnTransformParameterCommitted(FTransform NewTransform, ETextCommit::Type Type, const FString ParamName)
{
	if (Type != ETextCommit::OnEnter)
	{
		return;
	}

	const FTransform OldValue = CustomInstance->GetTransformParameterSelectedOption(ParamName);
	if (OldValue.Equals(NewTransform))
	{
		return;
	}

	{
		FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("OnTransformParameterCommited", "Set Transform Parameter: {0}"), FText::FromString(ParamName)));
		CustomInstance->Modify();
		CustomInstance->SetTransformParameterSelectedOption(ParamName, NewTransform);
	}

	UpdateInstance();
}


// PROJECTOR PARAMETERS -----------------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> FCustomizableInstanceDetails::GenerateSimpleProjector(const FString& ParamName)
{
	const TSharedPtr<ICustomizableObjectInstanceEditor> Editor = GetEditorChecked();
	const UProjectorParameter* ProjectorParameter = Editor->GetProjectorParameter();
	const bool bSelectedProjector = ProjectorParameter->IsProjectorSelected(ParamName);

	TSharedPtr<SButton> Button;
	TSharedPtr<SHorizontalBox> SimpleProjectorBox;

	SAssignNew(SimpleProjectorBox,SHorizontalBox)
	+ SHorizontalBox::Slot()
	.FillWidth(0.25f)
	[
		SAssignNew(Button, SButton)
		.OnClicked(this, &FCustomizableInstanceDetails::OnProjectorSelectChanged, ParamName)
		.HAlign(HAlign_Center)
		.Content()
		[
			SNew(STextBlock)
			.Text(bSelectedProjector ? LOCTEXT("Unselect Projector", "Unselect Projector") : LOCTEXT("Select Projector", "Select Projector"))
			.ToolTipText(bSelectedProjector ? LOCTEXT("Unselect Projector", "Unselect Projector") : LOCTEXT("Select Projector", "Select Projector"))
			.Font(LayoutBuilder.Pin()->GetDetailFont())
		]
	]

	+ SHorizontalBox::Slot()
	.FillWidth(0.25f)
	[
		SNew(SButton)
		.HAlign(HAlign_Center)
		.OnClicked(this, &FCustomizableInstanceDetails::OnProjectorCopyTransform, ParamName)
		.Content()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("CopyTransform_Text", "Copy Transform"))
			.ToolTipText(LOCTEXT("CopyTransform_Tooltip", "Copy Transform"))
			.Font(LayoutBuilder.Pin()->GetDetailFont())
		]
	]

	+ SHorizontalBox::Slot()
	.FillWidth(0.25f)
	[
		SNew(SButton)
		.HAlign(HAlign_Center)
		.OnClicked(this, &FCustomizableInstanceDetails::OnProjectorPasteTransform, ParamName)
		.Content()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("PasteTransform_Text", "Paste Transform"))
			.ToolTipText(LOCTEXT("PasteTransform_Tooltip", "Paste Transform"))
			.Font(LayoutBuilder.Pin()->GetDetailFont())
		]
	]

	+ SHorizontalBox::Slot()
	.FillWidth(0.25f)
	[
		SNew(SButton)
		.HAlign(HAlign_Center)
		.OnClicked(this, &FCustomizableInstanceDetails::OnProjectorResetTransform, ParamName)
		.Content()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ResetTransform_Text", "Reset Transform"))
			.ToolTipText(LOCTEXT("ResetTransform_Tooltip", "Reset Transform"))
			.Font(LayoutBuilder.Pin()->GetDetailFont())
		]
	];

	Button->SetBorderBackgroundColor(bSelectedProjector ? FLinearColor::Green : FLinearColor::White);

	return SimpleProjectorBox.ToSharedRef();
}


FReply FCustomizableInstanceDetails::OnProjectorSelectChanged(const FString ParamName) const
{
	const TSharedPtr<ICustomizableObjectInstanceEditor> Editor = GetEditorChecked();

	const UProjectorParameter* ProjectorParameter = Editor->GetProjectorParameter();
	if (ProjectorParameter->IsProjectorSelected(ParamName))
	{
		Editor->HideGizmo();
	}
	else
	{
		Editor->ShowGizmoProjectorParameter(ParamName);
	}

	return FReply::Handled();
}


FReply FCustomizableInstanceDetails::OnProjectorCopyTransform(const FString ParamName) const
{
	const int32 ParameterIndexInObject = CustomInstance->GetCustomizableObject()->GetPrivate()->FindParameter(ParamName);
	const FCustomizableObjectInstanceDescriptor& Descriptor = CustomInstance->GetPrivate()->GetDescriptor();

	if ((ParameterIndexInObject >= 0) && CustomInstance->ContainsProjectorParameter(ParamName))
	{
		const FCustomizableObjectProjector Value = Descriptor.GetProjectorParameterSelectedOption(ParamName);

		const UScriptStruct* Struct = Value.StaticStruct();
		FString Output = TEXT("");
		Struct->ExportText(Output, &Value, nullptr, nullptr, (PPF_ExportsNotFullyQualified | PPF_Copy | PPF_Delimited | PPF_IncludeTransient), nullptr);

		FPlatformApplicationMisc::ClipboardCopy(*Output);
	}

	return FReply::Handled();
}


FReply FCustomizableInstanceDetails::OnProjectorPasteTransform(const FString ParamName)
{
	FString ClipboardText;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
	FCustomizableObjectProjector DefaultValue;
	UScriptStruct* Struct = DefaultValue.StaticStruct();
	Struct->ImportText(*ClipboardText, &DefaultValue, nullptr, 0, GLog, GetPathNameSafe(Struct));

	{
		FScopedTransaction LocalTransaction(LOCTEXT("PasteTransform", "Paste Projector Transform"));
		CustomInstance->Modify();
		CustomInstance->SetProjectorParameterSelectedOption(ParamName, DefaultValue);
	}

	const TSharedPtr<ICustomizableObjectInstanceEditor> Editor = GetEditorChecked();

	Editor->ShowGizmoProjectorParameter(ParamName);
	UpdateInstance();

	return FReply::Handled();
}


FReply FCustomizableInstanceDetails::OnProjectorResetTransform(const FString ParamName)
{
	const FCustomizableObjectProjector DefaultValue = CustomInstance->GetCustomizableObject()->GetProjectorParameterDefaultValue(ParamName);

	{
		FScopedTransaction LocalTransaction(LOCTEXT("ResetTransform", "Reset Projector Transform"));
		CustomInstance->Modify();
		CustomInstance->SetProjectorParameterSelectedOption(ParamName, DefaultValue);
	}

	const TSharedPtr<ICustomizableObjectInstanceEditor> Editor = GetEditorChecked();

	Editor->ShowGizmoProjectorParameter(ParamName);
	UpdateInstance();

	return FReply::Handled();
}


TSharedPtr<ICustomizableObjectInstanceEditor> FCustomizableInstanceDetails::GetEditorChecked() const
{
	TSharedPtr<ICustomizableObjectInstanceEditor> Editor = WeakEditor.Pin();
	check(Editor);

	return Editor;
}


TSharedRef<SWidget> FCustomizableInstanceDetails::MakeTextureComboEntryWidget(TSharedPtr<FString> InItem) const
{
	return SNew(STextBlock).Text(FText::FromString(*InItem.Get()));
}


// BOOL PARAMETERS -----------------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> FCustomizableInstanceDetails::GenerateBoolWidget(const FString& ParamName)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.HAlign(HAlign_Left)
		[
			SNew(SCheckBox)
			.HAlign(HAlign_Left)
			.IsChecked(this, &FCustomizableInstanceDetails::GetBoolParameterValue, ParamName)
			.OnCheckStateChanged(this, &FCustomizableInstanceDetails::OnBoolParameterChanged, ParamName)
		];
}


ECheckBoxState FCustomizableInstanceDetails::GetBoolParameterValue(FString ParamName) const
{
	const bool bResult = CustomInstance->GetBoolParameterSelectedOption(ParamName);
	return bResult ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}


void FCustomizableInstanceDetails::OnBoolParameterChanged(ECheckBoxState InCheckboxState, FString ParamName)
{
	{
		FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("SetParameterBool", "Set Bool Parameter: {0}"), FText::FromString(ParamName)));
		CustomInstance->Modify();
		CustomInstance->SetBoolParameterSelectedOption(ParamName, InCheckboxState == ECheckBoxState::Checked);
	}

	UpdateInstance();
}


// PARAMETERS -----------------------------------------------------------------------------------------------------------------

FReply FCustomizableInstanceDetails::OnCopyAllParameters()
{
	const FString ExportedText = CustomInstance->GetPrivate()->GetDescriptor().ToString();
	FPlatformApplicationMisc::ClipboardCopy(*ExportedText);

	return FReply::Handled();
}


FReply FCustomizableInstanceDetails::OnPasteAllParameters()
{
	FString ClipText;
	FPlatformApplicationMisc::ClipboardPaste(ClipText);

	FCustomizableObjectInstanceDescriptor& Descriptor = CustomInstance->GetPrivate()->GetDescriptor();
	const UScriptStruct* Struct = Descriptor.StaticStruct();

	bool bImported = false;
	{
		FScopedTransaction LocalTransaction(LOCTEXT("OnPasteAllParameters", "Paste All Parameters"));
		CustomInstance->Modify();

		if (Struct->ImportText(*ClipText, &Descriptor, nullptr, 0, GLog, GetPathNameSafe(Struct)))
		{
			Descriptor.SetCustomizableObject(Descriptor.GetCustomizableObject());
			bImported = true;
		}
	}

	if (bImported)
	{
		UpdateInstance();
	}

	return FReply::Handled();
}


FReply FCustomizableInstanceDetails::OnResetAllParameters()
{
	{
		FScopedTransaction LocalTransaction(LOCTEXT("OnResetAllParameters", "Reset All Parameters"));
		CustomInstance->Modify();

		CustomInstance->SetDefaultValues();
	}

	UpdateInstance();

	return FReply::Handled();
}


void FCustomizableInstanceDetails::OnResetParameterButtonClicked(int32 ParameterIndex)
{
	FString ParameterName = CustomInstance->GetCustomizableObject()->GetParameterName(ParameterIndex);

	{
		FScopedTransaction LocalTransaction(FText::Format(LOCTEXT("OnResetParameter", "Reset Parameter: {0}"), FText::FromString(ParameterName)));
		CustomInstance->Modify();
		CustomInstance->SetDefaultValue(ParameterName);
	}

	UpdateInstance();
}

// TRANSACTION SYSTEM -----------------------------------------------------------------------------------------------------------------

void FCustomizableInstanceDetails::OnInstanceTransacted(const FTransactionObjectEvent& TransactionEvent)
{
	if (TransactionEvent.GetEventType() == ETransactionObjectEventType::UndoRedo)
	{
		// We want to make sure that the gizmo is hidden when we do an undo/redo transaction
		GetEditorChecked()->HideGizmo();
	}
}


#undef LOCTEXT_NAMESPACE
