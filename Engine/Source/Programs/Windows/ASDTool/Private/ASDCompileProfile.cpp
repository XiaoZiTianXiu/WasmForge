// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASDCompileProfile.h"

#include "ASDToolCommands.h"
#include "Containers/Set.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace ASDTool
{

/** Read an optional string-array field. Returns EASDAxisMode for this axis.
 *  Errors if both Supported and Excluded keys are present. */
static bool ParseAxis(
	const TSharedPtr<FJsonObject>& ProfileObj,
	const TCHAR* SupportedKey,
	const TCHAR* ExcludedKey,
	EASDAxisMode& OutMode,
	TArray<FString>& OutList,
	const FString& ProfileName,
	FString& OutError)
{
	const TArray<TSharedPtr<FJsonValue>>* SupportedArray = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ExcludedArray  = nullptr;
	const bool bHasSupported = ProfileObj->TryGetArrayField(SupportedKey, SupportedArray);
	const bool bHasExcluded  = ProfileObj->TryGetArrayField(ExcludedKey,  ExcludedArray);

	if (bHasSupported && bHasExcluded)
	{
		OutError = FString::Printf(
			TEXT("Profile '%s': '%s' and '%s' are mutually exclusive on the same axis"),
			*ProfileName, SupportedKey, ExcludedKey);
		return false;
	}

	OutMode = EASDAxisMode::NoFilter;
	OutList.Reset();

	const TArray<TSharedPtr<FJsonValue>>* Chosen = nullptr;
	if (bHasSupported)
	{
		OutMode = EASDAxisMode::Supported;
		Chosen = SupportedArray;
	}
	else if (bHasExcluded)
	{
		OutMode = EASDAxisMode::Excluded;
		Chosen = ExcludedArray;
	}

	if (Chosen != nullptr)
	{
		for (const TSharedPtr<FJsonValue>& Entry : *Chosen)
		{
			FString Str;
			if (Entry.IsValid() && Entry->TryGetString(Str) && !Str.IsEmpty())
			{
				OutList.Add(Str);
			}
		}
	}

	return true;
}

/** File-local container for the parsed set of profiles. An implementation detail of LoadCompileProfile. */
struct FASDCompileProfileSet
{
	FString DefaultProfileName;
	TMap<FString, FASDCompileProfile> Profiles;
};

static bool LoadASDCompileProfileSet(const FString& FilePath, FASDCompileProfileSet& OutSet, FString& OutError)
{
	OutSet = FASDCompileProfileSet();

	if (!FPaths::FileExists(FilePath))
	{
		OutError = FString::Printf(TEXT("Compile profile file not found: %s"), *FilePath);
		return false;
	}

	FString FileContents;
	if (!FFileHelper::LoadFileToString(FileContents, *FilePath))
	{
		OutError = FString::Printf(TEXT("Failed to read compile profile file: %s"), *FilePath);
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(FileContents);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("Failed to parse compile profile JSON: %s"), *FilePath);
		return false;
	}

	Root->TryGetStringField(TEXT("DefaultProfile"), OutSet.DefaultProfileName);

	const TSharedPtr<FJsonObject>* ProfilesObj = nullptr;
	if (!Root->TryGetObjectField(TEXT("Profiles"), ProfilesObj) || !ProfilesObj->IsValid())
	{
		OutError = FString::Printf(TEXT("Compile profile file missing 'Profiles' object: %s"), *FilePath);
		return false;
	}

	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*ProfilesObj)->Values)
	{
		const FString& ProfileName = Pair.Key;
		const TSharedPtr<FJsonObject>* ProfileObjPtr = nullptr;
		if (!Pair.Value.IsValid() || !Pair.Value->TryGetObject(ProfileObjPtr) || !ProfileObjPtr->IsValid())
		{
			OutError = FString::Printf(TEXT("Profile '%s' is not an object"), *ProfileName);
			return false;
		}
		const TSharedPtr<FJsonObject>& ProfileObj = *ProfileObjPtr;

		FASDCompileProfile Profile;
		Profile.Name = ProfileName;
		ProfileObj->TryGetStringField(TEXT("Description"), Profile.Description);
		ProfileObj->TryGetBoolField(TEXT("Enabled"),      Profile.bEnabled);
		ProfileObj->TryGetBoolField(TEXT("LocalAdapter"), Profile.bLocalAdapter);

		if (!ParseAxis(ProfileObj,
				TEXT("SupportedAdapterFamilies"), TEXT("ExcludedAdapterFamilies"),
				Profile.AdapterFamilyMode, Profile.AdapterFamilyList,
				ProfileName, OutError))
		{
			return false;
		}
		if (!ParseAxis(ProfileObj,
				TEXT("SupportedDriverVersions"), TEXT("ExcludedDriverVersions"),
				Profile.DriverVersionMode, Profile.DriverVersionList,
				ProfileName, OutError))
		{
			return false;
		}

		OutSet.Profiles.Add(ProfileName, MoveTemp(Profile));
	}

	if (OutSet.Profiles.Num() == 0)
	{
		OutError = FString::Printf(TEXT("Compile profile file has no profiles: %s"), *FilePath);
		return false;
	}

	if (!OutSet.DefaultProfileName.IsEmpty() && !OutSet.Profiles.Contains(OutSet.DefaultProfileName))
	{
		OutError = FString::Printf(
			TEXT("DefaultProfile '%s' is not in the Profiles list"),
			*OutSet.DefaultProfileName);
		return false;
	}

	return true;
}

