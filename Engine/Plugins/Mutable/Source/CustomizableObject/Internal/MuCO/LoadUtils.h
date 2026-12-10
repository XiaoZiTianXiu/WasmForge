// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ICookInfo.h"
#include "UObject/SoftObjectPtr.h"

class UClass;
class UObject;
struct FAssetData;
struct FSoftObjectPtr;


namespace UE::Mutable::Private
{
	CUSTOMIZABLEOBJECT_API UObject* LoadObject(const FAssetData& DataAsset);


	CUSTOMIZABLEOBJECT_API UObject* LoadObject(const FSoftObjectPath& Path);
	
	
	CUSTOMIZABLEOBJECT_API UObject* LoadObject(const FSoftObjectPtr& SoftObject);

	
	template <typename T>
	T* LoadObject(UObject* Outer, const TCHAR* Name, const TCHAR* Filename = nullptr, uint32 LoadFlags = LOAD_None, UPackageMap* Sandbox = nullptr, const FLinkerInstancingContext* InstancingContext = nullptr)
	{
#if WITH_EDITOR
		FCookLoadScope CookLoadScope(ECookLoadType::EditorOnly);
#endif
		return ::LoadObject<T>(Outer, Name, Filename, LoadFlags, Sandbox, InstancingContext);
	}
	

	template<typename T>
	T* LoadObject(const TSoftObjectPtr<T>& SoftObject)
	{
#if WITH_EDITOR
		FCookLoadScope CookLoadScope(ECookLoadType::EditorOnly);
#endif
	
		return SoftObject.LoadSynchronous();
	}


	template<typename T>
	UClass* LoadClass(const FSoftClassPath& Path)
	{
#if WITH_EDITOR
		FCookLoadScope CookLoadScope(ECookLoadType::EditorOnly);
#endif
		
		return Path.TryLoadClass<T>();
	}

	
	template<typename T>
	UClass* LoadClass(const TSoftClassPtr<T>& SoftClass)
	{
#if WITH_EDITOR
		FCookLoadScope CookLoadScope(ECookLoadType::EditorOnly);
#endif

		return SoftClass.LoadSynchronous();
	}	
}

