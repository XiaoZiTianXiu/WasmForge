// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/UAFLayerContentInputSourceCustomization.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "LayeringUncookedOnlyTypes.h"
#include "Layers/UAFBaseLayer.h"
#include "Layers/UAFLayer.h"
#include "PropertyHandle.h"
#include "Textures/SlateIcon.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UAFLayerContentInputSourceCustomization"

namespace UE::UAF::LayeringEditor
{
	TSharedRef<IPropertyTypeCustomization> FUAFLayerContentInputSourceCustomization::MakeInstance()
	{
		return MakeShared<FUAFLayerContentInputSourceCustomization>();
	}

	void FUAFLayerContentInputSourceCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils)
	{
		TArray<UObject*> OuterObjects;
		PropertyHandle->GetOuterObjects(OuterObjects);

		int32 NumBaseLayers = 0;
		int32 NumLayers = 0;
		for (const UObject* OuterObject : OuterObjects)
		{
			if (OuterObject && OuterObject->IsA<UUAFLayer>())
			{
				++NumLayers;
				NumBaseLayers += OuterObject->IsA<UUAFBaseLayer>() ? 1 : 0;
			}
		}

		// Outside of a layer, or with both kinds of layers selected, there is no single label for Nested Input
		const bool bHasSingleLayerKind = NumLayers > 0 && NumLayers == OuterObjects.Num() && (NumBaseLayers == 0 || NumBaseLayers == NumLayers);
		if (!bHasSingleLayerKind)
		{
			HeaderRow
			.NameContent()
			[
				PropertyHandle->CreatePropertyNameWidget()
			]
			.ValueContent()
			[
				PropertyHandle->CreatePropertyValueWidget()
			];
			return;
		}

		const bool bIsBaseLayer = NumBaseLayers > 0;

		HeaderRow
		.NameContent()
		[
			PropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		[
			SNew(SComboButton)
			.OnGetMenuContent_Lambda([PropertyHandle, bIsBaseLayer]() -> TSharedRef<SWidget>
			{
				const UEnum* InputSourceEnum = StaticEnum<EUAFLayerContentInputSource>();
				FMenuBuilder MenuBuilder(/*bInShouldCloseWindowAfterMenuSelection*/ true, nullptr);

				// NumEnums() - 1 skips the _MAX entry
				for (int32 EnumIndex = 0; EnumIndex < InputSourceEnum->NumEnums() - 1; ++EnumIndex)
				{
					const EUAFLayerContentInputSource InputSource = static_cast<EUAFLayerContentInputSource>(InputSourceEnum->GetValueByIndex(EnumIndex));
					MenuBuilder.AddMenuEntry(
						GetInputSourceDisplayName(InputSource, bIsBaseLayer),
						GetInputSourceToolTip(InputSource, bIsBaseLayer),
						FSlateIcon(),
						FUIAction(FExecuteAction::CreateLambda([PropertyHandle, InputSource]()
						{
							// Picking the current value again must not record a transaction or dirty the asset
							uint8 RawInputSource = 0;
							if (PropertyHandle->GetValue(RawInputSource) == FPropertyAccess::Success && RawInputSource == static_cast<uint8>(InputSource))
							{
								return;
							}

							PropertyHandle->SetValue(static_cast<uint8>(InputSource));
						})));
				}

				return MenuBuilder.MakeWidget();
			})
			.ButtonContent()
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text_Lambda([PropertyHandle, bIsBaseLayer]() -> FText
				{
					uint8 RawInputSource = 0;
					if (PropertyHandle->GetValue(RawInputSource) != FPropertyAccess::Success)
					{
						return LOCTEXT("MultipleValues", "Multiple Values");
					}

					return GetInputSourceDisplayName(static_cast<EUAFLayerContentInputSource>(RawInputSource), bIsBaseLayer);
				})
				.ToolTipText_Lambda([PropertyHandle, bIsBaseLayer]() -> FText
				{
					uint8 RawInputSource = 0;
					if (PropertyHandle->GetValue(RawInputSource) != FPropertyAccess::Success)
					{
						return FText::GetEmpty();
					}

					return GetInputSourceToolTip(static_cast<EUAFLayerContentInputSource>(RawInputSource), bIsBaseLayer);
				})
			]
		];
	}

	FText FUAFLayerContentInputSourceCustomization::GetInputSourceDisplayName(const EUAFLayerContentInputSource InputSource, const bool bIsBaseLayer)
	{
		// The pose any layer but the base is nested on is the output of the layer before it
		if (InputSource == EUAFLayerContentInputSource::NestedInput && !bIsBaseLayer)
		{
			return LOCTEXT("PreviousLayerOutputDisplayName", "Previous Layer Output");
		}

		return StaticEnum<EUAFLayerContentInputSource>()->GetDisplayNameTextByValue(static_cast<int64>(InputSource));
	}

	FText FUAFLayerContentInputSourceCustomization::GetInputSourceToolTip(const EUAFLayerContentInputSource InputSource, const bool bIsBaseLayer)
	{
		if (InputSource == EUAFLayerContentInputSource::NestedInput)
		{
			return bIsBaseLayer
				? LOCTEXT("NestedInputToolTip", "The pose handed to the layer stack from the outside, cached before this layer's content evaluates.")
				: LOCTEXT("PreviousLayerOutputToolTip", "The output of the layer before this one, cached before this layer's content evaluates.");
		}

		const UEnum* InputSourceEnum = StaticEnum<EUAFLayerContentInputSource>();
		return InputSourceEnum->GetToolTipTextByIndex(InputSourceEnum->GetIndexByValue(static_cast<int64>(InputSource)));
	}
}

#undef LOCTEXT_NAMESPACE
