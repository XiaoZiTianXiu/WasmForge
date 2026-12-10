// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"

#include "BlueprintDslTestBlueprint.generated.h"

// Reflected test types for the class allowlist and graph filter specs.
//
// Not inside #if WITH_DEV_AUTOMATION_TESTS: UHT does not evaluate that condition, so the reflected
// types would still be generated and then fail to compile where the define is off.

// A Blueprint subclass the Blueprint Graph DSL does not list.
UCLASS(Hidden)
class UBlueprintDslUnlistedTestBlueprint : public UBlueprint
{
	GENERATED_BODY()
};

/** A schema derived from K2 but not K2 itself, as anim graphs use. The Kismet compiler requires a K2
 *  schema on every function graph, so a non-K2 base would crash the compile. */
UCLASS(Hidden)
class UBlueprintDslNonScriptTestSchema : public UEdGraphSchema_K2
{
	GENERATED_BODY()
};
