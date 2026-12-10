// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Provenance/Data/Sensitive/SensitiveDataCollection.h"
#include "Provenance/Data/Sensitive/SensitivitySignArgs.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance
{
/** What signing does with the working manifest's sensitive data. Every low-level signing call takes one. */
class FSensitiveDataPolicy
{
public:

	/**
	 * Leaves sensitive values out of the manifest. Rolling forward then loses them.
	 * @param InCollection Also leaves out what it holds. Signing fails if the working manifest changed since it was collected.
	 */
	static FSensitiveDataPolicy Drop(TOptional<FSensitiveDataCollection> InCollection = {})
	{
		return FSensitiveDataPolicy({}, MoveTemp(InCollection), true);
	}

	/**
	 * Signs only if the working manifest holds no values marked sensitive, or made sensitive by the settings, and fails with
	 * SensitiveDataNotStorable otherwise.
	 */
	static FSensitiveDataPolicy RequireNone() { return FSensitiveDataPolicy({}, {}, false); }

	/** Replaces each sensitive value with an external reference to its stored record. @see IDataProvenance::CollectSensitiveInfo */
	FSensitiveDataPolicy(FSensitivitySignArgs InSignArgs)
		: SignArgs(MoveTemp(InSignArgs))
	{
	}

	/** @return The sign args, or null for Drop and RequireNone. */
	const FSensitivitySignArgs* GetSignArgs() const { return SignArgs.GetPtrOrNull(); }

	/** @return The collection from the sign args or from Drop, or null if there is none. */
	const FSensitiveDataCollection* GetCollection() const { return SignArgs ? &SignArgs->Collection : DroppedCollection.GetPtrOrNull(); }

	/** @return Whether this is Drop. */
	bool ShouldDrop() const { return bDrop; }

private:

	/** Set only by the constructor taking sign args. */
	TOptional<FSensitivitySignArgs> SignArgs;

	/** Set only by Drop. */
	TOptional<FSensitiveDataCollection> DroppedCollection;

	/** Meaningful only while SignArgs is unset. */
	bool bDrop = false;

	FSensitiveDataPolicy(TOptional<FSensitivitySignArgs> InSignArgs, TOptional<FSensitiveDataCollection> InDroppedCollection, bool bInDrop)
		: SignArgs(MoveTemp(InSignArgs))
		, DroppedCollection(MoveTemp(InDroppedCollection))
		, bDrop(bInDrop)
	{
	}
};
}
