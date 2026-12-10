// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "IDetailCustomization.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class IDetailCategoryBuilder;
class IDetailLayoutBuilder;
class IDetailPropertyRow;
class IPropertyHandle;
class UCompositeLayerBase;
class UObject;

/**
 * Common base for all composite-layer detail customizations.
 *
 * Owns the shared layout-builder cache, finalizes the IDetailCustomization
 * dispatch (caches the builder, then forwards to CustomizeLayerDetails), and provides the helpers
 * every layer customization needs:
 *
 *  - AddDefaultLayerProperties: re-adds the default "Composite" simple-tier properties to a category
 *    in declaration order, with the inherited LayerPasses array filtered out by construction.
 *  - HideLayerPasses: hides the inherited LayerPasses array, which is managed by the main panel
 *    layer tree rather than the details view.
 *  - RequestLayoutRefresh: invalidates the layout when a child widget reports a size change.
 *
 */
class FCompositeLayerCustomization : public IDetailCustomization
{
public:
	//~ Begin IDetailCustomization
	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder) override final;
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override final {}
	//~ End IDetailCustomization

	/** Layer-specific layout. Called after the base has cached the builder. */
	virtual void CustomizeLayerDetails(IDetailLayoutBuilder& InDetailLayout) = 0;


	/** Forces the cached layout to regenerate. Public so derived classes can bind it as a
	 *  SLATE_EVENT callback via FSimpleDelegate::CreateSP. */
	void RequestLayoutRefresh();

protected:
	using FOnRowAdded = TFunction<void(const TSharedRef<IPropertyHandle>&, IDetailPropertyRow&)>;

	/**
	 * Adds the default simple-tier properties of InCategory in declaration order, skipping the
	 * inherited UCompositeLayerBase::LayerPasses (managed by the main panel layer tree) and any names in
	 * InAdditionalHidden. Already-customized properties are skipped to avoid double-adding rows.
	 *
	 * If supplied, InOnRowAdded runs for each added row, allowing per-property overrides.
	 */
	void AddDefaultLayerProperties(
		IDetailCategoryBuilder& InCategory,
		TArrayView<const FName> InAdditionalHidden = {},
		const FOnRowAdded& InOnRowAdded = nullptr);

	/**
	 * Hides the inherited UCompositeLayerBase::LayerPasses property. Layer passes are created,
	 * selected, and reordered in the main panel layer tree instead of the details view.
	 */
	void HideLayerPasses(IDetailLayoutBuilder& InDetailLayout);

	TWeakPtr<IDetailLayoutBuilder> CachedDetailBuilder;
};
