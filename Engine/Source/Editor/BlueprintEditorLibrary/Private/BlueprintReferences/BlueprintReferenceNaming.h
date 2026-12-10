// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Templates/Function.h"

class FField;
class FProperty;
class UBlueprint;
class UClass;
class UField;
class UFunction;
class UObject;
class UStruct;

namespace UE::BlueprintReferences
{
	// The engine names a Blueprint's generated class after the asset with this suffix, and exports no symbol for it.
	inline constexpr const TCHAR* GeneratedClassSuffix = TEXT("_C");

	// A /Package/Asset spelling as an object path; a spelling with an inner '.' is one already.
	FString ObjectPathForAsset(const FString& Spelling);

	// "self" when Context's class chain resolves Owner and the node is self-context, else the owner's type spelling. A node with a target pin names its owner's type even when the owner is the Blueprint's own.
	FString MemberOwnerSpelling(const UClass& Owner, const UBlueprint* Context, bool bSelfContext = true);

	// The authored name, which is what a reference spells for a member.
	FString MemberSpelling(const UField& Field);
	FString MemberSpelling(const FField& Field);

	// Native names shared by more than one type of the given kind (UClass, UScriptStruct or UEnum).
	const TSet<FString>& DuplicatedNativeNames(const UClass& Kind);

	// Visits the functions a member reference on Scope can resolve: the class chain, then each interface.
	void ForEachMemberFunction(const UClass* Scope, TFunctionRef<void(UFunction&)> Visit);

	/**
	 * Resolves a function by authored name, then by exact FName. A display-name spelling is recognized
	 * only to name the reference to use in OutError; it never resolves.
	 */
	UFunction* FindMemberFunction(UClass* Scope, const FString& Member, FString& OutError);

	// Resolves a property by authored name, then by exact FName, refusing a name both spell differently. Covers user-defined struct members.
	FProperty* FindMemberProperty(UStruct* Scope, const FString& Member, FString& OutError);

	namespace Private
	{
		/**
		 * A class or struct path spelled as a reference owner: the bare name for native types, the package for assets. A native type whose
		 * name is a reserved owner word keeps its path, so the owner it names is never read as the word.
		 */
		FString OwnerSpellingForPath(const FString& ClassPath, bool bIsClass);

		// The class a read would have named for Class, so both directions normalize alike; Class itself if it has none.
		const UClass* AuthoritativeOrSelf(const UClass* Class);

		// Whether Context's own class chain resolves Owner, which a reference spells as "self".
		bool OwnerIsSelf(const UClass& Owner, const UBlueprint* Context);

		// Drops the census and its module subscription; used when the subscriptions are released.
		void ResetNamingCensus();

		/**
		 * The resolvers behind FindMemberFunction and FindMemberProperty, without a miss message: null means no
		 * member matched, or, with OutAmbiguity set, that more than one did. Creation uses these so a miss can
		 * fall through to the next kind of member.
		 */
		UFunction* FindMemberFunctionExact(UClass* Scope, const FString& Member, FString& OutAmbiguity);
		FProperty* FindMemberPropertyExact(UStruct* Scope, const FString& Member, FString& OutAmbiguity);
	}
}
