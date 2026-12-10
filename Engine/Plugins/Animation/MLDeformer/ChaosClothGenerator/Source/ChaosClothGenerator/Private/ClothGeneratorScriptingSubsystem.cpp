// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClothGeneratorScriptingSubsystem.h"

#include "ChaosClothGenerator.h"
#include "ClothGeneratorProperties.h"
#include "Dom/JsonObject.h"
#include "Misc/Guid.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ClothGeneratorScriptingSubsystem)

namespace
{
	FString SerializeClothResult(const TSharedRef<FJsonObject>& Result)
	{
		FString Json;
		FJsonSerializer::Serialize(Result, TJsonWriterFactory<>::Create(&Json));
		return Json;
	}
}

void UClothGeneratorScriptingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	DefaultSettings = NewObject<UClothGeneratorProperties>(this);
	Generator = MakeUnique<UE::Chaos::ClothGenerator::FChaosClothGenerator>();
}

void UClothGeneratorScriptingSubsystem::Deinitialize()
{
	Generator.Reset();
	DefaultSettings = nullptr;
	Super::Deinitialize();
}

UClothGeneratorProperties* UClothGeneratorScriptingSubsystem::GetSettings()
{
	return DefaultSettings;
}

FString UClothGeneratorScriptingSubsystem::ValidateGeneration(UClothGeneratorProperties* Settings)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	const FString Error = Generator ? Generator->ValidateSettings(Settings) : TEXT("The generator is unavailable.");
	Result->SetBoolField(TEXT("ready"), Error.IsEmpty());
	Result->SetStringField(TEXT("error"), Error);
	return SerializeClothResult(Result);
}

FString UClothGeneratorScriptingSubsystem::StartGeneration(UClothGeneratorProperties* Settings, bool bSaveOutput)
{
	if (!Generator || !Generator->BeginGeneration(Settings, bSaveOutput))
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetBoolField(TEXT("started"), false);
		Result->SetStringField(TEXT("error"), Generator ? TEXT("Generation is busy or inputs are invalid. ValidateGeneration provides input diagnostics.") : TEXT("The generator is unavailable."));
		return SerializeClothResult(Result);
	}
	ActiveJobId = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
	return GetJobStatus(ActiveJobId);
}

FString UClothGeneratorScriptingSubsystem::GetJobStatus(const FString& JobId)
{
	TSharedPtr<FJsonObject> Result;
	if (!Generator || JobId.IsEmpty() || JobId != ActiveJobId ||
		!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Generator->GetStatusJson()), Result) || !Result)
	{
		Result = MakeShared<FJsonObject>();
		Result->SetStringField(TEXT("state"), TEXT("NotFound"));
	}
	Result->SetStringField(TEXT("job_id"), JobId);
	return SerializeClothResult(Result.ToSharedRef());
}

bool UClothGeneratorScriptingSubsystem::CancelGeneration(const FString& JobId)
{
	if (!Generator || JobId.IsEmpty() || JobId != ActiveJobId)
	{
		return false;
	}
	Generator->CancelGeneration();
	return true;
}
