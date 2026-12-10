// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KnowledgeBaseDatabase.h"

#include "Containers/Set.h"
#include "Containers/StringView.h"
#include "Dom/JsonValue.h"
#include "Internationalization/LocKeyFuncs.h"
#include "KnowledgeBaseLog.h"
#include "Misc/ScopeExit.h"
#include "Misc/StringBuilder.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "SQLitePreparedStatement.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UE::KnowledgeBase::Private
{
	constexpr int32 TruncatedBodyLength = 512;

	using FCondensedJsonWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;
	using FCondensedJsonWriterFactory = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

	FString TagsToJson(TConstArrayView<FString> Tags)
	{
		FString Json;
		TSharedRef<FCondensedJsonWriter> Writer = FCondensedJsonWriterFactory::Create(&Json);
		Writer->WriteArrayStart();
		for (const FString& Tag : Tags)
		{
			Writer->WriteValue(Tag);
		}
		Writer->WriteArrayEnd();
		Writer->Close();
		return Json;
	}

	void TagsFromJson(const FString& Json, TArray<FString>& OutTags)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Values))
		{
			return;
		}

		OutTags.Reserve(Values.Num());
		for (const TSharedPtr<FJsonValue>& Value : Values)
		{
			FString Tag;
			if (Value.IsValid() && Value->TryGetString(Tag))
			{
				OutTags.Add(MoveTemp(Tag));
			}
		}
	}

	/**
	 * Under OR every term scores, so the scaffolding of a question phrased as a sentence would hand free
	 * rank to any long prose body. Deliberately short: only words no caller could mean as a search term.
	 */
	bool IsStopWord(const FString& Token)
	{
		static constexpr FStringView StopWords[] =
		{
			TEXTVIEW("a"), TEXTVIEW("an"), TEXTVIEW("and"), TEXTVIEW("are"), TEXTVIEW("as"), TEXTVIEW("at"), TEXTVIEW("be"),
			TEXTVIEW("but"), TEXTVIEW("by"), TEXTVIEW("can"), TEXTVIEW("do"), TEXTVIEW("does"), TEXTVIEW("for"), TEXTVIEW("from"),
			TEXTVIEW("how"), TEXTVIEW("i"), TEXTVIEW("if"), TEXTVIEW("in"), TEXTVIEW("into"), TEXTVIEW("is"), TEXTVIEW("it"),
			TEXTVIEW("me"), TEXTVIEW("my"), TEXTVIEW("of"), TEXTVIEW("on"), TEXTVIEW("or"), TEXTVIEW("should"), TEXTVIEW("that"),
			TEXTVIEW("the"), TEXTVIEW("their"), TEXTVIEW("them"), TEXTVIEW("then"), TEXTVIEW("there"), TEXTVIEW("these"),
			TEXTVIEW("they"), TEXTVIEW("this"), TEXTVIEW("to"), TEXTVIEW("was"), TEXTVIEW("what"), TEXTVIEW("when"),
			TEXTVIEW("where"), TEXTVIEW("which"), TEXTVIEW("who"), TEXTVIEW("why"), TEXTVIEW("will"), TEXTVIEW("with"),
			TEXTVIEW("would"), TEXTVIEW("you"), TEXTVIEW("your"),
			TEXTVIEW("ll"), TEXTVIEW("re"), TEXTVIEW("ve"), TEXTVIEW("don"), TEXTVIEW("doesn"), TEXTVIEW("didn"),
			TEXTVIEW("isn"), TEXTVIEW("aren"), TEXTVIEW("wasn"), TEXTVIEW("weren"), TEXTVIEW("won"), TEXTVIEW("couldn"),
			TEXTVIEW("wouldn"), TEXTVIEW("shouldn")
		};

		for (const FStringView& StopWord : StopWords)
		{
			if (StopWord.Equals(Token, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}

		return false;
	}

	/** Builds the FTS5 MATCH expression, every term quoted so a word like "NOT" cannot be read as syntax. */
	FString JoinQuoted(const TArray<FString>& Tokens, const TCHAR* InOperator)
	{
		TStringBuilder<256> Builder;
		for (const FString& Token : Tokens)
		{
			if (Builder.Len() > 0)
			{
				Builder.Append(InOperator);
			}
			Builder.Append(TEXT("\""));
			Builder.Append(Token);
			Builder.Append(TEXT("\""));
		}
		return Builder.ToString();
	}
}

namespace UE::KnowledgeBase
{

FKnowledgeBaseDatabase::~FKnowledgeBaseDatabase()
{
	if (Database.IsValid())
	{
		Database.Close();
	}
}

bool FKnowledgeBaseDatabase::IsValid() const
{
	return Database.IsValid();
}

bool FKnowledgeBaseDatabase::Build(TConstArrayView<FKnowledgeBaseEntry> Entries, FString& OutError)
{
	// ReadWrite rather than ReadWriteCreate: the create path makes a directory from the filename, which
	// is nonsense for ":memory:", and SQLite always materialises an in-memory database anyway.
	if (!Database.Open(TEXT(":memory:"), ESQLiteDatabaseOpenMode::ReadWrite))
	{
		OutError = FString::Printf(TEXT("Failed to open in-memory database: %s"), *Database.GetLastError());
		return false;
	}

	if (!CreateSchema(OutError) || !InsertEntries(Entries, OutError))
	{
		Database.Close();
		return false;
	}

	return true;
}

bool FKnowledgeBaseDatabase::CreateSchema(FString& OutError)
{
	// One entry per Execute call: the wrapper compiles a single prepared statement, so anything after
	// the first semicolon of a combined string is silently discarded.
	static constexpr const TCHAR* Schema[] =
	{
		TEXT("CREATE TABLE entries (")
		TEXT("  id TEXT PRIMARY KEY,")
		TEXT("  tags TEXT NOT NULL,")
		TEXT("  summary TEXT NOT NULL,")
		TEXT("  body TEXT NOT NULL,")
		TEXT("  source TEXT,")
		TEXT("  parent TEXT")
		TEXT(");"),
		TEXT("CREATE TABLE entry_tags (entry_id TEXT NOT NULL, tag TEXT NOT NULL);"),
		TEXT("CREATE INDEX entry_tags_tag ON entry_tags (tag);"),
		TEXT("CREATE INDEX entry_tags_entry ON entry_tags (entry_id);"),
		TEXT("CREATE VIRTUAL TABLE entries_fts USING fts5(id UNINDEXED, summary, body);"),

		// Query text is tokenized by FTS5 itself, through this scratch table and its instance vocabulary, so the
		// terms this code counts and quotes are exactly the terms FTS5 will match on.
		TEXT("CREATE VIRTUAL TABLE tokenize_scratch USING fts5(body);"),
		TEXT("CREATE VIRTUAL TABLE tokenize_scratch_instance USING fts5vocab('tokenize_scratch', 'instance');"),
	};

	for (const TCHAR* Statement : Schema)
	{
		if (!Database.Execute(Statement))
		{
			OutError = FString::Printf(TEXT("Failed to create schema (%s): %s"), Statement, *Database.GetLastError());
			return false;
		}
	}

	return true;
}

bool FKnowledgeBaseDatabase::InsertEntries(TConstArrayView<FKnowledgeBaseEntry> Entries, FString& OutError)
{
	if (!Database.Execute(TEXT("BEGIN TRANSACTION;")))
	{
		OutError = FString::Printf(TEXT("Failed to begin transaction: %s"), *Database.GetLastError());
		return false;
	}

	FSQLitePreparedStatement InsertEntry = Database.PrepareStatement(
		TEXT("INSERT INTO entries (id, tags, summary, body, source, parent) VALUES (?1, ?2, ?3, ?4, ?5, ?6);"),
		ESQLitePreparedStatementFlags::Persistent);
	FSQLitePreparedStatement InsertTag = Database.PrepareStatement(
		TEXT("INSERT INTO entry_tags (entry_id, tag) VALUES (?1, ?2);"),
		ESQLitePreparedStatementFlags::Persistent);
	FSQLitePreparedStatement InsertFts = Database.PrepareStatement(
		TEXT("INSERT INTO entries_fts (id, summary, body) VALUES (?1, ?2, ?3);"),
		ESQLitePreparedStatementFlags::Persistent);

	if (!InsertEntry.IsValid() || !InsertTag.IsValid() || !InsertFts.IsValid())
	{
		OutError = FString::Printf(TEXT("Failed to prepare insert statements: %s"), *Database.GetLastError());
		Database.Execute(TEXT("ROLLBACK;"));
		return false;
	}

	// Case-sensitive, as the primary key is: a default TSet<FString> would suffix "setup" after "Setup".
	// Every declared id is known before any suffix is chosen, so a duplicate's "-N" can never take an id a
	// later entry really declares; that entry keeps its own, and the duplicate skips to the next free suffix.
	TSet<FString, FLocKeySetFuncs> DeclaredIds;
	DeclaredIds.Reserve(Entries.Num());
	for (const FKnowledgeBaseEntry& Entry : Entries)
	{
		if (!Entry.Id.IsEmpty())
		{
			DeclaredIds.Add(Entry.Id);
		}
	}

	TSet<FString, FLocKeySetFuncs> UsedIds;
	UsedIds.Reserve(Entries.Num());

	for (const FKnowledgeBaseEntry& Entry : Entries)
	{
		FString Id = Entry.Id.IsEmpty() ? FString::Printf(TEXT("entry-%d"), UsedIds.Num()) : Entry.Id;
		if (UsedIds.Contains(Id) || (Entry.Id.IsEmpty() && DeclaredIds.Contains(Id)))
		{
			// Suffix rather than drop: silent shadowing is the failure mode this design exists to avoid.
			const FString CollidingId = Id;
			int32 Suffix = 2;
			while (UsedIds.Contains(Id) || DeclaredIds.Contains(Id))
			{
				Id = FString::Printf(TEXT("%s-%d"), *CollidingId, Suffix++);
			}

			UE_LOGF(LogKnowledgeBase, Warning,
				"Duplicate entry id '%ls' (source '%ls'); stored as '%ls'.",
				*CollidingId, *Entry.Source, *Id);
		}
		UsedIds.Add(Id);

		// Deduplicated here, not left to providers: a repeated tag would join an entry into a tag-filtered
		// query once per copy and count twice in the tag listing.
		// Case-sensitive, as tag filters and counts are: AddUnique would merge "Simulation" into "simulation".
		TArray<FString> Tags;
		Tags.Reserve(Entry.Tags.Num());
		for (const FString& Tag : Entry.Tags)
		{
			const bool bAlreadyPresent = Tags.ContainsByPredicate([&Tag](const FString& Existing)
			{
				return Existing.Equals(Tag, ESearchCase::CaseSensitive);
			});
			if (!Tag.IsEmpty() && !bAlreadyPresent)
			{
				Tags.Add(Tag);
			}
		}

		InsertEntry.Reset();
		InsertEntry.ClearBindings();
		// Bound as TCHAR*, not FString: the FString overload hands SQLite the raw data pointer, which is null for
		// an empty string, and SQLite reads a null text pointer as NULL whatever the length. The NOT NULL columns
		// would then reject the row and the whole base would fail to build over one empty summary or body.
		const FString TagsJson = Private::TagsToJson(Tags);
		InsertEntry.SetBindingValueByIndex(1, *Id);
		InsertEntry.SetBindingValueByIndex(2, *TagsJson);
		InsertEntry.SetBindingValueByIndex(3, *Entry.Summary);
		InsertEntry.SetBindingValueByIndex(4, *Entry.Body);
		InsertEntry.SetBindingValueByIndex(5, *Entry.Source);
		InsertEntry.SetBindingValueByIndex(6, *Entry.Parent);
		if (!InsertEntry.Execute())
		{
			OutError = FString::Printf(TEXT("Failed to insert entry '%s': %s"), *Id, *Database.GetLastError());
			Database.Execute(TEXT("ROLLBACK;"));
			return false;
		}

		InsertFts.Reset();
		InsertFts.ClearBindings();
		InsertFts.SetBindingValueByIndex(1, *Id);
		InsertFts.SetBindingValueByIndex(2, *Entry.Summary);
		InsertFts.SetBindingValueByIndex(3, *Entry.Body);
		if (!InsertFts.Execute())
		{
			OutError = FString::Printf(TEXT("Failed to index entry '%s': %s"), *Id, *Database.GetLastError());
			Database.Execute(TEXT("ROLLBACK;"));
			return false;
		}

		for (const FString& Tag : Tags)
		{
			InsertTag.Reset();
			InsertTag.ClearBindings();
			InsertTag.SetBindingValueByIndex(1, *Id);
			InsertTag.SetBindingValueByIndex(2, *Tag);
			if (!InsertTag.Execute())
			{
				OutError = FString::Printf(TEXT("Failed to insert tag '%s' for entry '%s': %s"), *Tag, *Id, *Database.GetLastError());
				Database.Execute(TEXT("ROLLBACK;"));
				return false;
			}
		}
	}

	InsertEntry.Destroy();
	InsertTag.Destroy();
	InsertFts.Destroy();

	if (!Database.Execute(TEXT("COMMIT;")))
	{
		OutError = FString::Printf(TEXT("Failed to commit entries: %s"), *Database.GetLastError());
		return false;
	}

	NumEntries = Entries.Num();
	return true;
}

bool FKnowledgeBaseDatabase::TokenizeWithIndex(const FString& Text, TArray<FString>& OutTokens, FString& OutError) const
{
	// Inserted, read back through the vocabulary, then rolled back: the scratch table stays empty and the
	// tokens come out folded and split exactly as FTS5 indexes them, whatever the platform's locale thinks.
	if (!Database.Execute(TEXT("BEGIN;")))
	{
		OutError = FString::Printf(TEXT("Failed to begin tokenizing: %s"), *Database.GetLastError());
		return false;
	}

	ON_SCOPE_EXIT
	{
		Database.Execute(TEXT("ROLLBACK;"));
	};

	FSQLitePreparedStatement Insert = Database.PrepareStatement(TEXT("INSERT INTO tokenize_scratch (rowid, body) VALUES (1, ?1);"));
	if (!Insert.IsValid() || !Insert.SetBindingValueByIndex(1, Text) || !Insert.Execute())
	{
		OutError = FString::Printf(TEXT("Failed to tokenize query text: %s"), *Database.GetLastError());
		return false;
	}

	FSQLitePreparedStatement Read = Database.PrepareStatement(TEXT("SELECT term FROM tokenize_scratch_instance ORDER BY offset;"));
	if (!Read.IsValid())
	{
		OutError = FString::Printf(TEXT("Failed to read query tokens: %s"), *Database.GetLastError());
		return false;
	}

	const int64 NumRows = Read.Execute([&OutTokens](const FSQLitePreparedStatement& Row)
	{
		FString& Token = OutTokens.AddDefaulted_GetRef();
		Row.GetColumnValueByIndex(0, Token);
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	if (NumRows == INDEX_NONE)
	{
		OutError = FString::Printf(TEXT("Failed to read query tokens: %s"), *Database.GetLastError());
		return false;
	}

	return true;
}

FKnowledgeBaseQueryResult FKnowledgeBaseDatabase::Query(const FKnowledgeBaseQuery& InQuery) const
{
	using namespace Private;

	if (InQuery.Text.IsEmpty())
	{
		return QueryWithMatch(InQuery, FString());
	}

	FKnowledgeBaseQueryResult Result;
	if (!Database.IsValid())
	{
		Result.Error = TEXT("Database is not open.");
		return Result;
	}

	TArray<FString> Tokens;
	if (!TokenizeWithIndex(InQuery.Text, Tokens, Result.Error))
	{
		return Result;
	}

	// Text made only of separators tokenises to nothing. That is a search that matches nothing, not the
	// "no text" listing an empty Text asks for, and an empty MATCH would be an FTS5 syntax error anyway.
	if (Tokens.IsEmpty())
	{
		return Result;
	}

	// All terms first, stopwords included: a caller being precise meant the words they typed.
	FKnowledgeBaseQueryResult AllTerms = QueryWithMatch(InQuery, JoinQuoted(Tokens, TEXT(" ")));
	if (!AllTerms.IsValid() || AllTerms.Entries.Num() > 0 || Tokens.Num() < 2)
	{
		return AllTerms;
	}

	// FTS5 reads a space as AND, so one absent word in a sentence returns nothing and the caller cannot
	// tell that from the subject being absent. Under OR every term scores, so stopwords go, and so do the
	// one-character fragments FTS5 leaves of "what's" or "don't". All stopwords keeps them: an empty MATCH
	// is a syntax error, not an empty result. BM25 still ranks the OR pass, so the best match stays on top.
	TArray<FString> AnyTerms = Tokens.FilterByPredicate([](const FString& Token)
	{
		return Token.Len() > 1 && !IsStopWord(Token);
	});
	if (AnyTerms.IsEmpty())
	{
		AnyTerms = Tokens;
	}

	return QueryWithMatch(InQuery, JoinQuoted(AnyTerms, TEXT(" OR ")));
}

FKnowledgeBaseQueryResult FKnowledgeBaseDatabase::QueryWithMatch(const FKnowledgeBaseQuery& InQuery, const FString& MatchExpression) const
{
	using namespace Private;

	FKnowledgeBaseQueryResult Result;
	if (!Database.IsValid())
	{
		Result.Error = TEXT("Database is not open.");
		return Result;
	}

	TArray<FString> Tags;
	for (const FString& Tag : InQuery.Tags)
	{
		if (!Tag.IsEmpty())
		{
			Tags.Add(Tag);
		}
	}

	// Empty only for the unranked listing an empty Text asks for; Query never passes an expression that
	// tokenised to nothing.
	const bool bHasText = !MatchExpression.IsEmpty();

	// Ranking lives in a subquery because bm25 only resolves where the FTS table is the queried one.
	TStringBuilder<1024> Sql;
	Sql.Append(TEXT("SELECT e.id, e.tags, e.summary, e.body, e.source, e.parent"));
	Sql.Append(bHasText ? TEXT(", m.rank AS rank") : TEXT(", 0.0 AS rank"));
	Sql.Append(TEXT(" FROM entries e"));

	int32 BindingIndex = 0;
	if (bHasText)
	{
		// bm25 weights per FTS5 column in declaration order: id (unindexed, inert), summary, body. Summary an
		// order of magnitude above body, or length normalisation lets a verbose entry outrank the one named.
		Sql.Appendf(TEXT(" JOIN (SELECT id, bm25(entries_fts, 0.0, 10.0, 1.0) AS rank FROM entries_fts WHERE entries_fts MATCH ?%d) m ON m.id = e.id"),
			++BindingIndex);
	}

	for (int32 TagIndex = 0; TagIndex < Tags.Num(); ++TagIndex)
	{
		Sql.Appendf(TEXT(" JOIN entry_tags t%d ON t%d.entry_id = e.id AND t%d.tag = ?%d"),
			TagIndex, TagIndex, TagIndex, ++BindingIndex);
	}

	const bool bHasId = !InQuery.Id.IsEmpty();
	if (bHasId)
	{
		Sql.Appendf(TEXT(" WHERE e.id = ?%d"), ++BindingIndex);
	}

	Sql.Append(bHasText ? TEXT(" ORDER BY rank") : TEXT(" ORDER BY e.id"));
	if (InQuery.Limit > 0)
	{
		Sql.Appendf(TEXT(" LIMIT %d"), InQuery.Limit);
	}
	Sql.Append(TEXT(";"));

	FSQLitePreparedStatement Statement = Database.PrepareStatement(Sql.ToString());
	if (!Statement.IsValid())
	{
		Result.Error = FString::Printf(TEXT("Failed to prepare query: %s"), *Database.GetLastError());
		return Result;
	}

	BindingIndex = 0;
	if (bHasText)
	{
		Statement.SetBindingValueByIndex(++BindingIndex, MatchExpression);
	}

	for (const FString& Tag : Tags)
	{
		Statement.SetBindingValueByIndex(++BindingIndex, Tag);
	}

	if (bHasId)
	{
		Statement.SetBindingValueByIndex(++BindingIndex, InQuery.Id);
	}

	const int64 NumRows = Statement.Execute([&Result, &InQuery](const FSQLitePreparedStatement& Row)
	{
		FKnowledgeBaseResultEntry& Hit = Result.Entries.AddDefaulted_GetRef();

		FString TagsJson;
		Row.GetColumnValueByIndex(0, Hit.Entry.Id);
		Row.GetColumnValueByIndex(1, TagsJson);
		Row.GetColumnValueByIndex(2, Hit.Entry.Summary);
		Row.GetColumnValueByIndex(3, Hit.Entry.Body);
		Row.GetColumnValueByIndex(4, Hit.Entry.Source);
		Row.GetColumnValueByIndex(5, Hit.Entry.Parent);
		Row.GetColumnValueByIndex(6, Hit.Rank);

		TagsFromJson(TagsJson, Hit.Entry.Tags);

		if (!InQuery.bFullBodies && Hit.Entry.Body.Len() > TruncatedBodyLength)
		{
			Hit.Entry.Body.LeftInline(TruncatedBodyLength);
			Hit.bBodyTruncated = true;
		}

		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	if (NumRows == INDEX_NONE)
	{
		Result.Entries.Reset();
		Result.Error = FString::Printf(TEXT("Query failed: %s"), *Database.GetLastError());
	}

	return Result;
}

bool FKnowledgeBaseDatabase::GetTagCounts(const FString& InPrefix, int32 InLimit, TArray<FKnowledgeBaseTagCount>& OutTags, FString& OutError) const
{
	if (!Database.IsValid())
	{
		OutError = TEXT("Database is not open.");
		return false;
	}

	// substr rather than LIKE, so a '%' or '_' in the prefix means itself; and SQLite's own length() for the
	// count, since it measures code points while FString::Len counts UTF-16 units and an emoji is two of those.
	TStringBuilder<256> Sql;
	Sql.Append(TEXT("SELECT tag, COUNT(*) AS n FROM entry_tags"));
	if (!InPrefix.IsEmpty())
	{
		Sql.Append(TEXT(" WHERE substr(tag, 1, length(?1)) = ?1"));
	}
	Sql.Append(TEXT(" GROUP BY tag ORDER BY n DESC, tag ASC"));
	if (InLimit > 0)
	{
		Sql.Appendf(TEXT(" LIMIT %d"), InLimit);
	}
	Sql.Append(TEXT(";"));

	FSQLitePreparedStatement Statement = Database.PrepareStatement(Sql.ToString());
	if (!Statement.IsValid())
	{
		OutError = FString::Printf(TEXT("Failed to prepare tag query: %s"), *Database.GetLastError());
		return false;
	}

	if (!InPrefix.IsEmpty())
	{
		Statement.SetBindingValueByIndex(1, InPrefix);
	}

	const int64 NumRows = Statement.Execute([&OutTags](const FSQLitePreparedStatement& Row)
	{
		FKnowledgeBaseTagCount& TagCount = OutTags.AddDefaulted_GetRef();
		Row.GetColumnValueByIndex(0, TagCount.Tag);
		Row.GetColumnValueByIndex(1, TagCount.NumEntries);
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	if (NumRows == INDEX_NONE)
	{
		OutTags.Reset();
		OutError = FString::Printf(TEXT("Tag query failed: %s"), *Database.GetLastError());
		return false;
	}

	return true;
}

}
