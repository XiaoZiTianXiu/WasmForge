// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "UObject/Interface.h"

#include "IMrcFocalDriver.generated.h"


UINTERFACE(Category="MixedRealityCapture", Blueprintable, meta=(DisplayName = "Focal Driver"))
class MIXEDREALITYCAPTUREFRAMEWORK_API UMrcFocalDriver : public UInterface
{
public:
	GENERATED_BODY()
};

/** Interface that should be implemented to provide focal information such as field of view. */
class MIXEDREALITYCAPTUREFRAMEWORK_API IMrcFocalDriver
{
public:
	GENERATED_BODY()

public:
	
	/** Get the horizontal field of view of this provider. */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "MixedRealityCapture", DisplayName = "GetHorizontalFieldOfView", meta = (CallInEditor = "true"))
	float GetHorizontalFieldOfView() const;
};
