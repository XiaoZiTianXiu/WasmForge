// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"

#include "VVMVerseAccessSpecifier.generated.h"

/** Mirrors uLang::SAccessLevel::EKind — sync enforced by static_assert in VVMVerseAccessSpecifier.cpp. */
UENUM()
enum class EVerseAccessLevel : uint8
{
	Public = 0,       // Unrestricted access
	Internal = 1,     // Access limited to the current module (verse default)
	Protected = 2,    // Access limited to the current class and subclasses
	Private = 3,      // Access limited to the current class
	Scoped = 4,       // Access limited to a code-specified list of modules
	EpicInternal = 5, // Access limited to Epic code
};

/**
 * Verse access specifier: combines a level kind with optional scope module paths.
 * Mirrors uLang::SAccessLevel (kind + _Scopes).
 */
USTRUCT()
struct FVerseAccessSpecifier
{
	GENERATED_BODY()

	FVerseAccessSpecifier() = default;

	FVerseAccessSpecifier(EVerseAccessLevel InKind, TArray<FString> InScopes = {})
		: Kind(InKind)
		, ScopeModulePaths(MoveTemp(InScopes))
	{
	}

	[[nodiscard]] TOptional<EVerseAccessLevel> GetAccess() const { return Kind; }
	[[nodiscard]] TConstArrayView<FString> GetAccessScopes() const { return ScopeModulePaths; }

	UPROPERTY()
	TOptional<EVerseAccessLevel> Kind;

	// Scoped:    explicit module paths granted access.
	// Internal:  the single module path this is internal to.
	// Private:   the single class path this is private to.
	// Protected: the single class path this is protected to.
	UPROPERTY()
	TArray<FString> ScopeModulePaths;
};

inline FString LexToString(EVerseAccessLevel Access)
{
	return StaticEnum<EVerseAccessLevel>()->GetNameStringByValue(static_cast<int64>(Access));
}
