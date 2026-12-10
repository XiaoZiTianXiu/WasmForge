// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Query/WFQuery.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/Internationalization.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Query/WFQueryParamRules.h"
#include "Query/WFQueryTermRegistry.h"
#include "Query/WFQueryValidators.h"
#include "UObject/NameTypes.h"
#include "WFTypes.h"

#define LOCTEXT_NAMESPACE "WFQuery"

// Functional query grammar. No term name is hardcoded here: every one is looked up in
// FQueryTermRegistry, and a term's declared typed parameters are all the parser reads its
// arguments from.
//
//   Term := [Name] Open Args Close
//   Open/Close := '(' ... ')'  (case-insensitive)  |  '[' ... ']'  (case-sensitive, single text arg only)
//   Args depend on the term's category:
//     Value/Meta/Aggregate : literal arguments, one per declared parameter, each parsed by its validator
//     Combinator           : a variadic list of sub-queries
//     Relationship         : a variadic list of sub-queries, plus an optional trailing integer step
//     Selector (sel)       : one '/'- or '//'-separated selector path
//
// An omitted Name is the `any` aggregate, and an unregistered one is a parse error, not a silent meta
// lookup. At the top level only, text that is not a function, path or bracket is taken whole as one implicit
// any() search. The validator unescapes literals.

namespace UE::WidgetFinder::Private::Query
{
	// The three terms the parser names itself rather than reading from the input.
	static const FLazyName AnyTermName = "any";
	static const FLazyName AndTermName = "and";
	static const FLazyName SelectorTermName = "sel";

	/** Deepest nesting Parse accepts, each level being one term inside another (and(has(not(...)))). */
	static TAutoConsoleVariable<int32> CVarMaxNestingDepth(
		TEXT("WidgetFinder.Query.MaxNestingDepth"),
		64,
		TEXT("Deepest term nesting a Widget Finder query may have (each level is one term inside another). Deeper queries are rejected with a parse error."),
		ECVF_Default);

	static FQueryNodePtr MakeSentinel(Matcher::FMatcherFn Match)
	{
		FQueryNodePtr Node = MakeShared<FQueryNode>();
		Node->Match = Match;
		return Node;
	}

	/** True if evaluating this node consults the graph's precomputed membership. */
	static bool IsStructural(const FQueryNode& Node)
	{
		return Node.Match == &Matcher::Structural;
	}

	/**
	 * Resolves an aggregate's member matchers once into its Children, each carrying the member term, its
	 * matcher and a copy of the aggregate's value, so Matcher::Aggregate only ORs the children and copies no
	 * node per candidate. Runs at parse time, depending on the query alone and never a record.
	 */
	static void PopulateAggregateMembers(FQueryNode& Node)
	{
		const FQueryAggregateTerm* Agg = static_cast<const FQueryAggregateTerm*>(Node.Term);
		if (!Agg)
		{
			return;
		}
		Node.Children.Reserve(Agg->Members.Num());
		for (const FName& MemberName : Agg->Members)
		{
			const FQueryCallableTerm* Member = FQueryTermRegistry::Get().FindTerm(MemberName);
			if (!Member || Member->Match == nullptr)
			{
				continue;
			}
			FQueryNodePtr Child = MakeShared<FQueryNode>();
			Child->Term = Member;
			Child->Match = Member->Match;
			Child->Params = Node.Params; // the aggregate's search value, copied once, not per candidate
			Node.Children.Add(Child);
		}
	}

	/**
	 * Can `[...]` apply to this term? Case only means something for a text argument, and the bracket carries
	 * no way to say which one, so the term has to lead with it. Optional parameters after it are fine, which
	 * is what keeps brushname[Save] working now that a layer follows the value.
	 */
	static bool TakesCaseSensitiveText(const FQueryCallableTerm& Term)
	{
		if (Term.Params.IsEmpty() || Term.Params[0].Type != EWidgetFinderQueryParamType::String)
		{
			return false;
		}
		for (int32 Index = 1; Index < Term.Params.Num(); ++Index)
		{
			if (!Term.Params[Index].bOptional)
			{
				return false;
			}
		}
		return true;
	}

