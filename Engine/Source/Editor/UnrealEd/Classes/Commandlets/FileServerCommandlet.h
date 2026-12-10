// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	FileServerCommandlet.h: Declares the UFileServerCommandlet class.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Misc/Guid.h"
#include "Commandlets/Commandlet.h"
#include "FileServerCommandlet.generated.h"

/**
 * Implements a file server commandlet.
 */
UCLASS()
class UFileServerCommandlet
	: public UCommandlet
{
	GENERATED_UCLASS_BODY()


public:

	//~ Begin UCommandlet Interface

	virtual int32 Main( const FString& Params ) override;
	
	//~ End UCommandlet Interface


private:

	// Holds the instance identifier.
	FGuid InstanceId;
};
