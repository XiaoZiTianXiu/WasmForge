// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Actors/VPViewportTickableActorBase.h"
#include "VPEditorTickableActorBase.generated.h"

/** Actor that tick in the Editor viewport with the event EditorTick. */
UCLASS(Abstract)
class VPUTILITIESEDITOR_API AVPEditorTickableActorBase : public AVPViewportTickableActorBase
{
	GENERATED_BODY()
};
