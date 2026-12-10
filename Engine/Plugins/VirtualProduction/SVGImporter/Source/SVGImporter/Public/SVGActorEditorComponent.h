// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/SceneComponent.h"
#include "SVGActorEditorComponent.generated.h"

class ASVGActor;

UCLASS(MinimalAPI)
class USVGActorEditorComponent : public USceneComponent
{
	GENERATED_BODY()
#if WITH_EDITOR
public:
	SVGIMPORTER_API ASVGActor* GetSVGActor() const;
#endif
};
