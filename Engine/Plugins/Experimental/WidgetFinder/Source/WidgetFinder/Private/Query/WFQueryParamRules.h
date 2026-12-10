// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Misc/Optional.h"
#include "Query/WFQueryValue.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"

namespace UE::WidgetFinder::Private
{
	/**
	 * A constraint on one parsed argument, beyond what its type guarantees. The parser runs it on the value
	 * Validator::Default produced, so a rule never re-parses the raw token.
	 *
	 * A derived rule builds both texts from its own data: the signature fragment follows the type in a term's
	 * usage form, and the sentence is what a failed parse says.
	 */
	class FQueryParamRule
	{
	public:
		virtual ~FQueryParamRule() = default;

		/** Does the parsed argument satisfy the constraint? */
		virtual bool Check(const FQueryValueVariant& Value) const = 0;

		/** Compact form for a term signature (eg: checked|unchecked, [1, inf]). */
		const FText& GetSignatureText() const { return SignatureText; }

		/** The constraint as a sentence, for the parse error and the syntax doc. */
		const FText& GetDocText() const { return DocText; }

	protected:
		FQueryParamRule(FText InSignatureText, FText InDocText)
			: SignatureText(MoveTemp(InSignatureText))
			, DocText(MoveTemp(InDocText))
		{
		}

	private:
		FText SignatureText;
		FText DocText;
	};

	/** Restricts a String argument to a fixed token set, compared case-insensitively. */
	class FQueryParamAllowedValuesRule final : public FQueryParamRule
	{
	public:
		explicit FQueryParamAllowedValuesRule(TArray<FString> InAllowedValues);

		virtual bool Check(const FQueryValueVariant& Value) const override;

	private:
		TArray<FString> AllowedValues;
	};

	/** Bounds an Int argument inclusively. An unset end is unbounded, so at least one must be set. */
	class FQueryParamRangeRule final : public FQueryParamRule
	{
	public:
		FQueryParamRangeRule(TOptional<int32> InMinValue, TOptional<int32> InMaxValue);

		virtual bool Check(const FQueryValueVariant& Value) const override;

	private:
		TOptional<int32> MinValue;
		TOptional<int32> MaxValue;
	};

	/**
	 * Every rule by name, populated with the built-ins on construction so no term can register before them.
	 * Rules are heap-owned here alone, a parameter storing only the name, so a name resolves to one stable
	 * instance shared by every parameter using it.
	 */
	class FQueryParamRuleRegistry
	{
	public:
		static FQueryParamRuleRegistry& Get();

		/** Takes ownership under Name. A duplicate is logged and ignored, the first registration winning. */
		void Register(FName Name, TUniquePtr<const FQueryParamRule> Rule);

		/**
		 * Null for None, the unconstrained common case, and for a name never registered, which the term
		 * registry reports at registration.
		 */
		const FQueryParamRule* FindRule(FName Name) const;

	private:
		FQueryParamRuleRegistry();

		void RegisterBuiltins();

		TMap<FName, TUniquePtr<const FQueryParamRule>> Rules;
	};
}
