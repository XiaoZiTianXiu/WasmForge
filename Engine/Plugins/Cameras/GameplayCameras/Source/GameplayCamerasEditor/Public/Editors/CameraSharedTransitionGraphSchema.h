// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editors/CameraRigTransitionGraphSchemaBase.h"

#include "CameraSharedTransitionGraphSchema.generated.h"

/**
 * Schema class for a camera asset's shared transition graph.
 */
UCLASS()
class UCameraSharedTransitionGraphSchema : public UCameraRigTransitionGraphSchemaBase
{
	GENERATED_BODY()

protected:

	// UCameraRigTransitionGraphSchemaBase interface.
	virtual void OnBuildGraphConfig(FObjectTreeGraphConfig& InOutGraphConfig) const override;
};

