// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Tools/PropertySetTedsTypes.h"
#include "UObject/NameTypes.h"

class SWidget;
class UClass;
class UInteractiveTool;
class UObject;

#define UE_API MODELESSTOOLS_API

namespace UE::ModelessTools
{
	/** Override-key "Purpose" segment names. Shared so every TU composes the exact same key. */
	namespace PurposeNames
	{
		static const FName Full      = FName(TEXT("Full"));
		static const FName Sectioned = FName(TEXT("Sectioned"));
		static const FName QS        = FName(TEXT("QS"));
	}
}

/**
 * Process-wide ground-truth registry of per-property widget override generators.
 *
 * Other modules push entries into this registry from their own StartupModule.
 * The ModelessTools TEDS data-storage factory snapshots the relevant subset
 * onto each property-set row at FPropertySetObjectTag-add time.
 *
 * Key format: "OwnerClass.PropertyName.Purpose" composed as a single FName.
 *   - OwnerClass is the UClass*->GetName() of the class that declared the
 *     property (no "U"/"A" prefix; matches UClass::GetName output).
 *   - PropertyName is the UPROPERTY identifier.
 *   - Purpose is one of the short names "Full", "Sectioned", "QS".
 *
 * Storage is a flat TMap<FName, TFunction<...>>. Class-chain matching is done
 * at lookup time by composing candidate keys for each class in the chain and
 * picking the most-derived hit. This is not a hot path.
 */
class FPropertyOverrideRegistry
{
public:
	using FGenerator = TFunction<TOptional<FModelessPropertyOverride>(UObject*, UInteractiveTool*)>;

	static UE_API FPropertyOverrideRegistry& Get();

	/**
	 * Register a generator for the composed key.
	 *
	 * Key format is "OwnerClass.PropertyName.Purpose"; see class header.
	 * Re-registering the same key overwrites the previous entry.
	 */
	UE_API void Register(FName Key, FGenerator Generator);

	/**
	 * Walks OwnerClass and its superclasses (most-derived first) and collects
	 * every entry whose key matches "<ClassName>.*.<Purpose>".
	 *
	 * If multiple classes in the chain register a key with the same property
	 * name, the most-derived class wins (by virtue of being inserted first).
	 */
	TArray<TPair<FName, FGenerator>> CollectForClassChain(const UClass* OwnerClass, FName Purpose) const;

	/**
	 * Compose a key from its three parts. Provided as a helper so callers and
	 * the TEDS factory share the exact same formatting.
	 */
	static UE_API FName ComposeKey(FName OwnerClassName, FName PropertyName, FName Purpose);

private:
	FPropertyOverrideRegistry() = default;

	TMap<FName, FGenerator> Entries;
};

#undef UE_API
