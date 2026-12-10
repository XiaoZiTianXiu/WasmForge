// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetasoundEditorNodeClassSearch.h"

#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "IMetasoundEngineModule.h"
#include "MetasoundAssetKey.h"
#include "MetasoundAssetManager.h"
#include "MetasoundAssetSubsystem.h"
#include "MetasoundEditorNodeClassTypes.h"
#include "MetasoundEngineNodesNames.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendQuery.h"
#include "MetasoundFrontendRegistryKey.h"
#include "MetasoundFrontendSearchEngine.h"
#include "Modules/ModuleManager.h"
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtr.h"

namespace Metasound::Editor::NodeClass::Private
{
	/** Highest version of each class, no deprecated. Includes unloaded asset MetaSounds. */
	static TArray<Metasound::Frontend::FMetaSoundClassInfo> GetNodeClasses()
	{
		using namespace Metasound::Frontend;

		// Already carries search text, pins and access flags, unloaded assets included.
		return ISearchEngine::Get().FindAllClasses(
			ISearchEngine::EResultVersion::Highest, /*bIncludeUnloadedAssets*/ true);
	}

	/** Requests the asset-tag sweep that lists asset MetaSounds. False until it settles; call again. */
	static bool TryPrimeNodeClasses()
	{
		using namespace Metasound::Engine;

		FModuleManager::GetModuleChecked<IMetasoundEngineModule>("MetasoundEngine").PrimeAssetManager();

		// The sweep waits on the scan, then loads assets with outdated tags; either pending leaves the
		// listing short.
		const FMetaSoundAssetManager& AssetManager = FMetaSoundAssetManager::GetChecked();
		return AssetManager.IsInitialAssetScanComplete()
			&& AssetManager.GetActiveAsyncLoadRequestCount() == 0;
	}

	static FTopLevelAssetPath FindAssetPathForClass(const Metasound::Frontend::FNodeClassRegistryKey& Key)
	{
		if (!FMetaSoundAssetKey::IsValidType(Key.Type))
		{
			return FTopLevelAssetPath();
		}

		// MetasoundEngine installs the manager before any caller here.
		return Metasound::Frontend::IMetaSoundAssetManager::GetChecked().FindAssetPath(FMetaSoundAssetKey(Key));
	}

	/** Declared label, else the asset name (asset classes declare none), else empty. */
	static FString GetClassDisplayName(const Metasound::Frontend::FMetaSoundClassInfo& ClassInfo)
	{
		FString Declared = ClassInfo.InterfaceInfo.SearchInfo.ClassDisplayName.ToString();
		if (!Declared.IsEmpty())
		{
			return Declared;
		}

		// IsValid, not an empty test: GetAssetName on a null path renders "None".
		const FTopLevelAssetPath Path = FindAssetPathForClass(ClassInfo.ToRegistryKey());
		return Path.IsValid() ? Path.GetAssetName().ToString() : FString();
	}

	// Match tiers, best first. Keywords rank with the class name: they are the author naming the node
	// as people ask for it ("gain" on Multiply), where a description hit is only prose mentioning it.
	static constexpr int32 MatchExactName = 0;
	static constexpr int32 MatchExactDisplay = 1;
	static constexpr int32 MatchWordInName = 2;
	static constexpr int32 MatchSubstringInName = 3;
	static constexpr int32 MatchCategory = 4;
	static constexpr int32 MatchDescription = 5;
	static constexpr int32 MatchNone = 99;

	// The whole query is the node's name. Outranks any per-term sum.
	static constexpr int32 PhraseExactName = 0;
	static constexpr int32 PhraseExactDisplay = 1;
	static constexpr int32 PhraseNone = 2;

	/** Split already-lowercased text into alphanumeric word tokens. */
	static void SplitWords(const FString& Text, TArray<FString>& OutWords)
	{
		OutWords.Reset();

		FString Current;
		for (const TCHAR Char : Text)
		{
			if (FChar::IsAlnum(Char))
			{
				Current.AppendChar(Char);
			}
			else if (!Current.IsEmpty())
			{
				OutWords.Add(MoveTemp(Current));
				Current.Reset();
			}
		}
		if (!Current.IsEmpty())
		{
			OutWords.Add(MoveTemp(Current));
		}
	}

