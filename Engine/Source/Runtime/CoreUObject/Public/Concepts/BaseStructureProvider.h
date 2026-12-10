// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UScriptStruct;

template <typename T>
struct TBaseStructure;

/**
 * Describes a type for which TBaseStructure<T>::Get() returning a UScriptStruct* is defined.
 */
struct CBaseStructureProvider
{
	template <typename T>
	auto Requires(UScriptStruct*& StructRef) -> decltype(
		StructRef = TBaseStructure<T>::Get()
	);
};
