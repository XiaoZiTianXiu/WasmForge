// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Provenance/Signing/ESetUpDefaultSigningResult.h"
#include "UObject/NameTypes.h"

namespace UE::AssetProvenance
{
/** AssetProvenance tried to set up default signing for a standard. */
struct FDefaultSigningSetUpEvent
{
	/** The identifier the standard was registered with. */
	FName StandardIdentifier;

	/** Success or Failed. */
	ESetUpDefaultSigningResult Result = ESetUpDefaultSigningResult::Failed;
};

/** @see ISigningSetupWorkflow::OnDefaultSigningSetUp */
using FOnDefaultSigningSetUp = TMulticastDelegate<void(const FDefaultSigningSetUpEvent&)>;
}
