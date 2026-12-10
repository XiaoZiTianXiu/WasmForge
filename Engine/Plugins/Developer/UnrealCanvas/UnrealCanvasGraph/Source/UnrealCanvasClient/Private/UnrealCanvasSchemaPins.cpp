// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSchemaPins.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBundlePorts.h"
#include "UnrealCanvasParamSpec.h"
#include "UnrealCanvasServiceRegistry.h"

namespace
{
	/** One of the node's input pins, flattened to the five facts a plan turns on. */
	struct FNodeInputPin
	{
		FString Id;
		FString Name;
		FName DataType;
		bool bBundle = false;
		bool bSystemManaged = false;
	};

	TArray<FNodeInputPin> ReadInputPins(const TSharedPtr<FJsonObject>& NodeJson)
	{
		TArray<FNodeInputPin> Out;

		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		if (!NodeJson.IsValid() || !NodeJson->TryGetArrayField(TEXT("pins"), Pins) || !Pins)
		{
			return Out;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Pins)
		{
			const TSharedPtr<FJsonObject>* PinObject = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(PinObject) || !PinObject)
			{
				continue;
			}

			FString Direction;
			(*PinObject)->TryGetStringField(TEXT("direction"), Direction);
			if (Direction == TEXT("output"))
			{
				continue;
			}

			FNodeInputPin Pin;
			if (!(*PinObject)->TryGetStringField(TEXT("id"), Pin.Id) || Pin.Id.IsEmpty())
			{
				continue;
			}

			FString Name;
			(*PinObject)->TryGetStringField(TEXT("name"), Name);
			Pin.Name = Name;

			FString DataType;
			(*PinObject)->TryGetStringField(TEXT("dataType"), DataType);
			Pin.DataType = FName(*DataType);

			(*PinObject)->TryGetBoolField(TEXT("bundle"), Pin.bBundle);
			(*PinObject)->TryGetBoolField(TEXT("systemManaged"), Pin.bSystemManaged);

			Out.Add(MoveTemp(Pin));
		}

		return Out;
	}

	/**
	 * Split `<root>_<n>` into its parts, built ON UnrealCanvasParamSpec::VariadicFamilyRoot so the family
	 * rule has exactly one implementation -- the lazy-group / end-anchor subtlety it documents is not
	 * something a second regex here would reliably reproduce.
	 *
	 * `OutSerial` is the name's own 1-based number, not an ordinal: families are 1-based and holes are
	 * legal, so the number is compared against the declared max and used for nothing else.
	 */
	bool ParseFamilyPin(const FString& PinName, FString& OutRoot, int32& OutSerial)
	{
		OutRoot = UnrealCanvasParamSpec::VariadicFamilyRoot(PinName);
		if (OutRoot.IsEmpty() || PinName.Len() <= OutRoot.Len() + 1)
		{
			return false;
		}

		OutSerial = FCString::Atoi(*PinName.RightChop(OutRoot.Len() + 1));
		return OutSerial >= 1;
	}

	/**
	 * Pin names with an incoming edge, PLUS the family root of each -- the superset the gate grammar
	 * needs, for the reason VariadicFamilyRoot's own comment gives: `anyPinConnected` names a PORT, and
	 * a wired variadic port appears in the document only as its minted member pins.
	 */
	TSet<FString> ConnectedNames(const TArray<FNodeInputPin>& Inputs, const TSet<FString>& ConnectedPinIds)
	{
		TSet<FString> Names;
		for (const FNodeInputPin& Pin : Inputs)
		{
			if (!ConnectedPinIds.Contains(Pin.Id))
			{
				continue;
			}
			Names.Add(Pin.Name);

			FString Root;
			int32 Serial = 0;
			if (ParseFamilyPin(Pin.Name, Root, Serial))
			{
				Names.Add(Root);
			}
		}
		return Names;
	}
}

