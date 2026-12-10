// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFReport.h"
#include "MTFOpCaptureScope.h"

#include "ModularTest.h"
#include "ModularTestLog.h"
#include "E2E/MTFWireReply.h"

#include "Math/UnrealMathUtility.h"
#include "UObject/Object.h"

namespace UE::MTF::Private
{
	namespace
	{
		thread_local FMTFOpCaptureScope* GActiveScope = nullptr;
	}

	FMTFOpCaptureScope::FMTFOpCaptureScope()
		: Prev(GActiveScope)
	{
		GActiveScope = this;
	}

	FMTFOpCaptureScope::~FMTFOpCaptureScope()
	{
		check(GActiveScope == this);

		if (!Buffer.IsEmpty() && Prev != nullptr)
		{
			Prev->Buffer.Append(MoveTemp(Buffer));
		}

		GActiveScope = Prev;
	}

	TArray<FMTFRemoteFailure> FMTFOpCaptureScope::ConsumeFailures()
	{
		return MoveTemp(Buffer);
	}

	TArray<FMTFRemoteFailure>* FMTFOpCaptureScope::GetActiveBuffer()
	{
		return GActiveScope != nullptr ? &GActiveScope->Buffer : nullptr;
	}

	void FMTFOpCaptureScope::PushFailuresToActiveBuffer(TArray<FMTFRemoteFailure>&& In)
	{
		if (GActiveScope == nullptr || In.IsEmpty())
		{
			return;
		}

		GActiveScope->Buffer.Append(MoveTemp(In));
	}
}

namespace UE::MTF::Report
{
	namespace
	{
		FString FormatLoc(const TCHAR* File, int32 Line, const TCHAR* What)
		{
			return FString::Printf(TEXT("%ls [%ls:%d]"), What, File, Line);
		}

		void PushFailure(EMTFRemoteFailureSeverity Severity, const TCHAR* File, int32 Line, FString Message)
		{
			TArray<FMTFRemoteFailure>* Buffer = UE::MTF::Private::FMTFOpCaptureScope::GetActiveBuffer();
			check(Buffer != nullptr);

			Buffer->Add(FMTFRemoteFailure{ Severity, FString(File), Line, MoveTemp(Message) });
		}

		void LogNoScope(const TCHAR* MacroName, const TCHAR* File, int32 Line, const TCHAR* What)
		{
			UE_LOGF(LogModularTest, Error, "%ls outside any test or op scope: %ls [%ls:%d]", MacroName, What, File, Line);
		}

		template <typename TBuildMsg>
		bool RouteBufferOutcome(bool bPassed, EMTFRemoteFailureSeverity Severity, const TCHAR* File, int32 Line, TBuildMsg&& BuildMsg)
		{
			if (UE::MTF::Private::FMTFOpCaptureScope::GetActiveBuffer() == nullptr)
			{
				return false;
			}

			if (!bPassed)
			{
				PushFailure(Severity, File, Line, BuildMsg());
			}
			return true;
		}
	}

