// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "SubversionSourceControlSettings.h"
#include "SubversionSourceControlProvider.h"

class FSubversionSourceControlModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** Access the Subversion source control settings */
	FSubversionSourceControlSettings& AccessSettings();

	/** Save the Subversion source control settings */
	void SaveSettings();

	/** Access the one and only Subversion provider */
	FSubversionSourceControlProvider& GetProvider()
	{
		return SubversionSourceControlProvider;
	}

private:
	/** The one and only Subversion source control provider */
	FSubversionSourceControlProvider SubversionSourceControlProvider;

	/** The settings for Subversion source control */
	FSubversionSourceControlSettings SubversionSourceControlSettings;
};
