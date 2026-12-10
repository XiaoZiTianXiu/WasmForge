// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeLayerCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "IDetailPropertyRow.h"
#include "IPropertyUtilities.h"
#include "Layers/CompositeLayerBase.h"
#include "PropertyHandle.h"

#define LOCTEXT_NAMESPACE "CompositeLayerCustomization"

namespace UE::Composite::Editor::Private
{
	static bool IsLayerPassesProperty(const TSharedRef<IPropertyHandle>& InProperty)
	{
		static const FName LayerPassesName = GET_MEMBER_NAME_CHECKED(UCompositeLayerBase, LayerPasses);
		const FProperty* Property = InProperty->GetProperty();
		return Property != nullptr && Property->GetFName() == LayerPassesName;
	}
}

void FCompositeLayerCustomization::CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder)
{
	CachedDetailBuilder = DetailBuilder;
	if (DetailBuilder.IsValid())
	{
		CustomizeLayerDetails(*DetailBuilder);
	}
}

void FCompositeLayerCustomization::AddDefaultLayerProperties(
	IDetailCategoryBuilder& InCategory,
	TArrayView<const FName> InAdditionalHidden,
	const FOnRowAdded& InOnRowAdded)
{
	TArray<TSharedRef<IPropertyHandle>> DefaultProperties;
	InCategory.GetDefaultProperties(DefaultProperties, /* bSimpleProperties */ true, /* bAdvancedProperties */ false);

	for (const TSharedRef<IPropertyHandle>& Property : DefaultProperties)
	{
		if (UE::Composite::Editor::Private::IsLayerPassesProperty(Property))
		{
			continue;
		}
		if (Property->IsCustomized())
		{
			continue;
		}
		const FProperty* RawProperty = Property->GetProperty();
		if (RawProperty == nullptr || InAdditionalHidden.Contains(RawProperty->GetFName()))
		{
			continue;
		}

		IDetailPropertyRow& Row = InCategory.AddProperty(Property);
		if (InOnRowAdded)
		{
			InOnRowAdded(Property, Row);
		}
	}
}

void FCompositeLayerCustomization::HideLayerPasses(IDetailLayoutBuilder& InDetailLayout)
{
	// Deliberate: passes are edited only in the Composure panel's layer tree, which provides what the pass arrays need (unique
	// display names, pass-specific controls, the Transform 2D gizmo). The arrays are hidden in every details view, including
	// ones the panel doesn't cover such as Blueprint class defaults, rather than offering a partial editor there.

	// LayerPasses lives on UCompositeLayerBase, not on the customized derived class.
	// Pass the explicit class outer so HideProperty's lookup resolves correctly.
	InDetailLayout.HideProperty(
		GET_MEMBER_NAME_CHECKED(UCompositeLayerBase, LayerPasses),
		UCompositeLayerBase::StaticClass());
}

void FCompositeLayerCustomization::RequestLayoutRefresh()
{
	// Queued/debounced refresh — child widgets bound to this callback can fire OnLayoutSizeChanged
	// on every relayout, so ForceRefreshDetails would create a feedback loop.
	if (TSharedPtr<IDetailLayoutBuilder> Builder = CachedDetailBuilder.Pin())
	{
		Builder->GetPropertyUtilities()->RequestRefresh();
	}
}

#undef LOCTEXT_NAMESPACE
