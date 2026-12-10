// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Misc/NotNull.h"
#include "Templates/Function.h"
#include "Templates/ValueOrError.h"

class UMetaHumanCollection;
class UObject;
struct FInstancedPropertyBag;
struct FMetaHumanPaletteItemPath;
struct FMetaHumanPipelineSlotSelection;
struct FPropertyChangedEvent;

namespace UE::MetaHuman::Private
{
/**
 * Walks each root's graph at most once. Only use it while the graphs can't change, e.g. after every
 * undo record has been restored and before reconciliation edits them.
 */
class FReferencedObjectCache
{
public:
	bool IsObjectReferencedByRoot(UObject* Root, UObject* Object);

private:
	TMap<UObject*, TSet<UObject*>> ReferencedObjectsByRoot;
};

/** Returns true on success. On failure, raises the error for script callers and returns false. */
bool SucceedOrRaiseScriptError(const TValueOrError<void, FText>& Result);

FString DescribeSlotSelection(const FMetaHumanPipelineSlotSelection& Selection);

/** Describes a property-change event on a staged object as a changed thing, relative to the session. */
FString DescribePropertyChange(const UObject* Session, const UObject* ChangedObject, const FPropertyChangedEvent& Event);

TValueOrError<void, FText> ValidateCollectionForUnpack(const UMetaHumanCollection* Collection);

/** Unpacks a validated Collection. OnCompleted runs when the pipeline finishes, before OnCollectionBuilt is broadcast. */
TValueOrError<void, FText> UnpackValidatedCollection(UMetaHumanCollection* Collection, TFunction<void()> OnCompleted);

/** Returns the parameters that a built Collection declares for an item, or nullptr if it declares none. */
const FInstancedPropertyBag* FindDeclaredInstanceParameters(TNotNull<const UMetaHumanCollection*> Collection, const FMetaHumanPaletteItemPath& ItemPath);
}
