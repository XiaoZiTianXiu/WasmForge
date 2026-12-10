// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "IMeshMergeUtilities.h"

class IMeshMergeModule : public IModuleInterface
{
public:
	virtual const IMeshMergeUtilities& GetUtilities() const = 0;
	virtual IMeshMergeUtilities& GetUtilities() = 0;
};
