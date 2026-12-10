// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
/** @see IProvenanceStandardSigningSetup::SetUpDefaultSigningIfNeeded */
enum class ESetUpDefaultSigningResult : uint8
{
	Success,

	/**
	 * Something was already configured, so nothing was changed. Never broadcast.
	 * @see ISigningSetupWorkflow::OnDefaultSigningSetUp
	 */
	AlreadySetUp,

	/** The credentials could not be created or saved. The log says why. */
	Failed,

	Count
};
}
