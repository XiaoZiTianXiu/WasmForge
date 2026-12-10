// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SharedVariablesEntryCustomization.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "IDetailGroup.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "ToolMenus.h"
#include "UAFStyle.h"
#include "UncookedOnlyUtils.h"
#include "Common/Outliner/CommonOutlinerMode.h"
#include "Common/Outliner/OutlinerItemMenuContexts.h"
#include "Variables/Outliner/VariablesOutlinerMode.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SharedVariablesEntryCustomization"

namespace UE::UAF::Editor
{

FName FSharedVariablesEntryCustomization::AddSharedVariablesContextMenuName = TEXT("SharedVariablesEntryCustomization.AddSharedVariablesContextMenu");

TSharedRef<IDetailCustomization> FSharedVariablesEntryCustomization::MakeInstance()
{
	return MakeShared<FSharedVariablesEntryCustomization>();
}

void FSharedVariablesEntryCustomization::RegisterToolMenus()
{
	UToolMenus* ToolMenus = UToolMenus::Get();
	if (UToolMenu* Menu = ToolMenus->ExtendMenu(AddSharedVariablesContextMenuName))
	{
		Menu->AddDynamicSection("SharedVariablesDynamic", FNewToolMenuDelegate::CreateLambda([](UToolMenu* InMenu)
		{
			constexpr bool bAddSeparator = false;
			constexpr bool bShowAddVariableEntries = false;
			constexpr bool bShowAddSharedVariableEntries = true;
			FVariablesOutlinerMode::PopulateNewVariableToolMenuEntries(InMenu, bAddSeparator, bShowAddVariableEntries, bShowAddSharedVariableEntries);
		}));
	}
}

void FSharedVariablesEntryCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> ObjectsBeingCustomized;
	DetailBuilder.GetObjectsBeingCustomized(ObjectsBeingCustomized);
	if (ObjectsBeingCustomized.Num() == 0)
	{
		return;
	}

	DetailBuilder.HideCategory("Asset");

	TArray<UUAFRigVMAssetEditorData*> EditorDatas;
	TArray<FSoftObjectPath> FocusedPaths;
	for (const TWeakObjectPtr<UObject>& WeakObject : ObjectsBeingCustomized)
	{
		if (UUAFSharedVariablesEntry* Entry = Cast<UUAFSharedVariablesEntry>(WeakObject.Get()))
		{
			if (UUAFRigVMAssetEditorData* EditorData = Entry->GetTypedOuter<UUAFRigVMAssetEditorData>())
			{
				EditorDatas.AddUnique(EditorData);
				FocusedPaths.AddUnique(Entry->GetObjectPath());
			}
		}
	}
	if (EditorDatas.IsEmpty())
	{
		return;
	}

	if (EditorDatas.Num() == 1)
	{
		WeakEditorData = EditorDatas[0];
	}

	IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(
		TEXT("SharedVariableReferences"),
		LOCTEXT("SharedVariableReferencesCategory", "Shared Variable References"),
		ECategoryPriority::Important);

	BuildSharedVariableReferencesCategory(Category, EditorDatas, FocusedPaths, WeakLayoutBuilder);
}

void FSharedVariablesEntryCustomization::CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder)
{
	WeakLayoutBuilder = DetailBuilder;
	CustomizeDetails(*DetailBuilder);
}

void FSharedVariablesEntryCustomization::BuildSharedVariableReferencesCategory(IDetailCategoryBuilder& Category, TConstArrayView<UUAFRigVMAssetEditorData*> EditorDatas, TConstArrayView<FSoftObjectPath> FocusedEntryPaths, TWeakPtr<IDetailLayoutBuilder> WeakLayoutBuilder)
{
	for (UUAFRigVMAssetEditorData* EditorData : EditorDatas)
	{
		if (EditorData == nullptr)
		{
			continue;
		}

		const UObject* OwningAsset = EditorData->GetOuter();
		const FText AssetDisplayName = OwningAsset ? FText::FromString(OwningAsset->GetName()) : FText::FromString(EditorData->GetName());

		const FName GroupName = *FString::Printf(TEXT("Asset_%s"), OwningAsset ? *OwningAsset->GetName() : *EditorData->GetName());
		IDetailGroup& Group = Category.AddGroup(GroupName, AssetDisplayName, false, true);
		Group.EnableReset(false);

		Group.HeaderRow()
			.NameContent()
			[
				SNew(SHorizontalBox)
				+SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFontBold()).Text(AssetDisplayName)
				]
				+SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f, 0.0f, 0.0f)
				[
					BuildAddPicker(EditorData)
				]
			];

		TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorData = EditorData;
		EditorData->ForEachEntryOfType<UUAFSharedVariablesEntry>([&Group, FocusedEntryPaths, WeakEditorData, WeakLayoutBuilder](UUAFSharedVariablesEntry* Entry) -> bool
		{
			if (Entry == nullptr)
			{
				return true;
			}

			const FSoftObjectPath ReferencePath = Entry->GetObjectPath();
			const bool bIsFocused = FocusedEntryPaths.Contains(ReferencePath);
			const FText RowFilterText = FText::FromString(ReferencePath.GetAssetName());

			Group.AddWidgetRow()
				.FilterString(RowFilterText)
				.WholeRowContent()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				[
					BuildPillWidget(Entry, bIsFocused)
				]
				.ResetToDefaultContent()
				[
					PropertyCustomizationHelpers::MakeDeleteButton(FSimpleDelegate::CreateStatic(&FSharedVariablesEntryCustomization::OnRemoveReferenceClicked, WeakEditorData, ReferencePath, WeakLayoutBuilder), LOCTEXT("RemoveReferenceToolTip", "Remove this shared-variables reference"))
				];
			return true;
		});
	}
}

