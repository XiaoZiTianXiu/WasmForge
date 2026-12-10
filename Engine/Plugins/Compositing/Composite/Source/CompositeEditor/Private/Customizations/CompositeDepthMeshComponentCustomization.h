// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "IDetailCustomization.h"
#include "UObject/WeakObjectPtrTemplates.h"

class IDetailCategoryBuilder;
class UCompositeDepthMeshComponent;

/**
 * Customization for the composite depth mesh component.
 */
class FCompositeDepthMeshComponentCustomization : public IDetailCustomization
{
public:
	/** Makes a new instance of the details customization */
	static TSharedRef<IDetailCustomization> MakeInstance();

	// IDetailCustomization interface
	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder) override;
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	// End of IDetailCustomization interface

private:
	/** Add the Generate Grid Mesh warning row, shown only while a component's mesh does not match its GridResolution. */
	static void AddGenerateGridMeshRow(IDetailCategoryBuilder& Category, const TArray<TWeakObjectPtr<UCompositeDepthMeshComponent>>& Components);

	TWeakPtr<IDetailLayoutBuilder> CachedDetailBuilder;
};
