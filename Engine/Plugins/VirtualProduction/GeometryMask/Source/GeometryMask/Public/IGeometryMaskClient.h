// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "IGeometryMaskClient.generated.h"

class UGeometryMaskCanvas;

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UGeometryMaskClient : public UInterface
{
	GENERATED_BODY()
};

/** Interface for objects using canvases */
class IGeometryMaskClient
{
	GENERATED_BODY()

public:
	/** Iterates each canvas that the client uses */
	virtual bool ForEachUsedCanvasName(TFunctionRef<bool(FName)> InFunc) const = 0;
};
