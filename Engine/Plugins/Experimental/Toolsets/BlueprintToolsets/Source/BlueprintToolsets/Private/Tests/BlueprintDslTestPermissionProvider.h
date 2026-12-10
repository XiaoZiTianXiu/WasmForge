// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolsetRegistry/ToolsetPermissionProvider.h"
#include "UObject/Object.h"

#include "BlueprintDslTestPermissionProvider.generated.h"

// Settable permission provider for the toolset visibility specs.
//
// Not inside #if WITH_DEV_AUTOMATION_TESTS: UHT does not evaluate that condition, so the reflected
// type would still be generated and then fail to compile where the define is off.
UCLASS(Hidden)
class UBlueprintDslTestPermissionProvider : public UObject, public IToolsetPermissionProvider
{
	GENERATED_BODY()

public:
	bool bRestricted = false;

	//~ Begin IToolsetPermissionProvider
	virtual TArray<FString> GetGrantedRoles() const override { return {}; }
	virtual bool IsRestricted() const override { return bRestricted; }
	//~ End IToolsetPermissionProvider
};