	static bool AnyFieldContains(const TArray<FString>& Fields, const FString& Term)
	{
		for (const FString& Field : Fields)
		{
			if (Field.Contains(Term, ESearchCase::CaseSensitive))
			{
				return true;
			}
		}
		return false;
	}

	/** Text reduced to its alphanumeric run, for comparing names that differ only in spacing. */
	static FString Compact(const FString& Text)
	{
		FString Result;
		Result.Reserve(Text.Len());
		for (const TCHAR Char : Text)
		{
			if (FChar::IsAlnum(Char))
			{
				Result.AppendChar(Char);
			}
		}
		return Result;
	}

	/** One class's searchable text, lowercase; matching is case-sensitive. */
	struct FClassSearchText
	{
		FString Namespace;
		FString Name;
		FString Variant;
		FString DisplayName;
		FString Description;
		TArray<FString> Keywords;
		TArray<FString> Categories;

		/** Words across name, variant, label and keywords, split once for set probes. */
		TSet<FString> IdentityWords;
	};

	static FString SegmentText(const FName Segment)
	{
		return SegmentName(Segment).ToLower();
	}

	static FClassSearchText MakeClassSearchText(const Metasound::Frontend::FMetaSoundClassInfo& Info)
	{
		const FMetaSoundClassSearchInfo& Search = Info.InterfaceInfo.SearchInfo;

		FClassSearchText SearchText;
		SearchText.Namespace = SegmentText(Info.ClassName.Namespace);
		SearchText.Name = SegmentText(Info.ClassName.Name);
		SearchText.Variant = SegmentText(Info.ClassName.Variant);
		SearchText.Description = Search.ClassDescription.ToString().ToLower();

		// Resolved, so an asset class matches by asset name, not just its GUID.
		SearchText.DisplayName = GetClassDisplayName(Info).ToLower();

		SearchText.Keywords.Reserve(Search.Keywords.Num());
		for (const FText& Keyword : Search.Keywords)
		{
			SearchText.Keywords.Add(Keyword.ToString().ToLower());
		}

		SearchText.Categories.Reserve(Search.Hierarchy.Num());
		for (const FText& Category : Search.Hierarchy)
		{
			SearchText.Categories.Add(Category.ToString().ToLower());
		}

		TArray<FString> Words;
		auto AppendWords = [&SearchText, &Words](const FString& Field)
		{
			SplitWords(Field, Words);
			SearchText.IdentityWords.Append(Words);
		};
		AppendWords(SearchText.Name);
		AppendWords(SearchText.Variant);
		AppendWords(SearchText.DisplayName);
		for (const FString& Keyword : SearchText.Keywords)
		{
			AppendWords(Keyword);
		}
		return SearchText;
	}

	/** Best (lowest) tier at which Term matches this class, or MatchNone. Term is already lowercase. */
	static int32 TermRank(const FClassSearchText& SearchText, const FString& Term)
	{
		if (Term == SearchText.Name || SearchText.Keywords.Contains(Term))
		{
			return MatchExactName;
		}
		if (Term == SearchText.DisplayName)
		{
			return MatchExactDisplay;
		}
		if (SearchText.IdentityWords.Contains(Term))
		{
			return MatchWordInName;
		}

		// Namespace only at this tier: where a node came from, not what it is called.
		if (SearchText.Name.Contains(Term, ESearchCase::CaseSensitive)
			|| SearchText.Variant.Contains(Term, ESearchCase::CaseSensitive)
			|| SearchText.DisplayName.Contains(Term, ESearchCase::CaseSensitive)
			|| SearchText.Namespace.Contains(Term, ESearchCase::CaseSensitive)
			|| AnyFieldContains(SearchText.Keywords, Term))
		{
			return MatchSubstringInName;
		}

		if (AnyFieldContains(SearchText.Categories, Term))
		{
			return MatchCategory;
		}
		if (SearchText.Description.Contains(Term, ESearchCase::CaseSensitive))
		{
			return MatchDescription;
		}
		return MatchNone;
	}

