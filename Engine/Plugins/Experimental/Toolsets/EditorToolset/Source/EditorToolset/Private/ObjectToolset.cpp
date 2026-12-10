// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ObjectToolset.h"

#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "EditorToolsetHelpers.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ToolsetRegistry/ToolsetLibrary.h"

TArray<FSoftClassPath> UObjectToolset::SearchSubclasses(UClass* BaseClass, const FString& ClassName)
{
	if (!BaseClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("BaseClass must not be null."));
		return {};
	}

	TArray<FSoftClassPath> Derived = UToolsetLibrary::GetDerivedClasses(BaseClass);
	if (ClassName.IsEmpty())
	{
		return Derived;
	}
	return Derived.FilterByPredicate([&ClassName](const FSoftClassPath& Path)
	{
		return Path.ToString().Contains(ClassName, ESearchCase::IgnoreCase);
	});
}

UClass* UObjectToolset::GetClass(UObject* Instance)
{
	if (!Instance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Instance must not be null."));
		return nullptr;
	}

	if (const UBlueprint* Blueprint = Cast<UBlueprint>(Instance))
	{
		return Blueprint->GeneratedClass;
	}
	if (UClass* AsClass = Cast<UClass>(Instance))
	{
		return AsClass;
	}
	return Instance->GetClass();
}

TArray<FString> UObjectToolset::ListProperties(UObject* Instance, const FString& Root, const FString& NameFilter, int32 MaxDepth)
{
	if (!Instance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Instance must not be null."));
		return {};
	}

	UObject* Target = Cast<UStruct>(Instance) ? Instance : GetInstanceObject(Instance);
	return UToolsetLibrary::ListObjectPropertyNames(Target, true, Root, NameFilter, MaxDepth);
}

FString UObjectToolset::GetPropertySchema(UObject* Instance, const FString& Root, int32 MaxDepth)
{
	if (!Instance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Instance must not be null."));
		return FString();
	}

	const UStruct* Struct = Cast<UStruct>(Instance);
	if (!Struct)
	{
		Struct = GetClass(Instance);
	}
	return UToolsetLibrary::ListStructProperties(Struct, true, Root, MaxDepth);
}

FString UObjectToolset::GetProperties(UObject* Instance, const TArray<FName>& Properties)
{
	if (!Instance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Instance must not be null."));
		return FString();
	}
	return UToolsetLibrary::GetObjectProperties(GetInstanceObject(Instance), Properties);
}

bool UObjectToolset::SetProperties(UObject* Instance, const FString& Values, bool bOverrideUnchangedValues)
{
	UObject* Object = RequireEditableInstance(Instance);
	if (!Object)
	{
		return false;
	}
	const ESetObjectPropertiesFlags Flags =
		bOverrideUnchangedValues ? ESetObjectPropertiesFlags::OverrideUnchangedValues : ESetObjectPropertiesFlags::None;
	return UToolsetLibrary::SetObjectProperties(Object, Values, Flags, TEXT("call ListProperties for the full list"));
}

bool UObjectToolset::ResetProperties(UObject* Instance, const TArray<FName>& Properties)
{
	UObject* Object = RequireEditableInstance(Instance);
	if (!Object)
	{
		return false;
	}
	return UToolsetLibrary::ResetObjectProperties(Object, Properties);
}

UObject* UObjectToolset::GetInstanceObject(UObject* Instance)
{
	if (const UBlueprint* Blueprint = Cast<UBlueprint>(Instance))
	{
		return Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject() : nullptr;
	}
	return Instance;
}

UObject* UObjectToolset::RequireEditableInstance(UObject* Instance)
{
	if (!Instance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Instance must not be null."));
		return nullptr;
	}

	UObject* Object = GetInstanceObject(Instance);
	if (!Object)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("'%s' has no generated class, so it has no defaults to edit. Compile the Blueprint first."), *Instance->GetPathName()));
		return nullptr;
	}
	if (!RequireBlueprintOwnedTemplate(Object) || !UE::EditorToolset::RequireEditable(Object))
	{
		return nullptr;
	}
	return Object;
}

bool UObjectToolset::RequireBlueprintOwnedTemplate(const UObject* Object)
{
	// SCS and inherited component templates are outered to the generated class, and default
	// subobjects to the CDO, so the first class or CDO up the outer chain owns the default data.
	const UClass* OwnerClass = nullptr;
	for (const UObject* Outer = Object; Outer && !OwnerClass; Outer = Outer->GetOuter())
	{
		if (const UClass* AsClass = Cast<UClass>(Outer))
		{
			OwnerClass = AsClass;
		}
		else if (Outer->HasAnyFlags(RF_ClassDefaultObject))
		{
			OwnerClass = Outer->GetClass();
		}
	}

	if (OwnerClass && !Cast<UBlueprintGeneratedClass>(OwnerClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("'%s' is class default data for '%s', which is not a Blueprint class. Only Blueprint ")
			TEXT("defaults and object instances can be edited; pass the Blueprint asset or its CDO, or ")
			TEXT("a placed actor."), *Object->GetPathName(), *OwnerClass->GetName()));
		return false;
	}
	return true;
}