	void AssertTrue(const TCHAR* File, int32 Line, const TCHAR* What, bool Condition)
	{
		if (RouteBufferOutcome(Condition, EMTFRemoteFailureSeverity::Assert, File, Line, [What]{ return FString(What); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertTrue(FormatLoc(File, Line, What), Condition);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_TRUE"), File, Line, What);
	}

	void AssertFalse(const TCHAR* File, int32 Line, const TCHAR* What, bool Condition)
	{
		if (RouteBufferOutcome(!Condition, EMTFRemoteFailureSeverity::Assert, File, Line, [What]{ return FString(What); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertFalse(FormatLoc(File, Line, What), Condition);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_FALSE"), File, Line, What);
	}

	void AssertIsValid(const TCHAR* File, int32 Line, const TCHAR* What, const UObject* Object)
	{
		if (RouteBufferOutcome(IsValid(Object), EMTFRemoteFailureSeverity::Assert, File, Line, [What]{ return FString(What); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertIsValid(FormatLoc(File, Line, What), Object);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_VALID"), File, Line, What);
	}

	void AssertNull(const TCHAR* File, int32 Line, const TCHAR* What, const UObject* Object)
	{
		if (RouteBufferOutcome(Object == nullptr, EMTFRemoteFailureSeverity::Assert, File, Line, [What]{ return FString(What); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertNull(FormatLoc(File, Line, What), Object);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_NULL"), File, Line, What);
	}

	void AssertEqual_Int(const TCHAR* File, int32 Line, const TCHAR* What, int32 Actual, int32 Expected)
	{
		const bool bPassed = (Actual == Expected);
		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Assert, File, Line,
				[What, Actual, Expected]{ return FString::Printf(TEXT("%ls (actual=%d expected=%d)"), What, Actual, Expected); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertEqual_Int(FormatLoc(File, Line, What), Actual, Expected);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_EQUAL_INT"), File, Line, What);
	}

	void AssertEqual_Float(const TCHAR* File, int32 Line, const TCHAR* What, float Actual, float Expected, float Tolerance)
	{
		const bool bPassed = FMath::IsNearlyEqual(Actual, Expected, Tolerance);
		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Assert, File, Line,
				[What, Actual, Expected, Tolerance]{ return FString::Printf(TEXT("%ls (actual=%f expected=%f tolerance=%f)"), What, Actual, Expected, Tolerance); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertEqual_Float(FormatLoc(File, Line, What), Actual, Expected, Tolerance);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_EQUAL_FLOAT"), File, Line, What);
	}

	void AssertEqual_Name(const TCHAR* File, int32 Line, const TCHAR* What, FName Actual, FName Expected)
	{
		const bool bPassed = (Actual == Expected);
		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Assert, File, Line,
				[What, Actual, Expected]{ return FString::Printf(TEXT("%ls (actual=%ls expected=%ls)"), What, *Actual.ToString(), *Expected.ToString()); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertEqual_Name(FormatLoc(File, Line, What), Actual, Expected);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_EQUAL_NAME"), File, Line, What);
	}

	void AssertEqual_String(const TCHAR* File, int32 Line, const TCHAR* What, const FString& Actual, const FString& Expected)
	{
		const bool bPassed = Actual.Equals(Expected);
		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Assert, File, Line,
				[What, &Actual, &Expected]{ return FString::Printf(TEXT("%ls (actual='%ls' expected='%ls')"), What, *Actual, *Expected); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertEqual_String(FormatLoc(File, Line, What), Actual, Expected);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_EQUAL_STRING"), File, Line, What);
	}

	void AssertGreaterThan_Int(const TCHAR* File, int32 Line, const TCHAR* What, int32 Actual, int32 Threshold)
	{
		const bool bPassed = (Actual > Threshold);
		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Assert, File, Line,
				[What, Actual, Threshold]{ return FString::Printf(TEXT("%ls (actual=%d threshold=%d)"), What, Actual, Threshold); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertGreaterThan_Int(FormatLoc(File, Line, What), Actual, Threshold);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_GT_INT"), File, Line, What);
	}

	void AssertLessThan_Int(const TCHAR* File, int32 Line, const TCHAR* What, int32 Actual, int32 Threshold)
	{
		const bool bPassed = (Actual < Threshold);
		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Assert, File, Line,
				[What, Actual, Threshold]{ return FString::Printf(TEXT("%ls (actual=%d threshold=%d)"), What, Actual, Threshold); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertLessThan_Int(FormatLoc(File, Line, What), Actual, Threshold);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_LT_INT"), File, Line, What);
	}

	void AssertGreaterThan_Float(const TCHAR* File, int32 Line, const TCHAR* What, float Actual, float Threshold, float Tolerance)
	{
		const bool bPassed = !FMath::IsNearlyEqual(Actual, Threshold, Tolerance) && (Actual > Threshold);
		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Assert, File, Line,
				[What, Actual, Threshold, Tolerance]{ return FString::Printf(TEXT("%ls (actual=%f threshold=%f tolerance=%f)"), What, Actual, Threshold, Tolerance); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertGreaterThan_Float(FormatLoc(File, Line, What), Actual, Threshold, Tolerance);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_GT_FLOAT"), File, Line, What);
	}

	void AssertLessThan_Float(const TCHAR* File, int32 Line, const TCHAR* What, float Actual, float Threshold, float Tolerance)
	{
		const bool bPassed = !FMath::IsNearlyEqual(Actual, Threshold, Tolerance) && (Actual < Threshold);
		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Assert, File, Line,
				[What, Actual, Threshold, Tolerance]{ return FString::Printf(TEXT("%ls (actual=%f threshold=%f tolerance=%f)"), What, Actual, Threshold, Tolerance); }))
		{
			return;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->AssertLessThan_Float(FormatLoc(File, Line, What), Actual, Threshold, Tolerance);
			return;
		}

		LogNoScope(TEXT("TEST_ASSERT_LT_FLOAT"), File, Line, What);
	}

	bool RequireTrue(const TCHAR* File, int32 Line, const TCHAR* What, bool Condition)
	{
		if (RouteBufferOutcome(Condition, EMTFRemoteFailureSeverity::Require, File, Line, [What]{ return FString(What); }))
		{
			return Condition;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->RequireTrue(FormatLoc(File, Line, What), Condition);
			return Condition;
		}

		LogNoScope(TEXT("TEST_REQUIRE_TRUE"), File, Line, What);
		return false;
	}

	bool RequireFalse(const TCHAR* File, int32 Line, const TCHAR* What, bool Condition)
	{
		if (RouteBufferOutcome(!Condition, EMTFRemoteFailureSeverity::Require, File, Line, [What]{ return FString(What); }))
		{
			return !Condition;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->RequireFalse(FormatLoc(File, Line, What), Condition);
			return !Condition;
		}

		LogNoScope(TEXT("TEST_REQUIRE_FALSE"), File, Line, What);
		return false;
	}

	bool RequireIsValid(const TCHAR* File, int32 Line, const TCHAR* What, const UObject* Object)
	{
		const bool bPassed = IsValid(Object);

		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Require, File, Line, [What]{ return FString(What); }))
		{
			return bPassed;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->RequireIsValid(FormatLoc(File, Line, What), Object);
			return bPassed;
		}

		LogNoScope(TEXT("TEST_REQUIRE_VALID"), File, Line, What);
		return false;
	}

	bool RequireNull(const TCHAR* File, int32 Line, const TCHAR* What, const UObject* Object)
	{
		const bool bPassed = (Object == nullptr);

		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Require, File, Line, [What]{ return FString(What); }))
		{
			return bPassed;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->RequireNull(FormatLoc(File, Line, What), Object);
			return bPassed;
		}

		LogNoScope(TEXT("TEST_REQUIRE_NULL"), File, Line, What);
		return false;
	}

	bool RequireEqual_Int(const TCHAR* File, int32 Line, const TCHAR* What, int32 Actual, int32 Expected)
	{
		const bool bPassed = (Actual == Expected);

		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Require, File, Line,
				[What, Actual, Expected]{ return FString::Printf(TEXT("%ls (actual=%d expected=%d)"), What, Actual, Expected); }))
		{
			return bPassed;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->RequireEqual_Int(FormatLoc(File, Line, What), Actual, Expected);
			return bPassed;
		}

		LogNoScope(TEXT("TEST_REQUIRE_EQUAL_INT"), File, Line, What);
		return false;
	}

	bool RequireEqual_Float(const TCHAR* File, int32 Line, const TCHAR* What, float Actual, float Expected, float Tolerance)
	{
		const bool bPassed = FMath::IsNearlyEqual(Actual, Expected, Tolerance);

		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Require, File, Line,
				[What, Actual, Expected, Tolerance]{ return FString::Printf(TEXT("%ls (actual=%f expected=%f tolerance=%f)"), What, Actual, Expected, Tolerance); }))
		{
			return bPassed;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->RequireEqual_Float(FormatLoc(File, Line, What), Actual, Expected, Tolerance);
			return bPassed;
		}

		LogNoScope(TEXT("TEST_REQUIRE_EQUAL_FLOAT"), File, Line, What);
		return false;
	}

	bool RequireEqual_Name(const TCHAR* File, int32 Line, const TCHAR* What, FName Actual, FName Expected)
	{
		const bool bPassed = (Actual == Expected);

		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Require, File, Line,
				[What, Actual, Expected]{ return FString::Printf(TEXT("%ls (actual=%ls expected=%ls)"), What, *Actual.ToString(), *Expected.ToString()); }))
		{
			return bPassed;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->RequireEqual_Name(FormatLoc(File, Line, What), Actual, Expected);
			return bPassed;
		}

		LogNoScope(TEXT("TEST_REQUIRE_EQUAL_NAME"), File, Line, What);
		return false;
	}

	bool RequireEqual_String(const TCHAR* File, int32 Line, const TCHAR* What, const FString& Actual, const FString& Expected)
	{
		const bool bPassed = Actual.Equals(Expected);

		if (RouteBufferOutcome(bPassed, EMTFRemoteFailureSeverity::Require, File, Line,
				[What, &Actual, &Expected]{ return FString::Printf(TEXT("%ls (actual='%ls' expected='%ls')"), What, *Actual, *Expected); }))
		{
			return bPassed;
		}

		if (UModularTest* Test = UE::MTF::Private::GetActiveMTFTest())
		{
			Test->RequireEqual_String(FormatLoc(File, Line, What), Actual, Expected);
			return bPassed;
		}

		LogNoScope(TEXT("TEST_REQUIRE_EQUAL_STRING"), File, Line, What);
		return false;
	}
}
