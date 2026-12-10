// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreMinimal.h"
#include "Field/FieldSystem.h"
#include "Field/FieldSystemCoreAlgo.h"
#include "Field/FieldSystemNodes.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "FieldSystemAsset.generated.h"

class FArchive;


UCLASS(MinimalAPI)
class UFieldSystem : public UObject
{
	GENERATED_BODY()

public:

	UFieldSystem() : UObject() {}
	virtual ~UFieldSystem() = default;

	void Reset() { Commands.Empty(); }

	FIELDSYSTEMENGINE_API void Serialize(FArchive& Ar);

	TArray< FFieldSystemCommand > Commands;

};