namespace UnrealCanvasSchemaPins
{
	FString PinNameForSpec(const FUnrealCanvasServiceSchema& Schema, const FString& PinId)
	{
		const FUnrealCanvasServicePin* Spec = Schema.Pins.FindByPredicate(
			[&PinId](const FUnrealCanvasServicePin& Candidate) { return Candidate.Id == PinId; });

		if (!Spec || Spec->bVariadic || Spec->Semantic.IsNone())
		{
			return PinId;
		}

		// Uniquely claimed, or the id stands -- and the claim is keyed on (semantic, DATATYPE), not on
		// the semantic alone. Several live schemas tag an image pin and a video pin `reference` at once
		// (kling-v3-omni-video, gemini-omni-flash, seed-audio-1-0); under a semantic-only key each would
		// look contested and keep its provider id, which is the opposite of what the pairing means. Two
		// pins that really do claim the same port identity cannot both be named for it, and naming one
		// of them for it would make which one a matter of declaration order.
		int32 Claims = 0;
		for (const FUnrealCanvasServicePin& Other : Schema.Pins)
		{
			if (!Other.bVariadic && Other.Semantic == Spec->Semantic && Other.DataType == Spec->DataType)
			{
				++Claims;
			}
		}

		return Claims == 1 ? Spec->Semantic.ToString() : PinId;
	}

