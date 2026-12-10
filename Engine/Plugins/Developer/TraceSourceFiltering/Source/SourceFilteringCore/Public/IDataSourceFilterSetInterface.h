// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "IDataSourceFilterSetInterface.generated.h"

enum class EFilterSetMode : uint8;

UINTERFACE(MinimalAPI, Blueprintable)
class UDataSourceFilterSetInterface : public UInterface
{
	GENERATED_BODY()
};

/** Interface used for implementing Engine and UnrealInsights versions respectively UDataSourceFilterSet and UTraceDataSourceFilterSet */
class IDataSourceFilterSetInterface
{
	GENERATED_BODY()

public:
	/** Return the current Filter Set operation mode */
	virtual EFilterSetMode GetFilterSetMode() const = 0;
};