	/** Sum of per-term tiers, or false when any term fails to match anywhere. Terms AND. */
	static bool ScoreClass(const FClassSearchText& SearchText, const TArray<FString>& Terms, int32& OutScore)
	{
		OutScore = 0;
		for (const FString& Term : Terms)
		{
			const int32 Rank = TermRank(SearchText, Term);
			if (Rank == MatchNone)
			{
				return false;
			}
			OutScore += Rank;
		}
		return true;
	}

	/** Requirements AND, "|" ORs. Whole type names, so Float misses Float:Array. */
	static bool MatchesTypeFilter(const TArray<FMetaSoundClassVertexInfo>& Vertices,
		const TArray<FString>& Requirements)
	{
		if (Requirements.IsEmpty())
		{
			return true;
		}

		TSet<FString> Present;
		Present.Reserve(Vertices.Num());
		for (const FMetaSoundClassVertexInfo& Vertex : Vertices)
		{
			Present.Add(Vertex.TypeName.ToString().ToLower());
		}

		for (const FString& Requirement : Requirements)
		{
			TArray<FString> Alternatives;
			Requirement.ParseIntoArray(Alternatives, TEXT("|"), /*InCullEmpty*/ false);

			bool bSatisfied = false;
			for (FString& Alternative : Alternatives)
			{
				if (Present.Contains(Alternative.TrimStartAndEnd().ToLower()))
				{
					bSatisfied = true;
					break;
				}
			}
			if (!bSatisfied)
			{
				return false;
			}
		}
		return true;
	}

	static bool IsAddableClassType(EMetasoundFrontendClassType ClassType)
	{
		return ClassType == EMetasoundFrontendClassType::External
			|| ClassType == EMetasoundFrontendClassType::Graph;
	}

	static bool IsAddable(const Metasound::Frontend::FMetaSoundClassInfo& Info)
	{
		return IsAddableClassType(Info.ClassType)
			&& EnumHasAnyFlags(Info.AccessFlags, EMetasoundFrontendClassAccessFlags::Referenceable);
	}

	/** The query in the forms ranking needs: whole, compacted, split, and as a set for coverage. */
	struct FQuery
	{
		FString Phrase;
		FString CompactPhrase;
		TArray<FString> Terms;
		TSet<FString> TermSet;
	};

	static FQuery MakeQuery(const FString& Pattern)
	{
		FQuery Query;
		Pattern.ToLower().ParseIntoArrayWS(Query.Terms);

		// Rejoined from terms so irregular spacing still reads as the phrase.
		Query.Phrase = FString::Join(Query.Terms, TEXT(" "));
		Query.CompactPhrase = Compact(Query.Phrase);
		Query.TermSet.Append(Query.Terms);
		return Query;
	}

	/** Compared in field order. */
	struct FMatchRank
	{
		int32 PhraseRank = PhraseNone;
		int32 Score = 0;
		int32 ExtraWords = 0;
	};

	// Namespace tiers, best first.
	static constexpr int32 NamespaceStandard = 0;
	static constexpr int32 NamespaceOrdinary = 1;
	static constexpr int32 NamespaceExperimental = 2;

	static const FLazyName ExperimentalNamespace = "Experimental";

	static int32 RankNamespace(const FName Namespace)
	{
		if (Namespace == Metasound::EngineNodes::Namespace)
		{
			return NamespaceStandard;
		}
		if (Namespace == ExperimentalNamespace)
		{
			return NamespaceExperimental;
		}
		return NamespaceOrdinary;
	}

