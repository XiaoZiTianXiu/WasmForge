// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Promises/RigPromiseSemanticResolution.h"

#include "Misc/Char.h"
#include "Misc/Optional.h"
#include "Promises/RigPromise.h"
#include "Promises/RigPromiseResolution.h"
#include "Promises/RigPromiseStore.h"
#include "Rigs/RigHierarchyDefines.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"

namespace UE::ControlRig::Promises::Private
{
	/** An address of one or more elements in a promise. */
	struct FRigPromiseAddress
	{
		/** The label of the promise */
		FName Label = NAME_None;

		/** The module instance which promised it. Only set for modular rig promises. */
		FName ModuleInstance = NAME_None;

		/** Set when a single element is addressed. Counts from the front when >= 0, from the back when < 0. */
		TOptional<int32> Index = 0;

		/** True if the address has no brackets, referring to a single element. */
		bool bWithoutBrackets = true;
	};

	/** Returns true where the text holds a whole number. A neative number means indexing from the back. */
	[[nodiscard]] static bool IsWholeNumber(const FString& InText)
	{
		const int32 TextLength = InText.Len();
		const int32 FirstDigitIndex = InText.StartsWith(TEXT("-"), ESearchCase::CaseSensitive) ? 1 : 0;

		if (TextLength <= FirstDigitIndex)
		{
			return false;
		}

		for (int32 CharacterIndex = FirstDigitIndex; CharacterIndex < TextLength; CharacterIndex++)
		{
			if (!FChar::IsDigit(InText[CharacterIndex]))
			{
				return false;
			}
		}

		return true;
	}

	/** Splits the module name and label */
	static void SplitModuleNameAndLabel(
		const FString& InModuleInstanceAndLabel,
		FName& OutLabel,
		FName& OutModuleName)
	{
		FString ModuleInstance;
		FString Label;

		if (InModuleInstanceAndLabel.Split(
			FRigHierarchyModulePath::ModuleNameSuffix,
			&ModuleInstance,
			&Label,
			ESearchCase::CaseSensitive))
		{
			OutModuleName = ModuleInstance.IsEmpty() ? NAME_None : FName(*ModuleInstance);
			OutLabel = Label.IsEmpty() ? NAME_None : FName(*Label);

			return;
		}

		OutModuleName = NAME_None;
		OutLabel = FName(*InModuleInstanceAndLabel);
	}

	/**
	 * Parses an address into a label and an index, unset where the text holds neither.
	 *
	 * Refuses a malformed address, so a missing bracket, a non-numeric index or text past the brackets
	 * all return nothing.
	 */
	[[nodiscard]] static TOptional<FRigPromiseAddress> ParseAddress(FString InAddress)
	{
		InAddress.TrimStartAndEndInline();

		int32 BracketIndex = INDEX_NONE;
		if (!InAddress.FindChar(TEXT('<'), BracketIndex))
		{
			if (InAddress.IsEmpty())
			{
				return {};
			}

			FRigPromiseAddress Address;
			SplitModuleNameAndLabel(InAddress, Address.Label, Address.ModuleInstance);

			return Address.Label.IsNone() ? TOptional<FRigPromiseAddress>() : Address;
		}

		const bool bBracketsWellFormed = BracketIndex > 0 &&
			InAddress.EndsWith(TEXT(">"), ESearchCase::CaseSensitive);

		if (!bBracketsWellFormed)
		{
			return {};
		}

		FRigPromiseAddress Address;
		Address.bWithoutBrackets = false;

		SplitModuleNameAndLabel(InAddress.Left(BracketIndex), Address.Label, Address.ModuleInstance);

		if (Address.Label.IsNone())
		{
			return {};
		}

		const int32 IndexTextLength = InAddress.Len() - BracketIndex - 2;
		const FString IndexText = InAddress.Mid(BracketIndex + 1, IndexTextLength);

		if (IndexText.IsEmpty())
		{
			Address.Index.Reset();

			return Address;
		}

		int32 ParsedIndex = 0;

		const bool bIndexParsed = IsWholeNumber(IndexText) &&
			LexTryParseString(ParsedIndex, *IndexText);

		if (!bIndexParsed)
		{
			return {};
		}

		Address.Index = ParsedIndex;

		return Address;
	}

	/** Returns the one promise whose name, as InGetName reads it, matches the address; nullptr for none or several. */
	[[nodiscard]] static const FRigPromise* FindPromiseNamed(
		const FRigPromiseStore& InPromiseStore,
		const FRigPromiseAddress& InAddress,
		TFunctionRef<FName(const FRigPromise&)> InGetName,
		bool& bOutAmbiguous)
	{
		const FRigPromise* FoundPromise = nullptr;
		bOutAmbiguous = false;

		for (const TArray<FRigPromise>* const FiledPromises :
			{ &InPromiseStore.GetTenablePromises(), &InPromiseStore.GetUntenablePromises() })
		{
			for (const FRigPromise& Promise : *FiledPromises)
			{
				const bool bMatchesAddress = InGetName(Promise) == InAddress.Label &&
					Promise.Key.ModuleName == InAddress.ModuleInstance;

				if (!bMatchesAddress)
				{
					continue;
				}

				if (FoundPromise)
				{
					bOutAmbiguous = true;
					return nullptr;
				}

				FoundPromise = &Promise;
			}
		}

		return FoundPromise;
	}

