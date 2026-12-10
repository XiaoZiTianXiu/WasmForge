// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/DateTime.h"
#include "Misc/Optional.h"

namespace UE::UnrealCanvasBridge
{
	/** One installed build, as recorded in the install state file (UE::UnrealCanvas::ExternalNames::InstallStateFileName). */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasInstalledVersion
	{
		FString Version;
		FString Sha256;
		FDateTime InstalledAt = FDateTime::MinValue();
	};

	/** Per-version consent. The two tiers are independent: extraction is local and
	 *  cheap, model download is large and networked, and a user may agree to the
	 *  first while refusing the second. */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasConsentRecord
	{
		FString Version;
		bool bServerTier = false;
		bool bModelsTier = false;
	};

	/**
	 * Machine-wide install bookkeeping, stored at <InstallRoot>/<InstallStateFileName>.
	 *
	 * Deliberately NOT in UUnrealCanvasBridgeSettings: that is
	 * Config=EditorPerProjectUserSettings, which would make a user re-consent once
	 * per project for an install that is shared across all of them.
	 */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasInstallState
	{
		TArray<FUnrealCanvasInstalledVersion> Installed;
		TArray<FUnrealCanvasConsentRecord> Consents;

		/** Stage-2 item ids the user left unticked in the consent dialog, so the next
		 *  offer starts with them unticked. Not per version: a model turned down is
		 *  turned down for the releases that follow too. */
		TArray<FString> DeclinedAssetIds;

		bool IsInstalled(const FString& Version) const;
		bool HasConsent(const FString& Version, bool bModelsTier) const;

		/** Grant one tier for one version. Idempotent. */
		void RecordConsent(const FString& Version, bool bModelsTier);

		/** Record a successful install, replacing any prior entry for that version. */
		void RecordInstalled(const FString& Version, const FString& Sha256);
	};

	/** <UserSettingsDir>/<SharedFolderName>/Builds — the install root, and a build search path. */
	UNREALCANVASBRIDGE_API FString GetInstallRoot();

	/**
	 * <UserSettingsDir>/<SharedFolderName>/Assets — where "local"-scope Stage-2 items install.
	 *
	 * A sibling of the build root, not a child of it: everything under the build
	 * root is a candidate build folder to version discovery, and assets outlive the
	 * build that downloaded them anyway.
	 */
	UNREALCANVASBRIDGE_API FString GetAssetsRoot();

	/** <InstallRoot>/<InstallStateFileName> */
	UNREALCANVASBRIDGE_API FString GetInstallStatePath();

	/** Unset only on malformed JSON. A minimal {"schema":1} yields an empty state. */
	UNREALCANVASBRIDGE_API TOptional<FUnrealCanvasInstallState> ParseInstallState(const FString& Json);

	UNREALCANVASBRIDGE_API FString SerializeInstallState(const FUnrealCanvasInstallState& State);

	/** Absent file yields a default-constructed state — that is first run, not an error. */
	UNREALCANVASBRIDGE_API FUnrealCanvasInstallState LoadInstallState();

	UNREALCANVASBRIDGE_API bool SaveInstallState(const FUnrealCanvasInstallState& State);
}
