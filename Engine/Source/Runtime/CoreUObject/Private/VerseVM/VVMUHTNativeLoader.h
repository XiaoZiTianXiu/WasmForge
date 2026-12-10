// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Serialization/Archive.h"
#include "UObject/UObjectThreadContext.h"
#include "VerseVM/VVMVerseClass.h"
#include "VerseVM/VVMVerseFunction.h"
#include "VerseVM/VVMVerseStruct.h"

namespace UE::CoreUObject::Private
{

// Checks to see if the UEType/Archive pair are loading a UHT Native verse type
template <typename UEType>
bool IsUHTNativeLoad(UEType* Type, FArchive& Ar)
{
	return Ar.IsLoading() && Type->IsUHTNative();
}

// For functions, we check the container class instead of the type itself.
template <>
inline bool IsUHTNativeLoad<UVerseFunction>(UVerseFunction* Type, FArchive& Ar)
{
	if (!Ar.IsLoading())
	{
		return false;
	}
	UVerseClass* VerseClass = Cast<UVerseClass>(Type->GetOuter());
	return VerseClass != nullptr && VerseClass->IsUHTNative();
}

// Copy key property information from the loaded properties to the previously existing properties
void MergeLoadedProperties(UStruct* Type, const TArray<FField*>& LoadedProperties);

template <typename UEType>
struct FSetUHTNativeLoadSerializeContext
{
	FSetUHTNativeLoadSerializeContext(UEType* InType)
	{
		FUObjectSerializeContext* SerializeContext = FUObjectThreadContext::Get().GetSerializeContext();
		check(SerializeContext != nullptr);
		SavedLoadSerializedProperties = SerializeContext->LoadSerializedProperties;
		bSavedLoadingExistingInstance = SerializeContext->SetLoadingExistingInstance(true);

		SerializeContext->LoadSerializedProperties = [InType](const TArray<FField*>& LoadedProperties) {
			MergeLoadedProperties(InType, LoadedProperties);
		};
	}

	~FSetUHTNativeLoadSerializeContext()
	{
		FUObjectSerializeContext* SerializeContext = FUObjectThreadContext::Get().GetSerializeContext();
		check(SerializeContext != nullptr);
		SerializeContext->LoadSerializedProperties = SavedLoadSerializedProperties;
		SerializeContext->SetLoadingExistingInstance(bSavedLoadingExistingInstance);
	}

	TFunction<void(const TArray<FField*>&)> SavedLoadSerializedProperties;
	bool bSavedLoadingExistingInstance;
};

} // namespace UE::CoreUObject::Private