	/** Build the validator context for one argument, from the parameter's shape and the `[...]` case flag. */
	static FQueryArgContext MakeArgContext(const FQueryParam& Param, FString RawArg, bool bCaseSensitive)
	{
		FQueryArgContext Context;
		Context.RawArg = MoveTemp(RawArg);
		Context.bCaseSensitive = bCaseSensitive;
		Context.bAllowMatchAny = Param.bAllowMatchAny;
		Context.bAllowPartialMatch = Param.bAllowPartialMatch;
		Context.Type = Param.Type;
		return Context;
	}

	struct FParser
	{
		const TCHAR* Data;
		int32 Len;
		int32 Pos = 0;
		bool bOk = true;
		FText Error;

		/** Terms currently being parsed, so ParseTerm can refuse input nested past MaxDepth. */
		int32 Depth = 0;

		/** The cvar, read once per parse so the limit cannot shift mid-query. */
		const int32 MaxDepth;

		explicit FParser(const FString& In)
			: Data(*In)
			, Len(In.Len())
			, MaxDepth(FMath::Max(CVarMaxNestingDepth.GetValueOnGameThread(), 1))
		{
		}

		TCHAR Peek() const
		{
			return Pos < Len ? Data[Pos] : TEXT('\0');
		}

		void SkipWhitespace()
		{
			while (Pos < Len && FChar::IsWhitespace(Data[Pos]))
			{
				++Pos;
			}
		}

		void Fail(FText Reason)
		{
			bOk = false;
			if (Error.IsEmpty())
			{
				Error = MoveTemp(Reason);
			}
		}

		bool Expect(TCHAR Char)
		{
			if (Peek() == Char)
			{
				++Pos;
				return true;
			}
			Fail(LOCTEXT("ExpectedClose", "Unbalanced or unterminated brackets."));
			return false;
		}

		/**
		 * Reads up to the matching Terminator, or to the next unescaped comma where the term has more
		 * parameters left. Backslash escapes are preserved for the validator to resolve, keeping a literal
		 * distinct from its structural meaning. Surrounding whitespace is trimmed, interior spaces kept.
		 */
		FString ReadLiteralArg(TCHAR Terminator, bool bStopAtComma)
		{
			FString Out;
			while (Pos < Len)
			{
				const TCHAR Char = Data[Pos];
				if (Char == TEXT('\\') && Pos + 1 < Len)
				{
					Out.AppendChar(Char);
					Out.AppendChar(Data[Pos + 1]);
					Pos += 2;
					continue;
				}
				if (Char == Terminator || (bStopAtComma && Char == TEXT(',')))
				{
					break;
				}
				Out.AppendChar(Char);
				++Pos;
			}
			return Out.TrimStartAndEnd();
		}

		/** Parse one argument into a typed value, then hold it to the parameter's rule. Reports through Fail. */
		bool ValidateArg(const FQueryCallableTerm& Term, const FQueryParam& Param,
			const FQueryArgContext& Context, FQueryValue& OutValue)
		{
			TValueOrError<FQueryValue, FText> Result = Validator::Default(Context);
			if (Result.HasError())
			{
				Fail(Result.GetError());
				return false;
			}
			OutValue = Result.StealValue();

			// A match-any argument opts out: it matches every stored value, so there is nothing to constrain.
			const FQueryParamRule* Rule = FQueryParamRuleRegistry::Get().FindRule(Param.Rule);
			if (Rule != nullptr && !OutValue.IsMatchAny() && !Rule->Check(OutValue.Value))
			{
				Fail(FText::Format(LOCTEXT("RuleCheckFailed", "Rule check failed for {0}:{1}: {2}"),
					FText::FromName(Term.Name), FText::FromName(Param.Name), Rule->GetDocText()));
				return false;
			}
			return true;
		}

