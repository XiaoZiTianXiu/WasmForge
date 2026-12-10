// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlendMaskFactory.h"
#include "Animation/Skeleton.h"
#include "MaskProfile/HierarchyTableTypeMask.h"
#include "HierarchyTableEditorModule.h"
#include "SkeletonHierarchyTableType.h"
#include "HierarchyTableEditorModule.h"
#include "Modules/ModuleManager.h"
#include "ClassViewerModule.h"
#include "ClassViewerFilter.h"
#include "Kismet2/SClassPickerDialog.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UAF/BlendMask/UAFAbstractBlendMask.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "AssetRegistry/AssetData.h"
#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "SPrimaryButton.h"

#include "UAF/BlendMask/UAFBlendMask.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BlendMaskFactory)

#define LOCTEXT_NAMESPACE "UAFBlendMaskFactory"

UUAFBlendMaskFactory::UUAFBlendMaskFactory()
{
	SupportedClass = UUAFBlendMask::StaticClass();
	bCreateNew = true;
}

UObject* UUAFBlendMaskFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	if (MaskClass == UUAFSkeletonBlendMask::StaticClass())
	{
		TObjectPtr<UUAFSkeletonBlendMask> NewBlendMask = NewObject<UUAFSkeletonBlendMask>(InParent, MaskClass, Name, Flags, Context);
		NewBlendMask->Table = NewObject<UHierarchyTable>(NewBlendMask);

		// TODO: Streamline hierarchy table creation API

		NewBlendMask->Table->Initialize(TableMetadata, FHierarchyTable_ElementType_Mask::StaticStruct());

		check(TableHandler);
		TableHandler->SetHierarchyTable(NewBlendMask->Table);
		TableHandler->ConstructHierarchy();

		return NewBlendMask;
	}
	else if (MaskClass == UUAFAbstractBlendMask::StaticClass() && SetCollection)
	{
		TObjectPtr<UUAFAbstractBlendMask> NewBlendMask = NewObject<UUAFAbstractBlendMask>(InParent, MaskClass, Name, Flags, Context);
		NewBlendMask->SetSetCollection(SetCollection.Get());

		return NewBlendMask;
	}
	else
	{
		return nullptr;
	}
}

bool UUAFBlendMaskFactory::ConfigureForSkeleton(TNonNullPtr<USkeleton> InSkeleton)
{
	MaskClass = UUAFSkeletonBlendMask::StaticClass();
	if (!InitSkeletonTable())
	{
		return false;
	}

	TableMetadata.GetMutable<FHierarchyTable_TableType_Skeleton>().Skeleton = InSkeleton;
	return true;
}

bool UUAFBlendMaskFactory::InitSkeletonTable()
{
	FHierarchyTableEditorModule& HierarchyTableModule = FModuleManager::GetModuleChecked<FHierarchyTableEditorModule>("HierarchyTableEditor");
	TableHandler = HierarchyTableModule.CreateTableHandler(FHierarchyTable_TableType_Skeleton::StaticStruct());
	TableMetadata = FInstancedStruct(FHierarchyTable_TableType_Skeleton::StaticStruct());
	return TableHandler != nullptr;
}

class FAssetClassParentFilter : public IClassViewerFilter
{
public:
	virtual bool IsClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const UClass* InClass, TSharedRef< FClassViewerFilterFuncs > InFilterFuncs) override
	{
		return !InClass->HasAnyClassFlags(CLASS_Abstract) && InClass->IsChildOf<UUAFBlendMask>();
	}

	virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const TSharedRef< const IUnloadedBlueprintData > InUnloadedClassData, TSharedRef< FClassViewerFilterFuncs > InFilterFuncs) override
	{
		return InUnloadedClassData->IsChildOf(UUAFBlendMask::StaticClass());
	}
};

