// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/** Framework is for cleanup that outlives the test that caused it (parked worlds): those records drop
 *  outright, since attributing them to whichever test is running would be wrong. Test windows downgrade. */
enum class EMTFSuppressionOwner : uint8
{
	Test,
	Framework,
};

#if WITH_MODULAR_TEST_RUNNER

class FMTFScopedSuspendErrorCapture
{
public:
	MODULARTESTFRAMEWORK_API explicit FMTFScopedSuspendErrorCapture(EMTFSuppressionOwner InOwner = EMTFSuppressionOwner::Test);
	MODULARTESTFRAMEWORK_API ~FMTFScopedSuspendErrorCapture();

	FMTFScopedSuspendErrorCapture(const FMTFScopedSuspendErrorCapture&) = delete;
	FMTFScopedSuspendErrorCapture& operator=(const FMTFScopedSuspendErrorCapture&) = delete;

private:
	const EMTFSuppressionOwner Owner;
};

#else // !WITH_MODULAR_TEST_RUNNER

class FMTFScopedSuspendErrorCapture
{
public:
	explicit FMTFScopedSuspendErrorCapture(EMTFSuppressionOwner = EMTFSuppressionOwner::Test)
	{
	}

	~FMTFScopedSuspendErrorCapture() = default;
};

#endif // WITH_MODULAR_TEST_RUNNER
