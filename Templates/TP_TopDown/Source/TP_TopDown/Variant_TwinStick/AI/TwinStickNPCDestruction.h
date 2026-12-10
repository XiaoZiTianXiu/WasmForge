// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TwinStickNPCDestruction.generated.h"

/**
 *  A NPC destruction proxy for a Twin Stick Shooter game
 *  Replaces the NPC when it is destroyed,
 *  allowing it to play effects without affecting gameplay 
 */
UCLASS(abstract)
class ATwinStickNPCDestruction : public AActor
{
	GENERATED_BODY()
	
public:

	/** Constructor */
	ATwinStickNPCDestruction();

};
