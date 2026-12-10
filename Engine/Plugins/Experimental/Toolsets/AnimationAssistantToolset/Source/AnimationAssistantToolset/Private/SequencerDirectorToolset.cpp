// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerDirectorToolset.h"

#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "MovieSceneSection.h"
#include "MovieSceneDynamicBinding.h"
#include "Sections/MovieSceneEventTriggerSection.h"
#include "Channels/MovieSceneEventChannel.h"
#include "MovieSceneTimeHelpers.h"
#include "ScopedTransaction.h"

#include "Bindings/MovieSceneReplaceableDirectorBlueprintBinding.h"
#include "Bindings/MovieSceneSpawnableDirectorBlueprintBinding.h"

#include "MovieSceneSequenceEditor.h"
#include "MovieSceneDirectorBlueprintUtils.h"
#include "MovieSceneDynamicBindingUtils.h"

#include "ExtensionLibraries/MovieSceneConditionExtensions.h"
#include "Conditions/MovieSceneDirectorBlueprintCondition.h"
#include "Conditions/MovieSceneDirectorBlueprintConditionUtils.h"

#include "Conditions/MovieSceneCondition.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node_FunctionEntry.h"
#include "Kismet2/BlueprintEditorUtils.h"

#include "SequencerTools.h"

#define LOCTEXT_NAMESPACE "SequencerDirectorToolset"

namespace UE::SequencerDirectorToolset::Private
{
	// Find the FMovieSceneDynamicBinding owned by the binding with the given GUID.
	// Works for any custom-binding type that exposes one (Replaceable and Spawnable
	// DirectorBlueprintBinding both do) because it goes through the sequence's own
	// dynamic-binding iteration rather than casting to a specific class.
	// Returns nullptr when no dynamic binding is registered for that GUID.
	FMovieSceneDynamicBinding* FindDynamicBinding(UMovieScene* MovieScene, const FGuid& BindingGuid)
	{
		if (!MovieScene)
		{
			return nullptr;
		}

		// IterateDynamicBindings walks the sequence's bindings and yields each
		// FMovieSceneDynamicBinding* paired with its owning binding GUID. It takes
		// a void callback with no early-out, so every binding is visited; the
		// !Found guard keeps the first match rather than the last.
		FMovieSceneDynamicBinding* Found = nullptr;
		FMovieSceneDynamicBindingUtils::IterateDynamicBindings(
			MovieScene,
			[&Found, &BindingGuid](const FGuid& InGuid, FMovieSceneDynamicBinding& InDynamic)
			{
				if (InGuid == BindingGuid && !Found)
				{
					Found = &InDynamic;
				}
			});
		return Found;
	}
}

UBlueprint* USequencerDirectorToolset::GetOrCreateDirectorBlueprint(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(
			TEXT("GetOrCreateDirectorBlueprint: Sequence is null"),
			ELogVerbosity::Error);
		return nullptr;
	}

	FMovieSceneSequenceEditor* SequenceEditor = FMovieSceneSequenceEditor::Find(Sequence);
	if (!SequenceEditor)
	{
		FFrame::KismetExecutionMessage(
			TEXT("GetOrCreateDirectorBlueprint: no sequence editor registered for this sequence type"),
			ELogVerbosity::Error);
		return nullptr;
	}

	if (!SequenceEditor->SupportsDirectorBlueprint(Sequence))
	{
		FFrame::KismetExecutionMessage(
			TEXT("GetOrCreateDirectorBlueprint: sequence type does not support a Director Blueprint"),
			ELogVerbosity::Error);
		return nullptr;
	}

	return SequenceEditor->GetOrCreateDirectorBlueprint(Sequence);
}

