// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Query/WFQueryTermRegistry.h"
#include "Internationalization/Internationalization.h"
#include "Math/UnrealMathUtility.h"
#include "Query/WFQuery.h"
#include "Query/WFQueryParamRules.h"
#include "WFCoreRecord.h"
#include "WFExtensions.h"
#include "WFLog.h"

#define LOCTEXT_NAMESPACE "WFQueryTermRegistry"

namespace UE::WidgetFinder::Private
{
	namespace TermRegistry
	{
		static const FLazyName AnyTermName = "any";

		/** One literal parameter. Glob is String-only, and Rule names an optional constraint on the value. */
		static FQueryParam LiteralParam(const TCHAR* Name, EWidgetFinderQueryParamType Type, FText Description, FName Rule = NAME_None)
		{
			FQueryParam Param;
			Param.Name = Name;
			Param.Type = Type;
			Param.Description = MoveTemp(Description);
			Param.Rule = Rule;
			Param.bAllowPartialMatch = (Type == EWidgetFinderQueryParamType::String) && Rule.IsNone();
			return Param;
		}

		/** A variadic sub-query parameter: a combinator's operands, or a relationship's target. */
		static FQueryParam QueryParam(const TCHAR* Name, bool bVariadic, FText Description)
		{
			FQueryParam Param;
			Param.Name = Name;
			Param.Type = EWidgetFinderQueryParamType::Query;
			Param.bVariadic = bVariadic;
			Param.Description = MoveTemp(Description);
			return Param;
		}

		/**
		 * The `any` aggregate copies its one value into each member's first param, so a member needs exactly
		 * one required argument and it must be that first one. Optional ones beyond it are fine.
		 */
		static bool CanJoinAny(const FQueryCallableTerm& Term)
		{
			int32 RequiredCount = 0;
			for (const FQueryParam& Param : Term.Params)
			{
				RequiredCount += Param.bOptional ? 0 : 1;
			}
			return RequiredCount == 1 && !Term.Params[0].bOptional;
		}

		/** One parameter's placeholder in a term signature. The catalog Description carries the legend. */
		static FString ParamSpec(const FQueryParam& Param)
		{
			FString Spec;
			switch (Param.Type)
			{
			// Bool spells its values out rather than naming a rule: true|false is the type, not a constraint
			// on it, and the validator parses those two tokens directly.
			case EWidgetFinderQueryParamType::Bool:   Spec = TEXT("bool: true|false"); break;
			case EWidgetFinderQueryParamType::Int:    Spec = TEXT("int"); break;
			// Wrapped in the wildcard it accepts, so the token looks like what a globbing argument may be.
			case EWidgetFinderQueryParamType::String: Spec = Param.bAllowPartialMatch ? TEXT("*string*") : TEXT("string"); break;
			case EWidgetFinderQueryParamType::Query:  Spec = TEXT("Q"); break;
			case EWidgetFinderQueryParamType::Path:   Spec = TEXT("P"); break;
			}
			// A constrained value states its domain after the type, as bool does.
			if (const FQueryParamRule* Rule = FQueryParamRuleRegistry::Get().FindRule(Param.Rule))
			{
				Spec += FString::Printf(TEXT(": %s"), *Rule->GetSignatureText().ToString());
			}
			// A globbing string already shows its wildcard, and Query and Path are structural.
			const bool bMatchAnyWorthSaying = Param.Type != EWidgetFinderQueryParamType::Query
				&& Param.Type != EWidgetFinderQueryParamType::Path
				&& !(Param.Type == EWidgetFinderQueryParamType::String && Param.bAllowPartialMatch);
			if (bMatchAnyWorthSaying && Param.bAllowMatchAny)
			{
				Spec += TEXT("|*");
			}
			if (Param.bVariadic)
			{
				Spec = Spec + TEXT(" [, ") + Spec + TEXT(", ...]");
			}
			return Spec;
		}

		/** Synthesize a term's usage signature from its params. */
		static FString BuildSignature(const FQueryCallableTerm& Term)
		{
			FString Inner;
			for (const FQueryParam& Param : Term.Params)
			{
				const FString Spec = ParamSpec(Param);
				if (Param.bOptional)
				{
					Inner += Inner.IsEmpty() ? FString::Printf(TEXT("[%s]"), *Spec) : FString::Printf(TEXT(" [, %s]"), *Spec);
				}
				else
				{
					Inner += Inner.IsEmpty() ? Spec : FString::Printf(TEXT(", %s"), *Spec);
				}
			}
			return FString::Printf(TEXT("%s(%s)"), *Term.Name.ToString(), *Inner);
		}
	}

	FQueryTermRegistry& FQueryTermRegistry::Get()
	{
		static FQueryTermRegistry Instance;
		return Instance;
	}

