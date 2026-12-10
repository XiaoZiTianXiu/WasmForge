// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 * Base class of any editor-only camera actors. Should be used when creating editor-only capture tools, etc.
 */

#pragma once

#include "Camera/CameraActor.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "EditorUtilityCamera.generated.h"

class UObject;


UCLASS(MinimalAPI, Abstract, Blueprintable, meta = (ShowWorldContextPin))
class AEditorUtilityCamera : public ACameraActor
{
	GENERATED_UCLASS_BODY()


};
