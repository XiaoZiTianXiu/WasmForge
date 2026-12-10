// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyGenerationUtilities.h"
#include "SDetailsViewBase.h"

/** Property generation utilities for widgets derived from SDetailsViewBase. */
class FDetailsViewPropertyGenerationUtilities : public IPropertyGenerationUtilities
{
public:
	FDetailsViewPropertyGenerationUtilities(SDetailsViewBase& InDetailsView);
	/** IPropertyGenerationUtilities interface */
	virtual const FCustomPropertyTypeLayoutMap& GetInstancedPropertyTypeLayoutMap() const override;
	virtual void RebuildTreeNodes() override;

private:
	TWeakPtr<SDetailsViewBase> DetailsViewPtr;
};