	/** Negative when A ranks better, positive when B does, zero when they tie. */
	static int32 CompareRank(const FMatchRank& A, const FMatchRank& B)
	{
		if (A.PhraseRank != B.PhraseRank)
		{
			return A.PhraseRank - B.PhraseRank;
		}
		if (A.Score != B.Score)
		{
			return A.Score - B.Score;
		}
		return A.ExtraWords - B.ExtraWords;
	}

	/** Whether the whole query is the class's name or label. */
	static int32 RankPhrase(const FClassSearchText& SearchText, const FQuery& Query)
	{
		if (Query.Phrase.IsEmpty())
		{
			return PhraseNone;
		}

		// Compacted on demand: this runs only for a class that matched every term.
		auto Names = [&Query](const FString& Field)
		{
			if (Field.IsEmpty())
			{
				return false;
			}
			return Field == Query.Phrase
				|| (!Query.CompactPhrase.IsEmpty() && Compact(Field) == Query.CompactPhrase);
		};

		if (Names(SearchText.Name))
		{
			return PhraseExactName;
		}
		if (Names(SearchText.DisplayName))
		{
			return PhraseExactDisplay;
		}
		return PhraseNone;
	}

	/** Words in Field that no term accounts for. */
	static int32 CountExtraWords(const FString& Field, const TSet<FString>& Terms)
	{
		TArray<FString> Words;
		SplitWords(Field, Words);

		int32 Extra = 0;
		for (const FString& Word : Words)
		{
			if (!Terms.Contains(Word))
			{
				++Extra;
			}
		}
		return Extra;
	}

	/** Unmatched words in name or label, whichever has fewer. */
	static int32 CountExtraWords(const FClassSearchText& SearchText, const TSet<FString>& Terms)
	{
		const int32 FromName = CountExtraWords(SearchText.Name, Terms);

		if (SearchText.DisplayName.IsEmpty())
		{
			return FromName;
		}
		return FMath::Min(FromName, CountExtraWords(SearchText.DisplayName, Terms));
	}

	/** False when the class does not match. An empty query matches all at one rank. */
	static bool MatchClass(const Metasound::Frontend::FMetaSoundClassInfo& Info, const FQuery& Query,
		FMatchRank& OutRank)
	{
		OutRank = FMatchRank();
		if (Query.Terms.IsEmpty())
		{
			return true;
		}

		// After the early-out: a plain listing lowercases nothing.
		const FClassSearchText SearchText = MakeClassSearchText(Info);
		if (!ScoreClass(SearchText, Query.Terms, OutRank.Score))
		{
			return false;
		}
		OutRank.PhraseRank = RankPhrase(SearchText, Query);
		OutRank.ExtraWords = CountExtraWords(SearchText, Query.TermSet);
		return true;
	}

	/** One matched class awaiting grouping. */
	struct FRankedClass
	{
		FMatchRank Rank;
		Metasound::Frontend::FMetaSoundClassInfo Info;

		/** Variant, or name suffix in a suffix group. Set at grouping. */
		FName Discriminator;
	};

	/** Classes to list. Caps only where the cap at least halves the list. */
	static int32 CountToList(int32 Total, int32 MaxPerGroup)
	{
		if (MaxPerGroup <= 0)
		{
			return Total;
		}

		// Not MaxPerGroup * 2, which a caller-supplied maximum can overflow.
		const int32 Excess = Total - MaxPerGroup;
		return Excess > MaxPerGroup ? MaxPerGroup : Total;
	}

	/** "Audio Mixer (Mono, 2)" -> "Audio Mixer", "(Mono, 2)". False without a " (...)" tail. */
	static bool SplitNameSuffix(const FName Name, FName& OutPrefix, FName& OutSuffix)
	{
		const FString Text = Name.ToString();

		int32 Open = INDEX_NONE;
		if (!Text.FindLastChar(TEXT('('), Open) || Open < 2 || !Text.EndsWith(TEXT(")")))
		{
			return false;
		}
		if (Text[Open - 1] != TEXT(' '))
		{
			return false;
		}

		OutPrefix = FName(*Text.Left(Open - 1));
		OutSuffix = FName(*Text.Mid(Open));
		return true;
	}

