// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// UE 5.9: Markdown agent skills. This file is 5.9-only (not in UE6).

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

#define UE_API TOOLSETREGISTRY_API

namespace UE::ToolsetRegistry::MarkdownSkills
{
	/**
	 * One Markdown skill: a folder holding a SKILL.md (frontmatter `name` and `description`, then the instructions).
	 * Key is the path agents pass to AgentSkillToolset.GetSkills, always under "/Skills/":
	 *   /Skills/<PluginName>[/<sub folder>]   for <Plugin>/Skills/.../SKILL.md of every enabled plugin,
	 *   /Skills/Engine/<name>                 for Engine/Extras/AgentTools/Skills/<name>/SKILL.md (engine skills),
	 *   /Skills/Engine/AgentTools[/<sub>]     for any other Engine/Extras/AgentTools/.../SKILL.md,
	 *   /Skills/Project[/<sub>]               for <Project>/Skills/.../SKILL.md,
	 *   /Skills/<Prefix>[/<sub>]              for roots added with AddSearchRoot.
	 */
	struct FMarkdownSkill
	{
		FString Key;
		FString Name;
		FString Description;
		/** Absolute path of the SKILL.md file. */
		FString File;
	};

	/** The path prefix of every Markdown skill key. */
	inline const TCHAR* KeyPrefix = TEXT("/Skills/");

	/** Finds every Markdown skill under the search roots (reads the files each call; they are small). */
	UE_API TArray<FMarkdownSkill> Discover();

	/** Whether Key names a Markdown skill (starts with KeyPrefix). */
	UE_API bool IsMarkdownSkillKey(const FString& Key);

	/**
	 * The instructions of the skill Key: the SKILL.md body without its frontmatter, preceded by the file's location, with
	 * relative Markdown links rewritten to absolute paths so an agent can open the pages and scripts next to it.
	 * Unset when no skill has that key.
	 */
	UE_API TOptional<FString> LoadInstructions(const FString& Key);

	/** Adds a search root (a folder searched recursively for SKILL.md). Keys become /Skills/<Prefix>/... */
	UE_API void AddSearchRoot(const FString& Directory, const FString& Prefix);

	/** Removes a root added with AddSearchRoot. */
	UE_API void RemoveSearchRoot(const FString& Directory);

	/** Parses a SKILL.md text into name, description and body (exposed for tests). */
	UE_API void ParseSkillText(const FString& Text, FString& OutName, FString& OutDescription, FString& OutBody);

	/** Rewrites relative links in Markdown text against BaseDirectory (exposed for tests). */
	UE_API FString ResolveRelativeLinks(const FString& Text, const FString& BaseDirectory);
}

#undef UE_API
