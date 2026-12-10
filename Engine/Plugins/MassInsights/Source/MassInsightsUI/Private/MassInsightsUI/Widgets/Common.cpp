// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common.h"

#include "InsightsCore/Common/TimeUtils.h"

namespace MassInsightsUI
{
	FText FTableCellFormatterTimeHMS::FormatValue(const TOptional<UE::Insights::FTableCellValue>& InValue) const
	{
		if (InValue.IsSet())
		{
			const double Value = InValue.GetValue().Double;
			return FText::FromString(UE::Insights::FormatTimeHMS(Value, UE::Insights::FTimeValue::Microsecond));
		}
		return FText();
	}
}
