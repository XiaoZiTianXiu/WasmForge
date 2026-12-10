// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FArchive;
class FStructuredArchiveSlot;
class UStruct;

/** Describes a struct that can be serialized with defaults. */
struct CStructSerializableWithDefaults
{
	template <typename StructType>
	auto Requires(FArchive& Ar, StructType* Data, UStruct* DefaultsStruct, const void* Defaults)
		-> decltype(Data->Serialize(Ar, DefaultsStruct, Defaults));
};

/** Describes a struct that can be serialized with defaults. */
struct CStructStructuredSerializableWithDefaults
{
	template <typename StructType>
	auto Requires(FStructuredArchiveSlot Slot, StructType* Data, UStruct* DefaultsStruct, const void* Defaults)
		-> decltype(Data->Serialize(Slot, DefaultsStruct, Defaults));
};
