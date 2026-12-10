// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/EditorDataHierarchyWidget.h"

#include "DataStorage/Handles.h"
#include "Elements/Columns/TypedElementLabelColumns.h"
#include "Elements/Columns/TypedElementMiscColumns.h"
#include "Elements/Columns/TypedElementTypeInfoColumns.h"
#include "Elements/Framework/TypedElementAttributeBinding.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Internationalization/Text.h"
#include "UObject/UObjectGlobals.h"
#include "TedsDebuggerModule.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditorDataHierarchyWidget)

#define LOCTEXT_NAMESPACE "EditorDataHierarchyWidget"

namespace UE::Editor::DataStorage::Debug::Private
{
	static FText FormatRowHandleText(RowHandle Handle)
	{
		if (Handle == InvalidRowHandle)
		{
			return LOCTEXT("InvalidRowHandle", "(none)");
		}

		FNumberFormattingOptions NumberFormattingOptions;
		NumberFormattingOptions.SetUseGrouping(false);
		return FText::AsNumber(Handle, &NumberFormattingOptions);
	}

	static TAttribute<FText> MakeLabelTooltipAttribute(ICoreProvider* DataStorage, RowHandle TargetRow)
	{
		return TAttribute<FText>::CreateLambda([DataStorage, TargetRow]()
		{
			if (TargetRow == InvalidRowHandle || !DataStorage->IsRowAssigned(TargetRow))
			{
				return FText::GetEmpty();
			}
			if (const FTypedElementLabelColumn* LabelColumn = DataStorage->GetColumn<FTypedElementLabelColumn>(TargetRow))
			{
				return FText::FromString(LabelColumn->Label);
			}
			return FText::GetEmpty();
		});
	}

	static TSharedRef<SWidget> MakeRowHandleWidget(ICoreProvider* DataStorage, RowHandle TargetRow, bool bAsHyperlink)
	{
		const FText DisplayText = FormatRowHandleText(TargetRow);
		TAttribute<FText> Tooltip = MakeLabelTooltipAttribute(DataStorage, TargetRow);

		if (!bAsHyperlink || TargetRow == InvalidRowHandle)
		{
			return SNew(STextBlock)
				.Text(DisplayText)
				.ToolTipText(Tooltip);
		}

		return SNew(SHyperlink)
			.Text(DisplayText)
			.ToolTipText(Tooltip)
			.Style(FAppStyle::Get(), "Common.GotoBlueprintHyperlink")
			.OnNavigate(FSimpleDelegate::CreateLambda([TargetRow]()
			{
				FTedsDebuggerModule::NavigateToRowHandle(TargetRow);
			}));
	}
} // namespace UE::Editor::DataStorage::Debug::Private

void UEditorDataHierarchyWidgetFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage::Queries;
	using IUiProvider = UE::Editor::DataStorage::IUiProvider;

	// Look up the hierarchy data template UScriptStruct at runtime so we don't have to include
	// the private TedsCore header that declares it. The matcher accepts any column type that
	// IsChildOf this template, which covers every generated dynamic instance.
	const UScriptStruct* HierarchyDataTemplate = FindObject<UScriptStruct>(
		nullptr, TEXT("/Script/TedsCore.EditorDataHierarchyData_Template"));
	if (!HierarchyDataTemplate)
	{
		return;
	}

	DataStorageUi.RegisterWidgetFactory<FEditorDataHierarchyWidgetConstructor>(
		DataStorageUi.FindPurpose(DataStorageUi.GetGeneralWidgetPurposeID()),
		TColumn(HierarchyDataTemplate));
}

FEditorDataHierarchyWidgetConstructor::FEditorDataHierarchyWidgetConstructor()
	: Super(FEditorDataHierarchyWidgetConstructor::StaticStruct())
{
}

TConstArrayView<const UScriptStruct*> FEditorDataHierarchyWidgetConstructor::GetAdditionalColumnsList() const
{
	using namespace UE::Editor::DataStorage;

	// FTypedElementScriptStructTypeInfoColumn is required so SRowDetails::CreateRow stamps the matched
	// dynamic column type onto our widget row -- without it we can't tell which hierarchy this instance
	// represents (PackageHierarchy vs EditorObjectHierarchy etc.).
	static TTypedElementColumnTypeList<
		FTypedElementRowReferenceColumn,
		FTypedElementScriptStructTypeInfoColumn> Columns;
	return Columns;
}

