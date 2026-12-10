// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"

namespace UE::KnowledgeBase
{
	/** A structured entry carried inside a markdown file, marked by a `kb` fenced block. */
	struct FMarkdownBlock
	{
		/** Explicit `id` attribute, or a slug of the summary. Always written back explicitly. */
		FString Id;

		/** Required attribute; it is what ranking returns. */
		FString Summary;

		/** Added to the file's frontmatter tags rather than replacing them. */
		TArray<FString> Tags;

		/** The block's JSON verbatim. Storing it unparsed is what makes the round trip lossless. */
		FString Json;

		/** The fence's language token as authored ("json", "jsonc"); empty writes "json". Kept so a write does not restyle the fence. */
		FString Language;

		/** Info-string attributes the parser does not model, verbatim and in order, so a write carries an author's own annotations through. */
		FString ExtraAttributes;
	};

	/** One top-level frontmatter key that is not id, summary or tags, in source order. */
	struct FMarkdownFrontmatterPair
	{
		FString Key;
		FString Value;
	};

	/**
	 * One markdown file: frontmatter, prose, and any structured blocks. Parsing is the only way to make one, so
	 * every default lives in the constructor. What the parser does not model (frontmatter lines without a
	 * top-level key, fenced blocks that are not knowledge) is kept verbatim and written back where it was read.
	 */
	class FMarkdownDocument
	{
	public:
		/**
		 * Parses one file's text. The id defaults to DefaultId and the summary to the first heading, then the
		 * first non-empty line, then the id. Malformed frontmatter or blocks are warned about against FilePath
		 * and kept as prose; parsing never fails. Empty text is a valid, empty document.
		 */
		KNOWLEDGEBASE_API FMarkdownDocument(const FString& Text, const FString& DefaultId, const FString& FilePath);

		const FString& GetId() const
		{
			return Id;
		}

		/**
		 * Changes the id this document is stored under, as a collision with another file requires. Blocks that
		 * had no id attribute take their id from the document's, so theirs are regenerated; explicit ids stay.
		 */
		KNOWLEDGEBASE_API void SetId(const FString& InId);

		const FString& GetSummary() const
		{
			return Summary;
		}

		const TArray<FString>& GetTags() const
		{
			return Tags;
		}

		/** Returns the top-level frontmatter keys other than id, summary and tags, in source order. */
		const TArray<FMarkdownFrontmatterPair>& GetExtraFrontmatter() const
		{
			return ExtraFrontmatter;
		}

		/** Returns everything below the frontmatter except the knowledge blocks, trimmed. */
		KNOWLEDGEBASE_API FString GetProse() const;

		const TArray<FMarkdownBlock>& GetBlocks() const
		{
			return Blocks;
		}

		/** Returns true when the block at BlockIndex had no id attribute, so its id follows the document id and changes with it. */
		bool IsBlockIdGenerated(int32 BlockIndex) const
		{
			return GeneratedIdOrdinals[BlockIndex] != INDEX_NONE;
		}

		/**
		 * Returns true when the body ends inside a fence that never closed. Anything appended after it would be
		 * read back as part of that fence. AddOrReplaceBlock does not check this, so a caller appending to such
		 * a document must; FMarkdownKnowledgeBaseProvider::WriteBlock refuses the append.
		 */
		bool EndsInOpenFence() const
		{
			return bEndsInOpenFence;
		}

		/** Returns true when the id came from an "id:" line rather than the default the parser was given. */
		bool HasExplicitId() const
		{
			return bHasExplicitId;
		}

		/**
		 * Replaces the block carrying the same id in place, or appends after the last line. Returns true when it
		 * replaced. A block with no id is always appended, under an id generated from the summary as the parser
		 * would generate it, and keeps following the document id if that is later changed.
		 */
		KNOWLEDGEBASE_API bool AddOrReplaceBlock(const FMarkdownBlock& Block);

		/** Renders the document back to markdown with explicit block ids, each block where it was read. */
		KNOWLEDGEBASE_API FString ToText() const;

	private:
		/** Which modelled key a frontmatter line carried; its text is re-rendered from the field on write. */
		enum class EFrontmatterKey : uint8
		{
			None,
			Id,
			Summary,
			Tags,
		};

		struct FFrontmatterLine
		{
			FString Text;
			EFrontmatterKey Key = EFrontmatterKey::None;

			/** What the line parsed to, so an unchanged value is written back as the author spelled it. */
			FString ParsedValue;
			TArray<FString> ParsedTags;

			/** A "tags:" line whose items followed as a block list; those lines were folded in, so it is always re-rendered inline. */
			bool bTagsFromList = false;

			/** The "- item" lines of a block-list "tags:" verbatim, written back unchanged while the tags are. */
			TArray<FString> ListItemLines;
		};

		void ParseFrontmatter(const TArray<FString>& Lines, int32 CloseIndex);
		void ParseBody(const TArray<FString>& Lines, int32 FirstLine, const FString& FilePath);

		/** Settles every block id: explicit ids first in file order, then generated ones from the current document id. */
		void AssignBlockIds();

		FString Id;
		FString Summary;
		TArray<FString> Tags;
		TArray<FMarkdownFrontmatterPair> ExtraFrontmatter;

		/** Every line between the fences. Unmodelled lines are written back verbatim, so nested YAML survives a write. */
		TArray<FFrontmatterLine> FrontmatterLines;

		/** The body with the knowledge blocks cut out, one entry per source line. */
		TArray<FString> BodyLines;

		TArray<FMarkdownBlock> Blocks;

		/** Parallel to Blocks: the BodyLines index each block is emitted before; BodyLines.Num() means after the last line. */
		TArray<int32> BlockLineIndices;

		/** Parallel to Blocks: the ordinal a block without an id attribute was read at, INDEX_NONE for an explicit id. */
		TArray<int32> GeneratedIdOrdinals;

		bool bEndsInOpenFence = false;
		bool bHasExplicitId = false;
	};
}
