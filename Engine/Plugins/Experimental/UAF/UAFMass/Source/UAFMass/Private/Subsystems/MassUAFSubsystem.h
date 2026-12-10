// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Mass/EntityHandle.h"
#include "MassEntityTypes.h"
#include "MassSubsystemBase.h"
#include "MassUAFSubsystem.generated.h"

/** @TODO: Dummy subsystem used as UObject owner of Mass - owned UAF systems.
 * Remove this when we have proper ownership of UAF system + per-entity rewind debugger support. 
 */
UCLASS(MinimalAPI)
class UMassUAFSubsystem : public UMassSubsystemBase
{
	GENERATED_BODY()	
};

template<>
struct TMassExternalSubsystemTraits<UMassUAFSubsystem> final
{
	enum
	{
		GameThreadOnly = false,
		ThreadSafeWrite = true
	};
};
