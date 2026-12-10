// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UClass;

/**
 * Describes a type with a StaticClass (static) member.
 */
struct CStaticClassProvider
{
	template <typename T>
	auto Requires(UClass*& ClassRef) -> decltype(
		ClassRef = T::StaticClass()
	);
};
