// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/** Describes a type that has a GetStaticTypeId() static function that returns FAvaTypeId */
struct CAvaStaticTypeable
{
	template <typename T>
	auto Requires(class FAvaTypeId& Value)->decltype(
		Value = T::GetStaticTypeId()
	);
};

/**
 * Describes a type with a FAvaInherits typedef or using declaration
 * @see UE_AVA_TYPE macro
 */
struct CAvaInheritable
{
	template<typename T>
	auto Requires()->typename T::FAvaInherits&;
};
