// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SubsonicEventCollectionFactory.h"

#include "SubsonicEventCollectionObjects.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SubsonicEventCollectionFactory)


namespace UE::Subsonic::Editor
{
	USubsonicEventCollectionFactory::USubsonicEventCollectionFactory(const FObjectInitializer& ObjectInitializer)
		: Super(ObjectInitializer)
	{
		bCreateNew = true;
		bEditorImport = false;
		bEditAfterNew = true;

		SupportedClass = USubsonicEventCollection::StaticClass();
	}

	UObject* USubsonicEventCollectionFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InFeedbackContext)
	{
		return NewObject<USubsonicEventCollection>(InParent, InClass, InName, InFlags);
	}
} // namespace UE::Subsonic::Editor
