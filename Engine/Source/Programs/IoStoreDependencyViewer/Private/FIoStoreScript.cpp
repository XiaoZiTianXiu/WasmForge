// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FIoStoreScript.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonReader.h"

bool FIoStoreScript::LoadFromFile(const FString& FilePath, FIoStoreScript& OutScript, FString& OutError)
{
	// Read the file
	FString JsonString;
	if (!FFileHelper::LoadFileToString(JsonString, *FilePath))
	{
		OutError = FString::Printf(TEXT("Failed to read script file: %s"), *FilePath);
		UE_LOGF(LogTemp, Error, "%ls", *OutError);
		return false;
	}

	// Parse JSON
	TSharedPtr<FJsonObject> RootObj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid())
	{
		OutError = TEXT("Failed to parse script JSON");
		UE_LOGF(LogTemp, Error, "%ls", *OutError);
		return false;
	}

	// Extract steps array
	const TArray<TSharedPtr<FJsonValue>>* StepsArray = nullptr;
	if (!RootObj->TryGetArrayField(TEXT("steps"), StepsArray) || !StepsArray)
	{
		OutError = TEXT("Script must contain 'steps' array");
		UE_LOGF(LogTemp, Error, "%ls", *OutError);
		return false;
	}

	OutScript.Steps.Empty();

	// Parse each step
	for (const TSharedPtr<FJsonValue>& StepValue : *StepsArray)
	{
		const TSharedPtr<FJsonObject>* StepObj = nullptr;
		if (!StepValue->TryGetObject(StepObj) || !StepObj)
		{
			OutError = TEXT("Invalid step object in script");
			UE_LOGF(LogTemp, Error, "%ls", *OutError);
			return false;
		}

		// Extract action
		FString ActionStr;
		if (!(*StepObj)->TryGetStringField(TEXT("action"), ActionStr) || ActionStr.IsEmpty())
		{
			OutError = TEXT("Step must have 'action' field");
			UE_LOGF(LogTemp, Error, "%ls", *OutError);
			return false;
		}

		// Parse action string to enum
		EIoStoreScriptAction Action;
		if (ActionStr == TEXT("LoadCloudBuild"))
			Action = EIoStoreScriptAction::LoadCloudBuild;
		else if (ActionStr == TEXT("LoadCloudBuildIni"))
			Action = EIoStoreScriptAction::LoadCloudBuildIni;
		else if (ActionStr == TEXT("LoadDirectory"))
			Action = EIoStoreScriptAction::LoadDirectory;
		else if (ActionStr == TEXT("ListBuilds"))
			Action = EIoStoreScriptAction::ListBuilds;
		else if (ActionStr == TEXT("Wait"))
			Action = EIoStoreScriptAction::Wait;
		else if (ActionStr == TEXT("ExportAssets"))
			Action = EIoStoreScriptAction::ExportAssets;
		else if (ActionStr == TEXT("ExportDeps"))
			Action = EIoStoreScriptAction::ExportDeps;
		else if (ActionStr == TEXT("SelectAsset"))
			Action = EIoStoreScriptAction::SelectAsset;
		else if (ActionStr == TEXT("Quit"))
			Action = EIoStoreScriptAction::Quit;
		else
		{
			OutError = FString::Printf(TEXT("Unknown action: %s"), *ActionStr);
			UE_LOGF(LogTemp, Error, "%ls", *OutError);
			return false;
		}

		FIoStoreScriptStep Step(Action);

		// Extract all fields as parameters (except "action")
		for (const auto& Field : (*StepObj)->Values)
		{
			if (Field.Key != TEXT("action"))
			{
				FString Value;
				if (Field.Value->TryGetString(Value))
				{
					Step.Params.Add(FString(Field.Key), Value);
				}
				else if (Field.Value->IsNull())
				{
					Step.Params.Add(FString(Field.Key), TEXT(""));
				}
				else
				{
					// Convert number or boolean to string
					Step.Params.Add(FString(Field.Key), Field.Value->AsString());
				}
			}
		}

		OutScript.Steps.Add(Step);
	}

	UE_LOGF(LogTemp, Display, "Loaded script with %d steps from: %ls", OutScript.Steps.Num(), *FilePath);
	return true;
}
