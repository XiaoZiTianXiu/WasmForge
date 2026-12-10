// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubsonicEditorSubsystem.h"

#include "SubsonicEventCollection.h"
#include "UObject/UObjectIterator.h"


namespace UE::Subsonic
{
	void USubsonicEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
	{
		Super::Initialize(Collection);
		RebuildActionStructChildCache();
	}

	void USubsonicEditorSubsystem::Deinitialize()
	{
		Super::Deinitialize();
	}

	void USubsonicEditorSubsystem::RebuildActionStructChildCache()
	{
		using namespace UE::Subsonic::Core;

		ActionStructs.Empty();
		for (TObjectIterator<UScriptStruct> It; It; ++It)
		{
			if (UScriptStruct* Struct = *It)
			{
				if (Struct->IsChildOf(FSubsonicEventActionBase::StaticStruct()))
				{
					ActionStructs.Add(TWeakObjectPtr<UScriptStruct>(Struct));
				}
			}
		}
	}

	void USubsonicEditorSubsystem::ForEachActionStruct(TFunctionRef<void(const UScriptStruct& Struct)> StructIter) const
	{
		for (const TWeakObjectPtr<const UScriptStruct>& Class : ActionStructs)
		{
			if (const UScriptStruct* Struct = Class.Get())
			{
				StructIter(*Struct);
			}
		}
	}
} // namespace UE::Subsonic
