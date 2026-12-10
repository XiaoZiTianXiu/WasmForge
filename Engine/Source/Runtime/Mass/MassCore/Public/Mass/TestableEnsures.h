// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Self-contained testable assertion macros for Mass.
// These allow Mass runtime checks to log-and-continue during automated tests
// instead of crashing, while behaving as standard ensure/check in production.
//
// @todo: if other engine systems need testable ensures, consider extracting
// this to a standalone TestableAssertions module rather than duplicating.

#include "Misc/AssertionMacros.h"

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST

#include "Logging/LogCategory.h"
#include <atomic>

MASSCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogMassTestableEnsures, Log, All);

namespace UE::Mass::Test
{
	// Counter indicating how many test scopes are active.
	// When > 0, testable macros log instead of crashing.
	// FBreakpoint::DebugBreak() (in MassDebuggerBreakpoints.cpp) also skips UE_DEBUG_BREAK() so an attached debugger isn't halted by test-driven breakpoint hits.
	// Atomic because testable macros can fire on worker threads while a test scope is being entered or exited.
	MASSCORE_API extern std::atomic<int32> TestsInProgress;

	// RAII scope that bumps TestsInProgress for its lifetime.
	// Use in tests that exercise runtime validation paths which would otherwise crash or (for Mass breakpoints) trip UE_DEBUG_BREAK() on an attached debugger.
	struct FInProgressTestScope
	{
		FInProgressTestScope()
		{
			++TestsInProgress;
		}

		~FInProgressTestScope()
		{
			--TestsInProgress;
		}

		FInProgressTestScope(const FInProgressTestScope&) = delete;
		FInProgressTestScope& operator=(const FInProgressTestScope&) = delete;
	};
}

#define testableEnsureMsgf(InExpression, InFormat, ... ) \
	(LIKELY(!!(InExpression)) || ([&]() \
		{ \
			if (UNLIKELY(UE::Mass::Test::TestsInProgress > 0)) \
			{ \
				UE_LOG(LogMassTestableEnsures, Warning, InFormat, ##__VA_ARGS__); \
			} \
			else \
			{ \
				ensureMsgf(InExpression, InFormat, ##__VA_ARGS__); \
			} \
		return false; \
		} ()))

#define testableCheckf(InExpression, InFormat, ... ) \
	if (UNLIKELY(UE::Mass::Test::TestsInProgress > 0)) \
	{ \
		if (!(InExpression))\
		{ \
			UE_LOG(LogMassTestableEnsures, Error, InFormat, ##__VA_ARGS__); \
			return; \
		}\
	} \
	else \
	{ \
		checkf(InExpression, InFormat, ##__VA_ARGS__); \
	}

#define testableCheckfReturn(InExpression, ReturnExpression, InFormat, ... ) \
	if (UNLIKELY(UE::Mass::Test::TestsInProgress > 0)) \
	{ \
		if (!(InExpression)) \
		{ \
			UE_LOG(LogMassTestableEnsures, Error, InFormat, ##__VA_ARGS__); \
			ReturnExpression; \
		} \
	} \
	else \
	{ \
		checkf(InExpression, InFormat, ##__VA_ARGS__); \
	}

#else // UE_BUILD_SHIPPING || UE_BUILD_TEST

namespace UE::Mass::Test
{
	struct FInProgressTestScope {};
}

#define testableEnsureMsgf ensureMsgf
#define testableCheckf checkf
#define testableCheckfReturn(InExpression, ReturnValue, InFormat, ... ) checkf(InExpression, InFormat, ##__VA_ARGS__)

#endif
