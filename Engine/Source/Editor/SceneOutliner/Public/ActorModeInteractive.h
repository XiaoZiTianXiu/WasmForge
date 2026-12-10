// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ActorMode.h"

class FActorModeInteractive : public FActorMode
{
public:
	SCENEOUTLINER_API FActorModeInteractive(const FActorModeParams& Params);
	SCENEOUTLINER_API virtual ~FActorModeInteractive();

	virtual bool IsInteractive() const override { return true; }
protected:
	/* Events */

	void OnMapChange(uint32 MapFlags);
	void OnNewCurrentLevel();

	SCENEOUTLINER_API virtual void OnActorLabelChanged(AActor* ChangedActor);
	
	void OnLevelSelectionChanged(UObject* Obj);
	void OnObjectsReplaced(const TMap<UObject*, UObject*>& ReplacementMap);
	void OnLevelActorRequestsRename(const AActor* Actor);
	void OnPostLoadMapWithWorld(UWorld* World);
};