TSharedRef<SWidget> FSharedVariablesEntryCustomization::BuildPillWidget(const UUAFSharedVariablesEntry* Entry, bool bIsFocused)
{
	const FSoftObjectPath ReferencePath = Entry->GetObjectPath();
	const FString ReferencePathString = ReferencePath.GetAssetPathString();
	const FString DisplayName = [Entry, &ReferencePath]() -> FString
	{
		const FString Asset = ReferencePath.GetAssetName();
		return Asset.IsEmpty() ? Entry->GetDisplayName().ToString() : Asset;
	}();

	const FLinearColor BackgroundColor = [&ReferencePathString]() -> FLinearColor
	{
		FRandomStream RandomStream(GetTypeHash(ReferencePathString));
		const float Hue = RandomStream.GetFraction() * 360.0f;
		const float Saturation = FMath::Lerp(0.35f, 0.8f, RandomStream.GetFraction());
		constexpr float Value = 0.2f;
		return FLinearColor(Hue, Saturation, Value).HSVToLinearRGB();
	}();

	TSharedRef<STextBlock> Label = SNew(STextBlock)
		.TextStyle(FUAFStyle::Get(), "VariablesOutliner.SharedVariablesPill.Text")
		.Text(FText::FromString(DisplayName))
		.OverflowPolicy(ETextOverflowPolicy::MiddleEllipsis);
	if (bIsFocused)
	{
		Label->SetFont(FCoreStyle::Get().GetFontStyle("SmallFontBold"));
	}

	return SNew(SBorder)
		.BorderImage(FUAFStyle::Get().GetBrush("VariablesOutliner.SharedVariablesPill.Border"))
		.BorderBackgroundColor(BackgroundColor)
		.ToolTipText(FText::FromString(ReferencePath.ToString()))
		.VAlign(VAlign_Center)
		.Padding(FMargin(8.0f, 1.0f, 8.0f, 2.0f))
		[
			Label
		];
}

TSharedRef<SWidget> FSharedVariablesEntryCustomization::BuildAddPicker(TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorDataCapture)
{
	return SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.WidthOverride(22.0f)
		.HeightOverride(22.0f)
		[
			SNew(SComboButton)
			.ContentPadding(FMargin(0.0f))
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.HasDownArrow(false)
			.ButtonContent()
			[
				SNew(SImage)
				.Image(FAppStyle::Get().GetBrush("Icons.PlusCircle"))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]
			.OnGetMenuContent_Lambda([WeakEditorDataCapture]() -> TSharedRef<SWidget>
			{
				FToolMenuContext Context;
				UCommonOutlinerItemMenuContext* CommonContext = NewObject<UCommonOutlinerItemMenuContext>();
				if (UUAFRigVMAssetEditorData* EditorData = WeakEditorDataCapture.Get())
				{
					CommonContext->WeakEditorDatas.AddUnique(EditorData);
				}
				Context.AddObject(CommonContext);
				// Required for the populate delegate to run; without this it early-exits.
				Context.AddObject(NewObject<UVariablesOutlinerItemMenuContext>());
				return UToolMenus::Get()->GenerateWidget(AddSharedVariablesContextMenuName, Context);
			})
		];
}

void FSharedVariablesEntryCustomization::OnRemoveReferenceClicked(TWeakObjectPtr<UUAFRigVMAssetEditorData> InWeakEditorData, FSoftObjectPath InReferencePath, TWeakPtr<IDetailLayoutBuilder> WeakLayoutBuilder)
{
	if (UUAFRigVMAssetEditorData* EditorData = InWeakEditorData.Get())
	{
		if (UncookedOnly::FUtils::RemoveSharedVariablesReference(EditorData, InReferencePath))
		{
			if (TSharedPtr<IDetailLayoutBuilder> LayoutBuilder = WeakLayoutBuilder.Pin())
			{
				LayoutBuilder->ForceRefreshDetails();
			}
		}
	}
}

}

#undef LOCTEXT_NAMESPACE
