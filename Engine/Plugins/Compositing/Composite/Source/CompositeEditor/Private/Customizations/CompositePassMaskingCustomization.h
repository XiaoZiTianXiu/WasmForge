// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositePassBaseCustomization.h"

class IDetailPropertyRow;
class IPropertyHandle;

/**
 * Customization for UCompositePassMasking that swaps the MaskTexture property's value widget for a media profile source texture picker.
 */
class FCompositePassMaskingCustomization : public FCompositePassBaseCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder) override;
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;

private:
	void CustomizeMaskTexturePropertyRow(const TSharedPtr<IPropertyHandle>& InPropertyHandle, IDetailPropertyRow& InPropertyRow);

	TWeakPtr<IDetailLayoutBuilder> CachedDetailBuilder;
};
