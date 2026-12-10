// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "ToolsetRegistry/ToolsetPermissionProvider.h"

#include "FileSystemToolsetTestPermissionProvider.generated.h"

// Settable test double for IToolsetPermissionProvider. Defaults to inert. Each test module that
// needs one has its own copy under a distinct class name, since reflected type names are global.
//
// Not inside #if WITH_DEV_AUTOMATION_TESTS: UHT does not evaluate that condition, so the reflected
// type would still be generated and then fail to compile where the define is off.
UCLASS(Hidden)
class UFileSystemToolsetTestPermissionProvider : public UObject, public IToolsetPermissionProvider
{
	GENERATED_BODY()

public:
	TArray<FString> Roles;
	bool bRestricted = false;

	//~ Begin IToolsetPermissionProvider
	virtual TArray<FString> GetGrantedRoles() const override { return Roles; }
	virtual bool IsRestricted() const override { return bRestricted; }
	//~ End IToolsetPermissionProvider
};