	/** Group identity, and group order once relevance ties. */
	struct FGroupKey
	{
		FName Namespace;
		FName Name;

		/** Suffix groups only; variant groups collapse over it. */
		FName Variant;
		int32 MajorVersion = 0;

		/** Keeps a family's variant classes and suffix classes in separate groups. */
		bool bBySuffix = false;

		bool operator==(const FGroupKey& Other) const
		{
			return Namespace == Other.Namespace
				&& Name == Other.Name
				&& Variant == Other.Variant
				&& MajorVersion == Other.MajorVersion
				&& bBySuffix == Other.bBySuffix;
		}

		friend uint32 GetTypeHash(const FGroupKey& Key)
		{
			return GetTypeHash(MakeTuple(
				Key.Namespace, Key.Name, Key.Variant, Key.MajorVersion, Key.bBySuffix));
		}
	};

	/**
	 * One group per node, best first.
	 *
	 * Variant is a data-type or channel discriminator, so classes sharing namespace and name are one
	 * node. Namespace stays in the key: UE.Multiply and Experimental.Multiply are different
	 * implementations. Major stays so a group's version holds for all its classes.
	 *
	 * Nodes generated per channel or input count say so in the name, so they group on its prefix and
	 * list suffixes. Their variant joins the key, giving the crossfades one group per type. Keying
	 * every group on variant would split the wave players per channel configuration.
	 */
	static TArray<FMetaSoundNodeClassGroup> GroupMatches(TArray<FRankedClass>&& Matched,
		int32 MaxPerGroup)
	{
		TMap<FGroupKey, TArray<FRankedClass>> Grouped;
		Grouped.Reserve(Matched.Num());
		for (FRankedClass& Match : Matched)
		{
			const FMetasoundFrontendClassName& ClassName = Match.Info.ClassName;

			FName GroupName = ClassName.Name;
			FName Suffix;
			const bool bBySuffix = SplitNameSuffix(ClassName.Name, GroupName, Suffix);

			Match.Discriminator = bBySuffix ? Suffix : ClassName.Variant;

			FGroupKey Key;
			Key.Namespace = ClassName.Namespace;
			Key.Name = GroupName;
			Key.Variant = bBySuffix ? ClassName.Variant : FName();
			Key.MajorVersion = Match.Info.Version.Major;
			Key.bBySuffix = bBySuffix;
			Grouped.FindOrAdd(Key).Add(MoveTemp(Match));
		}

		struct FRankedGroup
		{
			FMatchRank Rank;
			FGroupKey Key;
			FMetaSoundNodeClassGroup Group;
		};

		TArray<FRankedGroup> Ranked;
		Ranked.Reserve(Grouped.Num());
		for (TPair<FGroupKey, TArray<FRankedClass>>& Entry : Grouped)
		{
			TArray<FRankedClass>& Members = Entry.Value;
			Members.Sort([](const FRankedClass& A, const FRankedClass& B)
			{
				const int32 Compared = CompareRank(A.Rank, B.Rank);
				if (Compared != 0)
				{
					return Compared < 0;
				}
				return A.Discriminator.LexicalLess(B.Discriminator);
			});

			// Siblings' descriptions differ only by restating the variant name.
			const Metasound::Frontend::FMetaSoundClassInfo& Best = Members[0].Info;

			FMetaSoundNodeClassGroup Group;
			Group.Namespace = SegmentName(Entry.Key.Namespace);
			Group.Name = SegmentName(Entry.Key.Name);
			Group.MajorVersion = Entry.Key.MajorVersion;
			Group.MinorVersion = Best.Version.Minor;
			Group.Description = Best.InterfaceInfo.SearchInfo.ClassDescription.ToString();

			Group.Category.Reserve(Best.InterfaceInfo.SearchInfo.Hierarchy.Num());
			for (const FText& Category : Best.InterfaceInfo.SearchInfo.Hierarchy)
			{
				Group.Category.Add(Category.ToString());
			}

			// Only where all agree: the mixers' best is "Mono Mixer (2)", wrong for the Stereo half.
			Group.DisplayName = GetClassDisplayName(Best);
			for (const FRankedClass& Member : Members)
			{
				if (GetClassDisplayName(Member.Info) != Group.DisplayName)
				{
					Group.DisplayName.Reset();
					break;
				}
			}

			TArray<FString>& Discriminators =
				Entry.Key.bBySuffix ? Group.Suffixes : Group.Variants;

			// Shared by a suffix group's classes. Reported so the variant always reads off one field.
			if (Entry.Key.bBySuffix)
			{
				Group.Variants.Add(SegmentName(Entry.Key.Variant));
			}

			const int32 Listed = CountToList(Members.Num(), MaxPerGroup);
			Group.TotalClasses = Members.Num();
			Discriminators.Reserve(Listed);
			for (int32 Index = 0; Index < Listed; ++Index)
			{
				Discriminators.Add(SegmentName(Members[Index].Discriminator));
			}

			Ranked.Add(FRankedGroup{ Members[0].Rank, Entry.Key, MoveTemp(Group) });
		}

		// Then namespace tier, then the whole key: a total order, so pages are stable whatever the
		// plugin load order. Tier before name so equal matches list UE's nodes first.
		Ranked.Sort([](const FRankedGroup& A, const FRankedGroup& B)
		{
			const int32 Compared = CompareRank(A.Rank, B.Rank);
			if (Compared != 0)
			{
				return Compared < 0;
			}
			const int32 TierA = RankNamespace(A.Key.Namespace);
			const int32 TierB = RankNamespace(B.Key.Namespace);
			if (TierA != TierB)
			{
				return TierA < TierB;
			}
			if (A.Key.Name != B.Key.Name)
			{
				return A.Key.Name.LexicalLess(B.Key.Name);
			}
			if (A.Key.Namespace != B.Key.Namespace)
			{
				return A.Key.Namespace.LexicalLess(B.Key.Namespace);
			}
			if (A.Key.MajorVersion != B.Key.MajorVersion)
			{
				return A.Key.MajorVersion < B.Key.MajorVersion;
			}
			// Suffix groups of one node differ only here, e.g. the crossfades' Audio and Float.
			if (A.Key.Variant != B.Key.Variant)
			{
				return A.Key.Variant.LexicalLess(B.Key.Variant);
			}
			return !A.Key.bBySuffix && B.Key.bBySuffix;
		});

		TArray<FMetaSoundNodeClassGroup> Groups;
		Groups.Reserve(Ranked.Num());
		for (FRankedGroup& Entry : Ranked)
		{
			Groups.Add(MoveTemp(Entry.Group));
		}
		return Groups;
	}

