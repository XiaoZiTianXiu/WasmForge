// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class AActor;

namespace UE::DisplayClusterLightCardEditorUtils
{
	/** Check if the given actor is of a type that should be managed by the light card editor */
	bool IsManagedActor(const AActor* InActor);
	
	/** Check if the given actor is of a type that is selectable in the light card editor */
	bool IsProxySelectable(const AActor* InActor);

	/** Discover all classes implementing or inheriting the stage actor interface */
	TSet<UClass*> GetAllStageActorClasses();
}