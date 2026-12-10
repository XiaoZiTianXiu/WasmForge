// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class SWidget;


class IDisplayClusterConfiguratorView
	: public TSharedFromThis<IDisplayClusterConfiguratorView>
{
public:
	virtual ~IDisplayClusterConfiguratorView() = default;

public:
	virtual TSharedRef<SWidget> CreateWidget() = 0;
	virtual TSharedRef<SWidget> GetWidget() = 0;
	
	virtual void SetEnabled(bool bInEnabled) {};
	virtual bool GetIsEnabled() const { return false; };
};
