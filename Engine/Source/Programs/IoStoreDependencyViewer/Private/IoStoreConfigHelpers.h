// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/AES.h"

/**
 * Unified config helpers for IoStoreDependencyViewer
 * Centralizes path resolution for zen.exe, OidcToken.exe, and related config
 */
namespace IoStoreConfig
{
	/**
	 * Find zen.exe path with fallback search:
	 * 1. Config setting (Engine.ini [IoStoreDependencyViewer] ZenExePath)
	 * 2. Application directory
	 * 3. Project directory (if -projectdir= specified)
	 * @param OutPath - Resolved path (may not exist - use ValidateZenExe to check)
	 * @return true if a path was resolved (not validated for existence)
	 */
	bool FindZenExePath(FString& OutPath);

	/**
	 * Find OidcToken.exe path with fallback search:
	 * 1. Config setting (Engine.ini [IoStoreDependencyViewer] OidcTokenExePath)
	 * 2. ../DotNET/OidcToken/win-x64/OidcToken.exe (relative to app directory)
	 * 3. Project directory (if -projectdir= specified)
	 * 4. Same directory as zen.exe (if provided)
	 * @param OutPath - Resolved path (may not exist)
	 * @param ZenExePath - Optional zen.exe path to check alongside (for fallback #4)
	 * @return true if a path was resolved
	 */
	bool FindOidcTokenExePath(FString& OutPath, const FString& ZenExePath = FString());

	/**
	 * Validate that zen.exe exists and optionally show error dialog if missing
	 * @param ZenExePath - Path to validate
	 * @param bShowDialog - Show error dialog to user (default true)
	 * @return true if zen.exe exists
	 */
	bool ValidateZenExe(const FString& ZenExePath, bool bShowDialog = true);

	/**
	 * Validate that OidcToken.exe exists (warning only - not fatal)
	 * @param OidcExePath - Path to validate
	 * @param bShowWarning - Show warning if missing (default true)
	 * @return true if OidcToken.exe exists
	 */
	bool ValidateOidcTokenExe(const FString& OidcExePath, bool bShowWarning = true);

	/**
	 * Escapes a string for safe use as a command-line argument value on Windows.
	 * Implements proper Windows/CRT CommandLineToArgvW escaping rules:
	 * - Sequences of backslashes before quotes must be doubled, then the quote escaped
	 * - Trailing backslashes (before closing quote) must be doubled
	 * - Other backslashes are literal
	 * This prevents argument injection via embedded quotes.
	 * @param Argument - The string to escape
	 * @return Escaped string safe for use in command-line arguments
	 */
	FString EscapeCommandLineArgument(const FString& Argument);

	/**
	 * Resolve configured CryptoJsonSearchPath templates against TemplateVars and return
	 * the first existing path on disk. Read-only — does NOT copy the file. Useful for
	 * UI status preview ("would the search find a crypto.json for this build?").
	 *
	 * @param TemplateVars - Map of variable names to values for template substitution
	 * @return Resolved absolute path of the first match, or empty string if no match
	 */
	FString FindCryptoJsonInSearchPaths(const TMap<FString, FString>& TemplateVars);

	/**
	 * Try to load crypto.json from configured search paths.
	 * Reads path templates from Engine.ini [IoStoreDependencyViewer] +CryptoJsonSearchPath entries.
	 * Templates are expanded using provided variables (e.g., <buildname>, <branchname>, <cl>, <platform>).
	 * Example template: "\\epicgames.net\Root\Builds\Fortnite\++Fortnite+<branchname>-CL-<cl>\<platform>\Metadata\crypto.json"
	 *
	 * @param TemplateVars - Map of variable names to values for template substitution (e.g., "buildname" -> "Fortnite-Main-CL-123")
	 * @param DownloadDirectory - Local directory to copy crypto.json into (under <Platform>/Metadata/)
	 * @return true if crypto.json was found and copied successfully
	 */
	bool TryLoadCryptoJsonFromSearchPaths(const TMap<FString, FString>& TemplateVars, const FString& DownloadDirectory);

	/**
	 * Parse branch name from a cloud build name.
	 * Examples: "Fortnite-Main-CL-123" → "Main", "Fortnite-Release-40.20-CL-456" → "Release-40.20"
	 * @param BuildName - Cloud build name
	 * @return Branch name, or full BuildName if parsing fails
	 */
	FString ParseBranchFromBuildName(const FString& BuildName);

	/**
	 * Parse changelist number from a cloud build name.
	 * Examples: "Fortnite-Main-CL-12345" → "12345", "Fortnite-Release-40.20-CL-456789" → "456789"
	 * @param BuildName - Cloud build name
	 * @return Changelist number string, or empty string if not found
	 */
	FString ParseChangelistFromBuildName(const FString& BuildName);

	/**
	 * Load encryption keys from crypto.json files in a directory.
	 * Searches all platform subdirectories (e.g., Windows/Metadata/crypto.json) and merges keys.
	 * @param DirectoryPath - Root directory containing platform subdirectories
	 * @param OutKeys - Map of encryption keys (Guid -> AES key)
	 * @return true if any crypto.json files were found and loaded
	 */
	bool LoadEncryptionKeysFromDirectory(const FString& DirectoryPath, TMap<FGuid, FAES::FAESKey>& OutKeys);

	/**
	 * Parameters for loading a cloud build. Can be populated from download.ini or from CLI args.
	 */
	struct FCloudBuildConfig
	{
		FString Namespace;
		FString BucketId;
		FString BuildId;
		FString Host;
		FString BuildName;
		FString Changelist;
		FString Platforms;       // Comma-separated platform names
		FString DownloadDirectory;
		bool bPartialDownload = false;
	};

	/**
	 * Parse a download.ini file into a FCloudBuildConfig.
	 * Sets DownloadDirectory to the directory containing the ini file.
	 * @param IniPath - Path to download.ini
	 * @param OutConfig - Parsed config
	 * @return true if required fields (Namespace, BucketId, BuildId) were found
	 */
	bool ParseDownloadIni(const FString& IniPath, FCloudBuildConfig& OutConfig);

	/**
	 * Load encryption keys for a cloud build by searching configured crypto.json paths.
	 * Uses build name and platform info to resolve template variables.
	 * @param Config - Cloud build config with build name, changelist, and platforms
	 */
	void LoadCryptoKeysForBuild(const FCloudBuildConfig& Config);

	/**
	 * Scan a download directory for platform subdirectories (those containing a Metadata/ subfolder).
	 * Excludes hidden directories, "PartCache", and "FortniteGame".
	 * @param DownloadPath - Root download directory to scan
	 * @return Array of platform directory names found (e.g., "Windows", "WindowsServer")
	 */
	TArray<FString> ScanPlatformDirectories(const FString& DownloadPath);

	/**
	 * Write a download.ini file from a FCloudBuildConfig.
	 * Writes all CloudBuild section keys needed by ParseDownloadIni.
	 * @param DownloadPath - Directory to write download.ini into
	 * @param Config - Config to serialize
	 * @return true if file was written successfully
	 */
	bool WriteDownloadIni(const FString& DownloadPath, const FCloudBuildConfig& Config);

	/**
	 * Delete the PartCache directory under BaseDownloadDirectory if it exists.
	 * Zen struggles with stale PartCache files, so this should be called before loading.
	 * @param BaseDownloadDirectory - Directory containing the PartCache subfolder
	 */
	void CleanupPartCache(const FString& BaseDownloadDirectory);
}
