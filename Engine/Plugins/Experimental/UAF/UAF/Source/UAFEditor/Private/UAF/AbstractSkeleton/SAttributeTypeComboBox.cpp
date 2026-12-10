// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/SAttributeTypeComboBox.h"

#include "AttributeTypeUtil.h"
#include "Animation/AnimationSettings.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "StructUtils/UserDefinedStruct.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/ValueRuntimeRegistry.h"
#include "Widgets/Input/SComboBox.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::SAttributeTypeComboBox"

namespace UE::UAF::Editor
{
	void SAttributeTypeComboBox::Construct(const FArguments& InArgs)
	{	
		OnTypeSelected = InArgs._OnTypeSelected;
		SelectedTypeAttribute = InArgs._SelectedType;

		if (EnumHasAnyFlags(InArgs._IncludeFlags, EIncludeValueMapTypesFlag::Bound))
		{
			for (const UScriptStruct* BoundType : Editor::GetBoundValueMapTypes())
			{
				AvailableTypes.AddUnique(BoundType);
			}
		}
		if (EnumHasAnyFlags(InArgs._IncludeFlags, EIncludeValueMapTypesFlag::Unbound))
		{
			for (const UScriptStruct* UnboundType : Editor::GetUnboundValueMapTypes())
			{
				AvailableTypes.AddUnique(UnboundType);
			}
		}
	
		ChildSlot
		[
			SNew(SComboBox<const UScriptStruct*>)
			.IsEnabled(EnumHasAnyFlags(InArgs._IncludeFlags, EIncludeValueMapTypesFlag::Bound | EIncludeValueMapTypesFlag::Unbound))
			.OptionsSource(&AvailableTypes)
			.OnGenerateWidget_Lambda([](const UScriptStruct* InType)
			{
				check(InType);
				
				return SNew(STextBlock)
            	.Text(FText::FromString(InType->GetName()));
			})
			.OnSelectionChanged_Lambda([this](const UScriptStruct* InType, ESelectInfo::Type)
			{
				OnTypeSelected.ExecuteIfBound(InType);
			})
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.Padding(0.0f, 0.0f, 4.0f, 0.0)
				.AutoWidth()
				[
					SNew(SImage)
					.ToolTipText(LOCTEXT("UnsupportedType", "Unsupported attribute type selected!"))
					.Visibility_Lambda([this]()
					{
						const UScriptStruct* SelectedType = SelectedTypeAttribute.IsBound() ? SelectedTypeAttribute.Get() : nullptr;
						
						if (SelectedType == nullptr)
						{
							return EVisibility::Collapsed;
						}
						
						return AvailableTypes.Contains(SelectedType) ? EVisibility::Collapsed : EVisibility::Visible;
					})
					.Image(FAppStyle::Get().GetBrush("Icons.ErrorWithColor"))
				]
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						const UScriptStruct* SelectedType = SelectedTypeAttribute.IsBound() ? SelectedTypeAttribute.Get() : nullptr;
						
						return SelectedType
							? FText::FromString(SelectedType->GetName())
							: FText::FromName(NAME_None);
					})
				]
			]
		];
	}
}

#undef LOCTEXT_NAMESPACE