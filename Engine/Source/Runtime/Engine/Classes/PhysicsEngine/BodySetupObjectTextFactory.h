// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "Factories.h"
#include "PhysicsEngine/BodySetup.h"

class FBodySetupObjectTextFactory : public FCustomizableTextObjectFactory
{
public:
	FBodySetupObjectTextFactory() : FCustomizableTextObjectFactory(GWarn) { }
	ENGINE_API virtual bool CanCreateClass(UClass* InObjectClass, bool& bOmitSubObjs) const override;
	ENGINE_API virtual void ProcessConstructedObject(UObject* NewObject) override;

public:
	TArray<UBodySetup*> NewBodySetups;
};

#endif // WITH_EDITOR
