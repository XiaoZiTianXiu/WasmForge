// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointerFwd.h"

class AUsdStageActor;
class UWorld;
class ISequencer;

class IUsdStageModule : public IModuleInterface
{
public:
	virtual AUsdStageActor& GetUsdStageActor(UWorld* World) = 0;
	virtual AUsdStageActor* FindUsdStageActor(UWorld* World) = 0;

#if WITH_EDITOR
	virtual const TArray<TWeakPtr<ISequencer>>& GetExistingSequencers() const = 0;
#endif	  // WITH_EDITOR
};
