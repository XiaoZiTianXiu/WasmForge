// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HomeScreenWeb.h"
#include "Internationalization/Regex.h"
#include "Misc/MessageDialog.h"

#define LOCTEXT_NAMESPACE "HomeScreenWeb"

void UHomeScreenWeb::NavigateTo(EMainSectionMenu InSectionToNavigate)
{
	SectionToNavigate = InSectionToNavigate;

	OnNavigationChangedDelegate.Broadcast(InSectionToNavigate);
}

void UHomeScreenWeb::OpenGettingStartedProject()
{
	OnTutorialProjectRequestedDelegate.Broadcast();
}

void UHomeScreenWeb::OpenWebPage(const FString& InURL) const
{
	const FString ValidURLRegex = TEXT("^https?://");
	const FRegexPattern URLPattern(ValidURLRegex, ERegexPatternFlags::CaseInsensitive);
	FRegexMatcher URLMatcher(URLPattern, InURL);

	if (URLMatcher.FindNext())
	{
		OnOpenLinkDelegate.Broadcast(InURL);
	}
	else
	{
		const FText ErrorText = FText::Format(LOCTEXT("LaunchingURLNotValid", "URL is not valid:\n {0}"), FText::FromString(InURL));
		FMessageDialog::Open(EAppMsgType::Ok, ErrorText);
	}
}

#undef LOCTEXT_NAMESPACE
