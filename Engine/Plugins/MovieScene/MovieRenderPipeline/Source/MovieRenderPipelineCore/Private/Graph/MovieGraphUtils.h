// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// Forward declares
class FAudioDevice;
class UMovieGraphPin;
class UMovieGraphPipeline;
class UMovieGraphEvaluatedConfig;
class UMovieGraphNode;
class UEnum;
struct FMovieGraphEvaluationContext;
enum class EMovieGraphValueType : uint8;
namespace Audio
{
	class FMixerDevice;
}

namespace UE::MovieGraph
{
	/**
	 * Generate a unique name given a set of existing names and the desired base name. The base name will
	 * be given a postfix value if it conflicts with an existing name (eg, if the base name is "Foo" but
	 * there's already an existing name "Foo", the generated name would be "Foo 1").
	 */
	FString GetUniqueName(const TArray<FString>& InExistingNames, const FString& InBaseName);

	/**
	 * Gets the resolved value of an input pin (InFromPin), given all of its connections (InConnectedPins). Providing an evaluation context is needed,
	 * mostly to ensure that recursion doesn't occur. The resolved value is provided in OutResolvedValue as the serialized representation.
	 * Returns true if a value could be resolved, else false.
	 *
	 * Generally the normal graph evaluation process should resolve values, and using this method might indicate you're doing the wrong thing.
	 * However, for some non-setting nodes, it may be necessary to resolve values manually since non-setting nodes are not evaluated like normal
	 * setting nodes.
	 */
	bool ResolveConnectedPinValue(UMovieGraphPin* InFromPin, const TArray<UMovieGraphPin*>& InConnectedPins, const FMovieGraphEvaluationContext& InEvaluationContext, FString& OutResolvedValue);

	/**
	 * Resolves the value of one of InNode's own (built-in) input pins via its connection, using the subgraph stack and value resolution stack
	 * from InContext. Provides the serialized value in OutResolvedValue. Returns false if the pin doesn't exist, isn't connected, or its value
	 * can't be resolved.
	 */
	bool ResolveInputPinValue(const UMovieGraphNode* InNode, const FName& InPinName, const FMovieGraphEvaluationContext& InContext, FString& OutResolvedValue);

	/** Gets the name of a value type (eg, "Int32"), for use in messages. */
	FString GetValueTypeName(const EMovieGraphValueType InValueType);

	/**
	 * Parses a Bool value given as "true" or "false" (in any case) or as a decimal whole number (non-zero is true), ignoring surrounding
	 * whitespace. Returns false if the value isn't a valid Bool.
	 */
	bool ParseBool(const FString& InValue, bool& bOutValue);

	/** Parses an optionally-signed decimal whole number that fits in an int64. Returns false if the value isn't a valid whole number. */
	bool ParseInteger(const FString& InValue, int64& OutValue);

	/** Parses a finite decimal number with an optional sign and exponent (eg, "-1.5", "2", "1e-3"). Returns false for invalid or overflowing values. */
	bool ParseFloatingPoint(const FString& InValue, double& OutValue);

	/** Parses a Text value in serialized form (eg, NSLOCTEXT(...) or INVTEXT(...)) or as plain text. */
	FText ParseText(const FString& InValue);

	/**
	 * Parses an enumerator of InEnum from its name, display name, or value. For a flags enum, also parses a combination of flags, given as names
	 * separated by '|' or as a number. Returns false if the value isn't a value of InEnum.
	 */
	bool ParseEnum(const FString& InValue, const UEnum* InEnum, int64& OutValue);

	namespace Audio
	{
		/** Gets the audio device from the supplied world context (or nullptr if it could not be determined). */
		FAudioDevice* GetAudioDeviceFromWorldContext(const UObject* InWorldContextObject);

		/** Gets the audio mixer from the supplied world context (or nullptr if it could not be determined). */
		::Audio::FMixerDevice* GetAudioMixerDeviceFromWorldContext(const UObject* InWorldContextObject);

		/** Determines if the pipeline can generate audio. */
		bool IsMoviePipelineAudioOutputSupported(const UObject* InWorldContextObject);
	}

	namespace Capture
	{
		FString PrepareCapturePath(
			const UMovieGraphPipeline* InPipeline,
			const TObjectPtr<UMovieGraphEvaluatedConfig>& InEvaluatedConfig,
			const FString& InPathFormat, const FString& InExt, bool InForShot);
	}

#if WITH_EDITOR
	void ValidateAlphaProjectSettings(const FText& InRequestingFeatureLabel, bool bMandatePrimitiveAlphaHoldout = false);
#endif
}
