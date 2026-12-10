// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/LazyObjectPathResolver.h"

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Logging/LogMacros.h"
#include "Logging/StructuredLog.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace UE::LazyObjectPathResolver::Private
{
#if WITH_EDITOR
	UE_PRIVATE_DEFINE_LOG_CATEGORY(LogLazyObjectPath, Log, All);

	static TMap<FGuid, FSoftObjectPath> GGuidToPath;
	static const TCHAR* const SectionName = TEXT("LazyObjectGuidMap");
	static const TCHAR* const DefaultIniFilename = TEXT("LazyObjectGuidMap.ini");
	static const TCHAR* const CommandLineSwitch = TEXT("LazyObjectGuidMap=");

	static bool LoadFromIni(const FString& IniFilename)
	{
		FConfigFile ConfigFile;
		ConfigFile.Read(IniFilename);

		const FConfigSection* Section = ConfigFile.FindSection(SectionName);
		if (!Section || Section->Num() == 0)
		{
			UE_LOGFMT(LogLazyObjectPath, Display,
				"No [{Section}] section found in {File}; resolver will be empty.",
				SectionName, IniFilename);
			return false;
		}

		GGuidToPath.Reserve(GGuidToPath.Num() + Section->Num());

		int32 ParseFailures = 0;
		int32 Duplicates = 0;

		for (FConfigSection::TConstIterator It(*Section); It; ++It)
		{
			const FString GuidString = It.Key().ToString();

			FGuid Guid;
			if (!FGuid::Parse(GuidString, Guid))
			{
				UE_LOGFMT(LogLazyObjectPath, Error,
					"Skipping malformed GUID key '{GuidKey}' in {File}",
					GuidString, IniFilename);
				++ParseFailures;
				continue;
			}

			const FString& PathString = It.Value().GetValue();
			if (PathString.IsEmpty())
			{
				UE_LOGFMT(LogLazyObjectPath, Error,
					"Skipping empty path for GUID {Guid} in {File}",
					GuidString, IniFilename);
				++ParseFailures;
				continue;
			}

			FSoftObjectPath SoftPath(PathString);
			if (!SoftPath.IsValid())
			{
				UE_LOGFMT(LogLazyObjectPath, Error,
					"Skipping malformed path '{Path}' for GUID {Guid} in {File}",
					PathString, GuidString, IniFilename);
				++ParseFailures;
				continue;
			}

			if (FSoftObjectPath* Existing = GGuidToPath.Find(Guid))
			{
				UE_LOGFMT(LogLazyObjectPath, Warning,
					"Duplicate GUID {Guid} in {File}; keeping first-seen path '{ExistingPath}' (ignoring '{IgnoredPath}').",
					GuidString, IniFilename, Existing->ToString(), PathString);
				++Duplicates;
				continue;
			}

			GGuidToPath.Add(Guid, MoveTemp(SoftPath));
		}

		UE_LOGFMT(LogLazyObjectPath, Display,
			"Loaded {Count} mappings from {File} (parse failures: {ParseFailures}, duplicates skipped: {Duplicates})",
			GGuidToPath.Num(), IniFilename, ParseFailures, Duplicates);
		return true;
	}
#endif
}

bool FLazyObjectPathResolver::Initialize()
{
	static bool bIsInitialized = 
#if WITH_EDITOR
	[]()
	{
		using namespace UE::LazyObjectPathResolver::Private;
		FString IniPath;
		if (!FParse::Value(FCommandLine::Get(), CommandLineSwitch, IniPath) || IniPath.IsEmpty())
		{
			IniPath = FPaths::ProjectConfigDir() / DefaultIniFilename;
		}

		if (FPaths::FileExists(IniPath))
		{
			return LoadFromIni(IniPath);
		}
		else
		{
			UE_LOGFMT(LogLazyObjectPath, Verbose,
					  "LazyObjectGuidMap ini not found at {File}; resolver will be empty.",
					  IniPath);
		}
		return false;
	}();
#else
	false;
#endif
	return bIsInitialized;
}

bool FLazyObjectPathResolver::TryResolve(const FGuid& InGuid, FSoftObjectPath& OutPath)
{
	using namespace UE::LazyObjectPathResolver::Private;

	if (!Initialize())
	{
		return false;
	}
#if WITH_EDITOR
	if (const FSoftObjectPath* Found = GGuidToPath.Find(InGuid))
	{
		OutPath = *Found;
		return true;
	}

	// Couldn't resolve. Surface incomplete/missing mappings while migrating persistent data.
	// A null/zero GUID is a genuinely empty reference, not a missing mapping, so don't warn for it.
	if (InGuid.IsValid())
	{
		if (GGuidToPath.IsEmpty())
		{
			UE_LOGFMT(LogLazyObjectPath, Warning,
				"No LazyObjectGuidMap is installed; cannot resolve lazy GUID {Guid} to a soft object path.",
				InGuid.ToString(EGuidFormats::DigitsWithHyphens));
		}
		else
		{
			UE_LOGFMT(LogLazyObjectPath, Warning,
				"Lazy GUID {Guid} is not present in the installed LazyObjectGuidMap; cannot resolve it to a soft object path.",
				InGuid.ToString(EGuidFormats::DigitsWithHyphens));
		}
	}
#endif
	return false;
}
