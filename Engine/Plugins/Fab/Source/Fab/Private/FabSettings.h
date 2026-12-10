// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "UObject/SoftObjectPath.h"

#include "FabSettings.generated.h"

UENUM()
enum class EFabEnvironment : uint8
{
	Prod UMETA(DisplayName = "Prod"),
	Gamedev UMETA(DisplayName = "Gamedev"),
	Local UMETA(DisplayName = "Local"),
	/** Prod, except that the agents routes the MCP tools call go to the live origin. For testing the MCP tools. */
	McpTest UMETA(DisplayName = "MCP Test"),
};

UENUM()
enum class EFabPreferredFormats : uint8
{
	GLTF UMETA(DisplayName = "gltf / glb"),
	FBX UMETA(DisplayName = "fbx"),
};

UENUM()
enum class EFabExperienceMode : uint8
{
	Standard UMETA(DisplayName = "Standard"),
	Performance UMETA(DisplayName = "Performance"),
};

UENUM()
enum class EFabPreferredQualityTier : uint8
{
	Low UMETA(DisplayName = "low"),
	Medium UMETA(DisplayName = "medium"),
	High UMETA(DisplayName = "high"),
	Raw UMETA(DisplayName = "raw")
};

UCLASS(config=EditorPerProjectUserSettings, hideCategories=HiddenProperties)
class UFabSettings : public UObject
{
	GENERATED_BODY()

public:
	UFabSettings();

	/** Frontend used by the Fab plugin (reopen the tab to see the change) */
	UPROPERTY(config, EditAnywhere, Category=Frontend, meta=(DevOnly=true))
	EFabEnvironment Environment = EFabEnvironment::Prod;

	/** Custom auth token used when it's non-empty */
	UPROPERTY(config, EditAnywhere, Category=Frontend, meta=(DevOnly=true))
	FString CustomAuthToken;

	/** Experience mode: Standard uses OSR rendering, Performance uses native rendering (Windows only; Mac uses a single OSR tab) */
	UPROPERTY(config, EditAnywhere, Category=General)
	EFabExperienceMode ExperienceMode = EFabExperienceMode::Standard;

	/** Enable chrome debug options - default is false */
	UPROPERTY(config, EditAnywhere, Category = General)
	bool bEnableDebugOptions = false;

	/** Path to the local library */
	UPROPERTY(config, EditAnywhere, Category = General)
	FDirectoryPath CacheDirectoryPath { FPlatformProcess::UserTempDir() / FString("FabLibrary") };
	
	/** Cache directory */
	UPROPERTY(config, VisibleAnywhere, Category = General)
	FString CacheDirectorySize;

	/** Preferred default format */
	/* The preferred format will always be selected, if not available, the best available format for the product will be chosen. */
	UPROPERTY(config, VisibleAnywhere, Category = ProductFormats, meta=(DevOnly=true))
	FString ProductFormatsSectionSubText = "";

	/** Preferred default format */
	UPROPERTY(config, EditAnywhere, Category = ProductFormats, meta=(DevOnly=true))
	EFabPreferredFormats PreferredDefaultFormat = EFabPreferredFormats::GLTF;
	
	/** Preferred default quality for MS assets */
	UPROPERTY(config, EditAnywhere, Category = Megascans)
	EFabPreferredQualityTier PreferredQualityTier = EFabPreferredQualityTier::Medium;

	virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;

	/**
	 * Switches to another environment for the rest of this session and saves the choice.
	 *
	 * Use this rather than assigning Environment. The sign-in is tied to one environment - its EOS
	 * deployment and backend - so a bare assignment moves the API host while the signed-in token
	 * still belongs to the old environment, and every authenticated request fails until a restart.
	 * This signs out and re-creates the EOS platform, as the settings panel does. In an editor that
	 * never set EOS up - Emporium editors and commandlets - there is no platform to re-create: the
	 * API host still moves at once, and the sign-in follows at the next startup that sets EOS up.
	 *
	 * @return false, changing nothing, when NewEnvironment is already the current one.
	 */
	bool SetEnvironment(EFabEnvironment NewEnvironment);

	/**
	 * The browser origin for the current environment. Use this for anything
	 * the embedded browser loads or matches against. Prod returns the bare domain: FFabBrowser's
	 * URL matching assumes no www, and this is also the CEF cookie origin.
	 */
	FString GetUrlFromEnvironment() const;

	/**
	 * The API host for the current environment. Use this for the native REST clients - /p/agents and
	 * /e/. Prod and Gamedev serve those paths on the www host, Local on the browser host.
	 */
	FString GetApiUrlFromEnvironment() const;

private:
	/** Signs out and re-creates the EOS platform for the environment now in Environment. */
	void ApplyEnvironmentChange();
};
