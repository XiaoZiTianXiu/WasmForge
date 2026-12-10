// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Internationalization/Text.h"
#include "MediaFeatures.h"
#include "Subsystems/EngineSubsystem.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "MediaSubsystem.generated.h"

class UMediaSource;


/** A registered media player plugin. */
USTRUCT(meta = (PythonType))
struct FMediaPlayerPluginInfo
{
	GENERATED_BODY()

	/** The name a media source or a Media Player uses to request this plugin as its desired player. */
	UPROPERTY(meta = (PythonReadOnly))
	FName Name;

	UPROPERTY(meta = (PythonReadOnly))
	FText DisplayName;

	/** Platform names as in the platform ini files, i.e. "Windows". */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> Platforms;

	UPROPERTY(meta = (PythonReadOnly))
	bool bSupportsRunningPlatform = false;

	/** Without the leading dot. Empty if the plugin does not report them. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> FileExtensions;

	/** Empty if the plugin does not report them. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> UriSchemes;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<EMediaFeature> Features;
};


/** How one media player plugin answered a URL. */
USTRUCT(meta = (PythonType))
struct FMediaPlayerPluginPlayability
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FName PlayerName;

	/** A plugin that does not support the running platform is not asked, and scores 0. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bSupportsRunningPlatform = false;

	/** 0 if the plugin cannot play the URL; higher is more confident. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 ConfidenceScore = 0;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FText> Warnings;

	/** Why the plugin cannot play the URL, when it says. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FText> Errors;
};


/** Which media player plugins can play a URL, and which one opening it would use. */
USTRUCT(meta = (PythonType))
struct FMediaPlayerProbeResult
{
	GENERATED_BODY()

	/** The URL the plugins were asked about. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Url;

	/** Every registered plugin, best candidate first. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FMediaPlayerPluginPlayability> Plugins;

	/** The plugin requested by name, or None. A requested plugin is used without asking whether it can play the URL. */
	UPROPERTY(meta = (PythonReadOnly))
	FName DesiredPlayerName;

	/** The plugin opening the URL would use, or None if no plugin would be used. */
	UPROPERTY(meta = (PythonReadOnly))
	FName SelectedPlayerName;
};


/**
 * Lists the media player plugins, and tells which of them can play a media and which one opening it would use.
 * Also registers "stat MediaPlayers", which shows the playback info of every media player with media open.
 */
UCLASS()
class UMediaSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	//~ Begin USubsystem
	/** Registers "stat MediaPlayers" once the engine is initialized, in non-Shipping builds. */
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** Unregisters "stat MediaPlayers". */
	virtual void Deinitialize() override;
	//~ End USubsystem


	/** Every registered media player plugin, including those that do not support the running platform. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|Players")
	TArray<FMediaPlayerPluginInfo> ListPlayerPlugins() const;

	/**
	 * Ask every media player plugin whether it can play a URL.
	 *
	 * @param Url The media URL including its scheme, i.e. "file://D:/Movies/Clip.mp4". Plugins reject a plain file path.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Media|Players")
	FMediaPlayerProbeResult ProbeUrl(const FString& Url) const;

	/**
	 * Ask every media player plugin whether it can play a media source, with the source's options and desired player.
	 * A desired player set on a Media Player is not taken into account.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Media|Players")
	FMediaPlayerProbeResult ProbeSource(const UMediaSource* MediaSource) const;

private:
	/**
	 * Adds "stat MediaPlayers" to the engine stats. Called once the engine is initialized, so the stat comes after the
	 * engine's own: UEngine::RemoveEngineStat cannot remove the first stat of the list.
	 */
	void RegisterStatMediaPlayers();

	/** UEngine::RemoveEngineStat must only be called for a registered stat. */
	bool bIsStatMediaPlayersRegistered = false;

	/** Registration waiting for the engine to finish initializing. */
	FDelegateHandle PostEngineInitHandle;
};
