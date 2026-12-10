// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "WETypes.h"

#include <type_traits>

class SWidget;

namespace UE::WidgetExecutor::Private
{
	/** Short identification of a widget for refusal reasons: its type, plus text block text truncated. */
	FString DescribeWidget(const SWidget& Widget);

	/** The live widget for Ref, or null with OutReason saying whether the ref is empty, unknown or dead. */
	TSharedPtr<SWidget> ResolveRef(FName Ref, FString& OutReason);

	/** True when Slate is running, else false with OutReason filled. */
	bool IsSlateRunning(FString& OutReason);

	/** The longest a tool holds an input or waits, in seconds. */
	constexpr double MaxHoldSeconds = 60.0;

	/** Why Seconds is refused as the request field FieldName, or unset when it is in 0..MaxSeconds. NaN is refused too. */
	TOptional<FString> CheckSecondsInRange(const TCHAR* FieldName, double Seconds, double MaxSeconds = MaxHoldSeconds);

	/** Logs a refusal. Every refused call goes through here so the log reads as one stream. */
	void LogRefusal(const TCHAR* Tool, FName Target, const FString& Reason);

	/**
	 * A refused response of type TResponse carrying Reason, logged as a refusal of Tool on Target. Input responses
	 * report Result Refused, the others bSuccess false.
	 */
	template <typename TResponse>
	TResponse Refuse(const TCHAR* Tool, FName Target, const FString& Reason)
	{
		LogRefusal(Tool, Target, Reason);

		TResponse Response;
		if constexpr (std::is_base_of_v<FWidgetExecutorInputResponse, TResponse>)
		{
			Response.Result = EWidgetExecutorInputResult::Refused;
		}
		else
		{
			Response.bSuccess = false;
		}
		Response.ErrorMessage = FText::AsCultureInvariant(Reason);
		return Response;
	}
}