	/**
	 * One page of the ordered groups. MaxResults <= 0 returns all from FirstResult on.
	 *
	 * Total read separately: reading Num() while another argument moves the array is unsequenced.
	 */
	static FMetaSoundNodeClassSearchResult MakeSearchResult(TArray<FMetaSoundNodeClassGroup>&& Ordered,
		int32 FirstResult, int32 MaxResults)
	{
		FMetaSoundNodeClassSearchResult Result;
		Result.TotalMatches = Ordered.Num();
		Result.FirstResult = FMath::Clamp(FirstResult, 0, Result.TotalMatches);

		Result.Results = MoveTemp(Ordered);
		if (Result.FirstResult > 0)
		{
			Result.Results.RemoveAt(0, Result.FirstResult, EAllowShrinking::No);
		}
		if (MaxResults > 0 && Result.Results.Num() > MaxResults)
		{
			Result.Results.SetNum(MaxResults);
		}
		return Result;
	}

	static FMetaSoundNodeClassSearchResult RunSearch(const FSearchArgs& Args);

	/**
	 * Waits for the class listing on the ticker, then searches. Blocking would stall the asset scan,
	 * which advances on tick.
	 */
	class FNodeClassSearch : public TSharedFromThis<FNodeClassSearch>
	{
	public:
		static constexpr double TimeoutSeconds = 10.0;

