// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EngineSurveyContextProvider.h"

#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"

namespace UE::Survey::EngineSurveyContextProviderHelpers::Private
{
	// Per-OS-user, cross-project tenure persistence (EditorSettings.ini lives in the user's app data).
	// Separate section from UEFN's so the two products keep independent counts.
	const TCHAR* const TenureSection   = TEXT("PolarisSurveys");
	const TCHAR* const SessionCountKey = TEXT("SessionCount");
	const TCHAR* const FirstUseKey     = TEXT("FirstUseUtc");
}

FString FEngineSurveyContextProvider::GetProductTag() const
{
	// The Unreal Editor's product experience in Polaris (survey channel, experience "ue5").
	return TEXT("Product.UE5");
}

void FEngineSurveyContextProvider::RegisterSessionStart()
{
	using namespace UE::Survey::EngineSurveyContextProviderHelpers::Private;

	// Seed first use once.
	FString FirstUse;
	if (!GConfig->GetString(TenureSection, FirstUseKey, FirstUse, GEditorSettingsIni) || FirstUse.IsEmpty())
	{
		GConfig->SetString(TenureSection, FirstUseKey, *FDateTime::UtcNow().ToIso8601(), GEditorSettingsIni);
	}

	// Count this editor session (called once per session by FSurveyManager::Initialize).
	int32 SessionCount = 0;
	GConfig->GetInt(TenureSection, SessionCountKey, SessionCount, GEditorSettingsIni);
	GConfig->SetInt(TenureSection, SessionCountKey, SessionCount + 1, GEditorSettingsIni);

	GConfig->Flush(false, GEditorSettingsIni);
}

int32 FEngineSurveyContextProvider::GetSessionCount() const
{
	using namespace UE::Survey::EngineSurveyContextProviderHelpers::Private;

	int32 SessionCount = 0;
	if (GConfig->GetInt(TenureSection, SessionCountKey, SessionCount, GEditorSettingsIni) && SessionCount > 0)
	{
		return SessionCount;
	}
	return INDEX_NONE; // not yet recorded => omitted from the request
}

int32 FEngineSurveyContextProvider::GetDaysSinceFirstUse() const
{
	using namespace UE::Survey::EngineSurveyContextProviderHelpers::Private;

	FString FirstUse;
	FDateTime FirstUseTime;
	if (GConfig->GetString(TenureSection, FirstUseKey, FirstUse, GEditorSettingsIni)
		&& !FirstUse.IsEmpty()
		&& FDateTime::ParseIso8601(*FirstUse, FirstUseTime))
	{
		return FMath::Max(0, static_cast<int32>((FDateTime::UtcNow() - FirstUseTime).GetDays()));
	}
	return INDEX_NONE; // not yet recorded => omitted from the request
}

FSurveyTargetingParameters FEngineSurveyContextProvider::GetTargetingParameters() const
{
	FSurveyTargetingParameters Params;

	// Required: drives Polaris content localization.
	Params.Language = FInternationalization::Get().GetCurrentCulture()->GetName();

	// Required: consent flags. Same interim values as UEFN until a real consent source exists (FORT-1121770).
	Params.AllowedContentTypes = { TEXT("marketing"), TEXT("functional") };

	// Base OS name (Windows/Mac/Linux). IniPlatformName so editor builds report "Windows", not "WindowsEditor".
	Params.Platform = FString(FPlatformProperties::IniPlatformName());

	// Client-persisted tenure for Polaris conditions (e.g. Days Since First Use < N). INDEX_NONE => omitted.
	Params.SessionCount = GetSessionCount();
	Params.DaysSinceFirstUse = GetDaysSinceFirstUse();

	// Survey eligibility requires false. Client-supplied for now (FORT-1121770: derive server-side later).
	Params.bIsInternalEpicUser = false;

	return Params;
}