bool USequencerDirectorToolset::AddEventKey(
	UMovieSceneSequence* Sequence,
	UMovieSceneEventSectionBase* EventSection,
	UObject* BoundObject,
	const FString& FunctionName,
	int32 Frame,
	bool bCallInEditor)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("AddEventKey: Sequence is null"), ELogVerbosity::Error);
		return false;
	}
	if (!EventSection)
	{
		FFrame::KismetExecutionMessage(TEXT("AddEventKey: EventSection is null"), ELogVerbosity::Error);
		return false;
	}
	if (!BoundObject)
	{
		FFrame::KismetExecutionMessage(TEXT("AddEventKey: BoundObject is null"), ELogVerbosity::Error);
		return false;
	}
	if (FunctionName.IsEmpty())
	{
		FFrame::KismetExecutionMessage(TEXT("AddEventKey: FunctionName is empty"), ELogVerbosity::Error);
		return false;
	}

	// We currently support UMovieSceneEventTriggerSection (the common case;
	// event-track sections that fire on key crossing). Repeater sections fire
	// every frame and don't carry per-frame keys - wiring those is a separate
	// flow that this helper intentionally does not attempt.
	UMovieSceneEventTriggerSection* TriggerSection = Cast<UMovieSceneEventTriggerSection>(EventSection);
	if (!TriggerSection)
	{
		const FString Message = FString::Printf(
			TEXT("AddEventKey: EventSection must be a UMovieSceneEventTriggerSection. Got: %s"),
			*EventSection->GetClass()->GetName());
		FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
		return false;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		FFrame::KismetExecutionMessage(TEXT("AddEventKey: Sequence has no MovieScene"), ELogVerbosity::Error);
		return false;
	}

	// The section must belong to Sequence. Without this a section from another
	// sequence would be bound to THIS sequence's Director Blueprint and keyed,
	// leaving a cross-sequence event that references an endpoint its own sequence
	// knows nothing about. Matches the Binding.Sequence check in
	// CreateDynamicBindingResolver.
	if (EventSection->GetTypedOuter<UMovieScene>() != MovieScene)
	{
		FFrame::KismetExecutionMessage(
			TEXT("AddEventKey: EventSection does not belong to Sequence."),
			ELogVerbosity::Error);
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("AddEventKey", "Add Event Key"));
	Sequence->Modify();
	TriggerSection->Modify();

	// Step 1: Create the endpoint on the Director Blueprint.
	const FSequencerQuickBindingResult Endpoint =
		USequencerToolsFunctionLibrary::CreateQuickBinding(Sequence, BoundObject, FunctionName, bCallInEditor);

	if (!USequencerToolsFunctionLibrary::IsEventEndpointValid(Endpoint))
	{
		Transaction.Cancel();
		FFrame::KismetExecutionMessage(
			TEXT("AddEventKey: CreateQuickBinding produced an invalid endpoint. Confirm BoundObject's class has a method matching FunctionName."),
			ELogVerbosity::Error);
		return false;
	}

	// This entry point supplies no payload values, so any parameters the target
	// function takes are left unset and default-construct at runtime. That is a
	// supported use (the common case is a single bool), but it is silent otherwise:
	// CreateEvent below only emits a generic count-mismatch warning. Name the
	// parameters here so the caller can see which ones defaulted and switch to the
	// low-level GetOrCreateDirectorBlueprint path if they need real values.
	if (Endpoint.PayloadNames.Num() > 0)
	{
		FFrame::KismetExecutionMessage(
			*FString::Printf(
				TEXT("AddEventKey: '%s' takes payload parameter(s) [%s] which this entry point cannot set; they will default-construct at runtime. Use GetOrCreateDirectorBlueprint + BlueprintTools to author an event with explicit payload values."),
				*FunctionName, *FString::Join(Endpoint.PayloadNames, TEXT(", "))),
			ELogVerbosity::Warning);
	}

	// Step 2: Wrap the endpoint in a MovieSceneEvent bound to this section.
	const TArray<FString> EmptyPayload;
	FMovieSceneEvent EventValue = USequencerToolsFunctionLibrary::CreateEvent(
		Sequence, TriggerSection, Endpoint, EmptyPayload);

	// Step 3: Convert display-rate frame to tick resolution and add the key.
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameNumber TickFrame =
		FFrameRate::TransformTime(FFrameTime(Frame), DisplayRate, TickResolution).FrameNumber;

	TriggerSection->EventChannel.GetData().AddKey(TickFrame, EventValue);

	return true;
}

