// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Logging/LogCategory.h"
#include "Misc/AssertionMacros.h"

namespace UE::RigVM
{
#if NO_LOGGING
	using FScriptErrorLogCategory = FNoLoggingCategory;
#else
	using FScriptErrorLogCategory = FLogCategoryBase;
#endif

	/**
	 * Raises a script error while a script frame is active on this thread, and logs it as an error to InLogCategory
	 * otherwise. For a refusal native callers can expect, where the ensure of UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE would be wrong.
	 *
	 * A Test or Shipping build without the editor takes the log path, because its RaiseScriptError reports nothing.
	 */
	RIGVM_API void RaiseScriptErrorOrLog(const FString& InMessage, const FScriptErrorLogCategory& InLogCategory);

	/**
	 * Raises a script warning while a script frame is active on this thread, and logs it as a warning to InLogCategory
	 * otherwise. For a call that completes with a reduced result, where RaiseScriptErrorOrLog would stop a script caller.
	 */
	RIGVM_API void RaiseScriptWarningOrLog(const FString& InMessage, const FScriptErrorLogCategory& InLogCategory);
}

namespace UE::RigVM::Private
{
	/** Returns true if a script frame is active on this thread and UKismetSystemLibrary::RaiseScriptError reports in this build. */
	RIGVM_API bool CanRaiseScriptError();

	/** Raises InMessage as a script error through UKismetSystemLibrary::RaiseScriptError. */
	RIGVM_API void RaiseScriptError(const FString& InMessage);

	/** Logs InMessage at Error to LogRigVM. */
	RIGVM_API void LogError(const FString& InMessage);
}

// When the build has ensures, ensure at the call site, so each call site reports on its own. Otherwise log, so the refusal still reports.
#if DO_ENSURE
	#define UE_RIGVM_PRIVATE_ENSURE_OR_LOG_ERROR(InMessage) ensureMsgf(false, TEXT("%s"), *(InMessage))
#else
	#define UE_RIGVM_PRIVATE_ENSURE_OR_LOG_ERROR(InMessage) UE::RigVM::Private::LogError(InMessage)
#endif

/**
 * Raises a script error while a script frame is active on this thread, and fires an ensure at the call site otherwise.
 *
 * Each call site has its own ensure, so a refusal at one call site doesn't silence the ensure of another.
 * A Test or Shipping build without the editor takes the ensure path, because its RaiseScriptError reports nothing.
 * A build without ensures logs the refusal at Error to LogRigVM in place of the ensure.
 */
#define UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(InMessage) \
	do \
	{ \
		const FString RigVMScriptErrorMessage(InMessage); \
		if (UE::RigVM::Private::CanRaiseScriptError()) \
		{ \
			UE::RigVM::Private::RaiseScriptError(RigVMScriptErrorMessage); \
		} \
		else \
		{ \
			UE_RIGVM_PRIVATE_ENSURE_OR_LOG_ERROR(RigVMScriptErrorMessage); \
		} \
	} while (false)
