// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/StaticArray.h"
#include "Misc/Optional.h"

namespace UE::AssetProvenance::Sensitivity
{
/** Random bytes hashed together with a sensitive value, so the hash in a published manifest cannot be guessed. */
struct FSalt
{
	/** C2PA's own assertion salts are 16 or 32 bytes; this uses the larger. */
	static constexpr int32 NumBytes = 32;

	/** @return Unset when the platform could not produce secure random bytes. */
	static ASSETPROVENANCE_API TOptional<FSalt> Generate();

	/** @return Unset unless InBytes holds exactly NumBytes bytes, e.g. a salt read back from a backend. */
	static ASSETPROVENANCE_API TOptional<FSalt> FromBytes(TConstArrayView<uint8> InBytes);

	/** Exactly NumBytes bytes. */
	TConstArrayView<uint8> GetBytes() const { return Bytes; }

private:

	/** Secure random bytes, or bytes read back from where a generated salt was stored. */
	TStaticArray<uint8, NumBytes> Bytes = TStaticArray<uint8, NumBytes>(InPlace, 0);

	/** Private: every salt is generated or read back, never a zero-filled placeholder. */
	FSalt() = default;
};
}
