// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Toolkits/BaseToolkit.h"

class UAvaEdMode;

class FAvaEdModeToolkit : public FModeToolkit
{
public:
	FAvaEdModeToolkit(UAvaEdMode* InEdMode);

	//~ Begin IToolkit
	virtual FName GetToolkitFName() const override;
	virtual FText GetBaseToolkitName() const override;
	//~ End IToolkit

	//~ Begin FModeToolkit
	virtual void RequestModeUITabs() override {}
	virtual void InvokeUI() override {}
	virtual void ExtendSecondaryModeToolbar(UToolMenu* InToolbarMenu);
	//~ End FModeToolkit

private:
	TWeakObjectPtr<UAvaEdMode> EdModeWeak;
};
