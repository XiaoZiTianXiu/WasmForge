// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Features/IModularFeature.h"

#define PROJECT_BUILD_MUTATOR_FEATURE "ProjectBuildMutatorFeature"

class IProjectBuildMutatorFeature : public IModularFeature
{
public:
	virtual bool RequiresProjectBuild(const FName& InPlatformInfoName, FText& OutReason) const = 0;
};
