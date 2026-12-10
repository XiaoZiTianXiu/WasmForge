// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"

#include "TerminalSettings.generated.h"

UCLASS(MinimalAPI, config=EditorPerProjectUserSettings, meta=(DisplayName="Terminal"))
class UTerminalSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:

	/** Path to the shell executable. Leave empty to use the system default (COMSPEC on Windows, SHELL on Unix). */
	UPROPERTY(Config, EditAnywhere, Category="Terminal")
	FString ShellExecutablePath;

	/** Font filename stem (without extension) as found in the system Fonts directory, e.g. "consola" for Consolas. */
	UPROPERTY(Config, EditAnywhere, Category="Terminal")
	FString FontFamily = TEXT("CascadiaMono");

	/** Extra fallback font filename stems (as found in the system Fonts directory) appended to the terminal's
	 *  composite font, in order, for glyphs the primary font and the built-in symbol/CJK/Korean/emoji fallbacks
	 *  lack. Use this to add coverage for scripts not handled out of the box (e.g. "arial" for Arabic/Hebrew,
	 *  "tahoma" for Thai). The regional CJK font already adapts to the editor language automatically. */
	UPROPERTY(Config, EditAnywhere, Category="Terminal")
	TArray<FString> AdditionalFallbackFonts;

	/** Font size in points. */
	UPROPERTY(Config, EditAnywhere, Category="Terminal", meta=(ClampMin=6, ClampMax=72))
	int32 FontSize = 10;

	/** Maximum number of scrollback rows retained by the terminal. */
	UPROPERTY(Config, EditAnywhere, Category="Terminal", meta=(ClampMin=0, ClampMax=1000000))
	int32 ScrollbackLimit = 131072;

	/** Name of the color scheme to use. Must match a JSON file in Config/ColorSchemes/. */
	UPROPERTY(Config, EditAnywhere, Category="Terminal")
	FString ColorSchemeName = TEXT("Default");

	/** Commands to execute automatically when a new terminal window is created. Each entry is sent as a separate command. */
	UPROPERTY(Config, EditAnywhere, Category="Terminal")
	TArray<FString> StartupCommands;

	/** When true, prompt for confirmation if the editor is closed while a terminal session is producing output. */
	UPROPERTY(Config, EditAnywhere, Category="Terminal|Activity")
	bool bPreventCloseDuringActivity = true;

	/** Seconds of silence after which a terminal is no longer considered active. Floor is 1.0s to stay above realistic tick jitter (frame hitches, GC pauses). */
	UPROPERTY(Config, EditAnywhere, Category="Terminal|Activity", meta=(ClampMin=1.0, ClampMax=60.0, EditCondition="bPreventCloseDuringActivity"))
	float ActivityTimeoutSeconds = 5.0f;
};
