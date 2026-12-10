// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "ToolsetCore/ToolsetPermissionProvider.h"
#include "UObject/Object.h"

#include "ControlRigEditorSequencerTestPermissionProvider.generated.h"

// Settable IToolsetPermissionProvider test double for ControlRigEditor Sequencer scripting tests.
UCLASS(Hidden, Transient, HideDropdown, NotBlueprintType, NotBlueprintable)
class UControlRigEditorSequencerTestPermissionProvider : public UObject, public IToolsetPermissionProvider
{
	GENERATED_BODY()

public:
	bool bRestricted = false;

	//~ Begin IToolsetPermissionProvider
	virtual TArray<FString> GetGrantedRoles() const override { return {}; }
	virtual bool IsRestricted() const override { return bRestricted; }
	//~ End IToolsetPermissionProvider
};
