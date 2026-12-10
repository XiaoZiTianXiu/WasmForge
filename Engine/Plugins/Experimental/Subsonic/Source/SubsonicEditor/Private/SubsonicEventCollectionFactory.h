// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "UObject/Object.h"

#include "SubsonicEventCollectionObjects.h"

#include "SubsonicEventCollectionFactory.generated.h"


namespace UE::Subsonic::Editor
{
	UCLASS()
		class USubsonicEventCollectionFactory : public UFactory
	{
		GENERATED_UCLASS_BODY()

		//~ Begin UFactory Interface
		virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InFeedbackContext) override;
		//~ Begin UFactory Interface
	};
} // namespace UE::Subsonic::Editor
