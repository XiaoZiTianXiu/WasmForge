// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"

namespace UE::AgentCapability::Private
{
	/**
	 * A parsed capability Markdown file: its name and description frontmatter fields and the Markdown body that follows them.
	 * Flow scalar continuations discard indentation; literal and folded blocks retain their YAML whitespace semantics. Nested YAML is not modelled.
	 */
	struct FCapabilityMarkdownFile
	{
		/// Only exact lowercase name and description keys are returned; other frontmatter fields are ignored.
		TMap<FString, FString> Fields;

		/// Everything after the closing frontmatter delimiter, with leading blank lines removed.
		FString Body;
	};

	/**
	 * Parses a capability Markdown file that starts with a '---' delimited YAML frontmatter block.
	 * Plain, single-quoted, double-quoted, literal ('|') and folded ('>') scalars are supported. YAML indentation indicators are not supported.
	 * Double-quoted scalars support '\\n', '\\t', '\\"', '\\\\', and '\\/' escapes, plus escaped physical line breaks.
	 * @param FileContents The whole file as text.
	 * @param OutFile Receives the parsed fields and body when parsing succeeds.
	 * @param bIncludeBody Whether OutFile includes the Markdown body.
	 * @return False when the frontmatter block or a supported scalar is malformed.
	 */
	AGENTCAPABILITY_API bool TryParseCapabilityMarkdown(const FString& FileContents, FCapabilityMarkdownFile& OutFile, bool bIncludeBody = true);
}
