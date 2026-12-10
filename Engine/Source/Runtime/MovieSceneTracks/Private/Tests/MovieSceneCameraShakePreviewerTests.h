// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Camera/CameraShakeBase.h"
#include "UObject/UObjectGlobals.h"

#include "MovieSceneCameraShakePreviewerTests.generated.h"

/**
 * A pattern that never ends, like the shipped patterns whose duration is Infinite. The previewer only
 * drops a shake once IsFinished() returns true, so this is what makes a leaked preview instance
 * observable rather than something that tidies itself up on the next view update.
 */
UCLASS(MinimalAPI)
class UTestEndlessCameraShakePattern : public UCameraShakePattern
{
public:

	GENERATED_BODY()

private:

	virtual void GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const override
	{
		OutInfo.Duration = FCameraShakeDuration::Infinite();
	}

	virtual bool IsFinishedImpl() const override
	{
		return false;
	}
};

/** A concrete shake for the previewer to instantiate, rooted on the endless pattern above. */
UCLASS(MinimalAPI)
class UTestEndlessCameraShake : public UCameraShakeBase
{
public:

	GENERATED_BODY()

	UTestEndlessCameraShake(const FObjectInitializer& ObjectInitializer)
		: Super(ObjectInitializer)
	{
		SetRootShakePattern(ObjectInitializer.CreateDefaultSubobject<UTestEndlessCameraShakePattern>(this, TEXT("RootShakePattern")));
	}
};