	FQueryTermRegistry::FQueryTermRegistry()
	{
		// Categories must exist before any term is added, the registration calls FindChecked their bucket.
		// Terms are heap-owned, so pointer stability needs no array-reserve dance.
		RegisterCategories();
		RegisterBuiltins();
	}

	void FQueryTermRegistry::RegisterQueryTermValue(FQueryCallableTerm Term)
	{
		AddTerm(EWidgetFinderQueryTermCategory::Value, MakeUnique<FQueryCallableTerm>(MoveTemp(Term)));
	}

	void FQueryTermRegistry::RegisterQueryTermMeta(FQueryCallableTerm Term)
	{
		if (Term.Match == nullptr)
		{
			Term.Match = Matcher::Meta; // looks this key up in Record.Meta
		}
		const FQueryCallableTerm* Added = AddTerm(EWidgetFinderQueryTermCategory::Meta, MakeUnique<FQueryCallableTerm>(MoveTemp(Term)));

		// A meta term registered after `any`, eg: by another module, joins it here. The built-in ones are already registered.
		if (Added != nullptr && TermRegistry::CanJoinAny(*Added))
		{
			for (const TUniquePtr<FQueryCallableTerm>& Aggregate : Catalog.Categories.FindChecked(EWidgetFinderQueryTermCategory::Aggregate).Terms)
			{
				if (Aggregate->Name == TermRegistry::AnyTermName)
				{
					static_cast<FQueryAggregateTerm&>(*Aggregate).Members.Add(Added->Name);
				}
			}
		}
	}

	void FQueryTermRegistry::RegisterQueryTermCombinator(FQueryCallableTerm Term)
	{
		AddTerm(EWidgetFinderQueryTermCategory::Combinator, MakeUnique<FQueryCallableTerm>(MoveTemp(Term)));
	}

	void FQueryTermRegistry::RegisterQueryTermSelector(FQueryCallableTerm Term)
	{
		if (Term.Match == nullptr)
		{
			Term.Match = Matcher::Structural;
		}
		AddTerm(EWidgetFinderQueryTermCategory::Selector, MakeUnique<FQueryCallableTerm>(MoveTemp(Term)));
	}

	void FQueryTermRegistry::RegisterQueryTermAggregate(FQueryAggregateTerm Term)
	{
		if (Term.Match == nullptr)
		{
			Term.Match = Matcher::Aggregate;
		}
		// The concrete type, so Members survives. The base pointer still downcasts by Category.
		AddTerm(EWidgetFinderQueryTermCategory::Aggregate, MakeUnique<FQueryAggregateTerm>(MoveTemp(Term)));
	}

	void FQueryTermRegistry::RegisterQueryTermRelationship(FQueryRelationshipTerm Term)
	{
		if (Term.Match == nullptr)
		{
			Term.Match = Matcher::Structural;
		}
		// The concrete type, so Relation survives. The base pointer still downcasts by Category.
		AddTerm(EWidgetFinderQueryTermCategory::Relationship, MakeUnique<FQueryRelationshipTerm>(MoveTemp(Term)));
	}

	const FQueryCallableTerm* FQueryTermRegistry::AddTerm(EWidgetFinderQueryTermCategory Category, TUniquePtr<FQueryCallableTerm> Term)
	{
		using namespace TermRegistry;

		// The first registration of a name wins. A duplicate would list twice in the grammar while only one of
		// them ever resolved, the later Lookup entry shadowing the earlier term the catalog still owns.
		// RegisterMetaQueryTerm screens external meta keys; this covers every entry point, aliases included.
		auto IsTaken = [this](FName Name) { return Name.IsNone() || Lookup.Contains(Name); };
		if (IsTaken(Term->Name) || Term->Aliases.ContainsByPredicate(IsTaken))
		{
			UE_LOGF(LogWidgetFinder, Warning,
				"Query term '%ls' is unnamed, or it or one of its aliases is already registered; ignoring it.",
				*Term->Name.ToString());
			return nullptr;
		}

		Term->Category = Category;
		// A name no rule answers to constrains nothing, so it is dropped before BuildSignature would describe
		// a constraint that never runs. Only an externally registered term can get this wrong.
		for (FQueryParam& Param : Term->Params)
		{
			if (!Param.Rule.IsNone() && FQueryParamRuleRegistry::Get().FindRule(Param.Rule) == nullptr)
			{
				UE_LOGF(LogWidgetFinder, Warning,
					"Term '%ls' names an unregistered rule '%ls' on parameter '%ls'; the value goes unconstrained.",
					*Term->Name.ToString(), *Param.Rule.ToString(), *Param.Name.ToString());
				Param.Rule = NAME_None;
			}
		}
		Term->Signature = BuildSignature(*Term);

		TArray<TUniquePtr<FQueryCallableTerm>>& Terms = Catalog.Categories.FindChecked(Category).Terms;
		const FQueryCallableTerm& Added = *Terms.Add_GetRef(MoveTemp(Term));

		// Indexed as it lands, not by re-walking the catalog per registration. Safe because the term is
		// heap-owned, so its address survives the array growing.
		Lookup.Add(Added.Name, &Added);
		for (const FName& Alias : Added.Aliases)
		{
			Lookup.Add(Alias, &Added);
		}
		return &Added;
	}

