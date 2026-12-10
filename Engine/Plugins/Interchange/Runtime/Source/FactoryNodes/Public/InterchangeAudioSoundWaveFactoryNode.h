// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Nodes/InterchangeFactoryBaseNode.h"
#include "Sound/SoundWave.h"

#include "InterchangeAudioSoundWaveFactoryNode.generated.h"

UCLASS(MinimalAPI, BlueprintType)
class UInterchangeAudioSoundWaveFactoryNode : public UInterchangeFactoryBaseNode
{
	GENERATED_BODY()

public:
	virtual FString GetTypeName() const override
	{
		return TEXT("SoundWaveFactoryNode");
	}

	virtual UClass* GetObjectClass() const override
	{
		return USoundWave::StaticClass();
	}
};
