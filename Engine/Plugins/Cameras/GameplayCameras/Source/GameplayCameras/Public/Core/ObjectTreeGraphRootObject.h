// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"

#include "ObjectTreeGraphRootObject.generated.h"

UINTERFACE(MinimalAPI)
class UObjectTreeGraphRootObject : public UInterface
{
	GENERATED_BODY()
};

class IObjectTreeGraphRootObject
{
	GENERATED_BODY()

public:

#if WITH_EDITOR

	virtual void GetConnectableObjects(FName InGraphName, TSet<UObject*>& OutObjects) const {}
	virtual void AddConnectableObject(FName InGraphName, UObject* InObject) {}
	virtual void RemoveConnectableObject(FName InGraphName, UObject* InObject) {}

#endif  // WITH_EDITOR

};

