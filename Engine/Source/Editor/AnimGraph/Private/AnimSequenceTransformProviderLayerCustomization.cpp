// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimSequenceTransformProviderLayerCustomization.h"
#include "Animation/AnimSequenceTransformProviderData.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyUtilities.h"
#include "PropertyHandle.h"
#include "PropertyRestriction.h"

#define LOCTEXT_NAMESPACE "AnimSequenceTransformProviderCustomization"

namespace
{
	bool HasAdditiveLayer(TConstArrayView<TWeakObjectPtr<UObject>> Objects)
	{
		for (const TWeakObjectPtr<UObject>& Object : Objects)
		{
			const UAnimSequenceTransformProviderData* ProviderData = Cast<UAnimSequenceTransformProviderData>(Object.Get());
			if (!ProviderData)
			{
				continue;
			}

			const UAnimSequenceTransformProviderLayerStack* LayerStack = ProviderData->GetLayerStack();
			const TArray<FAnimSequenceTransformProviderLayer>& Layers = LayerStack ? LayerStack->GetLayers() : ProviderData->GetLayers();
			if (Layers.ContainsByPredicate([](const FAnimSequenceTransformProviderLayer& Layer)
			{
				return Layer.BlendMode == EAnimSequenceTransformProviderLayerBlendMode::Additive;
			}))
			{
				return true;
			}
		}

		return false;
	}
}

TSharedRef<IDetailCustomization> FAnimSequenceTransformProviderDataCustomization::MakeInstance()
{
	return MakeShared<FAnimSequenceTransformProviderDataCustomization>();
}

void FAnimSequenceTransformProviderDataCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);

	const FString PerSequenceValue = StaticEnum<EAnimSequenceBoundsQuality>()->GetNameStringByValue(
		static_cast<int64>(EAnimSequenceBoundsQuality::PerSequence));
	TSharedRef<FPropertyRestriction> Restriction = MakeShared<FPropertyRestriction>(
		LOCTEXT("PerSequenceAdditiveRestriction", "PerSequence bounds do not support additive layers. Use Conservative or PerPose bounds."));
	if (HasAdditiveLayer(Objects))
	{
		Restriction->AddDisabledValue(PerSequenceValue);
	}

	DetailBuilder.GetProperty(TEXT("BoundsQuality"))->AddRestriction(Restriction);

	TSharedPtr<IPropertyUtilities> PropertyUtilities = DetailBuilder.GetPropertyUtilities();
	FSimpleDelegate Refresh = FSimpleDelegate::CreateLambda(
		[Objects = MoveTemp(Objects), Restriction, PerSequenceValue, PropertyUtilities]()
		{
			Restriction->RemoveDisabledValue(PerSequenceValue);
			if (HasAdditiveLayer(Objects))
			{
				Restriction->AddDisabledValue(PerSequenceValue);
			}
			PropertyUtilities->RequestRefresh();
		});

	TSharedRef<IPropertyHandle> LayersHandle = DetailBuilder.GetProperty(TEXT("Layers"));
	LayersHandle->SetOnPropertyValueChanged(Refresh);
	LayersHandle->SetOnChildPropertyValueChanged(Refresh);
	TSharedRef<IPropertyHandle> LayerStackHandle = DetailBuilder.GetProperty(TEXT("LayerStack"));
	LayerStackHandle->SetOnPropertyValueChanged(Refresh);
	LayerStackHandle->SetOnChildPropertyValueChanged(Refresh);
}

TSharedRef<IPropertyTypeCustomization> FAnimSequenceTransformProviderLayerCustomization::MakeInstance()
{
	return MakeShareable(new FAnimSequenceTransformProviderLayerCustomization());
}

void FAnimSequenceTransformProviderLayerCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& Utils)
{
	HeaderRow.NameContent()
	[
		PropertyHandle->CreatePropertyNameWidget()
	];
}

void FAnimSequenceTransformProviderLayerCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& Utils)
{
	const int32 LayerIndex = PropertyHandle->GetIndexInArray();
	const bool bIsBaseLayer = (LayerIndex == 0);

	uint32 NumChildren = 0;
	PropertyHandle->GetNumChildren(NumChildren);

	for (uint32 ChildIndex = 0; ChildIndex < NumChildren; ChildIndex++)
	{
		TSharedRef<IPropertyHandle> ChildHandle = PropertyHandle->GetChildHandle(ChildIndex).ToSharedRef();
		ChildBuilder.AddProperty(ChildHandle).IsEnabled(!bIsBaseLayer);
	}
}

#undef LOCTEXT_NAMESPACE
