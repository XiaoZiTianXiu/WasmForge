// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Query/WFQueryMatchers.h"
#include "Query/WFQueryRelations.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"
#include "WFQueryTermTypes.h"

namespace UE::WidgetFinder::Private
{
	/**
	 * One declared parameter of a term. A literal param is fully declarative, these fields describing the
	 * token shape Validator::Default enforces, while Query and Path params are structural.
	 */
	struct FQueryParam
	{
		FName Name;
		EWidgetFinderQueryParamType Type = EWidgetFinderQueryParamType::String;
		FText Description;

		bool bOptional = false;
		bool bVariadic = false;
		bool bAllowMatchAny = true;
		bool bAllowPartialMatch = false;

		/**
		 * Names the constraint on the parsed value, resolved through FQueryParamRuleRegistry.
		 * None, the common case, means unconstrained. Named rather than owned, so this stays plain data.
		 */
		FName Rule;
	};

	/** Identity and documentation shared by every term. */
	struct FQueryTermBase
	{
		/**
		 * Virtual only so the catalog can delete a specialization through the base TUniquePtr it is stored in;
		 * nothing here is overridden. The rest are defaulted because declaring the destructor would otherwise
		 * suppress the move constructor, and registration moves terms by value into MakeUnique.
		 */
		FQueryTermBase() = default;
		virtual ~FQueryTermBase() = default;
		FQueryTermBase(const FQueryTermBase&) = default;
		FQueryTermBase& operator=(const FQueryTermBase&) = default;
		FQueryTermBase(FQueryTermBase&&) = default;
		FQueryTermBase& operator=(FQueryTermBase&&) = default;

		FName Name;
		TArray<FName> Aliases;
		FText Description;
		EWidgetFinderQueryTermCategory Category = EWidgetFinderQueryTermCategory::Value;

		/**
		 * Non-empty where the stored meta value is a list joined by it (isa, tag), so the matcher splits and
		 * matches each element independently. Empty matches the whole stored value.
		 */
		FString MultiValueSeparator;
	};

	/** Everything taking parsed arguments and evaluating through a matcher, so every concrete term. */
	struct FQueryCallableTerm : FQueryTermBase
	{
		TArray<FQueryParam> Params;
		Matcher::FMatcherFn Match = nullptr;

		/** Usage form, synthesized from Params at registration. */
		FString Signature;
	};

	/** An aggregate: its single value is OR-matched across the named member terms' fields. */
	struct FQueryAggregateTerm : FQueryCallableTerm
	{
		TArray<FName> Members;
	};

	/** A relationship: the graph resolves which records satisfy the sub-query. */
	struct FQueryRelationshipTerm : FQueryCallableTerm
	{
		ERelationKind Relation = ERelationKind::Descendant;
	};

	/**
	 * One category's entry in the catalog. Terms are owned by pointer so a category can hold a concrete
	 * specialization without slicing it to the base. That pointer is what FindTerm hands out and the parser
	 * downcasts by Category.
	 */
	struct FQueryTermCategory
	{
		FText Description;
		TArray<TUniquePtr<FQueryCallableTerm>> Terms;
	};

	/** Every registered term grouped by category: the payload GetQuerySyntax returns. */
	struct FQueryTermCatalog
	{
		/** Keyed by kind. Iterate EWidgetFinderQueryTermCategory in order for a stable presentation. */
		TMap<EWidgetFinderQueryTermCategory, FQueryTermCategory> Categories;

		/** Grammar overview plus the legend for the per-term Signature tokens. */
		FText Description;
	};

	/**
	 * The single source of truth for every query term: a singleton populated with the built-ins on
	 * construction and extensible by other modules before the first query. The parser looks each name up
	 * here, an unregistered one being a parse error, reads the term's params to parse its arguments, then
	 * evaluation runs its matcher.
	 *
	 * Register at module startup, before any query, since callers cache raw term pointers on parsed nodes.
	 * Terms are heap-owned so those addresses survive the catalog's containers growing.
	 */
	class FQueryTermRegistry
	{
	public:
		static FQueryTermRegistry& Get();

		// Split so each takes only the fields its category uses. Category, and a Match default for Meta, are
		// filled in by the call.
		void RegisterQueryTermValue(FQueryCallableTerm Term);
		void RegisterQueryTermMeta(FQueryCallableTerm Term);
		void RegisterQueryTermCombinator(FQueryCallableTerm Term);
		void RegisterQueryTermSelector(FQueryCallableTerm Term);
		void RegisterQueryTermAggregate(FQueryAggregateTerm Term);
		void RegisterQueryTermRelationship(FQueryRelationshipTerm Term);

		/** The whole grammar as one object: categories, descriptions and per-term signatures. */
		const FQueryTermCatalog& GetCatalog() const { return Catalog; }

		/** Look a term up by name or alias, case-insensitively through FName. Null when unregistered. */
		const FQueryCallableTerm* FindTerm(FName Name) const;

		/**
		 * Build a meta term, a name plus one literal value param, from its parts. Shared by the built-ins and
		 * the public RegisterMetaQueryTerm, so an externally registered key gets exactly the shape a built-in
		 * one does. Static because RegisterBuiltins runs from the constructor, where Get() would re-enter this
		 * singleton.
		 *
		 * A named Rule constrains the value and, on a String, disables globbing over it.
		 */
		static FQueryCallableTerm MakeMetaTerm(FName Key, FText Description, EWidgetFinderQueryParamType ValueType,
			const TCHAR* MultiValueSeparator, FName Rule,
			FName ValueParamName, FText ValueParamDescription);

	private:
		FQueryTermRegistry();

		/** Seed the category buckets and their descriptions, plus the grammar text, before any term. */
		void RegisterCategories();
		void RegisterBuiltins();

		/**
		 * Shared registration tail: stamp Category, cache Signature, own the term, index its name and aliases.
		 * Returns the owned term, or null when the name was taken.
		 */
		const FQueryCallableTerm* AddTerm(EWidgetFinderQueryTermCategory Category, TUniquePtr<FQueryCallableTerm> Term);

		FQueryTermCatalog Catalog;
		TMap<FName, const FQueryCallableTerm*> Lookup;
	};
}
