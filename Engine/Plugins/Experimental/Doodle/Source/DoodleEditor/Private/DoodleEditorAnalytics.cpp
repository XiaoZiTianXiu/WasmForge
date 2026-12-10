// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleEditorAnalytics.h"
#include "AnalyticsEventAttribute.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "EngineAnalytics.h"
#include "IAnalyticsProviderET.h"
#include "UObject/NameTypes.h"

namespace UE::Doodle
{
namespace Analytics
{
namespace Private
{
namespace
{

bool CanRecord()
{
	return FEngineAnalytics::IsAvailable() && !GIsAutomationTesting;
}

} // Anonymous namespace
} // Private

void RecordStarted(const FString& InContext)
{
	if (Private::CanRecord())
	{
		FEngineAnalytics::GetProvider().RecordEvent(TEXT("Editor.Usage.Doodle.Started"), TEXT("Context"), InContext);
	}
}

void RecordShared(FName InShareTargetName, const FString& InContext)
{
	if (Private::CanRecord())
	{
		FEngineAnalytics::GetProvider().RecordEvent(TEXT("Editor.Usage.Doodle.Shared"), MakeAnalyticsEventAttributeArray(
			TEXT("Target"), InShareTargetName.ToString(),
			TEXT("Context"), InContext));
	}
}

void RecordClearAll(const FString& InContext)
{
	if (Private::CanRecord())
	{
		FEngineAnalytics::GetProvider().RecordEvent(TEXT("Editor.Usage.Doodle.ClearAll"), TEXT("Context"), InContext);
	}
}

void RecordLoadWorldBookmark()
{
	if (Private::CanRecord())
	{
		FEngineAnalytics::GetProvider().RecordEvent(TEXT("Editor.Usage.Doodle.LoadWorldBookmark"));
	}
}

} // Analytics
} // UE::Doodle