	FPlan PlanForSchema(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FUnrealCanvasServiceSchema* Schema,
		const TSet<FString>& ConnectedPinIds)
	{
		FPlan Plan;

		// A schema we cannot read is not evidence that the node's pins are wrong. See the header.
		if (!NodeJson.IsValid() || !Schema)
		{
			return Plan;
		}

		const TArray<FNodeInputPin> Inputs = ReadInputPins(NodeJson);

		FUnrealCanvasVisibilityContext Context;
		Context.ConnectedPinNames = ConnectedNames(Inputs, ConnectedPinIds);
		{
			const TSharedPtr<FJsonObject>* Params = nullptr;
			const TSharedPtr<FJsonObject> NodeParams =
				(NodeJson->TryGetObjectField(TEXT("params"), Params) && Params) ? *Params : nullptr;

			// GetEffectiveParams rather than Params: a gate keyed on one of the four legacy video enum
			// fields reads undefined without their synthesized defaults filled in, and `mode` -- the
			// param the Luma pin gates hang off -- is one of them on several schemas.
			Context.Params = UnrealCanvasParamSpec::FillDefaults(Schema->GetEffectiveParams(), NodeParams);
		}

		// ── Index the schema, by every name a node pin may legitimately carry ────────────────────
		TMap<FString, const FUnrealCanvasServicePin*> ScalarByName;
		TMap<FString, const FUnrealCanvasServicePin*> FamilyByRoot;
		TSet<const FUnrealCanvasServicePin*> Visible;

		for (const FUnrealCanvasServicePin& Spec : Schema->Pins)
		{
			if (UnrealCanvasParamSpec::Evaluate(Spec.Visibility, Context))
			{
				Visible.Add(&Spec);
			}

			if (Spec.bVariadic)
			{
				FamilyByRoot.Add(Spec.Id, &Spec);
				continue;
			}

			// Both spellings: the id the schema declares, and the semantic a migrated pin was renamed
			// to. A pin carrying either is the same pin, and indexing only one of them makes a model
			// switch between two providers of the same semantic add a duplicate.
			ScalarByName.Add(Spec.Id, &Spec);
			const FString Named = PinNameForSpec(*Schema, Spec.Id);
			if (Named != Spec.Id)
			{
				ScalarByName.Add(Named, &Spec);
			}
		}

		/**
		 * Does the node already carry this pin -- the SAME pin, not merely the name?
		 *
		 * DataType-matched, and every "already there, nothing to do" question in this function is, for
		 * one reason: the removal pass below refuses to keep a pin whose type the new schema does not
		 * declare, so an add pass that answered the untyped question would see the doomed pin, mint
		 * nothing, and hand back a plan that removes an input and never replaces it. Two providers
		 * declaring `source` as an image and as a video is all it takes.
		 *
		 * The web escapes this by construction rather than by care -- its removal and its add are
		 * separate store operations, so the next reconcile tick mints what the previous one retired.
		 * This plan is computed once, from one snapshot, and is applied as one transaction, so it has to
		 * be self-consistent the first time. Same end state either way.
		 */
		auto HasInputPin = [&Inputs](const FString& Name, const FName DataType)
		{
			return Inputs.ContainsByPredicate(
				[&Name, DataType](const FNodeInputPin& Pin)
				{
					return Pin.Name == Name && Pin.DataType == DataType;
				});
		};

		/** The same question for a family: any inline member the new schema would keep. */
		auto HasFamilyMembers = [&Inputs](const FUnrealCanvasServicePin& Spec)
		{
			return Inputs.ContainsByPredicate(
				[&Spec](const FNodeInputPin& Pin)
				{
					FString Root;
					int32 Serial = 0;
					return ParseFamilyPin(Pin.Name, Root, Serial)
						&& Root == Spec.Id
						&& Pin.DataType == Spec.DataType;
				});
		};

		/**
		 * Bound or inline, for one declared family on this node.
		 *
		 * Three questions in a fixed order, and the order is the rule:
		 *  1. a `perSlotIndex` family is INLINE-ONLY however the node is configured -- its per-slot param
		 *     has no pin to hang off once the array arrives down one wire;
		 *  2. inline members already in the document WIN over the strategy param, which is the web's
		 *     inline-adopt branch: a family the document has materialised IS the family, and a receptacle
		 *     minted beside it shadows wires the user can see -- the "video generator ignores its inputs"
		 *     bug;
		 *  3. only then the node's own strategy.
		 */
		auto IsBoundFamily = [&](const FUnrealCanvasServicePin& Spec)
		{
			return !Spec.bPerSlotIndex
				&& !HasFamilyMembers(Spec)
				&& UnrealCanvasBundlePorts::ResolveStrategy(NodeJson, Spec.Id) == UnrealCanvasBundlePorts::EStrategy::Bound;
		};

		// ── Adds: what the schema declares and the node lacks ────────────────────────────────────
		for (const FUnrealCanvasServicePin& Spec : Schema->Pins)
		{
			if (!Visible.Contains(&Spec))
			{
				continue;
			}

			// Every pin this plan mints is system-managed and promoted, and both are load-bearing:
			// system-managed is the mark that makes the pin removable by a LATER model change (an
			// authored pin never is), and promoted is what puts it on the node body rather than
			// leaving it reachable only from the details panel.
			//
			// No LABEL, on any of them, and that is a deviation worth naming rather than a shortcut. The
			// web labels a semantic-RENAMED scalar from `SEMANTIC_VOCABULARY` -- a per-category table that
			// lives only in the frontend and is not served by any route -- and leaves every other minted
			// pin unlabelled. Writing the SCHEMA's label instead would put a different string in the
			// document than the web puts there ("First Frame" where the web writes "Start frame"), and
			// transcribing the table into C++ makes a second copy of data whose own comment calls adding an
			// entry "a deliberate, reviewed act". Absent is the one option that is a strict subset of what
			// the web writes rather than a disagreement with it. The fix is upstream: publish the
			// vocabulary from the server and both clients label from one source.
			FUnrealCanvasManifestPin Add;
			Add.DataType = Spec.DataType;
			Add.bPromoted = true;
			Add.bSystemManaged = true;

			if (!Spec.bVariadic)
			{
				const FString Name = PinNameForSpec(*Schema, Spec.Id);
				if (HasInputPin(Name, Spec.DataType) || HasInputPin(Spec.Id, Spec.DataType))
				{
					continue;
				}

				Add.Name = Name;
				Plan.Adds.Add(MoveTemp(Add));
				continue;
			}

			if (IsBoundFamily(Spec))
			{
				if (HasInputPin(Spec.Id, Spec.DataType))
				{
					continue;
				}
				Add.Name = Spec.Id;
				Add.bBundle = true;
				Plan.Adds.Add(MoveTemp(Add));
				continue;
			}

			// Inline. Members already present are the family, so there is nothing to open.
			if (HasFamilyMembers(Spec))
			{
				continue;
			}

			// Bootstrap the declared opening count. Deliberately no trailing-empty-slot growth -- that
			// belongs to the wiring gesture (UnrealCanvasBundlePorts), and doing it here too would give a node
			// one more empty slot every time a param was touched.
			//
			// The EFFECTIVE max, so a conditional cap of zero opens nothing: luma-agents-ray-3-2 declares
			// its keyframe family max 0 outside edit mode, which is the schema saying the family is not
			// there. Reading the unconditional `max` would put two keyframe slots on every Ray 3.2 node in
			// generate mode -- pins the web does not draw and the provider does not read.
			const int32 Max = FMath::Max(Spec.GetEffectiveMax(Context), 0);
			const int32 Count = FMath::Min(FMath::Max(Spec.VariadicDefaultCount, 0), Max);
			for (int32 Index = 1; Index <= Count; ++Index)
			{
				FUnrealCanvasManifestPin Member = Add;
				Member.Name = FString::Printf(TEXT("%s_%d"), *Spec.Id, Index);
				Plan.Adds.Add(MoveTemp(Member));
			}
		}

		// ── Removes: what the node carries and the schema no longer declares ─────────────────────
		auto StillDeclared = [&](const FNodeInputPin& Pin)
		{
			FString Root;
			int32 Serial = 0;
			if (ParseFamilyPin(Pin.Name, Root, Serial))
			{
				const FUnrealCanvasServicePin* const* Found = FamilyByRoot.Find(Root);
				if (!Found || (*Found)->DataType != Pin.DataType)
				{
					// Family gone or retyped.
					return false;
				}

				// Past the cap that applies RIGHT NOW. Two things are deliberately not the same here.
				// `visibleIf` does not gate this -- an invisible family is one a mode flip can bring back,
				// and destroying its slots on the way out would make the flip lossy in a way the user never
				// asked for. A conditional `maxWhen` DOES, because it is the schema stating the family's
				// width in this mode rather than whether to draw it, and the web's own keep() compares
				// against the narrowed value. luma-agents-ray-3-2 is both cases at once: its keyframe family
				// has no visibleIf and a maxWhen of 0 outside edit mode, so leaving generate mode retires the
				// slots -- which is what the web does, and a wired one is stranded rather than cut anyway.
				return Serial <= FMath::Max((*Found)->GetEffectiveMax(Context), 0);
			}

			if (Pin.bBundle)
			{
				const FUnrealCanvasServicePin* const* Found = FamilyByRoot.Find(Pin.Name);
				// A receptacle stays only while the family is still SHAPED bound. When inline members have
				// appeared under it the receptacle is the shadow the web's inline-adopt branch removes, and
				// leaving it would present the same family twice with only one of the two wired.
				return Found && (*Found)->DataType == Pin.DataType && IsBoundFamily(**Found);
			}

			const FUnrealCanvasServicePin* const* Found = ScalarByName.Find(Pin.Name);
			// Scalars DO respect visibility, matching the web: a mutually-exclusive input set (Luma's
			// generate/edit/reframe modes) is expressed by gating pins, so a pin whose gate has closed is
			// not a pin the node still has -- it is one the model has stopped offering.
			return Found && (*Found)->DataType == Pin.DataType && Visible.Contains(*Found);
		};

		for (const FNodeInputPin& Pin : Inputs)
		{
			// An authored pin is never touched. Only pins this system minted are its to remove, which is
			// the entire job `systemManaged` does in the document.
			if (!Pin.bSystemManaged || StillDeclared(Pin))
			{
				continue;
			}

			if (ConnectedPinIds.Contains(Pin.Id))
			{
				Plan.StrandedIds.Add(Pin.Id);
				continue;
			}

			Plan.RemoveIds.Add(Pin.Id);
		}

		return Plan;
	}
}
