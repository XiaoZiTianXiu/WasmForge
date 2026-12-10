// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "ClassTemplateEditorSubsystem.h"
#include "SoundModulationGenerator.h"

#include "AudioModulationClassTemplates.generated.h"


UCLASS(MinimalAPI, Abstract)
class USoundModulationClassTemplate : public UPluginClassTemplate
{
	GENERATED_UCLASS_BODY()
};

UCLASS(MinimalAPI)
class USoundModulationGeneratorClassTemplate : public USoundModulationClassTemplate
{
	GENERATED_UCLASS_BODY()
};
