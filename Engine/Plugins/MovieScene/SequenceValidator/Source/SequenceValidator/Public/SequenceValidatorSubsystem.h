// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Misc/FrameTime.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/ObjectPtr.h"

#include "SequenceValidatorSubsystem.generated.h"

#define UE_API SEQUENCEVALIDATOR_API

class UMovieSceneSequence;
class UMovieSceneSubSection;

/** How serious a Sequence Validator finding is. */
UENUM(BlueprintType)
enum class ESequenceValidationSeverity : uint8
{
	Info,
	Warning,
	Error,
};

/** A validation rule registered with the Sequence Validator. */
USTRUCT(BlueprintType)
struct FSequenceValidationRuleDescription
{
	GENERATED_BODY()

	/** The rule's name, as the Sequence Validator's Rules list shows it and as ValidateSequence accepts it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	FString Name;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	FString Description;

	/** Whether ValidateSequence runs the rule when no rule names are given. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	bool bEnabledByDefault = true;
};

/** A problem a Sequence Validator rule found in a sequence. */
USTRUCT(BlueprintType)
struct FSequenceValidationFinding
{
	GENERATED_BODY()

	/** The name of the rule that reported the finding. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	FString RuleName;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	ESequenceValidationSeverity Severity = ESequenceValidationSeverity::Info;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	FString Message;

	/** The object the finding is about, usually a section. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	TObjectPtr<UObject> Target;

	/** The sequence that contains Target: the validated sequence, or one of its subsequences. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	TObjectPtr<UMovieSceneSequence> Sequence;

	/**
	 * The sub sections leading from the validated sequence to Sequence, outermost first. Empty when Target is in the
	 * validated sequence, and when one of the sub sections no longer exists.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	TArray<TObjectPtr<UMovieSceneSubSection>> SubSectionTrail;

	/** Whether the finding is at a particular time, given by LocalTime. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	bool bHasLocalTime = false;

	/** Where the finding is, in the tick resolution of Sequence and in its local time. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sequence Validator")
	FFrameTime LocalTime;
};

/**
 * Script access to the Sequence Validator rules, which check sequences for common authoring mistakes such as
 * duplicate keys, sections a frame or two off notable times, sections on sub-frames, and missing assets or bindings.
 */
UCLASS(MinimalAPI)
class USequenceValidatorSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/** List the validation rules registered with the Sequence Validator. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FSequenceValidationRuleDescription> GetValidationRules() const;

	/**
	 * Run validation rules on Sequence and its subsequences, as the Sequence Validator window does. The sequence is
	 * not modified. Findings in, or reached through, subsequences hidden in this editor are left out.
	 * @param RuleNames The names of the rules to run, from GetValidationRules; a name runs every rule that has it.
	 *                  Empty runs every rule enabled by default.
	 * @return The findings, empty when the rules found nothing.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read", AutoCreateRefTerm = "RuleNames"))
	UE_API TArray<FSequenceValidationFinding> ValidateSequence(UMovieSceneSequence* Sequence, const TArray<FString>& RuleNames);

	//~ IToolsetProvider interface
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
};

#undef UE_API
