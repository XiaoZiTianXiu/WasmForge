// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutoRTFM/Defines.h"
#include "CoreMinimal.h"
#include "Features/IModularFeatures.h"

class IPlugin;

#ifndef MODULARTESTFRAMEWORK_API
#define MODULARTESTFRAMEWORK_API
#endif

// Extension point for content prep at a plugin's mount/unmount boundary; register via IModularFeatures in StartupModule.
// A preparer may be asked to prepare or release the same plugin more than once, from different call sites, and must tolerate that.
class AUTORTFM_OVERRIDE_MAY_DISABLE IModularTestContentPreparer : public IModularFeature
{
public:
	static MODULARTESTFRAMEWORK_API const FName FeatureName;

	virtual ~IModularTestContentPreparer() = default;

	// Return false to block the companion (OutError explains why); a later provider does not run. May be called more than once for the same Plugin.
	virtual bool PrepareTestCompanion(const IPlugin& Plugin, FString& OutError) = 0;

	// May run for a Plugin this preparer never prepared, or more than once for the same Plugin.
	virtual void ReleaseTestCompanion(const IPlugin& Plugin) = 0;
};
