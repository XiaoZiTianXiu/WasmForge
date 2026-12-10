// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SmartObjectTestTypes.h"
#include "SmartObjectDefinitionReference.h"

//----------------------------------------------------------------------//
// USmartObjectTestSubsystem
//----------------------------------------------------------------------//

#include UE_INLINE_GENERATED_CPP_BY_NAME(SmartObjectTestTypes)
USmartObjectTestSubsystem::USmartObjectTestSubsystem(const FObjectInitializer& ObjectInitializer)
{
	// for testing we want to directly control the moment and parameters of InitializeRuntime call
	bAutoInitializeEditorInstances = false;
}

void USmartObjectTestSubsystem::RebuildAndInitializeForTesting()
{
	UWorld& World = GetWorldRef();
	// note that the following call won't result in InitializeRuntime call, even in the editor - due to bAutoInitializeEditorInstances
	OnWorldComponentsUpdated(World);

	InitializeRuntime();
}

//----------------------------------------------------------------------//
// ASmartObjectTestCollection
//----------------------------------------------------------------------//
bool ASmartObjectTestCollection::RegisterWithSubsystem(const FString & Context)
{
	return false;
}

bool ASmartObjectTestCollection::UnregisterWithSubsystem(const FString& Context)
{
	return false;
}
