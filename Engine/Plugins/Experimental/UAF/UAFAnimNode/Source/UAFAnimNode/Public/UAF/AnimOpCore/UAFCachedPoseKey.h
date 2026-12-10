// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Misc/AssertionMacros.h"
#include "Templates/TypeHash.h"
#include "UObject/NameTypes.h"

namespace UE::UAF
{
	// Identifies a pose in the value evaluator's cache for one evaluation pass.
	// Shared keys use an authored name, so any reader that knows the name can find the pose.
	// Private keys use an owner address and an index, so only code that can derive the same owner and index can find the pose.
	struct FUAFCachedPoseKey
	{
		FUAFCachedPoseKey() = default;

		[[nodiscard]] static FUAFCachedPoseKey FromName(FName InName);

		// Creates a key for one of the owner's poses. The owner must outlive all operations using the key.
		// InDebugName only identifies the key in traces and logs, it is not part of the key's identity.
		[[nodiscard]] static FUAFCachedPoseKey Private(const void* InOwner, int32 InIndex, FName InDebugName = NAME_None);

		[[nodiscard]] bool IsValid() const;

		// Name for traces and logs, built once when the key is created.
		// The authored name of a shared key, the debug name and index of a private key.
		[[nodiscard]] FName GetDebugName() const;

		[[nodiscard]] FString ToString() const;

		bool operator==(const FUAFCachedPoseKey& Other) const;
		bool operator!=(const FUAFCachedPoseKey& Other) const;

		[[nodiscard]] friend uint32 GetTypeHash(const FUAFCachedPoseKey& Key)
		{
			return Key.Owner != nullptr ? HashCombineFast(PointerHash(Key.Owner), GetTypeHash(Key.Index)) : GetTypeHash(Key.Name);
		}

	private:
		// The identity of a shared key.
		// The debug name for a private key, which is excluded from equality and hashing.
		FName Name;

		const void* Owner = nullptr;
		int32 Index = 0;
	};

	inline FUAFCachedPoseKey FUAFCachedPoseKey::FromName(FName InName)
	{
		FUAFCachedPoseKey Key;
		Key.Name = InName;
		return Key;
	}

	inline FUAFCachedPoseKey FUAFCachedPoseKey::Private(const void* InOwner, int32 InIndex, FName InDebugName)
	{
		// Without an owner the key would fall back to comparing Name and turn into a shared key
		checkf(InOwner != nullptr, TEXT("A private cached pose key needs an owner."));

		FUAFCachedPoseKey Key;
		Key.Owner = InOwner;
		Key.Index = InIndex;
		Key.Name = FName(FString::Printf(TEXT("Private(%s, (%d))"), *InDebugName.ToString(), InIndex));
		return Key;
	}

	inline bool FUAFCachedPoseKey::IsValid() const
	{
		return !Name.IsNone() || Owner != nullptr;
	}

	inline FName FUAFCachedPoseKey::GetDebugName() const
	{
		return Name;
	}

	inline FString FUAFCachedPoseKey::ToString() const
	{
		return GetDebugName().ToString();
	}

	inline bool FUAFCachedPoseKey::operator==(const FUAFCachedPoseKey& Other) const
	{
		if (Owner != nullptr || Other.Owner != nullptr)
		{
			return Owner == Other.Owner && Index == Other.Index;
		}

		return Name == Other.Name;
	}

	inline bool FUAFCachedPoseKey::operator!=(const FUAFCachedPoseKey& Other) const
	{
		return !(*this == Other);
	}
}
