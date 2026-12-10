// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/**
* Traits class which tests if a type is polymorphic (virtual).
*/
template <typename T>
struct TIsPolymorphic
{
	enum { Value = __is_polymorphic(T) };
};
