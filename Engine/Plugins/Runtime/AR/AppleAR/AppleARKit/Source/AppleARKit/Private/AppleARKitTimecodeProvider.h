// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/TimecodeProvider.h"
#include "AppleARKitTimecodeProvider.generated.h"

/**
 * This class is an implementation of the ITimecodeProvider and is used to abstract
 * out the calculation of the frame & time for an update
 */
UCLASS()
class UAppleARKitTimecodeProvider :
	public UTimecodeProvider
{
	GENERATED_BODY()

public:
	UAppleARKitTimecodeProvider();

	// ~UTimecodeProvider
	virtual FQualifiedFrameTime GetQualifiedFrameTime() const override;
	virtual ETimecodeProviderSynchronizationState GetSynchronizationState() const override;
	virtual bool Initialize(class UEngine* InEngine) override;
	virtual void Shutdown(class UEngine* InEngine) override;
	// ~UTimecodeProvider

private:
	/** The frame rate of updates is 60 hz */
	FFrameRate FrameRate;
};