	void FQueryTermRegistry::RegisterCategories()
	{
		Catalog.Description = LOCTEXT("GrammarOverview",
			"Uniform prefix grammar: every term is name(args); combine with and()/or()/not(). A bare word (or "
			"(word)) is a free-text 'any' search over type/name/meta. Signature legend: Q = a nested sub-query, "
			"P = a selector path (//...), 'bool: true|false' / int / string = literal values, *string* = globs "
			"allowed here (plain string = exact tokens only), |* = the '*' match-any token is allowed (a "
			"globbing string accepts it too, its own form already showing so), ': x|y' or ': [min, max]' after "
			"the type = the values it accepts ('inf' being an unbounded end), [, x] = optional argument, "
			"x [, x, ...] = one or more. Text matches EXACTLY unless it globs, and an exact miss returns "
			"nothing rather than erroring: type(SButton) is exact, type(*Button*) contains, type(SButton*) a "
			"prefix. An EMPTY argument is not '*': '*' matches any value, empty matches an empty one, so "
			"text() finds widgets whose text is blank while text(*) finds every widget that has a text key "
			"at all, and not(text(*)) those with none. Only an unconstrained text value can be "
			"empty, so visible() and depth() are errors. (...) is case-insensitive, [...] case-sensitive; "
			"escape a literal special character with a backslash.");

		auto AddCategory = [this](EWidgetFinderQueryTermCategory Category, FText Description)
		{
			FQueryTermCategory Entry;
			Entry.Description = MoveTemp(Description);
			Catalog.Categories.Add(Category, MoveTemp(Entry));
		};

		AddCategory(EWidgetFinderQueryTermCategory::Value, LOCTEXT("CatValue",
			"Scalar record fields (type/name/visible/nth/position/...). Text values follow the glob/case rules; "
			"bool values take true|false (or * for either); int values a whole number (or * for any)."));
		AddCategory(EWidgetFinderQueryTermCategory::Meta, LOCTEXT("CatMeta",
			"Stored trait values emitted by per-type extractors (text/checked/brushname/tint/...); a key only "
			"matches widgets whose type emits it. Same text/glob/case rules as value terms."));
		AddCategory(EWidgetFinderQueryTermCategory::Aggregate, LOCTEXT("CatAggregate",
			"ORs a single value across several member fields at once - any(save) matches 'save' in type, name, "
			"or any meta text field."));
		AddCategory(EWidgetFinderQueryTermCategory::Combinator, LOCTEXT("CatCombinator",
			"Boolean composition over sub-queries: and(A, B), or(A, B), not(A). Variadic."));
		AddCategory(EWidgetFinderQueryTermCategory::Relationship, LOCTEXT("CatRelationship",
			"Match a widget by a related widget matching a sub-query. The bare term walks the whole axis; a "
			"count narrows it to exactly that far, so has(A) is any descendant and has(A, 1) a direct child. "
			"Variadic sugar: has(A, B) = and(has(A), has(B)) (two separate relatives); to constrain one "
			"relative by several conditions put the and inside: has(and(A, B)). innermost/outermost instead "
			"thin a stack of nested matches down to its deepest or topmost."));
		AddCategory(EWidgetFinderQueryTermCategory::Selector, LOCTEXT("CatSelector",
			"Match by a structural selector path from an ancestor: sel(//type(SWindow)//type(SButton))."));
	}

	const FQueryCallableTerm* FQueryTermRegistry::FindTerm(FName Name) const
	{
		const FQueryCallableTerm* const* Found = Lookup.Find(Name);
		return Found ? *Found : nullptr;
	}

	FQueryCallableTerm FQueryTermRegistry::MakeMetaTerm(FName Key, FText Description, EWidgetFinderQueryParamType ValueType,
		const TCHAR* MultiValueSeparator, FName Rule,
		FName ValueParamName, FText ValueParamDescription)
	{
		FQueryCallableTerm Term;
		Term.Name = Key;
		Term.Description = MoveTemp(Description);
		Term.MultiValueSeparator = MultiValueSeparator;
		// Match is left null for RegisterQueryTermMeta to fill in Matcher::Meta, which looks the term's name
		// up in Record.Meta. That is why a meta key and its term must be the same FName.

		FQueryParam Value;
		Value.Name = ValueParamName;
		Value.Type = ValueType;
		Value.Description = MoveTemp(ValueParamDescription);
		// Globs make sense over free text only; a constrained value wants one of the tokens the rule names,
		// which a partial glob could never be.
		Value.bAllowPartialMatch = ValueType == EWidgetFinderQueryParamType::String && Rule.IsNone();
		Value.Rule = Rule;
		Term.Params.Add(MoveTemp(Value));

		return Term;
	}

