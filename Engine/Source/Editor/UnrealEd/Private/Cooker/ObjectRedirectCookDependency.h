// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Serialization/CompactBinary.h"
#include "UObject/NameTypes.h"

namespace UE::Cook { class FCookDependency; }
namespace UE::Cook { struct FCookDependencyContext; }

namespace UE::Cook
{
	/** Create a function dependency tracking the object redirect for a given package. */
	FCookDependency CreateObjectRedirectDependency(const FName& PackageName);

	/** Deserialize the function dependency parameters and recompute the hash value. */
	void ValidateObjectRedirectDependency(FCbFieldViewIterator Args, FCookDependencyContext& Context);
}
