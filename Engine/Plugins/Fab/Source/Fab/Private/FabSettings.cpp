// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabSettings.h"

#include "FabAuthentication.h"
#include "FabBrowser.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FabSettings)

UFabSettings::UFabSettings()
{
	#if WITH_EDITOR
	for (TFieldIterator<FProperty> It(GetClass()); It; ++It)
	{
		FProperty* Property = *It;
		if (Property && Property->GetMetaData(TEXT("DevOnly")).ToBool())
		{
			Property->SetMetaData(TEXT("Category"), TEXT("HiddenProperties"));
		}
	}
	#endif
}

void UFabSettings::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UFabSettings, CacheDirectoryPath))
		{
			if (!FPaths::DirectoryExists(CacheDirectoryPath.Path) || FPaths::IsRelative(CacheDirectoryPath.Path))
			{
				CacheDirectoryPath = FDirectoryPath { FPlatformProcess::UserTempDir() / FString("FabLibrary") };
			}
		}
		
		SaveConfig();
		
		if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UFabSettings, Environment))
		{
			ApplyEnvironmentChange();
		}
	}
}

bool UFabSettings::SetEnvironment(EFabEnvironment NewEnvironment)
{
	if (NewEnvironment == Environment)
	{
		return false;
	}

	Environment = NewEnvironment;
	SaveConfig();
	ApplyEnvironmentChange();
	return true;
}

void UFabSettings::ApplyEnvironmentChange()
{
	// Where the module never set EOS up - Emporium editors and commandlets - there is nothing to
	// sign out of, and nothing at shutdown would release a platform created here. The API host has
	// already moved; the sign-in follows at the next startup that does set EOS up. Where the
	// platform failed to create, the code below retries it and reopens the Fab tab.
	if (!FabAuthentication::IsSignInEnabled())
	{
		return;
	}

	// Replaced at once rather than after the sign-out, which keeps the old platform alive until its
	// logout and delete have run. Waiting would leave the API host already on the new environment
	// while the old session's token was still the one handed out.
	FabAuthentication::DeletePersistentAuth();
	FabAuthentication::Init();
	FFabBrowser::OpenURL();
}

FString UFabSettings::GetUrlFromEnvironment() const
{
	switch (Environment)
	{
	default:
		// fall through
	case EFabEnvironment::McpTest:
		// fall through
	case EFabEnvironment::Prod:
		// The bare domain, deliberately. This is the browser origin, and FFabBrowser's URL
		// matching is built around it - GetMatchingFabBaseUrl adds the www itself and so double
		// prefixes any base that already carries one. It is also the CEF cookie origin, so
		// changing it would orphan the cookies already set on fab.com. The REST paths need the
		// www host instead: see GetApiUrlFromEnvironment.
		return TEXT("https://fab.com");
	case EFabEnvironment::Gamedev:
		return TEXT("https://fab-public.cceb.dev.use1a.on.epicgames.com");
	case EFabEnvironment::Local:
		return TEXT("https://local-fab.on.epicgames.com");
	}
}

FString UFabSettings::GetApiUrlFromEnvironment() const
{
	switch (Environment)
	{
	default:
		// fall through
	case EFabEnvironment::McpTest:
		// fall through
	case EFabEnvironment::Prod:
		// Must be the www host. The REST paths are not routed on the bare domain at all - they
		// return 404 with no redirect, before authentication is even considered. Browser
		// navigation is unaffected either way, because fab.com redirects HTML requests.
		return TEXT("https://www.fab.com");
	case EFabEnvironment::Gamedev:
		return TEXT("https://www.fab-public.cceb.dev.use1a.on.epicgames.com");
	case EFabEnvironment::Local:
		// Local serves the API from the same host the browser uses.
		return GetUrlFromEnvironment();
	}
}
