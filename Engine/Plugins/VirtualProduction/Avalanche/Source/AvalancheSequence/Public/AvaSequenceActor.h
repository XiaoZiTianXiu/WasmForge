// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LevelSequenceActor.h"
#include "AvaSequenceActor.generated.h"

class UAvaSequence;
class UAvaSequencePlayer;

UCLASS(MinimalAPI)
class AAvaSequenceActor : public ALevelSequenceActor
{
	GENERATED_BODY()

public:
	AAvaSequenceActor(const FObjectInitializer& InObjectInitializer);

	AVALANCHESEQUENCE_API void Initialize(UAvaSequence* InSequence);

protected:
	//~ Begin AActor
	virtual void PostInitializeComponents() override;
	//~ End AActor

private:
	void InitSequencePlayer(UAvaSequence* InSequence);
};
