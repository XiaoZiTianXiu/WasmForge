// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "Misc/Guid.h"
#include "Templates/ValueOrError.h"
#include "UObject/ObjectMacros.h"

template <typename T> class TSubclassOf;

class UMovieSceneSequence;
class UObject;
class UTemplateSequence;

/**
 * Utility class for template sequence factories
 */
class FTemplateSequenceFactoryUtil
{
public:

	// Create a new template sequence
	static UTemplateSequence* CreateTemplateSequence(UObject* InParent, FName InName, EObjectFlags Flags, TSubclassOf<UTemplateSequence> InSequenceClass, TSubclassOf<UObject> InObjectTemplateClass);

	// Create a new spawnable for the chosen root object class, with a spawn track that keeps it spawned throughout.
	// Returns the new binding, or why no object spawner could create the class.
	static TValueOrError<FGuid, FText> InitializeSpawnable(UMovieSceneSequence* InTemplateSequence, TSubclassOf<UObject> InObjectTemplateClass);
};

