// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/**
 * Type trait which yields the type being pointed to of a member pointer type, e.g.:
 *
 * TRemoveMemberPtr_T<decltype(&FVector::X)>   == double
 * TRemoveMemberPtr_T<decltype(&FVector::Dot)> == double(const FVector&)
 */
template <typename T>
struct TRemoveMemberPtr
{
	using Type = T;
};

template <typename OuterType, typename MemberType>
struct TRemoveMemberPtr<MemberType OuterType::*>
{
	using Type = MemberType;
};

template <typename T>
using TRemoveMemberPtr_T = typename TRemoveMemberPtr<T>::Type;
