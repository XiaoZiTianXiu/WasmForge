// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Templates/UniquePtr.h"
#include "UObject/ObjectPtr.h"
#include "ClothGeneratorScriptingSubsystem.generated.h"

class UClothGeneratorProperties;
namespace UE::Chaos::ClothGenerator
{
	class FChaosClothGenerator;
}

/** Script access to the native cloth generator, with one isolated job at a time. */
UCLASS()
class CHAOSCLOTHGENERATOR_API UClothGeneratorScriptingSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Edit these reusable settings before starting a job. Running jobs retain a separate snapshot. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Cloth Generator")
	UClothGeneratorProperties* GetSettings();

	/** Returns readiness and input diagnostics without changing assets. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Cloth Generator")
	FString ValidateGeneration(UClothGeneratorProperties* Settings);

	/** Schedules native simulation on editor ticks. The selected output cache is replaced on success. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "Cloth Generator")
	FString StartGeneration(UClothGeneratorProperties* Settings, bool bSaveOutput = false);

	/** Read state, effective settings and source frame mapping for the latest job. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Cloth Generator")
	FString GetJobStatus(const FString& JobId);

	/** Requests cancellation without replacing the destination with partial output. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Cloth Generator")
	bool CancelGeneration(const FString& JobId);

private:
	UPROPERTY(Transient)
	TObjectPtr<UClothGeneratorProperties> DefaultSettings;

	TUniquePtr<UE::Chaos::ClothGenerator::FChaosClothGenerator> Generator;
	FString ActiveJobId;
};
