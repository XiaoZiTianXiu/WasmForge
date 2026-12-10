// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugExpressionNodes.h"

#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::LiveDebugView
{

namespace Private
{

bool HasTypePrefix(const FString& Name)
{
	return Name.Len() > 1 && (Name[0] == TEXT('U') || Name[0] == TEXT('A')) && FChar::IsUpper(Name[1]);
}

bool NameMatchesClass(const FString& ClassName, const FString& Name)
{
	if (ClassName.Equals(Name, ESearchCase::IgnoreCase) || ClassName.Equals(Name + TEXT("_C"), ESearchCase::IgnoreCase))
	{
		return true;
	}
	if (!HasTypePrefix(Name))
	{
		return false;
	}
	const FString Unprefixed = Name.Mid(1);
	return ClassName.Equals(Unprefixed, ESearchCase::IgnoreCase) || ClassName.Equals(Unprefixed + TEXT("_C"), ESearchCase::IgnoreCase);
}

/** False for names not already in the name table: no class can have them, and looking them up would add them for good. */
bool IsExistingName(const FString& Name)
{
	return !Name.IsEmpty() && Name.Len() < NAME_SIZE && !FName(*Name, FNAME_Find).IsNone();
}

/** The one loaded class with this name, preferring a native one; null with OutError set when several Blueprint classes share it. */
UClass* FindClassByShortName(const FString& Name, FString& OutError)
{
	if (!IsExistingName(Name))
	{
		return nullptr;
	}
	TArray<UObject*> Found;
	StaticFindAllObjectsFast(Found, UClass::StaticClass(), FName(*Name, FNAME_Find), EFindObjectFlags::None, RF_NoFlags, EInternalObjectFlags::Garbage);
	if (Found.Num() <= 1)
	{
		return Found.IsEmpty() ? nullptr : CastChecked<UClass>(Found[0]);
	}
	for (UObject* Object : Found)
	{
		if (CastChecked<UClass>(Object)->HasAnyClassFlags(CLASS_Native))
		{
			return CastChecked<UClass>(Object);
		}
	}
	TArray<FString> Paths;
	for (const UObject* Object : Found)
	{
		Paths.Add(Object->GetPathName());
	}
	OutError = FString::Printf(TEXT("class name '%s' is ambiguous; use a full path: %s"), *Name, *FString::Join(Paths, TEXT(", ")));
	return nullptr;
}

/** A full path such as /Script/Engine.Pawn or /Game/AI/BP_Bot.BP_Bot_C. */
UClass* FindClassByPath(const FString& Path)
{
	FString PackageName;
	FString ObjectName;
	if (!Path.Split(TEXT("."), &PackageName, &ObjectName, ESearchCase::CaseSensitive, ESearchDir::FromEnd)
		|| !IsExistingName(PackageName)
		|| !IsExistingName(ObjectName))
	{
		return nullptr;
	}
	return FindObject<UClass>(nullptr, *Path);
}

} // namespace Private

UClass* FindClassByName(const FString& Name, FString* OutError)
{
	if (Name.IsEmpty())
	{
		return nullptr;
	}
	if (Name.StartsWith(TEXT("/")))
	{
		return Private::FindClassByPath(Name);
	}

	TArray<FString, TInlineAllocator<4>> Candidates = { Name };
	if (Private::HasTypePrefix(Name))
	{
		Candidates.Add(Name.Mid(1));
	}
	if (!Name.EndsWith(TEXT("_C")))
	{
		Candidates.Add(Name + TEXT("_C"));
		if (Private::HasTypePrefix(Name))
		{
			Candidates.Add(Name.Mid(1) + TEXT("_C"));
		}
	}

	for (const FString& Candidate : Candidates)
	{
		FString AmbiguityError;
		if (UClass* Class = Private::FindClassByShortName(Candidate, AmbiguityError))
		{
			return Class;
		}
		if (!AmbiguityError.IsEmpty())
		{
			if (OutError != nullptr)
			{
				*OutError = MoveTemp(AmbiguityError);
			}
			return nullptr;
		}
	}
	return nullptr;
}

bool IsClassOrSubclassNamed(const UClass* Class, const FString& Name)
{
	for (const UClass* Current = Class; Current != nullptr; Current = Current->GetSuperClass())
	{
		if (Private::NameMatchesClass(Current->GetName(), Name))
		{
			return true;
		}
	}
	return false;
}

bool IsCallableFunction(const UFunction* Function)
{
	if (Function == nullptr || Function->HasAnyFunctionFlags(FUNC_Net | FUNC_Exec | FUNC_Static | FUNC_Delegate))
	{
		return false;
	}
	// Const only; a const BlueprintCallable that opts out with BlueprintPure=false signals side effects, so it's refused.
	const bool bImpureBlueprintCallable = Function->HasAnyFunctionFlags(FUNC_BlueprintCallable) && !Function->HasAnyFunctionFlags(FUNC_BlueprintPure);
	if (!Function->HasAnyFunctionFlags(FUNC_Const) || bImpureBlueprintCallable || Function->GetReturnProperty() == nullptr)
	{
		return false;
	}
	for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		if (!It->HasAnyPropertyFlags(CPF_ReturnParm))
		{
			return false;
		}
	}
	return true;
}

} // namespace UE::LiveDebugView