		/** Read a term's literal parameters, validating each into Node->Params. */
		void ParseLiteralParams(const FQueryCallableTerm& Term, TCHAR Terminator, bool bCaseSensitive, FQueryNode& Node)
		{
			const int32 Num = Term.Params.Num();
			bool bSeparated = false;
			for (int32 Index = 0; Index < Num; ++Index)
			{
				const FQueryParam& Param = Term.Params[Index];
				SkipWhitespace();

				// The list ended before this parameter, which only an optional one allows. A comma commits to
				// an argument, so a trailing one is an empty argument to validate, not an omission.
				if (Param.bOptional && !bSeparated && Peek() == Terminator)
				{
					break;
				}

				// `[...]` names the leading text argument (see TakesCaseSensitiveText),
				// so a trailing layer index in brushname[Save, 1] validates as a plain number.
				const bool bLast = (Index == Num - 1);
				const FQueryArgContext Context = MakeArgContext(
					Param, ReadLiteralArg(Terminator, /*bStopAtComma*/ !bLast), bCaseSensitive && Index == 0);

				FQueryValue Value;
				if (!ValidateArg(Term, Param, Context, Value))
				{
					return;
				}
				Node.Params.Add(MoveTemp(Value));

				if (bLast)
				{
					break;
				}

				SkipWhitespace();
				bSeparated = Peek() == TEXT(',');
				if (bSeparated)
				{
					++Pos;
					continue;
				}

				// No separator, so the list ended. The next parameter answers for the rest, optional ones being declared last.
				if (!Term.Params[Index + 1].bOptional)
				{
					Fail(LOCTEXT("MissingArg", "This term needs more arguments."));
					return;
				}
				break;
			}
			Expect(Terminator);
		}

		/** Read a combinator's variadic list of sub-queries into Node->Children. */
		void ParseQueryList(FQueryNode& Node)
		{
			SkipWhitespace();
			if (Peek() == TEXT(')'))
			{
				++Pos;
				return; // empty, so the combinators fall out as identities
			}
			while (true)
			{
				FQueryNodePtr Child = ParseTerm();
				if (!bOk)
				{
					return;
				}
				Node.Children.Add(Child);

				SkipWhitespace();
				const TCHAR Char = Peek();
				if (Char == TEXT(','))
				{
					++Pos;
					continue;
				}
				if (Char == TEXT(')'))
				{
					++Pos;
					return;
				}
				Fail(LOCTEXT("BadArgList", "Expected , or ) in the argument list."));
				return;
			}
		}

