// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

template <typename T>
struct TObjectPtr;

template <typename T> constexpr bool TIsTObjectPtr_V                               = false;
template <typename T> constexpr bool TIsTObjectPtr_V<               TObjectPtr<T>> = true;
template <typename T> constexpr bool TIsTObjectPtr_V<const          TObjectPtr<T>> = true;
template <typename T> constexpr bool TIsTObjectPtr_V<      volatile TObjectPtr<T>> = true;
template <typename T> constexpr bool TIsTObjectPtr_V<const volatile TObjectPtr<T>> = true;

template <typename T>
struct TIsTObjectPtr
{
	static constexpr bool Value = TIsTObjectPtr_V<T>;
};
