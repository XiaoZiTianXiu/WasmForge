// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Views/Details/DisplayClusterConfiguratorBaseDetailCustomization.h"

class FDisplayClusterConfiguratorClusterDetailsCustomization final : public FDisplayClusterConfiguratorBaseDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShared<FDisplayClusterConfiguratorClusterDetailsCustomization>();
	}

	virtual void CustomizeDetails(IDetailLayoutBuilder& InLayoutBuilder) override;
};