TSharedPtr<SWidget> FEditorDataHierarchyWidgetConstructor::CreateWidget(UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow, UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Debug::Private;

	const FTypedElementScriptStructTypeInfoColumn* TypeInfoColumn =
		DataStorage->GetColumn<FTypedElementScriptStructTypeInfoColumn>(WidgetRow);
	if (!TypeInfoColumn || !TypeInfoColumn->TypeInfo.IsValid())
	{
		return SNew(STextBlock)
			.Text(LOCTEXT("MissingTypeInfo", "Missing type info for column"));
	}

	const UScriptStruct* DynamicColumnType = TypeInfoColumn->TypeInfo.Get();

	// The dynamic column generator stamps the hierarchy identifier (== hierarchy name) onto each
	// generated struct as package metadata. Recovering it here means we don't need to include the
	// private TedsCore header that declares FEditorDataHierarchyData_Template.
	const FString HierarchyIdentifier = DynamicColumnType->GetMetaData(
		TEXT("EditorDataStorage_DerivedFromDynamicTemplate"));
	if (HierarchyIdentifier.IsEmpty())
	{
		return SNew(STextBlock)
			.Text(LOCTEXT("MissingMetadata", "Dynamic column has no hierarchy identifier"));
	}

	const FHierarchyHandle HierarchyHandle = DataStorage->FindHierarchyByName(FName(*HierarchyIdentifier));
	if (!DataStorage->IsValidHierarchyHandle(HierarchyHandle))
	{
		return SNew(STextBlock)
			.Text(LOCTEXT("UnknownHierarchy", "Unknown hierarchy"));
	}

	const RowHandle ParentRow = DataStorage->GetParentRow(HierarchyHandle, TargetRow);

	TArray<RowHandle> Children;
	DataStorage->IterateChildren(HierarchyHandle, TargetRow,
		[&Children](const ICoreProvider& /*Provider*/, RowHandle Child) -> bool
		{
			Children.Add(Child);
			return true;
		});

	const FMetaDataEntryView HyperlinkFlagView = Arguments.FindGeneric("TedsDebugEnableHyperlinkNavToRowDetails");
	const bool* bHyperlinkEnabledPtr = HyperlinkFlagView.TryGetExact<bool>();
	const bool bUseHyperlinks = bHyperlinkEnabledPtr && *bHyperlinkEnabledPtr;

	auto MakeInlineLabeledSection = [](const FText& Label, const TSharedRef<SWidget>& ValueWidget) -> TSharedRef<SWidget>
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 8.f, 0.f)
			[
				SNew(STextBlock)
					.Text(Label)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				ValueWidget
			];
	};

	TSharedRef<SHorizontalBox> Layout = SNew(SHorizontalBox);

	// Parent section (always visible).
	Layout->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, 16.f, 0.f)
		[
			MakeInlineLabeledSection(LOCTEXT("ParentLabel", "Parent:"),
				MakeRowHandleWidget(DataStorage, ParentRow, bUseHyperlinks))
		];

	// Children section.
	if (Children.IsEmpty())
	{
		Layout->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				MakeInlineLabeledSection(LOCTEXT("ChildrenLabel", "Children:"),
					SNew(STextBlock)
						.Text(LOCTEXT("NoChildren", "(none)")))
			];
	}
	else
	{
		TSharedRef<SVerticalBox> ChildrenBody = SNew(SVerticalBox);
		for (const RowHandle Child : Children)
		{
			ChildrenBody->AddSlot()
				.AutoHeight()
				.Padding(0.f, 1.f)
				[
					MakeRowHandleWidget(DataStorage, Child, bUseHyperlinks)
				];
		}

		const FText HeaderText = FText::Format(
			LOCTEXT("ChildrenHeaderCount", "Children ({0})"),
			FText::AsNumber(Children.Num()));

		Layout->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SExpandableArea)
					.InitiallyCollapsed(true)
					.HeaderContent()
					[
						SNew(STextBlock)
							.Text(HeaderText)
					]
					.BodyContent()
					[
						ChildrenBody
					]
			];
	}

	return SNew(SBox)
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Center)
		[
			Layout
		];
}

#undef LOCTEXT_NAMESPACE
