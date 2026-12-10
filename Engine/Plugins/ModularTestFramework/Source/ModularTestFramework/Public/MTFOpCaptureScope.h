// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Framework-internal RAII scope that buffers TEST_ASSERT_* / TEST_REQUIRE_* failures fired inside captureless lambdas passed to
// RunInline / TickUntilInline / MTF_DEFINE_*_OPERATION _Impl bodies. Test authors do not construct this directly; the op dispatchers manage it.
// Lives in a public header because the dispatcher templates in MTFRoles.h instantiate it at call sites.

#pragma once

#include "CoreMinimal.h"

#include "E2E/MTFWireReply.h"

class UMTFEnv;

namespace UE::MTF::Private
{
	class FMTFOpCaptureScope
	{
	public:
		MODULARTESTFRAMEWORK_API FMTFOpCaptureScope();
		MODULARTESTFRAMEWORK_API ~FMTFOpCaptureScope();

		FMTFOpCaptureScope(const FMTFOpCaptureScope&) = delete;
		FMTFOpCaptureScope& operator=(const FMTFOpCaptureScope&) = delete;

		MODULARTESTFRAMEWORK_API TArray<FMTFRemoteFailure> ConsumeFailures();

		MODULARTESTFRAMEWORK_API static TArray<FMTFRemoteFailure>* GetActiveBuffer();
		MODULARTESTFRAMEWORK_API static void PushFailuresToActiveBuffer(TArray<FMTFRemoteFailure>&& In);

	private:
		TArray<FMTFRemoteFailure> Buffer;
		FMTFOpCaptureScope* Prev = nullptr;
	};

	// Thunk for dispatcher templates in MTFRoles.h: those templates include this header and see
	// UMTFEnv as a forward decl only, so they cannot call Env->ReportRemoteFailures directly.
	MODULARTESTFRAMEWORK_API void ReportFailuresThroughEnv(UMTFEnv* Env, const TArray<FMTFRemoteFailure>& Failures, const FString& OpCallSite);
}
