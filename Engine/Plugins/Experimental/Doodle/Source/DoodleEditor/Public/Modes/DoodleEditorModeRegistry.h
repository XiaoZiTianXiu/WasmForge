// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "Misc/Optional.h"
#include "Modes/DoodleEditorMode.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

#define UE_API DOODLEEDITOR_API

namespace UE::Doodle
{

class IEditorContext;

/** Holds the mode types available to the editor overlay */
class FModeRegistry
{
	struct FModeEntry
	{
		using FGetMetadata = FModeMetadata(*)();
		using FSupports = bool(*)(const IEditorContext&);
		using FCreateMode = TSharedRef<FMode>(*)();

		FName ModeName;
		FGetMetadata GetMetadata = nullptr;
		FSupports Supports = nullptr;
		FCreateMode CreateMode = nullptr;
	};

public:
	UE_API static FModeRegistry& Get();
	UE_API static FModeRegistry* GetPtr();

	static void TearDown();

	/** Registers the mode type under its TModeTraits name, which must be unique */
	template<CMode T>
	void RegisterMode()
	{
		this->RegisterModeImpl(FModeEntry
			{
				.ModeName = TModeTraits<T>::GetModeName(),
				.GetMetadata = &TModeTraits<T>::GetMetadata,
				.Supports = &TModeTraits<T>::Supports,
				.CreateMode = []()->TSharedRef<FMode>
					{
						return MakeShared<T>();
					},
			});
	}

	template<CMode T>
	void UnregisterMode()
	{
		this->UnregisterModeImpl(TModeTraits<T>::GetModeName());
	}

	/** Called after a mode type is unregistered, while the code of its instances is still loaded */
	TMulticastDelegate<void(FName)>::RegistrationType& OnModeUnregistered();

	/** Returns the names of the registered modes that support the given context, by display priority, highest first. Equal priorities keep registration order. */
	TArray<FName> GetSupportedModeNames(const IEditorContext& InContext) const;

	/** Returns the number of registered modes that support the given context */
	int32 NumSupportedModes(const IEditorContext& InContext) const;

	/** Returns true if a mode is registered under the given name and supports the given context */
	bool IsModeSupported(FName InModeName, const IEditorContext& InContext) const;

	/** Returns the metadata of the mode registered under the given name, if any */
	TOptional<FModeMetadata> GetModeMetadata(FName InModeName) const;

	/** Creates an uninitialized mode of the given name, or null if unregistered or unsupported by the context */
	TSharedPtr<FMode> CreateMode(FName InModeName, const IEditorContext& InContext) const;

private:
	UE_API void RegisterModeImpl(FModeEntry InModeEntry);
	UE_API void UnregisterModeImpl(FName InModeName);

	/** All the registered modes */
	TArray<FModeEntry> ModeEntries;

	/** Called after a mode type is unregistered */
	TMulticastDelegate<void(FName)> OnModeUnregisteredDelegate;
};

} // UE::Doodle

#undef UE_API
