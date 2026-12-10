// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Templates/SubclassOf.h"
#include "Templates/Casts.h"
#include "UObject/Interface.h"
#include "Interface_ActorSubobject.generated.h"

class UAssetUserData;

/** Interface for actor subobjects. WARNING: Experimental. This interface may change or be removed without notice. **/
UINTERFACE(MinimalApi, Experimental, meta=(CannotImplementInterfaceInBlueprint))
class UInterface_ActorSubobject : public UInterface
{
	GENERATED_UINTERFACE_BODY()
};

class IInterface_ActorSubobject
{
	GENERATED_IINTERFACE_BODY()

	virtual void OnCreatedFromReplication() {}
	virtual void OnDestroyedFromReplication() {}

};

