// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

enum class EGLTFTaskPriority : uint8
{
	Animation,
	Mesh,
	Material,
	Texture,
	MAX
};

class FGLTFDelayedTask
{
public:

	const EGLTFTaskPriority Priority;

	FGLTFDelayedTask(EGLTFTaskPriority Priority)
		: Priority(Priority)
	{
	}

	virtual ~FGLTFDelayedTask() = default;

	virtual FString GetName() = 0;

	virtual void Process() = 0;
};
