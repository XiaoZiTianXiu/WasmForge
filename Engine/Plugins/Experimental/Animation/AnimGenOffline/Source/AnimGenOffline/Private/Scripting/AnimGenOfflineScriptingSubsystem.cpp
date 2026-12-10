// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineScriptingSubsystem.h"

#include "Editor.h"
#include "Subsystems/SubsystemCollection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineScriptingSubsystem)

void UAnimGenOfflineScriptingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	bIsDeinitialized = false;
	ToolsetRegistration = MakeUnique<UE::Toolset::FToolsetRegistration>(StaticClass());
}

void UAnimGenOfflineScriptingSubsystem::Deinitialize()
{
	ShutdownGenerationTracker();
	bIsDeinitialized = true;
	ToolsetRegistration.Reset();
	Super::Deinitialize();
}

UObject* UAnimGenOfflineScriptingSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UAnimGenOfflineScriptingSubsystem>() : nullptr;
}
