// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "CoreFwd.h"

class AActor;

/**
 * Pushes a new context initialized from the provided actor.
 */
class FScopedActorEditorContextFromActor
{
public:
	ENGINE_API FScopedActorEditorContextFromActor(AActor* InActor);
	ENGINE_API ~FScopedActorEditorContextFromActor();
};

#endif