UK2Node_FunctionEntry* USequencerDirectorToolset::CreateDynamicBindingResolver(
	UMovieSceneSequence* Sequence,
	const FMovieSceneBindingProxy& Binding,
	const FString& FunctionName)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("CreateDynamicBindingResolver: Sequence is null"), ELogVerbosity::Error);
		return nullptr;
	}
	if (!Binding.BindingID.IsValid())
	{
		FFrame::KismetExecutionMessage(TEXT("CreateDynamicBindingResolver: Binding is invalid"), ELogVerbosity::Error);
		return nullptr;
	}
	if (FunctionName.IsEmpty())
	{
		FFrame::KismetExecutionMessage(TEXT("CreateDynamicBindingResolver: FunctionName is empty"), ELogVerbosity::Error);
		return nullptr;
	}
	if (Binding.Sequence != Sequence)
	{
		FFrame::KismetExecutionMessage(
			TEXT("CreateDynamicBindingResolver: Binding does not belong to Sequence. Pass a binding obtained from get_bindings on the same sequence."),
			ELogVerbosity::Error);
		return nullptr;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return nullptr;
	}

	FMovieSceneDynamicBinding* DynamicBinding =
		UE::SequencerDirectorToolset::Private::FindDynamicBinding(MovieScene, Binding.BindingID);
	if (!DynamicBinding)
	{
		FFrame::KismetExecutionMessage(
			TEXT("CreateDynamicBindingResolver: Binding has no FMovieSceneDynamicBinding. The binding must be a Replaceable/Spawnable DirectorBlueprintBinding custom binding type."),
			ELogVerbosity::Error);
		return nullptr;
	}

	FMovieSceneSequenceEditor* SequenceEditor = FMovieSceneSequenceEditor::Find(Sequence);
	if (!SequenceEditor || !SequenceEditor->SupportsDirectorBlueprint(Sequence))
	{
		FFrame::KismetExecutionMessage(
			TEXT("CreateDynamicBindingResolver: sequence does not support a Director Blueprint"),
			ELogVerbosity::Error);
		return nullptr;
	}

	UBlueprint* Blueprint = SequenceEditor->GetOrCreateDirectorBlueprint(Sequence);
	if (!Blueprint)
	{
		FFrame::KismetExecutionMessage(
			TEXT("CreateDynamicBindingResolver: failed to create or acquire Director Blueprint"),
			ELogVerbosity::Error);
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("CreateDynamicBindingResolver", "Create Dynamic Binding Resolver"));
	Blueprint->Modify();
	Sequence->Modify();
	// The FMovieSceneDynamicBinding mutated below lives on the MovieScene, which is a
	// separate UObject from the Sequence - Modify() is per-object, so the Sequence's
	// does not cover it. Without this, undo leaves the binding pointing at the
	// newly created resolver. The editor's endpoint picker Modifies the MovieScene
	// for the same reason.
	MovieScene->Modify();

	// UMovieSceneDynamicBindingEndpointUtil::SampleResolveBinding is the canonical
	// stub UFunction used as the EndpointSignature template. Its signature is
	// "FMovieSceneDynamicBindingResolveResult ()" - it takes NO parameters, which is
	// why the resolve-params pin has to be added explicitly below.
	// Look up by string to avoid the private-access check on the C++ symbol
	// (the function is declared `private`, but UFUNCTION reflection ignores
	// C++ visibility).
	UFunction* SignatureFunction = UMovieSceneDynamicBindingEndpointUtil::StaticClass()->FindFunctionByName(
		TEXT("SampleResolveBinding"));
	if (!SignatureFunction)
	{
		Transaction.Cancel();
		FFrame::KismetExecutionMessage(
			TEXT("CreateDynamicBindingResolver: SampleResolveBinding stub function missing - internal engine error"),
			ELogVerbosity::Error);
		return nullptr;
	}

	FMovieSceneDirectorBlueprintEndpointDefinition EndpointDefinition;
	EndpointDefinition.EndpointType = EMovieSceneDirectorBlueprintEndpointType::Function;
	EndpointDefinition.GraphName = FunctionName;
	EndpointDefinition.EndpointName = FunctionName;
	EndpointDefinition.EndpointSignature = SignatureFunction;

	// SampleResolveBinding takes NO parameters, and CreateFunctionEndpoint derives the
	// entry node's pins from the signature function plus ExtraPins only. Without this
	// the generated graph has no resolve-params pin at all, the scan below finds
	// nothing, ResolveParamsPinName stays NAME_None, and
	// MovieSceneDynamicBindingBlueprintExtension never forwards the runtime params.
	// (Contrast the condition path, whose SampleDirectorBlueprintCondition signature
	// already declares an FMovieSceneConditionContext parameter, so its pin exists.)
	EndpointDefinition.AddExtraOutputPin(
		TEXT("ResolveParams"),
		UEdGraphSchema_K2::PC_Struct,
		FMovieSceneDynamicBindingResolveParams::StaticStruct());

	UK2Node_FunctionEntry* FunctionEntry =
		FMovieSceneDirectorBlueprintUtils::CreateFunctionEndpoint(Blueprint, EndpointDefinition);
	if (!FunctionEntry)
	{
		Transaction.Cancel();
		FFrame::KismetExecutionMessage(
			TEXT("CreateDynamicBindingResolver: failed to create function endpoint on the Director Blueprint"),
			ELogVerbosity::Error);
		return nullptr;
	}

	// FMovieSceneDynamicBindingInvoker refuses to resolve in a non-game world
	// unless the compiled function carries CallInEditor, so without this the
	// binding silently falls back to its default object during editor preview
	// and scrubbing.
	FunctionEntry->MetaData.bCallInEditor = true;

	// Bind the endpoint to the FMovieSceneDynamicBinding so the resolver fires
	// at runtime, and ensure the dynamic-binding blueprint extension exists on
	// the Director BP (without it, the compiled function name doesn't get
	// stamped onto the binding).
	FMovieSceneDynamicBindingUtils::SetEndpoint(MovieScene, DynamicBinding, FunctionEntry);
	FMovieSceneDynamicBindingUtils::EnsureBlueprintExtensionCreated(Sequence, Blueprint);

	// Same requirement as CreateConditionEndpoint: SetEndpoint does not bind the
	// resolve-params pin, so without this the runtime
	// FMovieSceneDynamicBindingResolveParams is never forwarded into the authored
	// resolver. The editor's picker binds it right after SetEndpoint
	// (FMovieSceneDynamicBindingCustomization). Parameter pins are outputs on the
	// function entry node.
	for (UEdGraphPin* Pin : FunctionEntry->Pins)
	{
		if (Pin
			&& Pin->Direction == EGPD_Output
			&& Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Struct
			&& Pin->PinType.PinSubCategoryObject == FMovieSceneDynamicBindingResolveParams::StaticStruct())
		{
			DynamicBinding->ResolveParamsPinName = Pin->GetFName();
			break;
		}
	}

	// Mark the blueprint structurally modified so the next compile picks up
	// the new function. The agent is expected to call BlueprintToolset.CompileBlueprint
	// after authoring the body; that's what populates
	// DynamicBinding->CompiledFunctionName.
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);

	return FunctionEntry;
}

