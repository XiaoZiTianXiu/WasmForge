// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyAccessBlueprintBinding.h"
#include "Templates/SharedPointer.h"

class FExtender;

class FPropertyAccessAnimBlueprintBinding : public IPropertyAccessBlueprintBinding
{
public:
	// IPropertyAccessBlueprintBinding interface
	virtual bool CanBindToContext(const FContext& InContext) const override;
	virtual TSharedPtr<FExtender> MakeBindingMenuExtender(const FContext& InContext, const FBindingMenuArgs& InArgs) const override;
};
