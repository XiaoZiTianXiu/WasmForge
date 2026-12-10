// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAvaAttributeEditorModule.h"

class FAvaAttributeEditorModule : public IAvaAttributeEditorModule
{
public:
	//~ Begin IAvaAttributeEditorModule
	virtual void CustomizeAttributes(const TSharedRef<IPropertyHandle>& InAttributesHandle, IDetailLayoutBuilder& InDetailBuilder) override;
	//~ End IAvaAttributeEditorModule
};
