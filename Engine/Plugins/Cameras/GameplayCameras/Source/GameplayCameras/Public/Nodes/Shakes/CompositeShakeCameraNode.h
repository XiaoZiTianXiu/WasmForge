// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Core/ShakeCameraNode.h"
#include "UObject/ObjectPtr.h"

#include "CompositeShakeCameraNode.generated.h"

UCLASS()
class UCompositeShakeCameraNode : public UShakeCameraNode
{
	GENERATED_BODY()

protected:

	// UCameraNode interface.
	virtual FCameraNodeEvaluatorPtr OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const;

public:

	/** The shakes to run simultaneously, in order. */
	UPROPERTY()
	TArray<TObjectPtr<UShakeCameraNode>> Shakes;
};

