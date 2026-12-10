// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISourceControlProvider.h"
#include "AssetRegistry/AssetData.h"

class FMetaHumanBatchMenuExtensions
{
public:
	FMetaHumanBatchMenuExtensions();
	~FMetaHumanBatchMenuExtensions();

	void RegisterMenuExtensions();
	void UnregisterMenuExtensions();

private:
	void AddMenuExtensions();
	void AddSoundWaveMenuExtensions();
	void AddPerformanceMenuExtensions();
};
