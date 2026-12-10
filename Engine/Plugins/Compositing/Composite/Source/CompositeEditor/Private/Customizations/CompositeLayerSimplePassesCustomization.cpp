// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeLayerSimplePassesCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "Layers/CompositeLayerBase.h"

TSharedRef<IDetailCustomization> FCompositeLayerSimplePassesCustomization::MakeInstance()
{
	return MakeShared<FCompositeLayerSimplePassesCustomization>();
}

void FCompositeLayerSimplePassesCustomization::CustomizeLayerDetails(IDetailLayoutBuilder& InDetailLayout)
{
	TArray<TWeakObjectPtr<UCompositeLayerBase>> Objects = InDetailLayout.GetObjectsOfTypeBeingCustomized<UCompositeLayerBase>();

	IDetailCategoryBuilder& LayerCategory = (Objects.Num() > 0 && Objects[0].IsValid())
		? InDetailLayout.EditCategory("Composite", Objects[0]->GetClass()->GetDisplayNameText())
		: InDetailLayout.EditCategory("Composite");

	AddDefaultLayerProperties(LayerCategory);

	// Layer passes are managed by the main panel layer tree
	HideLayerPasses(InDetailLayout);
}