UK2Node_FunctionEntry* USequencerDirectorToolset::CreateConditionEndpoint(
	UMovieSceneSequence* Sequence,
	UObject* ConditionHost,
	const FString& FunctionName,
	int32 RowIndex)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("CreateConditionEndpoint: Sequence is null"), ELogVerbosity::Error);
		return nullptr;
	}
	if (!ConditionHost)
	{
		FFrame::KismetExecutionMessage(TEXT("CreateConditionEndpoint: ConditionHost is null"), ELogVerbosity::Error);
		return nullptr;
	}
	if (FunctionName.IsEmpty())
	{
		FFrame::KismetExecutionMessage(TEXT("CreateConditionEndpoint: FunctionName is empty"), ELogVerbosity::Error);
		return nullptr;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return nullptr;
	}

	UMovieSceneSection* Section = Cast<UMovieSceneSection>(ConditionHost);
	UMovieSceneTrack* Track = Cast<UMovieSceneTrack>(ConditionHost);
	if (!Section && !Track)
	{
		FFrame::KismetExecutionMessage(
			TEXT("CreateConditionEndpoint: ConditionHost must be a MovieSceneSection or MovieSceneTrack"),
			ELogVerbosity::Error);
		return nullptr;
	}

	// The host must belong to Sequence. Without this an endpoint created on THIS
	// sequence's Director Blueprint would be attached to a host owned by another
	// sequence, whose own director BP has no such function - the condition would
	// then be silently skipped at runtime. Matches the Binding.Sequence check in
	// CreateDynamicBindingResolver.
	if (ConditionHost->GetTypedOuter<UMovieScene>() != MovieScene)
	{
		FFrame::KismetExecutionMessage(
			TEXT("CreateConditionEndpoint: ConditionHost does not belong to Sequence."),
			ELogVerbosity::Error);
		return nullptr;
	}

	// Read the host's current condition through the same accessors the
	// condition-attach toolset uses, so section / whole-track / track-row are
	// handled the one canonical way. RowIndex only applies to a track host.
	auto GetHostCondition = [&]() -> UMovieSceneCondition*
	{
		if (Section)
		{
			return UMovieSceneConditionExtensions::GetSectionCondition(Section);
		}
		return RowIndex < 0
			? UMovieSceneConditionExtensions::GetTrackCondition(Track)
			: UMovieSceneConditionExtensions::GetTrackRowCondition(Track, RowIndex);
	};

	UMovieSceneCondition* Existing = GetHostCondition();
	UMovieSceneDirectorBlueprintCondition* Condition = Cast<UMovieSceneDirectorBlueprintCondition>(Existing);
	if (!Condition && Existing)
	{
		FFrame::KismetExecutionMessage(
			TEXT("CreateConditionEndpoint: host already carries a non-director-blueprint condition. Clear it via MovieSceneConditionExtensions.ClearSectionCondition or ClearTrackCondition first."),
			ELogVerbosity::Error);
		return nullptr;
	}

	FMovieSceneSequenceEditor* SequenceEditor = FMovieSceneSequenceEditor::Find(Sequence);
	if (!SequenceEditor || !SequenceEditor->SupportsDirectorBlueprint(Sequence))
	{
		FFrame::KismetExecutionMessage(
			TEXT("CreateConditionEndpoint: sequence does not support a Director Blueprint"),
			ELogVerbosity::Error);
		return nullptr;
	}

	UBlueprint* Blueprint = SequenceEditor->GetOrCreateDirectorBlueprint(Sequence);
	if (!Blueprint)
	{
		FFrame::KismetExecutionMessage(
			TEXT("CreateConditionEndpoint: failed to create or acquire Director Blueprint"),
			ELogVerbosity::Error);
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("CreateConditionEndpoint", "Create Director Blueprint Condition"));
	Blueprint->Modify();
	Sequence->Modify();
	// See CreateDynamicBindingResolver: the condition data mutated below is reached
	// through the MovieScene, which needs its own Modify() for undo to restore it.
	MovieScene->Modify();

	// Create the director-blueprint condition on the host if there isn't one yet,
	// delegating attachment to the shared condition extension, then re-read it.
	if (!Condition)
	{
		if (Section)
		{
			UMovieSceneConditionExtensions::SetSectionCondition(Section, UMovieSceneDirectorBlueprintCondition::StaticClass());
		}
		else if (RowIndex < 0)
		{
			UMovieSceneConditionExtensions::SetTrackCondition(Track, UMovieSceneDirectorBlueprintCondition::StaticClass());
		}
		else
		{
			UMovieSceneConditionExtensions::SetTrackRowCondition(Track, RowIndex, UMovieSceneDirectorBlueprintCondition::StaticClass());
		}

		Condition = Cast<UMovieSceneDirectorBlueprintCondition>(GetHostCondition());
	}

	if (!Condition)
	{
		Transaction.Cancel();
		FFrame::KismetExecutionMessage(
			TEXT("CreateConditionEndpoint: failed to create the Director Blueprint Condition on the host"),
			ELogVerbosity::Error);
		return nullptr;
	}

	// Snapshot the condition before its DirectorBlueprintConditionData is rewritten
	// below (SetEndpoint, and the context-pin binding). On the reuse path - a host
	// that already carries a director condition - nothing else Modifies it, so undo
	// would not restore its previous endpoint data. Harmless on the just-created
	// path, where it is already part of this transaction.
	Condition->Modify();

	// The condition endpoint signature is "bool (const FMovieSceneConditionContext&)".
	// UMovieSceneDirectorBlueprintConditionEndpointUtil::SampleDirectorBlueprintCondition
	// is the canonical stub used as the EndpointSignature template; look it up by
	// string to avoid the private-access check on the C++ symbol.
	UFunction* SignatureFunction = UMovieSceneDirectorBlueprintConditionEndpointUtil::StaticClass()->FindFunctionByName(
		TEXT("SampleDirectorBlueprintCondition"));
	if (!SignatureFunction)
	{
		Transaction.Cancel();
		FFrame::KismetExecutionMessage(
			TEXT("CreateConditionEndpoint: SampleDirectorBlueprintCondition stub function missing - internal engine error"),
			ELogVerbosity::Error);
		return nullptr;
	}

	FMovieSceneDirectorBlueprintEndpointDefinition EndpointDefinition;
	EndpointDefinition.EndpointType = EMovieSceneDirectorBlueprintEndpointType::Function;
	EndpointDefinition.GraphName = FunctionName;
	EndpointDefinition.EndpointName = FunctionName;
	EndpointDefinition.EndpointSignature = SignatureFunction;

	UK2Node_FunctionEntry* FunctionEntry =
		FMovieSceneDirectorBlueprintUtils::CreateFunctionEndpoint(Blueprint, EndpointDefinition);
	if (!FunctionEntry)
	{
		Transaction.Cancel();
		FFrame::KismetExecutionMessage(
			TEXT("CreateConditionEndpoint: failed to create function endpoint on the Director Blueprint"),
			ELogVerbosity::Error);
		return nullptr;
	}

	// Conditions are evaluated during editor scrub as well as at runtime.
	FunctionEntry->MetaData.bCallInEditor = true;

	// Bind the endpoint to the condition and ensure the condition blueprint
	// extension exists on the Director BP, so the next compile stamps the
	// generated function name onto DirectorBlueprintConditionData.
	FMovieSceneDirectorBlueprintConditionUtils::SetEndpoint(MovieScene, &Condition->DirectorBlueprintConditionData, FunctionEntry);
	FMovieSceneDirectorBlueprintConditionUtils::EnsureBlueprintExtensionCreated(Sequence, Blueprint);

	// SetEndpoint does not bind the condition-context pin, so without this the
	// runtime FMovieSceneConditionContext is never forwarded into the authored
	// function. The editor's endpoint picker performs this same scan-and-bind
	// immediately after SetEndpoint (FMovieSceneDirectorBlueprintConditionCustomization).
	// Parameter pins are outputs on the function entry node.
	for (UEdGraphPin* Pin : FunctionEntry->Pins)
	{
		if (Pin
			&& Pin->Direction == EGPD_Output
			&& Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Struct
			&& Pin->PinType.PinSubCategoryObject == FMovieSceneConditionContext::StaticStruct())
		{
			Condition->DirectorBlueprintConditionData.ConditionContextPinName = Pin->GetFName();
			break;
		}
	}

	// The agent authors the bool-returning body, then BlueprintToolset.CompileBlueprint
	// populates DirectorBlueprintConditionData.CompiledFunctionName; without that the
	// condition is skipped at runtime.
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);

	return FunctionEntry;
}

bool USequencerDirectorToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}

#undef LOCTEXT_NAMESPACE
