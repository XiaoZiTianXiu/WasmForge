// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AvaTagLibrary.generated.h"

struct FAvaTag;
struct FAvaTagHandle;
struct FAvaTagHandleContainer;
struct FAvaTagSoftHandle;

UCLASS(MinimalAPI, DisplayName = "Motion Design Tag Library", meta=(ScriptName = "MotionDesignTagLibrary"))
class UAvaTagLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Motion Design|Tag", meta=(CompactNodeTitle = "->", BlueprintAutocast))
	static AVALANCHETAG_API TArray<FAvaTag> ResolveTagHandle(const FAvaTagHandle& InTagHandle);

	UFUNCTION(BlueprintPure, Category = "Motion Design|Tag", meta=(CompactNodeTitle = "->", BlueprintAutocast))
	static AVALANCHETAG_API TArray<FAvaTag> ResolveTagHandles(const FAvaTagHandleContainer& InTagHandleContainer);

	UFUNCTION(BlueprintPure, Category = "Motion Design|Tag", meta=(CompactNodeTitle = "->", BlueprintAutocast))
	static AVALANCHETAG_API FAvaTagHandle ResolveTagSoftHandle(const FAvaTagSoftHandle& InTagSoftHandle);
};
