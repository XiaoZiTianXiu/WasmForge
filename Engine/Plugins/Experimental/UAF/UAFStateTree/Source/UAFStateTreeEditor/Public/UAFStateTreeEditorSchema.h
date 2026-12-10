// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StateTreeEditorSchema.h"

#include "UAFStateTreeEditorSchema.generated.h"

UCLASS(MinimalAPI)
class UUAFStateTreeEditorSchema : public UStateTreeEditorSchema
{
	GENERATED_BODY()

	virtual EStateTreeTransitionEditingRules GetTransitionEditingRules(TNotNull<UStateTreeEditorData*> StateTree) const override
	{
		return EStateTreeTransitionEditingRules::AllowReactivation;
	}
};
