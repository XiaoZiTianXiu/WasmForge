// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Interface.h"

#include "IDisplayClusterComponent.generated.h"


UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UDisplayClusterComponent : public UInterface
{
	GENERATED_BODY()
};


class IDisplayClusterComponent
{
	GENERATED_BODY()

#if WITH_EDITOR
public:
	/** Changes scale of visualization data (custom viz components, gizmo, etc.) */
	virtual void SetVisualizationScale(float Scale)
	{ }

	/** Activates or deactivates component visualization */
	virtual void SetVisualizationEnabled(bool bEnabled)
	{ }
#endif
};
