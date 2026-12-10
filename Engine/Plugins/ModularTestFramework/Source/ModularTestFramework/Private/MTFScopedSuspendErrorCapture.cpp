// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFScopedSuspendErrorCapture.h"

#if WITH_MODULAR_TEST_RUNNER

#include "ModularTestErrorCapture.h"

FMTFScopedSuspendErrorCapture::FMTFScopedSuspendErrorCapture(EMTFSuppressionOwner InOwner)
	: Owner(InOwner)
{
	FErrorLogCapture::SuspendActive(Owner);
}

FMTFScopedSuspendErrorCapture::~FMTFScopedSuspendErrorCapture()
{
	FErrorLogCapture::ResumeActive(Owner);
}

#endif // WITH_MODULAR_TEST_RUNNER