		/** Build a relationship node: variadic sub-queries, plus an optional step for next and prev. */
		FQueryNodePtr ParseRelationship(const FQueryRelationshipTerm& Term)
		{
			const bool bHasStep = !Term.Params.IsEmpty() && Term.Params.Last().Type == EWidgetFinderQueryParamType::Int;

			TArray<FQueryNodePtr> Queries;
			int32 Step = RelationWholeAxis;

			SkipWhitespace();
			if (Peek() == TEXT(')'))
			{
				++Pos;
			}
			else
			{
				while (true)
				{
					// A bracketed term is a sub-query. A bare token is the count, only reachable where the term
					// declares one, sub-queries always being bracketed. Validating it through the count
					// parameter's own Int validator reuses the rule and message every other int term has.
					if (bHasStep && !StartsStructuredTerm())
					{
						const FQueryParam& StepParam = Term.Params.Last();
						const FQueryArgContext Context = MakeArgContext(
							StepParam, ReadLiteralArg(TEXT(')'), /*bStopAtComma*/ true), /*bCaseSensitive*/ false);
						FQueryValue Value;
						if (!ValidateArg(Term, StepParam, Context, Value))
						{
							return nullptr;
						}
						// An explicit `*` says the whole axis, the same as omitting the count entirely.
						const FQueryIntValue* Int = Value.Value.TryGet<FQueryIntValue>();
						Step = (Int != nullptr && !Int->bMatchAny) ? Int->Value : RelationWholeAxis;
					}
					else
					{
						FQueryNodePtr Child = ParseTerm();
						if (!bOk)
						{
							return nullptr;
						}
						Queries.Add(Child);
					}

					SkipWhitespace();
					const TCHAR Char = Peek();
					if (Char == TEXT(','))
					{
						++Pos;
						continue;
					}
					if (Char == TEXT(')'))
					{
						++Pos;
						break;
					}
					Fail(LOCTEXT("BadRelArgs", "Expected , or ) in the argument list."));
					return nullptr;
				}
			}

			// A relationship with no inner query does not filter.
			if (Queries.IsEmpty())
			{
				return MakeSentinel(&Matcher::All);
			}

			auto MakeRel = [&Term, Step](const FQueryNodePtr& Query)
			{
				FQueryNodePtr Rel = MakeShared<FQueryNode>();
				Rel->Term = &Term;
				Rel->Match = &Matcher::Structural;
				Rel->Relation = Term.Relation;
				Rel->N = Step;
				Rel->Children.Add(Query);
				return Rel;
			};

			if (Queries.Num() == 1)
			{
				return MakeRel(Queries[0]);
			}

			// Variadic sugar: rel(A, B) is and(rel(A), rel(B)), so: separate related widgets.
			FQueryNodePtr AndNode = MakeShared<FQueryNode>();
			AndNode->Term = FQueryTermRegistry::Get().FindTerm(AndTermName);
			AndNode->Match = &Matcher::And;
			for (const FQueryNodePtr& Query : Queries)
			{
				AndNode->Children.Add(MakeRel(Query));
			}
			return AndNode;
		}

		FQueryNodePtr ParseTerm()
		{
			// Every nesting path (combinator, relationship, path segment) comes through here, so this one check
			// bounds the recursion of the parser and of every walk over the tree it builds.
			if (Depth >= MaxDepth)
			{
				Fail(FText::Format(LOCTEXT("TooDeep", "The query nests more than {0} levels deep."), MaxDepth));
				return nullptr;
			}
			++Depth;
			ON_SCOPE_EXIT { --Depth; };

			SkipWhitespace();
			if (Pos >= Len)
			{
				Fail(LOCTEXT("UnexpectedEnd", "Unexpected end of query."));
				return nullptr;
			}

			// The optional function name.
			FString Name;
			while (Pos < Len)
			{
				const TCHAR Char = Data[Pos];
				if (FChar::IsAlnum(Char) || Char == TEXT('_'))
				{
					Name.AppendChar(Char);
					++Pos;
				}
				else
				{
					break;
				}
			}
			SkipWhitespace();

			const TCHAR Opener = Peek();
			if (Opener != TEXT('(') && Opener != TEXT('['))
			{
				// Every nested term must be bracketed, so a bare token is invalid, including a stray
				// non-number step. Say how to fix it rather than the cryptic "expected (".
				if (Name.IsEmpty())
				{
					Fail(LOCTEXT("ExpectedTerm", "Expected a search term."));
				}
				else
				{
					Fail(FText::Format(
						LOCTEXT("BareToken", "'{0}' needs brackets - write {0}(value) for a term, or ({0}) to search for the text."),
						FText::FromString(Name)));
				}
				return nullptr;
			}

			const bool bCaseSensitive = (Opener == TEXT('['));
			const TCHAR Terminator = bCaseSensitive ? TEXT(']') : TEXT(')');
			++Pos;

			const FName Lookup = Name.IsEmpty() ? FName(AnyTermName) : FName(*Name);
			const FQueryCallableTerm* Term = FQueryTermRegistry::Get().FindTerm(Lookup);
			if (Term == nullptr)
			{
				Fail(FText::Format(LOCTEXT("UnknownTerm", "'{0}' is not a known search term."), FText::FromString(Name)));
				return nullptr;
			}

			if (bCaseSensitive && !TakesCaseSensitiveText(*Term))
			{
				Fail(LOCTEXT("CaseOnlyText", "Case-sensitive [...] is only valid where the term's first argument is text."));
				return nullptr;
			}

			switch (Term->Category)
			{
			case EWidgetFinderQueryTermCategory::Value:
			case EWidgetFinderQueryTermCategory::Meta:
			case EWidgetFinderQueryTermCategory::Aggregate:
			{
				FQueryNodePtr Node = MakeShared<FQueryNode>();
				Node->Term = Term;
				Node->Match = Term->Match;
				ParseLiteralParams(*Term, Terminator, bCaseSensitive, *Node);
				if (bOk && Term->Category == EWidgetFinderQueryTermCategory::Aggregate)
				{
					PopulateAggregateMembers(*Node);
				}
				return bOk ? Node : nullptr;
			}

			case EWidgetFinderQueryTermCategory::Combinator:
			{
				FQueryNodePtr Node = MakeShared<FQueryNode>();
				Node->Term = Term;
				Node->Match = Term->Match;
				ParseQueryList(*Node);
				return bOk ? Node : nullptr;
			}

			case EWidgetFinderQueryTermCategory::Relationship:
				return ParseRelationship(static_cast<const FQueryRelationshipTerm&>(*Term));

			case EWidgetFinderQueryTermCategory::Selector:
			{
				FQueryNodePtr PathNode = ParsePath();
				if (!Expect(Terminator))
				{
					return nullptr;
				}
				return bOk ? PathNode : nullptr;
			}
			}

			Fail(LOCTEXT("BadTerm", "Malformed term."));
			return nullptr;
		}

