// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

#include "ModelContextProtocolVersion.generated.h"

#define UE_API MODELCONTEXTPROTOCOL_API

namespace UE::ModelContextProtocol
{
	UENUM()
	enum class EProtocolVersion : uint8
	{
		Version2024_11_05 UMETA(DisplayName="2024-11-05"),
		Version2025_06_18 UMETA(DisplayName="2025-06-18"),
		Version2025_11_25 UMETA(DisplayName="2025-11-25"),
		Version2026_07_28 UMETA(DisplayName="2026-07-28")
	};

	inline constexpr EProtocolVersion DefaultMaximumProtocolVersion = EProtocolVersion::Version2026_07_28;

	/** The compatibility identifier for initialization. */
	inline constexpr const TCHAR* ProtocolVersion = TEXT("2025-11-25");

	enum class EProtocolVersionSelection : uint8
	{
		Initialization,
		RequestMetadata
	};

	struct FProtocolVersionInfo
	{
		EProtocolVersion Version;
		const TCHAR* Identifier;
		const TCHAR* DefaultJsonSchemaDialect;
		EProtocolVersionSelection Selection;
	};

	UE_API TConstArrayView<FProtocolVersionInfo> GetProtocolVersions();
	UE_API const TCHAR* ToString(EProtocolVersion Version);
	UE_API TOptional<EProtocolVersion> ParseProtocolVersion(const FString& Identifier);
	UE_API bool IsProtocolVersionSupported(EProtocolVersion Version, EProtocolVersion MaximumProtocolVersion);
	UE_API TOptional<EProtocolVersion> SelectInitializationProtocolVersion(const FString& RequestedVersion, EProtocolVersion MaximumProtocolVersion);

	/** Protocol versions enabled by MaximumProtocolVersion, ordered newest-first. This list includes request-metadata versions. */
	UE_API TArray<FString> GetEnabledProtocolVersions(EProtocolVersion MaximumProtocolVersion);

	/** Initialization versions supported by the compatibility maximum, ordered newest-first. */
	UE_API const TArray<FString>& GetSupportedProtocolVersions();

	/** Returns the client's initialization version when supported by the compatibility maximum, or its preferred initialization version otherwise. */
	UE_API FString NegotiateProtocolVersion(const FString& ClientRequestedVersion);
}

#undef UE_API
