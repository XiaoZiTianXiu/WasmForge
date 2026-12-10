// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SLayerMemberView.h"

#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Layers/UAFLayer.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"

namespace UE::UAF::Layering
{

TSharedRef<IPropertyRowGenerator> MakeLayerRowGenerator(UUAFLayer* Layer)
{
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::Get().LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	const TSharedRef<IPropertyRowGenerator> Generator = PropertyEditorModule.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	if (Layer)
	{
		Generator->SetObjects({ Layer });
	}
	return Generator;
}

void SLayerMemberView::Construct(const FArguments& InArgs)
{
	Args = InArgs;

	if (Args._RowGenerator.IsValid())
	{
		// The generator rebuilds its tree on revalidation; rebuild so the row re-resolves to the new property handle
		Args._RowGenerator->OnRowsRefreshed().AddSP(this, &SLayerMemberView::RebuildContent);
	}

	RebuildContent();
}

void SLayerMemberView::RebuildContent()
{
	const TSharedPtr<IPropertyHandle> Handle = Args._RowGenerator.IsValid() ? FindMemberInNodes(Args._RowGenerator->GetRootTreeNodes(), Args._Member) : nullptr;
	if (Handle.IsValid())
	{
		const TSharedRef<SWidget> ValueWidget = Handle->CreatePropertyValueWidgetWithCustomization(nullptr);
		if (!Args._ToolTip.IsEmpty())
		{
			ValueWidget->SetToolTipText(Args._ToolTip);
		}

		if (Args._bShowName)
		{
			ChildSlot
			[
				SNew(SHorizontalBox)
				// Name and value insets match the property editor's default so rows align with standard property rows.
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f)
				[
					Handle->CreatePropertyNameWidget(Args._NameOverride, Args._ToolTip)
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f)
				[
					ValueWidget
				]
			];
		}
		else
		{
			// Match the property editor's default value-widget inset so rows align with standard property rows.
			ChildSlot
			.Padding(4.0f, 0.0f)
			[
				ValueWidget
			];
		}
	}
	else
	{
		// No valid handle for this member
		ChildSlot
		[
			SNullWidget::NullWidget
		];
	}
}

TSharedPtr<IPropertyHandle> SLayerMemberView::FindMemberInNodes(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName MemberName)
{
	for (const TSharedRef<IDetailTreeNode>& Node : Nodes)
	{
		if (const TSharedPtr<IPropertyHandle> Handle = Node->CreatePropertyHandle())
		{
			if (Handle->GetProperty() && Handle->GetProperty()->GetFName() == MemberName)
			{
				return Handle;
			}
		}

		TArray<TSharedRef<IDetailTreeNode>> Children;
		Node->GetChildren(Children, true);
		if (const TSharedPtr<IPropertyHandle> Found = FindMemberInNodes(Children, MemberName))
		{
			return Found;
		}
	}
	return nullptr;
}

}
