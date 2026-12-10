// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "Misc/FrameRate.h"
#include "Misc/Timespan.h"
#include "Utils/TmvMediaTimeUtils.h"

TEST_CLASS(FTmvMediaTimeUtilsTests, "System.Plugins.TmvMedia.TimeUtils")
{
	TEST_METHOD(GetFrameRateFindsTheRateOfAnImpreciseValue)
	{
		using UE::TmvMedia::TimeUtils::GetFrameRate;

		const auto FromDuration = [](double InSeconds)
		{
			return 1.0 / FTimespan::FromSeconds(InSeconds).GetTotalSeconds();
		};

		struct FCase
		{
			const TCHAR* Name;
			double Value;
			FFrameRate Expected;
		};
		const FCase Cases[] =
		{
			{ TEXT("30"), 30.0, FFrameRate(30, 1) },
			{ TEXT("23.976 as a float"), static_cast<float>(24000.0 / 1001.0), FFrameRate(24000, 1001) },
			{ TEXT("29.97 as a float"), static_cast<float>(30000.0 / 1001.0), FFrameRate(30000, 1001) },
			{ TEXT("12.5"), 12.5, FFrameRate(25, 2) },
			{ TEXT("30 from a frame duration"), FromDuration(1.0 / 30.0), FFrameRate(30, 1) },
			{ TEXT("59.94 from a frame duration"), FromDuration(1001.0 / 60000.0), FFrameRate(60000, 1001) },
			{ TEXT("240 from a frame duration"), FromDuration(1.0 / 240.0), FFrameRate(240, 1) },
		};
		for (const FCase& Case : Cases)
		{
			const FFrameRate FrameRate = GetFrameRate(Case.Value);
			ASSERT_THAT(AreEqual(Case.Expected.Numerator, FrameRate.Numerator, Case.Name));
			ASSERT_THAT(AreEqual(Case.Expected.Denominator, FrameRate.Denominator, Case.Name));
		}
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS
