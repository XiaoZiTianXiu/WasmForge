// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkDebugCurveNodeBase.h"

#include "LiveLinkDebuggerSettings.h"

	FLiveLinkDebugCurveNodeBase::FLiveLinkDebugCurveNodeBase(FName InCurveName, float InCurveValue)
		: CurveName(InCurveName)
		, CurveValue(InCurveValue)
	{}

	FSlateColor FLiveLinkDebugCurveNodeBase::GetCurveFillColor() const
	{
		const ULiveLinkDebuggerSettings* UISettings = GetDefault<ULiveLinkDebuggerSettings>(ULiveLinkDebuggerSettings::StaticClass());
		if (UISettings)
		{
			return UISettings->GetBarColorForCurveValue(CurveValue);
		}

		return FSlateColor(FLinearColor::Red);
	}