		explicit FNodeClassSearch(FSearchArgs&& InArgs)
			: Args(MoveTemp(InArgs))
			, Result(NewObject<UMetaSoundNodeClassSearchAsyncResult>())
			, StartTime(FPlatformTime::Seconds())
		{
		}

		static UMetaSoundNodeClassSearchAsyncResult* Start(FSearchArgs&& Args)
		{
			// Completes before return when ready, for synchronous scripts.
			if (TryPrimeNodeClasses())
			{
				UMetaSoundNodeClassSearchAsyncResult* Result = NewObject<UMetaSoundNodeClassSearchAsyncResult>();
				Result->SetValue(RunSearch(Args));
				return Result;
			}
			return MakeShared<FNodeClassSearch>(MoveTemp(Args))->Begin().Get();
		}

	private:
		TStrongObjectPtr<UMetaSoundNodeClassSearchAsyncResult> Begin()
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[This = AsShared().ToSharedPtr()](float) mutable -> bool
				{
					const bool bContinue = This->OnTick();
					if (!bContinue)
					{
						This.Reset();
					}
					return bContinue;
				}));
			return Result;
		}

		/** True to keep waiting. */
		bool OnTick()
		{
			// Resolved even when canceled; nothing else will.
			if (Result->IsCanceled())
			{
				Result->SetError(TEXT("Canceled."));
				return false;
			}

			// Idempotent, so re-priming each tick costs nothing once the request is in.
			if (!TryPrimeNodeClasses())
			{
				if (FPlatformTime::Seconds() - StartTime > TimeoutSeconds)
				{
					Result->SetError(TEXT("Timed out waiting for the MetaSound asset scan."));
					return false;
				}
				return true;
			}

			Result->SetValue(RunSearch(Args));
			return false;
		}

		FSearchArgs Args;
		TStrongObjectPtr<UMetaSoundNodeClassSearchAsyncResult> Result;
		double StartTime;
	};
}

FMetaSoundNodeClassSearchResult Metasound::Editor::NodeClass::Private::RunSearch(
	const FSearchArgs& Args)
{
	TArray<Metasound::Frontend::FMetaSoundClassInfo> Classes = Private::GetNodeClasses();

	const Private::FQuery Query = Private::MakeQuery(Args.Pattern);

	// Before grouping, so groups list only the classes that pass.
	TArray<Private::FRankedClass> Matched;
	Matched.Reserve(Classes.Num());
	for (Metasound::Frontend::FMetaSoundClassInfo& Info : Classes)
	{
		// Unlike non-addable classes, gated ones stay out even when asked for.
		if (!Metasound::Frontend::IsNodeClassOffered(Info.AccessFlags))
		{
			continue;
		}
		if (!Args.bIncludeNonAddable && !Private::IsAddable(Info))
		{
			continue;
		}
		if (!Private::MatchesTypeFilter(Info.InterfaceInfo.Inputs, Args.Inputs))
		{
			continue;
		}
		if (!Private::MatchesTypeFilter(Info.InterfaceInfo.Outputs, Args.Outputs))
		{
			continue;
		}

		Private::FMatchRank Rank;
		if (!Private::MatchClass(Info, Query, Rank))
		{
			continue;
		}
		Matched.Add(Private::FRankedClass{ Rank, MoveTemp(Info) });
	}

	return Private::MakeSearchResult(
		Private::GroupMatches(MoveTemp(Matched), Args.MaxPerGroup), Args.FirstResult, Args.MaxResults);
}

FString Metasound::Editor::NodeClass::SegmentName(const FName Segment)
{
	return Segment.IsNone() ? FString() : Segment.ToString();
}

UMetaSoundNodeClassSearchAsyncResult* Metasound::Editor::NodeClass::StartSearch(FSearchArgs&& Args)
{
	return Private::FNodeClassSearch::Start(MoveTemp(Args));
}
