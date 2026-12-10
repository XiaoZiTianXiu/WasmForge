// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolSettings.h"

#include "CoreGlobals.h"
#include "HttpPath.h"
#include "Misc/CommandLine.h"
#include "ModelContextProtocol.h"
#include "ModelContextProtocolUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModelContextProtocolSettings)

FString UE::ModelContextProtocol::GetServerUrlPath()
{
	return GetDefault<UModelContextProtocolSettings>()->ServerUrlPath;
}

uint32 UE::ModelContextProtocol::GetServerPortNumber()
{
	uint32 Port = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("ModelContextProtocolPort="), Port))
	{
		if (Port >= 1 && Port <= 65535)
		{
			return Port;
		}
		UE_LOGF(LogModelContextProtocol, Warning, "Invalid command-line port %u. Must be 1-65535. Falling back to settings.", Port);
	}

	return GetDefault<UModelContextProtocolSettings>()->ServerPortNumber;
}

bool UE::ModelContextProtocol::ShouldAutoStartServer()
{
	if (FParse::Param(FCommandLine::Get(), TEXT("ModelContextProtocolStartServer")))
	{
		return true;
	}

	if (FParse::Param(FCommandLine::Get(), TEXT("StartModelContextProtocolServer")))
	{
		static bool bDeprecationWarned = false;
		if (!bDeprecationWarned)
		{
			bDeprecationWarned = true;
			UE_LOGF(LogModelContextProtocol, Warning, "-StartModelContextProtocolServer is deprecated; use -ModelContextProtocolStartServer instead.");
		}
		return true;
	}

	// Config-driven auto-start is for interactive sessions only. A commandlet (e.g. cook)
	// would race a concurrently running editor for the listen port, and the resulting
	// bind-failure error fails the commandlet. Commandlets that want the server must opt
	// in explicitly via -ModelContextProtocolStartServer.
	if (IsRunningCommandlet())
	{
		UE_LOGF(LogModelContextProtocol, Log, "Auto-start skipped when running as a commandlet. Pass -ModelContextProtocolStartServer to override");
		return false;
	}

	return GetDefault<UModelContextProtocolSettings>()->bAutoStartServer;
}

const TArray<FString>& UE::ModelContextProtocol::GetAdditionalAllowedOrigins()
{
	return GetDefault<UModelContextProtocolSettings>()->AdditionalAllowedOrigins;
}

UModelContextProtocolSettings::UModelContextProtocolSettings()
{
	CategoryName = "AgenticWorkflows";
	SectionName = TEXT("Model Context Protocol");
}

UModelContextProtocolProjectSettings::UModelContextProtocolProjectSettings()
{
	CategoryName = "AgenticWorkflows";
	SectionName = TEXT("Model Context Protocol");
}

void UModelContextProtocolSettings::EnforceValidServerUrlPath(FString& InOutPath)
{
	if (!FHttpPath(InOutPath).IsValidPath())
	{
		UE_LOGF(LogModelContextProtocol, Warning, "ServerUrlPath '%ls' is not a valid HTTP path; falling back to '%ls'.", *InOutPath, UE::ModelContextProtocol::DefaultServerUrlPath);
		InOutPath = UE::ModelContextProtocol::DefaultServerUrlPath;
	}
}

void UModelContextProtocolSettings::EnforceValidAdditionalAllowedOrigins(TArray<FString>& InOutOrigins)
{
	for (int32 Index = InOutOrigins.Num() - 1; Index >= 0; --Index)
	{
		const FString Original = InOutOrigins[Index];
		const FString TrimmedOrigin = UE::ModelContextProtocol::TrimOriginForConfiguration(Original);

		if (TrimmedOrigin.IsEmpty() && Original.TrimStartAndEnd().IsEmpty())
		{
			InOutOrigins[Index] = TrimmedOrigin;
			continue;
		}

		FString Host;
		FString NormalizedOrigin;
		if (!UE::ModelContextProtocol::TryParseBareOrigin(TrimmedOrigin, Host, NormalizedOrigin))
		{
			UE_LOGF(LogModelContextProtocol, Warning, "AdditionalAllowedOrigins entry '%ls' is not a scheme://host[:port] origin and was removed. A browser sends its Origin in that form, so an entry in any other form can never match.", *Original);
			InOutOrigins.RemoveAt(Index);
			continue;
		}

		InOutOrigins[Index] = NormalizedOrigin;
	}
}

void UModelContextProtocolSettings::PostInitProperties()
{
	Super::PostInitProperties();

	EnforceValidServerUrlPath(ServerUrlPath);
	EnforceValidAdditionalAllowedOrigins(AdditionalAllowedOrigins);
}

void UModelContextProtocolSettings::PostReloadConfig(FProperty* PropertyThatWasLoaded)
{
	Super::PostReloadConfig(PropertyThatWasLoaded);

	EnforceValidServerUrlPath(ServerUrlPath);
	EnforceValidAdditionalAllowedOrigins(AdditionalAllowedOrigins);
}

#if WITH_EDITOR
void UModelContextProtocolSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Don't fight the user while they are still typing - only act on the final value.
	if (PropertyChangedEvent.ChangeType == EPropertyChangeType::Interactive)
	{
		return;
	}

	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UModelContextProtocolSettings, ServerUrlPath))
	{
		EnforceValidServerUrlPath(ServerUrlPath);
	}
	else if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UModelContextProtocolSettings, AdditionalAllowedOrigins))
	{
		EnforceValidAdditionalAllowedOrigins(AdditionalAllowedOrigins);
	}
}
#endif