	/**
	 * Returns the promise that matches the address, or nullptr when no promise or more than one matches.
	 *
	 * By label first, then by the name the derivation gave it before its label was shortened, so an address written
	 * against the long name still resolves where that name picks out one promise.
	 */
	[[nodiscard]] static const FRigPromise* FindAddressedPromise(
		const FRigPromiseStore& InPromiseStore,
		const FRigPromiseAddress& InAddress)
	{
		bool bAmbiguous = false;
		if (const FRigPromise* const ByLabel = FindPromiseNamed(InPromiseStore, InAddress,
			[](const FRigPromise& InPromise) { return InPromise.Label; }, bAmbiguous))
		{
			return ByLabel;
		}
		if (bAmbiguous)
		{
			return nullptr;
		}
		return FindPromiseNamed(InPromiseStore, InAddress,
			[](const FRigPromise& InPromise) { return InPromise.DerivedName; }, bAmbiguous);
	}
}

namespace UE::ControlRig::Promises
{
	FRigPromiseSemanticResolution::FRigPromiseSemanticResolution(
		const FRigPromiseStore& InPromiseStore,
		const FRigPromiseResolution& InResolution)
		: PromiseStore(InPromiseStore)
		, Resolution(InResolution)
	{
	}

	TArray<FRigElementKey> FRigPromiseSemanticResolution::Resolve(const FString& InAddress) const
	{
		using namespace UE::ControlRig::Promises::Private;

		const TOptional<FRigPromiseAddress> Address = ParseAddress(InAddress);
		if (!Address.IsSet())
		{
			return {};
		}

		const FRigPromise* const Promise = FindAddressedPromise(PromiseStore, *Address);
		if (!Promise)
		{
			return {};
		}

		const FRigResolvedPromise* const ResolvedPromise = Resolution.FindResolvedPromise(*Promise);
		if (!ResolvedPromise)
		{
			return {};
		}

		if (const bool bWholeRange = !Address->Index.IsSet())
		{
			return ResolvedPromise->Elements;
		}

		if (Address->bWithoutBrackets)
		{
			// Require the promise to declare exactly one element, so a range that produced one element
			// does not resolve without brackets.
			const bool bCoversExactlyOne = Promise->MinCount == 1 &&
				Promise->MaxCount.IsSet() &&
				Promise->MaxCount.GetValue() == 1;

			if (!bCoversExactlyOne)
			{
				return {};
			}
		}

		// When the index is negative, count back from the end, so -1 reaches the last element. 
		// An index past either end reaches nothing.
		const int32 ElementIndex = Address->Index.GetValue() < 0 ?
			ResolvedPromise->Elements.Num() + *Address->Index :
			*Address->Index;

		const TOptional<FRigElementKey> Element = ResolvedPromise->FindElement(ElementIndex);

		return Element.IsSet() ? TArray<FRigElementKey>({ *Element }) : TArray<FRigElementKey>();
	}

	TOptional<FString> FRigPromiseSemanticResolution::FindPromisedElementLabel(
		const FRigElementKey& Element,
		const bool bConsiderUntenablePromises) const
	{
		TOptional<FString> Result;

		const FRigPromiseKey* PromiseKeyPtr = Resolution.FindPromise(Element);
		if (!PromiseKeyPtr)
		{
			return Result;
		}

		const FRigPromise* PromisePtr = [PromiseKeyPtr, bConsiderUntenablePromises, this]() -> const FRigPromise*
			{
				const FRigPromise* TenablePromisePtr = PromiseStore.GetTenablePromises().FindByPredicate(
					[PromiseKeyPtr](const FRigPromise& Promise)
					{
						return Promise.Key == *PromiseKeyPtr;
					});
				if (TenablePromisePtr)
				{
					return TenablePromisePtr;
				}

				if (!bConsiderUntenablePromises)
				{
					return nullptr;
				}

				const FRigPromise* UntenablePromisePtr = PromiseStore.GetUntenablePromises().FindByPredicate(
					[PromiseKeyPtr](const FRigPromise& Promise)
					{
						return Promise.Key == *PromiseKeyPtr;
					});

				return UntenablePromisePtr;
			}();
		if (!PromisePtr)
		{
			return Result;
		}

		const FRigResolvedPromise* ResolvedPromisePtr = Resolution.FindResolvedPromise(*PromisePtr);
		if (!ResolvedPromisePtr)
		{
			return Result;
		}

		const int32 ElementIndex =
			ResolvedPromisePtr->Elements.IndexOfByPredicate([&Element](const FRigElementKey& PromisedElement)
			{
				return PromisedElement == Element;
			});

		if (ElementIndex != INDEX_NONE)
		{
			if (PromisePtr->Key.ModuleName.IsNone())
			{
				Result = FString::Printf(TEXT("%s<%i>"), *PromisePtr->Label.ToString(), ElementIndex);
			}
			else
			{
				Result = FString::Printf(TEXT("%s/%s<%i>"), *PromisePtr->Key.ModuleName.ToString(), *PromisePtr->Label.ToString(), ElementIndex);
			}
		}

		return Result;
	}
}
