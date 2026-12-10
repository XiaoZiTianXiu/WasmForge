// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WECommon.h"
#include "Framework/Application/SlateApplication.h"
#include "Logging/LogMacros.h"
#include "WELog.h"
#include "WHRefCache.h"
#include "Widgets/SWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace UE::WidgetExecutor::Private
{
	FString DescribeWidget(const SWidget& Widget)
	{
		static const FLazyName TextBlockType("STextBlock");
		constexpr int32 MaxDescribedTextLength = 64;

		const FName WidgetType = Widget.GetType();
		FString Description = WidgetType.ToString();
		if (WidgetType == TextBlockType)
		{
			FString Text = static_cast<const STextBlock&>(Widget).GetText().ToString();
			if (Text.Len() > MaxDescribedTextLength)
			{
				Text.LeftInline(MaxDescribedTextLength);
				Text += TEXT("...");
			}
			Description += FString::Printf(TEXT(" \"%s\""), *Text);
		}
		return Description;
	}

	TSharedPtr<SWidget> ResolveRef(FName Ref, FString& OutReason)
	{
		if (Ref.IsNone())
		{
			OutReason = TEXT("no Ref was given; pass a Ref from a Widget Finder query result");
			return nullptr;
		}

		TSharedPtr<SWidget> Widget = UE::WidgetHelper::FWidgetRefCache::Get().ResolveRef(Ref);
		if (!Widget.IsValid())
		{
			OutReason = FString::Printf(
				TEXT("could not resolve ref '%s' -- it is unknown or its widget was destroyed; query again for a fresh ref"),
				*Ref.ToString());
		}
		return Widget;
	}

	bool IsSlateRunning(FString& OutReason)
	{
		if (!FSlateApplication::IsInitialized())
		{
			OutReason = TEXT("Slate is not running, so there are no widgets to act on");
			return false;
		}
		return true;
	}

	TOptional<FString> CheckSecondsInRange(const TCHAR* FieldName, double Seconds, double MaxSeconds)
	{
		// Written so that NaN is refused too.
		if (Seconds >= 0.0 && Seconds <= MaxSeconds)
		{
			return {};
		}
		return FString::Printf(TEXT("%s %g is out of range; it must be 0..%g"), FieldName, Seconds, MaxSeconds);
	}

	void LogRefusal(const TCHAR* Tool, FName Target, const FString& Reason)
	{
		UE_LOGF(LogWidgetExecutor, Log, "%ls refused on '%ls': %ls", Tool, *Target.ToString(), *Reason);
	}
}
