// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"

struct FPropertyAndParent;

/** Customization that re-uses the module-registered Customization for UStateTreeState, and tweaks a few settings for it */
class FAvaStateTreeStateCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	static bool IsPropertyVisible(const FPropertyAndParent& InPropertyAndParent);

protected:
	//~ Begin IDetailCustomization
	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;
	//~ End IDetailCustomization

private:
	TSharedPtr<IDetailCustomization> GetDefaultCustomization() const;
};