bool UUAFBlendMaskFactory::ConfigureProperties()
{
	MaskClass = nullptr;
	SetCollection = nullptr;

	FClassViewerModule& ClassViewerModule = FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer");

	FClassViewerInitializationOptions Options;
	Options.Mode = EClassViewerMode::ClassPicker;

	TSharedPtr<FAssetClassParentFilter> Filter = MakeShareable(new FAssetClassParentFilter);
	Options.ClassFilters.Add(Filter.ToSharedRef());

	const FText TitleText = LOCTEXT("BlendMaskSource", "Pick Blend Mask Source");
	UClass* ChosenClass = nullptr;
	
	const bool bPressedOk = SClassPickerDialog::PickClass(TitleText, Options, ChosenClass, UUAFBlendMask::StaticClass());
	if (!bPressedOk || !ChosenClass)
	{
		return false;
	}

	MaskClass = ChosenClass;

	if (MaskClass == UUAFSkeletonBlendMask::StaticClass())
	{
		InitSkeletonTable();
		check(TableHandler);

		// Displays window for setting skeleton
		const bool bSuccess = TableHandler->FactoryConfigureProperties(TableMetadata);

		return bSuccess;
	}
	else if (MaskClass == UUAFAbstractBlendMask::StaticClass())
	{
		FAssetData SelectedAssetData;
		bool bConfirmed = false;

		FAssetPickerConfig Config;
		Config.Filter.ClassPaths.Add(UAbstractSkeletonSetCollection::StaticClass()->GetClassPathName());
		Config.SelectionMode = ESelectionMode::Single;
		Config.OnAssetSelected = FOnAssetSelected::CreateLambda([&SelectedAssetData](const FAssetData& AssetData)
		{
			SelectedAssetData = AssetData;
		});

		FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");

		TSharedRef<SWidget> Picker = ContentBrowserModule.Get().CreateAssetPicker(Config);

		TSharedPtr<SWindow> PickerWindow;
		PickerWindow = SAssignNew(PickerWindow, SWindow)
			.Title(LOCTEXT("SelectSetCollectionAsset", "Select Set Collection Asset"))
			.ClientSize(FVector2D(800, 500))
			.SupportsMaximize(false)
			.SupportsMinimize(false)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					Picker
				]
				+ SVerticalBox::Slot()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Bottom)
				.Padding(8.0f)
				.AutoHeight()
				[
					SNew(SUniformGridPanel)
					.SlotPadding(FAppStyle::GetMargin("StandardDialog.SlotPadding"))
					+ SUniformGridPanel::Slot(0,0)
					[
						SNew(SPrimaryButton)
						.Text(NSLOCTEXT("SClassPickerDialog", "ClassPickerSelectButton", "Select"))
						.Visibility_Lambda([&SelectedAssetData]()
						{
							return SelectedAssetData.IsValid() ? EVisibility::Visible : EVisibility::Collapsed;
						})
						.OnClicked_Lambda([&PickerWindow, &bConfirmed]()
						{
							PickerWindow->RequestDestroyWindow();
							bConfirmed = true;
							return FReply::Handled();
						})
					]
					+ SUniformGridPanel::Slot(1,0)
					[
						SNew(SButton)
						.Text(NSLOCTEXT("SClassPickerDialog", "ClassPickerCancelButton", "Cancel"))
						.HAlign(HAlign_Center)
						.OnClicked_Lambda([&PickerWindow, &SelectedAssetData]()
						{
							SelectedAssetData = FAssetData();
							PickerWindow->RequestDestroyWindow();
							return FReply::Handled();
						})
					]
				]
			];

		FSlateApplication::Get().AddModalWindow(PickerWindow.ToSharedRef(), nullptr);

		if (bConfirmed)
		{
			SetCollection = Cast<UAbstractSkeletonSetCollection>(SelectedAssetData.GetAsset());
		}

		return SetCollection != nullptr;
	}

	return true;
}

#undef LOCTEXT_NAMESPACE
