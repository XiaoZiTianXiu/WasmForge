// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "UObject/ObjectPtr.h"

#include "ToolsetRegistry/ToolsetRegistry.h"

#include "ToolsetRegistrySubsystem.generated.h"

#define UE_API TOOLSETREGISTRYEDITOR_API

class FSubsystemCollectionBase;

UCLASS(BlueprintType, MinimalAPI)
class UToolsetRegistrySubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	// Get the toolset registry subsystem.  Optionally log a warning if passed a non-empty string
	// (the warning message will start with the passed-in string).
	UE_API static TValueOrError<TObjectPtr<UToolsetRegistrySubsystem>, FString> Get(
		const FString& WarningMessage = FString());

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// The set of registered toolset handlers. Forwards each call to FToolsetRegistry::Get()
	// Here for backwards compatible reasons. New code should just use the singleton directly
	UE::ToolsetRegistry::FToolsetRegistrySingletonHandle ToolsetRegistry;
};

#undef UE_API
