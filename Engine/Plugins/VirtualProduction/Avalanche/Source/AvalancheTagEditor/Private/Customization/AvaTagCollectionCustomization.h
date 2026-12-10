// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"

class IPropertyHandle;
class SWidget;

class FAvaTagCollectionCustomization : public IDetailCustomization
{
public:
	//~ Begin IDetailCustomization
	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;
	//~ End IDetailCustomization

	TSharedRef<SWidget> BuildHeaderContent(const TSharedRef<IPropertyHandle>& InPropertyHandle);
};