		/** Parse one path segment, a node predicate, rejecting the structural nodes. */
		FQueryNodePtr ParseSegment()
		{
			FQueryNodePtr Seg = ParseTerm();
			if (Seg.IsValid() && (IsStructural(*Seg) || !Seg->PathSteps.IsEmpty()))
			{
				Fail(LOCTEXT("BadSegment", "A path segment cannot itself be a relationship or path."));
			}
			return Seg;
		}

		/**
		 * An optional leading combinator, absolute or floating, then `/`- or `//`-separated segments.
		 * Omitting it floats, which is what sel() does. The node is tagged as the registered `sel` term and evaluated through the graph.
		 */
		FQueryNodePtr ParsePath()
		{
			FQueryNodePtr Node = MakeShared<FQueryNode>();
			Node->Term = FQueryTermRegistry::Get().FindTerm(SelectorTermName);
			Node->Match = &Matcher::Structural;

			SkipWhitespace();
			EPathCombinator First = EPathCombinator::Float;
			if (Peek() == TEXT('/'))
			{
				++Pos;
				if (Peek() == TEXT('/'))
				{
					++Pos;
					First = EPathCombinator::Float;
				}
				else
				{
					First = EPathCombinator::Root;
				}
			}
			Node->PathSteps.Add(First);
			Node->Children.Add(ParseSegment());

			while (bOk)
			{
				SkipWhitespace();
				if (Peek() != TEXT('/'))
				{
					break;
				}
				++Pos;
				EPathCombinator Step = EPathCombinator::Child;
				if (Peek() == TEXT('/'))
				{
					++Pos;
					Step = EPathCombinator::Descendant;
				}
				Node->PathSteps.Add(Step);
				Node->Children.Add(ParseSegment());
			}
			return Node;
		}

		/**
		 * Lookahead only, restoring Pos: does the input begin a structured term, a leading bracket or an
		 * identifier immediately followed by one? When it does not, the top level takes the whole box as free
		 * text, an implicit `any` search, rather than demanding brackets.
		 */
		bool StartsStructuredTerm()
		{
			const int32 Saved = Pos;
			SkipWhitespace();
			const TCHAR First = Peek();
			if (First == TEXT('(') || First == TEXT('['))
			{
				Pos = Saved;
				return true;
			}
			while (Pos < Len && (FChar::IsAlnum(Data[Pos]) || Data[Pos] == TEXT('_')))
			{
				++Pos;
			}
			SkipWhitespace();
			const TCHAR After = Peek();
			Pos = Saved;
			return After == TEXT('(') || After == TEXT('[');
		}
	};
}

