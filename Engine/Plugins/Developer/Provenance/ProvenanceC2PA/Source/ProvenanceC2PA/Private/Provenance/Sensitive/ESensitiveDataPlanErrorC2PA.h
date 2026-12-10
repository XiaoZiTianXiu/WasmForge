// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::ProvenanceC2PA
{
/** Why the sensitive values of a working History cannot be signed. Each signing call maps it to its own error code. */
enum class ESensitiveDataPlanErrorC2PA : uint8
{
	/** The working manifest holds sensitive values, and the policy is RequireNone. */
	NotStorable,

	/** The collection was made from another version of the History. */
	Stale,

	/** A sensitive value has no handle in the collection or no reference in its records, or its URL is empty or another value's. */
	RecordMissing,

	/** A value could not be hashed. */
	GenericError,

	Count
};
}
