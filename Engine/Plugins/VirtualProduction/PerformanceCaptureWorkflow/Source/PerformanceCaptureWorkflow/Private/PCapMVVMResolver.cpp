// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "PCapMVVMResolver.h"
#include "Engine/Engine.h" //Is this allowed?
#include "PCapSubsystem.h"
#include "PCapSettings.h"
#include "Types/MVVMViewModelCollection.h"

#if WITH_EDITOR

UObject* UPCapMVVMResolver::CreateInstance(const UClass* ExpectedType, const UUserWidget* UserWidget, const UMVVMView* View) const
{
	const UPerformanceCaptureSettings* Settings = UPerformanceCaptureSettings::GetPerformanceCaptureSettings();
	const UPerformanceCaptureSubsystem* Subsystem =  GEngine->GetEngineSubsystem<UPerformanceCaptureSubsystem>();
	const UMVVMViewModelCollectionObject* Collection = Subsystem->GetViewModelCollection();

	//Check the viewmodel class is valid and force load it if it's not already there.
	if(UClass* ViewModelClass = Settings->ViewModelClass.LoadSynchronous())
	{
		FMVVMViewModelContext Context;
		Context.ContextClass = ViewModelClass;
		Context.ContextName = "PerformanceCaptureWorkflow";
		
		return Collection->FindViewModelInstance(Context);
	}
	return Super::CreateInstance(ExpectedType, UserWidget, View);
}
#endif