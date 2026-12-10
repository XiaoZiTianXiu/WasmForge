// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolVersion.h"

#include "Containers/StringView.h"

namespace UE::ModelContextProtocol
{
	namespace Private
	{
		// Catalogue order selects the initialization fallback without inferring compatibility from enum values or date strings.
		static constexpr FProtocolVersionInfo ProtocolVersions[] = {
			{EProtocolVersion::Version2026_07_28, TEXT("2026-07-28"), TEXT("https://json-schema.org/draft/2020-12/schema"), EProtocolVersionSelection::RequestMetadata},
			{EProtocolVersion::Version2025_11_25, ProtocolVersion, TEXT("https://json-schema.org/draft/2020-12/schema"), EProtocolVersionSelection::Initialization},
			{EProtocolVersion::Version2025_06_18, TEXT("2025-06-18"), TEXT("http://json-schema.org/draft-07/schema#"), EProtocolVersionSelection::Initialization},
			{EProtocolVersion::Version2024_11_05, TEXT("2024-11-05"), TEXT("http://json-schema.org/draft-07/schema#"), EProtocolVersionSelection::Initialization},
		};

		const FProtocolVersionInfo* GetPreferredInitializationVersion(EProtocolVersion MaximumProtocolVersion)
		{
			for (const FProtocolVersionInfo& Entry : ProtocolVersions)
			{
				if (IsProtocolVersionSupported(Entry.Version, MaximumProtocolVersion) && Entry.Selection == EProtocolVersionSelection::Initialization)
				{
					return &Entry;
				}
			}
			return nullptr;
		}
	}

	TConstArrayView<FProtocolVersionInfo> GetProtocolVersions()
	{
		return Private::ProtocolVersions;
	}

	const TCHAR* ToString(EProtocolVersion Version)
	{
		for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
		{
			if (Entry.Version == Version)
			{
				return Entry.Identifier;
			}
		}
		checkNoEntry();
		return TEXT("");
	}

	TOptional<EProtocolVersion> ParseProtocolVersion(const FString& Identifier)
	{
		for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
		{
			if (FStringView(Identifier).Equals(FStringView(Entry.Identifier), ESearchCase::CaseSensitive))
			{
				return Entry.Version;
			}
		}
		return {};
	}

	bool IsProtocolVersionSupported(EProtocolVersion Version, EProtocolVersion MaximumProtocolVersion)
	{
		bool bReachedMaximumProtocolVersion = false;
		for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
		{
			bReachedMaximumProtocolVersion |= Entry.Version == MaximumProtocolVersion;
			if (Entry.Version == Version)
			{
				return bReachedMaximumProtocolVersion;
			}
		}
		return false;
	}

	TOptional<EProtocolVersion> SelectInitializationProtocolVersion(const FString& RequestedVersion, EProtocolVersion MaximumProtocolVersion)
	{
		for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
		{
			if (!IsProtocolVersionSupported(Entry.Version, MaximumProtocolVersion) || Entry.Selection != EProtocolVersionSelection::Initialization)
			{
				continue;
			}
			if (FStringView(RequestedVersion).Equals(FStringView(Entry.Identifier), ESearchCase::CaseSensitive))
			{
				return Entry.Version;
			}
		}
		const FProtocolVersionInfo* PreferredVersion = Private::GetPreferredInitializationVersion(MaximumProtocolVersion);
		return PreferredVersion ? TOptional<EProtocolVersion>(PreferredVersion->Version) : TOptional<EProtocolVersion>();
	}

	TArray<FString> GetEnabledProtocolVersions(EProtocolVersion MaximumProtocolVersion)
	{
		TArray<FString> Versions;
		for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
		{
			if (IsProtocolVersionSupported(Entry.Version, MaximumProtocolVersion))
			{
				Versions.Add(Entry.Identifier);
			}
		}
		return Versions;
	}

	const TArray<FString>& GetSupportedProtocolVersions()
	{
		static const TArray<FString> Versions = []
		{
			TArray<FString> InitializationVersions;
			for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
			{
				if (IsProtocolVersionSupported(Entry.Version, DefaultMaximumProtocolVersion) && Entry.Selection == EProtocolVersionSelection::Initialization)
				{
					InitializationVersions.Add(Entry.Identifier);
				}
			}
			return InitializationVersions;
		}();
		return Versions;
	}

	FString NegotiateProtocolVersion(const FString& ClientRequestedVersion)
	{
		const TOptional<EProtocolVersion> SelectedVersion = SelectInitializationProtocolVersion(ClientRequestedVersion, DefaultMaximumProtocolVersion);
		return SelectedVersion.IsSet() ? ToString(SelectedVersion.GetValue()) : TEXT("");
	}

}