static const FASDCompileProfile* ResolveASDCompileProfile(
	const FASDCompileProfileSet& Set,
	const FString& RequestedName,
	FString& OutError)
{
	const FString& NameToUse = RequestedName.IsEmpty() ? Set.DefaultProfileName : RequestedName;

	if (NameToUse.IsEmpty())
	{
		FString AvailableList;
		for (const TPair<FString, FASDCompileProfile>& Pair : Set.Profiles)
		{
			if (!AvailableList.IsEmpty())
			{
				AvailableList += TEXT(", ");
			}
			AvailableList += Pair.Key;
		}
		OutError = FString::Printf(
			TEXT("No -Profile= specified and no DefaultProfile set. Available profiles: %s"),
			*AvailableList);
		return nullptr;
	}

	const FASDCompileProfile* Profile = Set.Profiles.Find(NameToUse);
	if (Profile == nullptr)
	{
		FString AvailableList;
		for (const TPair<FString, FASDCompileProfile>& Pair : Set.Profiles)
		{
			if (!AvailableList.IsEmpty())
			{
				AvailableList += TEXT(", ");
			}
			AvailableList += Pair.Key;
		}
		OutError = FString::Printf(
			TEXT("Profile '%s' not found. Available profiles: %s"),
			*NameToUse, *AvailableList);
		return nullptr;
	}

	return Profile;
}

EASDLoadProfileResult LoadCompileProfile(
	const FString& ProfileFilePath,
	const FString& RequestedProfileName,
	TOptional<FASDCompileProfile>& OutProfile)
{
	OutProfile.Reset();

	if (ProfileFilePath.IsEmpty())
	{
		return EASDLoadProfileResult::NoProfileFile;
	}

	FASDCompileProfileSet ProfileSet;
	FString LoadError;
	if (!LoadASDCompileProfileSet(ProfileFilePath, ProfileSet, LoadError))
	{
		UE_LOGF(LogASDTool, Error, "%ls", *LoadError);
		return EASDLoadProfileResult::Error;
	}

	FString ResolveError;
	const FASDCompileProfile* Resolved = ResolveASDCompileProfile(ProfileSet, RequestedProfileName, ResolveError);
	if (Resolved == nullptr)
	{
		UE_LOGF(LogASDTool, Error, "%ls", *ResolveError);
		return EASDLoadProfileResult::Error;
	}

	UE_LOGF(LogASDTool, Display, "Using compile profile '%ls': %ls",
		*Resolved->Name, *Resolved->Description);

	if (!Resolved->bEnabled)
	{
		UE_LOGF(LogASDTool, Display,
			"Profile '%ls' is disabled (Enabled=false). Nothing to compile; exiting cleanly.",
			*Resolved->Name);
		return EASDLoadProfileResult::Disabled;
	}

	if (Resolved->bLocalAdapter)
	{
		UE_LOGF(LogASDTool, Display,
			"Profile '%ls' requests local-adapter mode.", *Resolved->Name);
		return EASDLoadProfileResult::LocalAdapter;
	}

	// Copy the resolved profile out by value; ProfileSet goes out of scope after this call.
	OutProfile = *Resolved;
	return EASDLoadProfileResult::Loaded;
}

} // namespace ASDTool
