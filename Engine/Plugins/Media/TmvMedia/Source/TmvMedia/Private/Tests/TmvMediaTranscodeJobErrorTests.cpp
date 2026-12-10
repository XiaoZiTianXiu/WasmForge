// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "Transcoder/ITmvMediaTranscodeJobManager.h"
#include "Transcoder/TmvMediaTranscodeJob.h"

TEST_CLASS(FTmvMediaTranscodeJobErrorMessageTests, "System.Plugins.TmvMedia.TranscodeJob")
{
	/** A job kept out of the editor's job monitor. */
	static UTmvMediaTranscodeJob* MakeDetachedJob()
	{
		UTmvMediaTranscodeJob* Job = NewObject<UTmvMediaTranscodeJob>();
		ITmvMediaTranscodeJobManager::SafeUnregisterTranscodeJob(Job);
		return Job;
	}

	TEST_METHOD(FirstReportedErrorIsKept)
	{
		UTmvMediaTranscodeJob* Job = MakeDetachedJob();
		ASSERT_THAT(IsTrue(Job->GetErrorMessage().IsEmpty()));

		UTmvMediaTranscodeJob::SafeReportError(Job, FText::FromString(TEXT("First")));
		UTmvMediaTranscodeJob::SafeReportError(Job, FText::FromString(TEXT("Second")));

		ASSERT_THAT(IsTrue(Job->bIsError.load()));
		ASSERT_THAT(AreEqual(Job->GetErrorMessage().ToString(), FString(TEXT("First"))));
	}

	TEST_METHOD(StartForgetsThePreviousRunError)
	{
		TestRunner->AddExpectedErrorPlain(TEXT("missing the Frame Producer stage"), EAutomationExpectedErrorFlags::Contains, 1);

		UTmvMediaTranscodeJob* Job = MakeDetachedJob();
		UTmvMediaTranscodeJob::SafeReportError(Job, FText::FromString(TEXT("Previous run")));

		// A job without stages fails to start and reports why.
		ASSERT_THAT(IsFalse(Job->Start(0.0)));
		ASSERT_THAT(AreNotEqual(Job->GetErrorMessage().ToString(), FString(TEXT("Previous run"))));
		ASSERT_THAT(IsFalse(Job->GetErrorMessage().IsEmpty()));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