namespace UE::WidgetFinder::Private::Query
{
	FQueryNodePtr MatchAll()
	{
		return MakeSentinel(&Matcher::All);
	}

	FQueryNodePtr MatchNone()
	{
		return MakeSentinel(&Matcher::None);
	}

	TValueOrError<FQueryNodePtr, FText> Parse(const FString& Text)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::Query::Parse);

		const FString Trimmed = Text.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			return MakeValue(MatchAll());
		}

		FParser Parser(Text);
		Parser.SkipWhitespace();

		FQueryNodePtr Root;
		if (Parser.Peek() == TEXT('/'))
		{
			// A leading slash switches the whole expression into path mode.
			Root = Parser.ParsePath();
		}
		else if (Parser.StartsStructuredTerm())
		{
			Root = Parser.ParseTerm();
		}
		else
		{
			// Free text: the whole box is one implicit any() search, spaces kept and case-insensitive.
			// The context defaults are already a glob-String that allows match-any, so only the token is set,
			// and the validator therefore cannot reject it.
			FQueryArgContext Context;
			Context.RawArg = Trimmed;
			TValueOrError<FQueryValue, FText> Value = Validator::Default(Context);
			Root = MakeShared<FQueryNode>();
			Root->Term = FQueryTermRegistry::Get().FindTerm(AnyTermName);
			Root->Match = &Matcher::Aggregate;
			Root->Params.Add(Value.StealValue());
			PopulateAggregateMembers(*Root);
			Parser.Pos = Parser.Len; // the whole box is one literal
		}
		Parser.SkipWhitespace();

		// Malformed or incomplete input, and trailing past one top-level term, are all rejected,
		// so a broken query is reported rather than silently misrepresenting the tree.
		if (!Parser.bOk || !Root.IsValid() || Parser.Pos != Parser.Len)
		{
			return MakeError(Parser.Error.IsEmpty()
				? LOCTEXT("GenericParseError", "The query could not be parsed.")
				: Parser.Error);
		}
		return MakeValue(MoveTemp(Root));
	}

	bool IsMatchAll(const FQueryNodePtr& Root)
	{
		return Root.IsValid() && Root->Match == &Matcher::All;
	}

	bool UsesRelationships(const FQueryNodePtr& Root)
	{
		if (!Root.IsValid())
		{
			return false;
		}
		if (IsStructural(*Root))
		{
			return true;
		}
		for (const FQueryNodePtr& Child : Root->Children)
		{
			if (UsesRelationships(Child))
			{
				return true;
			}
		}
		return false;
	}

	bool QueryNeedsMeta(const FQueryNodePtr& Root)
	{
		if (!Root.IsValid())
		{
			return false;
		}

		// A Meta or Aggregate node reads the meta table. A structural node is looked through rather than stopped at:
		// its inner query runs against the same records, so has(text(Save)) needs meta as text(Save) does.
		if (Root->Term != nullptr
			&& (Root->Term->Category == EWidgetFinderQueryTermCategory::Meta
				|| Root->Term->Category == EWidgetFinderQueryTermCategory::Aggregate))
		{
			return true;
		}

		for (const FQueryNodePtr& Child : Root->Children)
		{
			if (QueryNeedsMeta(Child))
			{
				return true;
			}
		}
		return false;
	}

	void CollectRelationshipNodes(const FQueryNodePtr& Root, TArray<const FQueryNode*>& OutInOrder)
	{
		if (!Root.IsValid())
		{
			return;
		}
		// Children first, so a nested graph node gets a lower index than its container.
		for (const FQueryNodePtr& Child : Root->Children)
		{
			CollectRelationshipNodes(Child, OutInOrder);
		}
		if (IsStructural(*Root))
		{
			Root->MembershipIndex = OutInOrder.Num();
			OutInOrder.Add(Root.Get());
		}
	}

	bool Evaluate(const FQueryNode& Node, const FRecord& Record, const FGraph& Graph)
	{
		return Node.Match != nullptr && Node.Match(Record, Node, Graph);
	}

	const FQueryTermCatalog& GetRegisteredTerms()
	{
		return FQueryTermRegistry::Get().GetCatalog();
	}

	void BuildQuerySyntax(FWidgetFinderQuerySyntaxResponse& OutSyntax)
	{
		OutSyntax = FWidgetFinderQuerySyntaxResponse();

		const FQueryTermCatalog& Catalog = GetRegisteredTerms();
		OutSyntax.Description = Catalog.Description.ToString();

		// Enum order, not TMap iteration order, for a stable and learnable layout.
		static const EWidgetFinderQueryTermCategory CategoryOrder[] = {
			EWidgetFinderQueryTermCategory::Value,
			EWidgetFinderQueryTermCategory::Meta,
			EWidgetFinderQueryTermCategory::Aggregate,
			EWidgetFinderQueryTermCategory::Combinator,
			EWidgetFinderQueryTermCategory::Relationship,
			EWidgetFinderQueryTermCategory::Selector,
		};

		for (const EWidgetFinderQueryTermCategory CategoryKind : CategoryOrder)
		{
			const FQueryTermCategory& Category = Catalog.Categories.FindChecked(CategoryKind);

			FWidgetFinderQuerySyntaxCategoryInfo& OutCategory = OutSyntax.Categories.AddDefaulted_GetRef();
			OutCategory.Category = CategoryKind;
			OutCategory.Description = Category.Description.ToString();
			OutCategory.Terms.Reserve(Category.Terms.Num());

			for (const TUniquePtr<FQueryCallableTerm>& TermPtr : Category.Terms)
			{
				const FQueryCallableTerm& Term = *TermPtr;

				FWidgetFinderQuerySyntaxTermInfo& OutTerm = OutCategory.Terms.AddDefaulted_GetRef();
				OutTerm.Name = Term.Name.ToString();
				OutTerm.Description = Term.Description.ToString();
				OutTerm.Signature = Term.Signature;

				OutTerm.Aliases.Reserve(Term.Aliases.Num());
				for (const FName& Alias : Term.Aliases)
				{
					OutTerm.Aliases.Add(Alias.ToString());
				}

				OutTerm.Params.Reserve(Term.Params.Num());
				for (const FQueryParam& Param : Term.Params)
				{
					FWidgetFinderQuerySyntaxParamInfo& OutParam = OutTerm.Params.AddDefaulted_GetRef();
					OutParam.Name = Param.Name.ToString();
					OutParam.Type = Param.Type;
					OutParam.Description = Param.Description.ToString();
					OutParam.bOptional = Param.bOptional;
					OutParam.bVariadic = Param.bVariadic;
					OutParam.bAllowMatchAny = Param.bAllowMatchAny;
					OutParam.bAllowPartialMatch = Param.bAllowPartialMatch;
					if (const FQueryParamRule* Rule = FQueryParamRuleRegistry::Get().FindRule(Param.Rule))
					{
						OutParam.Rule = Rule->GetDocText().ToString();
					}

					OutTerm.bTakesSubQuery = OutTerm.bTakesSubQuery
						|| Param.Type == EWidgetFinderQueryParamType::Query
						|| Param.Type == EWidgetFinderQueryParamType::Path;
				}

				// The base pointer downcasts safely by Category, mirroring the parser.
				if (CategoryKind == EWidgetFinderQueryTermCategory::Aggregate)
				{
					const FQueryAggregateTerm& Aggregate = static_cast<const FQueryAggregateTerm&>(Term);
					OutTerm.Members.Reserve(Aggregate.Members.Num());
					for (const FName& Member : Aggregate.Members)
					{
						OutTerm.Members.Add(Member.ToString());
					}
				}
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
