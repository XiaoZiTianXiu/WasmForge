// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "Sections/TemplateSequenceSection.h"
#include "TemplateSequenceSectionExtensions.generated.h"

struct FMovieSceneBindingProxy;

/**
 * Function library containing the property multiplier methods hoisted onto UTemplateSequenceSection for scripting.
 */
UCLASS()
class UTemplateSequenceSectionExtensions : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Adds a multiplier channel with a default of 1 over a property that the template sequence animates. Binding is
	 * one of the template sequence's bindings and PropertyPath names a property track on it, which decides the
	 * multiplier types it supports: FloatProperty for float tracks, the location and rotation types for transform tracks.
	 * Returns the index of the new entry, which is also its channel's index in the section's channel proxy.
	 * Raises a script error and returns INDEX_NONE when the section has no template sequence, the path is empty, the
	 * binding is not found, the path matches no property track or more than one, the type is unsupported, the
	 * multiplier already exists or the section is not writable.
	 */
	UFUNCTION(meta = (ScriptMethod, PythonCallable))
	static int32 AddPropertyScale(UTemplateSequenceSection* const Section, const FMovieSceneBindingProxy& Binding, const FString& PropertyPath, const ETemplateSectionPropertyScaleType PropertyScaleType);

	/** Removes the multiplier channel at Index, raising a script error for an out of range index or a section that is not writable */
	UFUNCTION(meta = (ScriptMethod, PythonCallable))
	static void RemovePropertyScale(UTemplateSequenceSection* const Section, const int32 Index);

	/** Returns a copy of the section's multiplier entries, in channel proxy order */
	UFUNCTION(meta = (ScriptMethod, PythonCallable))
	static TArray<FTemplateSectionPropertyScale> GetPropertyScales(UTemplateSequenceSection* const Section);
};
