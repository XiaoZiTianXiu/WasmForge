// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/NotNull.h"
#include "UObject/Object.h"
#include "VerseVM/VVMVerseAccessSpecifier.h"

#include "VVMVerseSubobjectBase.generated.h"

class UBaseVerseSubobject;

namespace UE::AccessSpecifier
{
/**
 * Returns the Verse access specifier declared on the field that owns this subobject.
 * The specifier is relative to the owning class — see UBaseVerseSubobject class comment.
 */
COREUOBJECT_API FVerseAccessSpecifier GetOwningFieldAccessSpecifier(TNotNull<const UBaseVerseSubobject*> Subobject);

/** Sets the Verse access specifier on this subobject. Call once during initialization. */
COREUOBJECT_API void SetOwningFieldAccessSpecifier(TNotNull<UBaseVerseSubobject*> Subobject, const FVerseAccessSpecifier& InSpec);
} // namespace UE::AccessSpecifier

/**
 * Base class for UObject subobjects owned by a Verse class (entities, components).
 * Carries the Verse-level accessibility declared on the owning field, not the object itself —
 * conceptually this is the access specifier of the field on the parent that points here.
 * Default is Public for backward compatibility with all existing subobjects.
 * This class is intended to be temporary until access data is stored directly on the owning field.
 */
UCLASS(MinimalAPI, Abstract)
class UBaseVerseSubobject : public UObject
{
	GENERATED_BODY()

private:
	UPROPERTY()
	FVerseAccessSpecifier VerseAccessibility;

	friend FVerseAccessSpecifier UE::AccessSpecifier::GetOwningFieldAccessSpecifier(TNotNull<const UBaseVerseSubobject*>);
	friend void UE::AccessSpecifier::SetOwningFieldAccessSpecifier(TNotNull<UBaseVerseSubobject*>, const FVerseAccessSpecifier&);
};