	void FQueryTermRegistry::RegisterBuiltins()
	{
		using namespace TermRegistry;

		// --- Value terms: scalar record fields ---
		auto StringValue = [](const TCHAR* Name, Matcher::FMatcherFn Match, FText Desc)
		{
			FQueryCallableTerm Term;
			Term.Name = Name;
			Term.Description = MoveTemp(Desc);
			Term.Match = Match;
			Term.Params.Add(LiteralParam(TEXT("value"), EWidgetFinderQueryParamType::String,
				LOCTEXT("ParamStringValue", "Text to match (exact by default; * globs and matches any; [] case-sensitive; empty matches an empty value).")));
			return Term;
		};

		// Each supplies its matcher inline, bound to its record field, so nothing compares names at match
		// time. The handlers are captureless, converting to Matcher::FMatcherFn, and call the shared helpers.
		using FRec = FRecord;
		using FNode = FQueryNode;

		RegisterQueryTermValue(StringValue(TEXT("type"),
			[](const FRec& R, const FNode& N, const FGraph&) { return !N.Params.IsEmpty() && Matcher::MatchStringField(N.Params[0], R.Type); },
			LOCTEXT("TermType", "Widget class name, e.g. type(SButton).")));
		RegisterQueryTermValue(StringValue(TEXT("name"),
			[](const FRec& R, const FNode& N, const FGraph&) { return !N.Params.IsEmpty() && Matcher::MatchStringField(N.Params[0], R.Name); },
			LOCTEXT("TermName", "Widget tag/debug name.")));
		RegisterQueryTermValue(StringValue(TEXT("path"),
			[](const FRec& R, const FNode& N, const FGraph&) { return !N.Params.IsEmpty() && Matcher::MatchStringField(N.Params[0], R.Path); },
			LOCTEXT("TermPath", "Canonical selector path identity.")));
		RegisterQueryTermValue(StringValue(TEXT("windowtitle"),
			[](const FRec& R, const FNode& N, const FGraph&) { return !N.Params.IsEmpty() && Matcher::MatchStringField(N.Params[0], R.WindowTitle); },
			LOCTEXT("TermWindowTitle", "Owning window's title.")));
		RegisterQueryTermValue(StringValue(TEXT("src"),
			[](const FRec& R, const FNode& N, const FGraph&) { return !N.Params.IsEmpty() && Matcher::MatchStringField(N.Params[0], R.SourceLocation); },
			LOCTEXT("TermSrc", "Creation call site, as the compiler's absolute path plus a line (glob it: *SMyPanel.cpp*).")));

		auto BoolValue = [](const TCHAR* Name, Matcher::FMatcherFn Match, FText Desc)
		{
			FQueryCallableTerm Term;
			Term.Name = Name;
			Term.Description = MoveTemp(Desc);
			Term.Match = Match;
			Term.Params.Add(LiteralParam(TEXT("state"), EWidgetFinderQueryParamType::Bool,
				LOCTEXT("ParamBoolState", "true, false, or * for either.")));
			return Term;
		};

		RegisterQueryTermValue(BoolValue(TEXT("visible"),
			[](const FRec& R, const FNode& N, const FGraph&) { return Matcher::BoolMatches(N, R.bVisible); }, LOCTEXT("TermVisible", "Widget is visible.")));
		RegisterQueryTermValue(BoolValue(TEXT("enabled"),
			[](const FRec& R, const FNode& N, const FGraph&) { return Matcher::BoolMatches(N, R.bEnabled); }, LOCTEXT("TermEnabled", "Widget is enabled.")));
		RegisterQueryTermValue(BoolValue(TEXT("hovered"),
			[](const FRec& R, const FNode& N, const FGraph&) { return Matcher::BoolMatches(N, R.bHovered); }, LOCTEXT("TermHovered", "Widget is hovered.")));
		RegisterQueryTermValue(BoolValue(TEXT("focused"),
			[](const FRec& R, const FNode& N, const FGraph&) { return Matcher::BoolMatches(N, R.bFocused); }, LOCTEXT("TermFocused", "Widget has focus.")));
		RegisterQueryTermValue(BoolValue(TEXT("detached"),
			[](const FRec& R, const FNode& N, const FGraph&) { return Matcher::BoolMatches(N, R.bDetached); }, LOCTEXT("TermDetached", "Widget is detached from the live tree.")));
		RegisterQueryTermValue(BoolValue(TEXT("focusable"),
			[](const FRec& R, const FNode& N, const FGraph&) { return Matcher::BoolMatches(N, R.bFocusable); }, LOCTEXT("TermFocusable", "Widget can receive focus.")));
		RegisterQueryTermValue(BoolValue(TEXT("hoverable"),
			[](const FRec& R, const FNode& N, const FGraph&) { return Matcher::BoolMatches(N, R.bHoverable); }, LOCTEXT("TermHoverable", "Widget is hit-test visible.")));
		RegisterQueryTermValue(BoolValue(TEXT("customnav"),
			[](const FRec& R, const FNode& N, const FGraph&) { return Matcher::BoolMatches(N, R.bHasCustomNav); }, LOCTEXT("TermCustomNav", "Widget has explicit navigation rules.")));
		// The engine's own test, derived from the stored primitives so it cannot drift from them.
		RegisterQueryTermValue(BoolValue(TEXT("navigable"),
			[](const FRec& R, const FNode& N, const FGraph&) { return Matcher::BoolMatches(N, R.IsNavigable()); }, LOCTEXT("TermNavigable", "Widget can be navigated to.")));

		auto IntValue = [](const TCHAR* Name, Matcher::FMatcherFn Match, FText Desc, FName Rule = NAME_None)
		{
			FQueryCallableTerm Term;
			Term.Name = Name;
			Term.Description = MoveTemp(Desc);
			Term.Match = Match;
			Term.Params.Add(LiteralParam(TEXT("index"), EWidgetFinderQueryParamType::Int,
				LOCTEXT("ParamIntIndex", "Whole number, or * for any."), Rule));
			return Term;
		};

		RegisterQueryTermValue(IntValue(TEXT("nth"),
			[](const FRec& R, const FNode& N, const FGraph&)
			{
				if (N.Params.IsEmpty())
				{
					return false;
				}
				const FQueryIntValue* Int = N.Params[0].Value.TryGet<FQueryIntValue>();
				return Int != nullptr && (Int->bMatchAny || R.SiblingIndex == Int->Value);
			},
			LOCTEXT("TermNth", "Sibling index among all children."), QueryRule::GreaterThanOrEqualToZero));
		RegisterQueryTermValue(IntValue(TEXT("nthtype"),
			[](const FRec& R, const FNode& N, const FGraph&)
			{
				if (N.Params.IsEmpty())
				{
					return false;
				}
				const FQueryIntValue* Int = N.Params[0].Value.TryGet<FQueryIntValue>();
				return Int != nullptr && (Int->bMatchAny || R.TypeIndex == Int->Value);
			},
			LOCTEXT("TermNthType", "Index among same-type siblings."), QueryRule::GreaterThanOrEqualToZero));
		RegisterQueryTermValue(IntValue(TEXT("depth"),
			[](const FRec& R, const FNode& N, const FGraph&)
			{
				if (N.Params.IsEmpty())
				{
					return false;
				}
				const FQueryIntValue* Int = N.Params[0].Value.TryGet<FQueryIntValue>();
				return Int != nullptr && (Int->bMatchAny || R.Depth == Int->Value);
			},
			LOCTEXT("TermDepth", "Levels below the window root, which is 0."), QueryRule::GreaterThanOrEqualToZero));

		// Two required integer axes. Either may be `*` for any but neither may be omitted, so position(100) is
		// an error and position(100, *) matches any Y. Two Int params rather than a bespoke point kind, so
		// this reuses the comma-separated parsing every other term uses.
		auto PointValue = [](const TCHAR* Name, Matcher::FMatcherFn Match, FText Desc, FName Rule = NAME_None)
		{
			FQueryCallableTerm Term;
			Term.Name = Name;
			Term.Description = MoveTemp(Desc);
			Term.Match = Match;
			Term.Params.Add(LiteralParam(TEXT("x"), EWidgetFinderQueryParamType::Int,
				LOCTEXT("ParamPointX", "X axis: a whole number, or * for any."), Rule));
			Term.Params.Add(LiteralParam(TEXT("y"), EWidgetFinderQueryParamType::Int,
				LOCTEXT("ParamPointY", "Y axis: a whole number, or * for any."), Rule));
			return Term;
		};

		// position hit-tests the absolute rect, size matches each axis exactly, rounded to whole pixels. Only
		// size takes the zero floor: a negative coordinate is legitimate on a multi-monitor desktop.
		RegisterQueryTermValue(PointValue(TEXT("position"),
			[](const FRec& R, const FNode& N, const FGraph&)
			{
				if (N.Params.Num() < 2)
				{
					return false;
				}
				const FQueryIntValue* X = N.Params[0].Value.TryGet<FQueryIntValue>();
				const FQueryIntValue* Y = N.Params[1].Value.TryGet<FQueryIntValue>();
				if (X == nullptr || Y == nullptr)
				{
					return false;
				}
				const bool bInX = X->bMatchAny || (R.PosX <= X->Value && X->Value <= R.PosX + R.AbsSizeX);
				const bool bInY = Y->bMatchAny || (R.PosY <= Y->Value && Y->Value <= R.PosY + R.AbsSizeY);
				return bInX && bInY;
			}, LOCTEXT("TermPosition", "Pixel under which the widget's rect sits.")));
		RegisterQueryTermValue(PointValue(TEXT("size"),
			[](const FRec& R, const FNode& N, const FGraph&)
			{
				if (N.Params.Num() < 2)
				{
					return false;
				}
				const FQueryIntValue* X = N.Params[0].Value.TryGet<FQueryIntValue>();
				const FQueryIntValue* Y = N.Params[1].Value.TryGet<FQueryIntValue>();
				if (X == nullptr || Y == nullptr)
				{
					return false;
				}
				const bool bMatchX = X->bMatchAny || FMath::RoundToInt(R.SizeX) == X->Value;
				const bool bMatchY = Y->bMatchAny || FMath::RoundToInt(R.SizeY) == Y->Value;
				return bMatchX && bMatchY;
			}, LOCTEXT("TermSize", "Widget's local (unscaled) size."), QueryRule::GreaterThanOrEqualToZero));

		// --- Meta terms: stored trait values ---
		// Built by MakeMetaTerm, as the public RegisterMetaQueryTerm is, so a key another module registers is
		// shaped exactly like a built-in one. A non-empty separator marks an array-like field, which the
		// matcher then splits and matches per element.
		auto StringMeta = [](FName Name, FText Desc, const TCHAR* Separator = TEXT(""))
		{
			return MakeMetaTerm(Name, MoveTemp(Desc), EWidgetFinderQueryParamType::String, Separator, NAME_None,
				TEXT("value"), LOCTEXT("ParamMetaString", "Text to match against the stored value; * for any, empty for an empty one."));
		};
		auto IntMeta = [](FName Name, FText Desc)
		{
			return MakeMetaTerm(Name, MoveTemp(Desc), EWidgetFinderQueryParamType::Int, TEXT(""), NAME_None,
				TEXT("value"), LOCTEXT("ParamMetaInt", "Whole number, or * for any."));
		};

		// A brush field an SLayeredImage stores once per layer, one term covering them all: the trailing layer
		// is optional and matches any by default, 0 being the widget's own image.
		auto BrushMeta = [](FName Name, FText Desc)
		{
			FQueryCallableTerm Term = MakeMetaTerm(Name, MoveTemp(Desc), EWidgetFinderQueryParamType::String,
				TEXT(""), NAME_None,
				TEXT("value"), LOCTEXT("ParamBrushValue", "Text to match against the stored value; * for any, empty for an empty one."));
			Term.Match = Matcher::IndexedMeta;

			FQueryParam Layer = LiteralParam(TEXT("layer"), EWidgetFinderQueryParamType::Int,
				LOCTEXT("ParamBrushLayer", "Which layer: 0 is the widget's own image, 1+ an overlay. Omitted or * matches any."),
				QueryRule::GreaterThanOrEqualToZero);
			Layer.bOptional = true;
			Term.Params.Add(MoveTemp(Layer));
			return Term;
		};

		// Short aliases for the two text halves, typed often enough in queries to be worth it.
		FQueryCallableTerm DisplayTextTerm = StringMeta(Meta::DisplayText, LOCTEXT("TermDisplayText", "Displayed (localized) text of a text/editable widget, what a user reads on screen."));
		DisplayTextTerm.Aliases.Add(TEXT("dsptext"));
		RegisterQueryTermMeta(MoveTemp(DisplayTextTerm));
		FQueryCallableTerm SourceTextTerm = StringMeta(Meta::SourceText, LOCTEXT("TermSourceText", "Authored source string of a text/editable widget, unchanged by the active culture."));
		SourceTextTerm.Aliases.Add(TEXT("srctext"));
		RegisterQueryTermMeta(MoveTemp(SourceTextTerm));
		RegisterQueryTermMeta(StringMeta(Meta::Color, LOCTEXT("TermColor", "Foreground/content color.")));
		RegisterQueryTermMeta(BrushMeta(Meta::Tint, LOCTEXT("TermTint", "Brush tint color (e.g. #FFFFFFFF).")));
		RegisterQueryTermMeta(BrushMeta(Meta::BrushName, LOCTEXT("TermBrushName", "Short brush/resource name.")));
		RegisterQueryTermMeta(BrushMeta(Meta::BrushPath, LOCTEXT("TermBrushPath", "Full brush/resource path.")));
		RegisterQueryTermMeta(BrushMeta(Meta::StyleName, LOCTEXT("TermStyleName", "Style key the brush was registered under.")));
		RegisterQueryTermMeta(BrushMeta(Meta::StyleSetName, LOCTEXT("TermStyleSetName", "Style set the brush came from.")));
		RegisterQueryTermMeta(BrushMeta(Meta::StyleType, LOCTEXT("TermStyleType", "Widget style the brush lives inside (e.g. ButtonStyle).")));
		RegisterQueryTermMeta(StringMeta(Meta::Tag, LOCTEXT("TermTag", "FTagMetaData tag(s) on the widget; matches per tag."), Meta::MultiValueSeparator));
		RegisterQueryTermMeta(StringMeta(Meta::IsA, LOCTEXT("TermIsA", "Any type in the widget's class hierarchy; matches per type."), Meta::MultiValueSeparator));
		RegisterQueryTermMeta(StringMeta(Meta::TooltipType,
			LOCTEXT("TermTooltipType", "Tooltip content widget type (present when a widget has a tooltip; e.g. STextBlock for plain text).")));
		RegisterQueryTermMeta(StringMeta(Meta::TooltipText,
			LOCTEXT("TermTooltipText", "Plain tooltip text (present only for simple text tooltips; rich tooltips expose only tooltiptype).")));
		RegisterQueryTermMeta(IntMeta(Meta::RowCount, LOCTEXT("TermRowCount", "Rows generated by a list/tree/tile view.")));
		RegisterQueryTermMeta(IntMeta(Meta::LayerNum,
			LOCTEXT("TermLayerNum", "Layer count of an SLayeredImage, counting its base image, so layernum(3) has layers 0, 1 and 2.")));

		RegisterQueryTermMeta(MakeMetaTerm(Meta::Pressed,
			LOCTEXT("TermPressed", "Button pressed state (true/false)."),
			EWidgetFinderQueryParamType::Bool, TEXT(""), NAME_None,
			TEXT("state"), LOCTEXT("ParamPressedState", "true, false, or * for either.")));
		// checked is a restricted token set, and its rule is the single source for both the validation, so a
		// typo is a clear error rather than a silent non-match, and the usage signature.
		RegisterQueryTermMeta(MakeMetaTerm(Meta::Checked,
			LOCTEXT("TermChecked", "Checkbox state: checked, unchecked, or undetermined."),
			EWidgetFinderQueryParamType::String, TEXT(""), QueryRule::CheckBoxState,
			TEXT("state"), LOCTEXT("ParamCheckState", "checked, unchecked, undetermined, or * for any.")));

		// --- Aggregate: `text`, the term a human reaches for first ---
		// Searches both values of a widget's text, so the natural query works whichever culture is active
		// and whether the author typed what they read on screen or what is in the source.
		// displaytext and sourcetext narrow to one value when the distinction matters.
		{
			FQueryAggregateTerm Text;
			Text.Name = TEXT("text");
			Text.Description = LOCTEXT("TermText", "Text of a text/editable widget, matching either the displayed (localized) string or the authored source string. Use displaytext or sourcetext to match one alone.");
			Text.Params.Add(LiteralParam(TEXT("value"), EWidgetFinderQueryParamType::String,
				LOCTEXT("ParamTextValue", "Text to match against the displayed or the source string.")));
			Text.Members.Add(Meta::DisplayText);
			Text.Members.Add(Meta::SourceText);
			RegisterQueryTermAggregate(MoveTemp(Text));
		}

		// --- Aggregate: `any`, also the default when no function name is given ---
		{
			FQueryAggregateTerm Any;
			Any.Name = TermRegistry::AnyTermName;
			Any.Description = LOCTEXT("TermAny", "Match text across a widget's type, name, and every meta value.");
			Any.Params.Add(LiteralParam(TEXT("value"), EWidgetFinderQueryParamType::String,
				LOCTEXT("ParamAnyValue", "Text to match against any string field.")));
			// Type, name and every meta term registered above, so `any` scans all content but no bool, int or point state.
			// Meta registered later, by another module, joins through RegisterQueryTermMeta.
			Any.Members.Add(TEXT("type"));
			Any.Members.Add(TEXT("name"));
			for (const TUniquePtr<FQueryCallableTerm>& MetaTermPtr : Catalog.Categories.FindChecked(EWidgetFinderQueryTermCategory::Meta).Terms)
			{
				if (TermRegistry::CanJoinAny(*MetaTermPtr))
				{
					Any.Members.Add(MetaTermPtr->Name);
				}
			}
			RegisterQueryTermAggregate(MoveTemp(Any));
		}

		// --- Combinators ---
		auto Combinator = [](const TCHAR* Name, Matcher::FMatcherFn Match, FText Desc)
		{
			FQueryCallableTerm Term;
			Term.Name = Name;
			Term.Description = MoveTemp(Desc);
			Term.Match = Match;
			Term.Params.Add(QueryParam(TEXT("query"), /*bVariadic*/ true,
				LOCTEXT("ParamCombinatorQuery", "One or more sub-queries.")));
			return Term;
		};
		RegisterQueryTermCombinator(Combinator(TEXT("and"), &Matcher::And, LOCTEXT("TermAnd", "All sub-queries match.")));
		RegisterQueryTermCombinator(Combinator(TEXT("or"), &Matcher::Or, LOCTEXT("TermOr", "Any sub-query matches.")));
		RegisterQueryTermCombinator(Combinator(TEXT("not"), &Matcher::Not, LOCTEXT("TermNot", "The (combined) sub-query does not match.")));

		// --- Relationships ---
		// CountParam names the optional offset along the axis, or is null for a term that has no axis to
		// travel. Omitting it, or passing *, means the whole axis; a number means exactly that far.
		auto Relationship = [](const TCHAR* Name, ERelationKind Relation, FText Desc,
			const TCHAR* CountParam, FText CountDesc, TArray<FName> Aliases = {})
		{
			FQueryRelationshipTerm Term;
			Term.Name = Name;
			Term.Aliases = MoveTemp(Aliases);
			Term.Description = MoveTemp(Desc);
			Term.Relation = Relation;
			Term.Params.Add(QueryParam(TEXT("query"), /*bVariadic*/ true,
				LOCTEXT("ParamRelQuery", "Sub-query the related widget must match.")));
			if (CountParam != nullptr)
			{
				FQueryParam Count = LiteralParam(CountParam, EWidgetFinderQueryParamType::Int,
					MoveTemp(CountDesc), QueryRule::GreaterThanZero);
				Count.bOptional = true;
				Term.Params.Add(MoveTemp(Count));
			}
			return Term;
		};
		const FText DepthDesc = LOCTEXT("ParamRelDepth", "Exactly this many levels away, or * for any depth.");
		const FText StepDesc = LOCTEXT("ParamRelStep", "Exactly this many sibling positions away, or * for all of them.");
		RegisterQueryTermRelationship(Relationship(TEXT("has"), ERelationKind::Descendant,
			LOCTEXT("TermHas", "A descendant matches, or the widget exactly depth levels below (1 = a direct child)."),
			TEXT("depth"), DepthDesc, { TEXT("contains"), TEXT("descendant") }));
		RegisterQueryTermRelationship(Relationship(TEXT("under"), ERelationKind::Ancestor,
			LOCTEXT("TermUnder", "Nested inside a match, or exactly depth levels below one (1 = its immediate parent)."),
			TEXT("depth"), DepthDesc, { TEXT("ancestor") }));
		RegisterQueryTermRelationship(Relationship(TEXT("innermost"), ERelationKind::Innermost,
			LOCTEXT("TermInnermost", "Matches the sub-query while no descendant does: the deepest of a nested stack."),
			nullptr, FText::GetEmpty()));
		RegisterQueryTermRelationship(Relationship(TEXT("outermost"), ERelationKind::Outermost,
			LOCTEXT("TermOutermost", "Matches the sub-query while no ancestor does: the topmost of a nested stack."),
			nullptr, FText::GetEmpty()));
		RegisterQueryTermRelationship(Relationship(TEXT("next"), ERelationKind::Next,
			LOCTEXT("TermNext", "Every following sibling of a match, or the one exactly step positions after."),
			TEXT("step"), StepDesc, { TEXT("following") }));
		RegisterQueryTermRelationship(Relationship(TEXT("prev"), ERelationKind::Prev,
			LOCTEXT("TermPrev", "Every preceding sibling of a match, or the one exactly step positions before."),
			TEXT("step"), StepDesc, { TEXT("previous"), TEXT("preceding") }));
		RegisterQueryTermRelationship(Relationship(TEXT("sibling"), ERelationKind::Sibling,
			LOCTEXT("TermSibling", "Any other child of the same parent, so next and prev together."),
			nullptr, FText::GetEmpty(), { TEXT("siblings") }));

		// --- Selector ---
		{
			FQueryCallableTerm Sel;
			Sel.Name = TEXT("sel");
			Sel.Description = LOCTEXT("TermSel", "Embed a selector path, e.g. sel(//text(Save)).");
			FQueryParam PathParam;
			PathParam.Name = TEXT("path");
			PathParam.Type = EWidgetFinderQueryParamType::Path;
			PathParam.Description = LOCTEXT("ParamSelPath", "A /, // selector path.");
			Sel.Params.Add(MoveTemp(PathParam));
			RegisterQueryTermSelector(MoveTemp(Sel));
		}
	}
}

#undef LOCTEXT_NAMESPACE
