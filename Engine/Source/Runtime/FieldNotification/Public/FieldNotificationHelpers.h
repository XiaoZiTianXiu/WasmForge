// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Class.h"

namespace UE::FieldNotification::Helpers
{
	[[nodiscard]] inline bool IsValidAsField(const UFunction* InFunction)
	{
		return InFunction != nullptr
			&& !InFunction->HasAnyFunctionFlags(FUNC_Net | FUNC_Event)
			&& InFunction->HasAllFunctionFlags(FUNC_BlueprintCallable | FUNC_Const)
			&& InFunction->NumParms == 1
			&& InFunction->GetReturnProperty() != nullptr;
	}

} //namespace
