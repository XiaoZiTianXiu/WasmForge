// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDisplayClusterColorGrading.h"

class FDisplayClusterColorGradingDrawerSingleton;

/**
 * Display Cluster Color Grading module
 */
class FDisplayClusterColorGradingModule : public IDisplayClusterColorGrading
{
public:
	//~ IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface interface

	//~ IDisplayClusterColorGrading interface
	virtual IDisplayClusterColorGradingDrawerSingleton& GetColorGradingDrawerSingleton() const override;
	//~ End IDisplayClusterColorGrading interface

private:
	/** The color grading drawer singleton, which manages the color grading drawer widget */
	TUniquePtr<FDisplayClusterColorGradingDrawerSingleton> ColorGradingDrawerSingleton;
};
