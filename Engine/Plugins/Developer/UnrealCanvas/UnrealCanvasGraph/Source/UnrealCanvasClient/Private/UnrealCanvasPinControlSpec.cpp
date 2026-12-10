// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasPinControlSpec.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasGraphEdges.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasManifestCache.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasServiceRegistry.h"
#include "UnrealCanvasServiceRegistryCache.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasPinControlSpec"

FUnrealCanvasPinControlContext FUnrealCanvasPinControlContext::FromCaches()
{
	FUnrealCanvasPinControlContext Context;
	Context.Manifest = &FUnrealCanvasManifestCache::Get().GetManifest();
	Context.Registry = &FUnrealCanvasServiceRegistryCache::Get().GetRegistry();
	Context.bStrictApproval = FUnrealCanvasServiceRegistryCache::Get().IsStrictApproval();
	return Context;
}

namespace UnrealCanvasPinControlSpec
{
	namespace
	{
		/** The kind's (category, model param key), or false when the kind has no model picker at all.
		 *  Both halves are required: a kind that declares one and not the other cannot be resolved
		 *  against the registry, and the web's `!modelKey || !category` guard bails on exactly that. */
		bool KindModelIdentity(
			const FUnrealCanvasPinControlContext& Context, FName Kind, FName& OutCategory, FString& OutModelKey)
		{
			if (!Context.Manifest)
			{
				return false;
			}
			const FUnrealCanvasNodeKind* KindDef = Context.Manifest->FindKind(Kind);
			if (!KindDef || KindDef->ServiceCategory.IsNone() || KindDef->ModelParamKey.IsEmpty())
			{
				return false;
			}
			OutCategory = KindDef->ServiceCategory;
			OutModelKey = KindDef->ModelParamKey;
			return true;
		}

		/** A node's `params` object, or null. */
		TSharedPtr<FJsonObject> NodeParams(const TSharedPtr<FJsonObject>& NodeJson)
		{
			if (!NodeJson.IsValid())
			{
				return nullptr;
			}
			const TSharedPtr<FJsonObject>* Params = nullptr;
			return NodeJson->TryGetObjectField(TEXT("params"), Params) && Params ? *Params : nullptr;
		}

		/** GetEffectiveParams()'s entry for `Key`, or null. Effective rather than declared, so the four
		 *  legacy video enum fields resolve -- see ResolveTargetParamSpec's comment. */
		bool FindEffectiveSpec(const FUnrealCanvasServiceSchema& Schema, const FString& Key, FUnrealCanvasParamSpec& Out)
		{
			for (const FUnrealCanvasParamSpec& Spec : Schema.GetEffectiveParams())
			{
				if (Spec.Key == Key)
				{
					Out = Spec;
					return true;
				}
			}
			return false;
		}
	}

	bool FindOutputPin(
		const TSharedPtr<FJsonObject>& NodeJson, FString& OutPinId, FString& OutPinName, FName& OutDataType)
	{
		if (!NodeJson.IsValid())
		{
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		if (!NodeJson->TryGetArrayField(TEXT("pins"), Pins) || !Pins)
		{
			return false;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Pins)
		{
			const TSharedPtr<FJsonObject>* Pin = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Pin) || !Pin)
			{
				continue;
			}
			if (UnrealCanvasJson::ReadString(*Pin, TEXT("direction")) != TEXT("output"))
			{
				continue;
			}

			OutPinId = UnrealCanvasJson::ReadString(*Pin, TEXT("id"));
			OutPinName = UnrealCanvasJson::ReadString(*Pin, TEXT("name"));
			OutDataType = FName(*UnrealCanvasJson::ReadString(*Pin, TEXT("dataType")));
			return true;
		}

		return false;
	}

	TArray<FUnrealCanvasPinTarget> ResolvePinTargets(
		const FUnrealCanvasBoardDoc& Doc, const FString& SourceNodeId, const FString& OutPinId)
	{
		TArray<FUnrealCanvasPinTarget> Targets;

		for (const FUnrealCanvasEdgeEnd& End : UnrealCanvasGraphEdges::OutgoingFromPin(Doc, SourceNodeId, OutPinId))
		{
			const TSharedPtr<FJsonObject> NodeJson = Doc.FindNodeById(End.NodeId);
			if (!NodeJson.IsValid())
			{
				continue;
			}

			// An edge naming a pin the node no longer carries is DROPPED, not resolved to the node with an
			// empty pin. The pin's NAME is the whole basis of every rule below, so a target with no pin
			// would silently vote for the empty key -- and the web drops it for the same reason
			// (`targetNode.pins.find(...)` returning undefined `continue`s).
			const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
			if (!NodeJson->TryGetArrayField(TEXT("pins"), Pins) || !Pins)
			{
				continue;
			}

			for (const TSharedPtr<FJsonValue>& Value : *Pins)
			{
				const TSharedPtr<FJsonObject>* Pin = nullptr;
				if (!Value.IsValid() || !Value->TryGetObject(Pin) || !Pin)
				{
					continue;
				}
				if (UnrealCanvasJson::ReadString(*Pin, TEXT("id")) != End.PinId)
				{
					continue;
				}

				FUnrealCanvasPinTarget Target;
				Target.NodeJson = NodeJson;
				Target.NodeId = End.NodeId;
				Target.Kind = FName(*UnrealCanvasJson::ReadString(NodeJson, TEXT("kind")));
				Target.PinId = End.PinId;
				Target.PinName = UnrealCanvasJson::ReadString(*Pin, TEXT("name"));
				Target.PinDataType = FName(*UnrealCanvasJson::ReadString(*Pin, TEXT("dataType")));
				Targets.Add(MoveTemp(Target));
				break;
			}
		}

		return Targets;
	}

	FUnrealCanvasPinModelCategoryResult ResolveModelCategoryForTargets(
		const FUnrealCanvasPinControlContext& Context, const TArray<FUnrealCanvasPinTarget>& Targets)
	{
		FUnrealCanvasPinModelCategoryResult Result;
		if (Targets.Num() == 0)
		{
			return Result;
		}

		// All-or-nothing. See the header.
		for (const FUnrealCanvasPinTarget& Target : Targets)
		{
			FName Category;
			FString ModelKey;
			if (!KindModelIdentity(Context, Target.Kind, Category, ModelKey) || Target.PinName != ModelKey)
			{
				return Result;
			}
		}

		TArray<FName> Categories;
		for (const FUnrealCanvasPinTarget& Target : Targets)
		{
			FName Category;
			FString ModelKey;
			if (KindModelIdentity(Context, Target.Kind, Category, ModelKey))
			{
				Categories.AddUnique(Category);
			}
		}

		if (Categories.Num() == 0)
		{
			return Result;
		}
		if (Categories.Num() == 1)
		{
			Result.Kind = EUnrealCanvasPinModelCategory::Category;
			Result.Category = Categories[0];
			return Result;
		}

		Result.Kind = EUnrealCanvasPinModelCategory::Conflict;
		Result.Categories = MoveTemp(Categories);
		return Result;
	}

	const FUnrealCanvasServiceSchema* ResolveTargetSchema(
		const FUnrealCanvasPinControlContext& Context, const FUnrealCanvasPinTarget& Target)
	{
		FName Category;
		FString ModelKey;
		if (!Context.Registry || !KindModelIdentity(Context, Target.Kind, Category, ModelKey))
		{
			return nullptr;
		}

		const TSharedPtr<FJsonObject> Params = NodeParams(Target.NodeJson);
		if (!Params.IsValid())
		{
			return nullptr;
		}

		FString ModelId;
		if (!Params->TryGetStringField(ModelKey, ModelId) || ModelId.IsEmpty())
		{
			return nullptr;
		}

		// The category check is not redundant with the id lookup: a node whose params carry a model id
		// from another family (a kind change, a hand edit) must resolve to nothing rather than to a
		// video schema's params on an image node.
		const FUnrealCanvasServiceSchema* Schema = Context.Registry->FindService(ModelId);
		return Schema && Schema->Category == Category ? Schema : nullptr;
	}

	bool ResolveTargetParamSpec(
		const FUnrealCanvasPinControlContext& Context,
		const FUnrealCanvasPinTarget& Target,
		const FString& Key,
		FUnrealCanvasParamSpec& OutSpec)
	{
		const FUnrealCanvasServiceSchema* Schema = ResolveTargetSchema(Context, Target);
		if (!Schema)
		{
			return false;
		}
		return FindEffectiveSpec(*Schema, Key.IsEmpty() ? Target.PinName : Key, OutSpec);
	}

	bool ResolveCategoryUnionParamSpec(
		const FUnrealCanvasPinControlContext& Context, const FUnrealCanvasPinTarget& Target, FUnrealCanvasParamSpec& OutSpec)
	{
		FName Category;
		FString ModelKey;
		if (!Context.Registry || !KindModelIdentity(Context, Target.Kind, Category, ModelKey))
		{
			return false;
		}
		if (Target.PinName.IsEmpty())
		{
			return false;
		}

		// bIncludeUnavailable so the union sees the same catalogue the web's `getServicesByCategory`
		// does. This is asking "does any model in this family define this param", which a momentarily
		// unresolvable credential has no bearing on -- and hiding the option list because some other
		// model's key rotated would be a control that changes shape for an unrelated reason.
		//
		// Order divergence, accepted: the web takes the registry map's iteration order, this takes label
		// order, and neither is authored. It only decides which spelling wins when two models in a
		// family declare the same key with DIFFERENT option lists; label order at least gives the same
		// answer twice in a row, which the web's does not guarantee either.
		for (const FUnrealCanvasServiceSchema* Schema : Context.Registry->GetServicesInCategory(Category, /*bIncludeUnavailable*/ true))
		{
			FUnrealCanvasParamSpec Spec;
			if (!Schema || !FindEffectiveSpec(*Schema, Target.PinName, Spec))
			{
				continue;
			}
			if (PinDataTypeForSpec(Spec) == Target.PinDataType)
			{
				OutSpec = MoveTemp(Spec);
				return true;
			}
		}

		return false;
	}

	FUnrealCanvasPinControl ResolveFromTargets(
		const FUnrealCanvasPinControlContext& Context,
		const TArray<FUnrealCanvasPinTarget>& Targets,
		FName OutPinDataType)
	{
		FUnrealCanvasPinControl Control;
		Control.DataType = OutPinDataType;

		if (Targets.Num() == 0)
		{
			return Control;
		}

		const FUnrealCanvasPinModelCategoryResult ModelCategory = ResolveModelCategoryForTargets(Context, Targets);
		if (ModelCategory.Kind == EUnrealCanvasPinModelCategory::Category)
		{
			Control.Kind = EUnrealCanvasPinControlKind::Model;
			Control.Category = ModelCategory.Category;
			return Control;
		}
		if (ModelCategory.Kind == EUnrealCanvasPinModelCategory::Conflict)
		{
			TArray<FString> Names;
			for (const FName Category : ModelCategory.Categories)
			{
				Names.Add(Category.ToString());
			}
			Control.Kind = EUnrealCanvasPinControlKind::Conflict;
			Control.Message = FString::Printf(
				TEXT("Targets disagree on model category: %s"), *FString::Join(Names, TEXT(" vs ")));
			return Control;
		}

		// The FIRST target defines the control; the rest only validate against it. That is the web's
		// rule and it is deliberate -- a fan-out to two models with different option lists still has to
		// render one widget, and picking the first is at least stable and explainable.
		FUnrealCanvasParamSpec Spec;
		if (ResolveTargetParamSpec(Context, Targets[0], FString(), Spec)
			|| ResolveCategoryUnionParamSpec(Context, Targets[0], Spec))
		{
			Control.Kind = EUnrealCanvasPinControlKind::Spec;
			Control.Spec = MoveTemp(Spec);
			return Control;
		}

		return Control;
	}

	FUnrealCanvasPinControl Resolve(
		const FUnrealCanvasPinControlContext& Context,
		const FUnrealCanvasBoardDoc& Doc,
		const FString& SourceNodeId,
		const FString& OutPinId,
		FName OutPinDataType)
	{
		return ResolveFromTargets(Context, ResolvePinTargets(Doc, SourceNodeId, OutPinId), OutPinDataType);
	}

	FName PinDataTypeForSpec(const FUnrealCanvasParamSpec& Spec)
	{
		static const FName NameInt(TEXT("int"));
		static const FName NameFloat(TEXT("float"));
		static const FName NameBoolean(TEXT("boolean"));
		static const FName NameChoice(TEXT("choice"));
		static const FName NameText(TEXT("text"));

		switch (Spec.Type)
		{
		case EUnrealCanvasParamType::Number:
			// `bInteger` only, never inferred from the step -- a float param with a whole-number step
			// would otherwise be silently rounded by the pin it mints.
			return Spec.bInteger ? NameInt : NameFloat;

		case EUnrealCanvasParamType::Slider:
		{
			// A slider declares no integer flag, so the step is all there is. The 0.01 default matches
			// the renderer's own readout logic; without it an unstepped slider would read as integer.
			const double Step = Spec.Step.Get(0.01);
			return (Step >= 1.0 && FMath::IsNearlyEqual(Step, FMath::RoundToDouble(Step))) ? NameInt : NameFloat;
		}

		case EUnrealCanvasParamType::Seed:
		case EUnrealCanvasParamType::Count:
			return NameInt;

		case EUnrealCanvasParamType::Toggle:
			return NameBoolean;

		case EUnrealCanvasParamType::Select:
		case EUnrealCanvasParamType::Resolution:
		case EUnrealCanvasParamType::AspectRatio:
			return NameChoice;

		// Text, TextArea, NegativePrompt, and Unknown. Unknown lands here because a schema whose type
		// we cannot read still holds *something*, and text is the only pin type that can carry it.
		default:
			return NameText;
		}
	}

	TArray<FString> ReadModelAllowlist(const TSharedPtr<FJsonObject>& NodeJson)
	{
		TArray<FString> Allowlist;

		const TSharedPtr<FJsonObject> Params = NodeParams(NodeJson);
		const TArray<TSharedPtr<FJsonValue>>* Raw = nullptr;
		if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("modelAllowlist"), Raw) || !Raw)
		{
			return Allowlist;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Raw)
		{
			FString Id;
			if (Value.IsValid() && Value->TryGetString(Id) && !Id.IsEmpty())
			{
				Allowlist.Add(Id);
			}
		}

		return Allowlist;
	}

	FUnrealCanvasParamSpec MakeModelSpec(
		const FUnrealCanvasPinControlContext& Context,
		FName Category,
		const FString& Key,
		const TArray<FString>& Allowlist)
	{
		FUnrealCanvasParamSpec Spec;
		Spec.Key = Key.IsEmpty() ? TEXT("value") : Key;
		Spec.Type = EUnrealCanvasParamType::Select;
		Spec.RawType = TEXT("select");
		Spec.Label = TEXT("Model");

		if (!Context.Registry)
		{
			return Spec;
		}

		for (const FUnrealCanvasModelPickerEntry& Entry : Context.Registry->GetModelPickerEntries(Category, Context.bStrictApproval))
		{
			if (Allowlist.Num() > 0 && !Allowlist.Contains(Entry.Id))
			{
				continue;
			}

			FUnrealCanvasParamOption Option;
			Option.Value = Entry.Id;
			// Slate's combo box has no disabled entries, so a non-selectable model carries its reason in
			// its LABEL rather than being greyed. Dropping it instead is not an option: a node already
			// set to a retired model has to be able to show what it is set to.
			Option.Label = Entry.bSelectable
				? Entry.Label
				: FString::Printf(TEXT("%s \x2014 %s"), *Entry.Label, *Entry.UnselectableReason);
			Spec.Options.Add(MoveTemp(Option));
		}

		return Spec;
	}

	TArray<FUnrealCanvasParamOption> EffectiveChoiceOptions(
		const TSharedPtr<FJsonObject>& SourceNodeJson, const FUnrealCanvasPinControl& Control, bool& bOutFromSpec)
	{
		bOutFromSpec = false;

		if (Control.Kind == EUnrealCanvasPinControlKind::Spec)
		{
			switch (Control.Spec.Type)
			{
			case EUnrealCanvasParamType::Select:
			case EUnrealCanvasParamType::Resolution:
			case EUnrealCanvasParamType::AspectRatio:
				// AspectRatio declares bare strings, so Value == Label already -- except for the "match"
				// sentinel, which the parser is responsible for labelling "Auto". Nothing to special-case
				// here, and re-labelling it at this layer would give two spellings of the same rule.
				if (Control.Spec.Options.Num() > 0)
				{
					bOutFromSpec = true;
					return Control.Spec.Options;
				}
				break;

			default:
				break;
			}
		}

		// The authored list. Read defensively -- params are user- and collab-editable -- and never
		// overwritten by the borrow above, so unwiring reverts to exactly what the author built.
		TArray<FUnrealCanvasParamOption> Options;
		const TSharedPtr<FJsonObject> Params = NodeParams(SourceNodeJson);
		const TArray<TSharedPtr<FJsonValue>>* Raw = nullptr;
		if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("options"), Raw) || !Raw)
		{
			return Options;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Raw)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Entry) || !Entry)
			{
				continue;
			}

			FString OptionValue;
			FString OptionLabel;
			// BOTH required, matching the web's type guard: a half-formed entry renders as a blank row
			// that selects an empty string, which is worse than not offering it.
			if (!(*Entry)->TryGetStringField(TEXT("value"), OptionValue)
				|| !(*Entry)->TryGetStringField(TEXT("label"), OptionLabel))
			{
				continue;
			}

			Options.Add(FUnrealCanvasParamOption{ OptionValue, OptionLabel });
		}

		return Options;
	}

	bool ResolveValueParamKey(
		const FUnrealCanvasPinControlContext& Context,
		const TSharedPtr<FJsonObject>& SourceNodeJson,
		FName Kind,
		FName OutPinDataType,
		FString& OutKey)
	{
		static const FName NameText(TEXT("text"));
		static const FName NameAny(TEXT("any"));
		static const FName NameChoice(TEXT("choice"));
		static const FName NameInt(TEXT("int"));
		static const FName NameFloat(TEXT("float"));
		static const FName NameBoolean(TEXT("boolean"));
		static const FName NameVector2(TEXT("vector2"));
		static const FName NameVector3(TEXT("vector3"));

		OutKey.Reset();

		const FUnrealCanvasNodeKind* KindDef = Context.Manifest ? Context.Manifest->FindKind(Kind) : nullptr;
		const bool bConstant = KindDef && KindDef->HasTrait(UnrealCanvasKindTraits::IsConstant);

		// The value-typed pins, plus the string-ish ones on a CONSTANT. Capability, never kind: this is
		// what gives a legacy text-locked constant wired to an enum param the same `value` write path as
		// a purpose-built choice node, and it is the same test WorkflowCell.tsx makes.
		if (OutPinDataType == NameChoice
			|| OutPinDataType == NameInt
			|| OutPinDataType == NameFloat
			|| OutPinDataType == NameBoolean
			|| OutPinDataType == NameVector2
			|| OutPinDataType == NameVector3
			|| (bConstant && (OutPinDataType == NameText || OutPinDataType == NameAny)))
		{
			OutKey = TEXT("value");
			return true;
		}

		if (OutPinDataType == NameText)
		{
			const TSharedPtr<FJsonObject> Params = NodeParams(SourceNodeJson);
			if (!Params.IsValid())
			{
				return false;
			}
			for (const TCHAR* Candidate : { TEXT("markdown"), TEXT("text"), TEXT("value") })
			{
				if (Params->HasField(Candidate))
				{
					OutKey = Candidate;
					return true;
				}
			}
		}

		return false;
	}

	FUnrealCanvasParamSpec ResolveEditorSpec(
		const FUnrealCanvasPinControlContext& Context,
		const TSharedPtr<FJsonObject>& SourceNodeJson,
		const FUnrealCanvasPinControl& Control,
		const FString& Key,
		FName OutPinDataType)
	{
		FUnrealCanvasParamSpec Spec;
		Spec.Key = Key;

		if (Control.Kind == EUnrealCanvasPinControlKind::Model)
		{
			Spec = MakeModelSpec(Context, Control.Category, Key, ReadModelAllowlist(SourceNodeJson));
		}
		else
		{
			bool bFromSpec = false;
			const TArray<FUnrealCanvasParamOption> Options = EffectiveChoiceOptions(SourceNodeJson, Control, bFromSpec);

			if (Control.Kind == EUnrealCanvasPinControlKind::Spec)
			{
				// The target's spec entire -- bounds, step, placeholder, rows, integer flag. Those are the
				// half of a control that a data type alone cannot supply, and they are why resolving
				// through the target beats synthesising from the pin.
				Spec = Control.Spec;
				Spec.Key = Key;

				// A spec that declares no list of its own but sits on a source that authored one: the
				// authored list is what the user picks from, so the control has to become a select. A
				// select with no options renders read-only (ControlKindFor), which is how this used to
				// present as "the dropdown is a dead label".
				if (Spec.Options.Num() == 0 && Options.Num() > 0)
				{
					Spec.Options = Options;
					Spec.Type = EUnrealCanvasParamType::Select;
					Spec.RawType = TEXT("select");
				}
			}
			else if (Options.Num() > 0)
			{
				Spec.Type = EUnrealCanvasParamType::Select;
				Spec.RawType = TEXT("select");
				Spec.Options = Options;
			}
			else
			{
				// Nothing resolved: an editor for the raw pin type. `choice` lands on text with the rest,
				// matching the web -- a choice with no options anywhere is a free-form string, and offering
				// an empty dropdown would be offering a control with nothing in it.
				static const FName NameInt(TEXT("int"));
				static const FName NameFloat(TEXT("float"));
				static const FName NameBoolean(TEXT("boolean"));
				static const FName NameText(TEXT("text"));
				static const FName NameAny(TEXT("any"));
				static const FName NameChoice(TEXT("choice"));

				if (OutPinDataType == NameInt || OutPinDataType == NameFloat)
				{
					Spec.Type = EUnrealCanvasParamType::Number;
					Spec.RawType = TEXT("number");
					Spec.bInteger = OutPinDataType == NameInt;
				}
				else if (OutPinDataType == NameBoolean)
				{
					Spec.Type = EUnrealCanvasParamType::Toggle;
					Spec.RawType = TEXT("toggle");
				}
				else if (OutPinDataType == NameText || OutPinDataType == NameAny || OutPinDataType == NameChoice)
				{
					// One line or several is a capability question, and the web already answers it:
					// `WorkflowCell.tsx:676` promotes a **text**-typed output to its prompt composer -- a
					// textarea -- unless the node is a CONSTANT, whose whole point is one short value the
					// graph reads (a model name, a seed, an enum). A Text Input holds a prompt, and a
					// prompt in a single-line box cannot be read while it is being written.
					const bool bConstantSource = [&]()
					{
						FString KindString;
						if (!Context.Manifest || !SourceNodeJson.IsValid()
							|| !SourceNodeJson->TryGetStringField(TEXT("kind"), KindString))
						{
							return false;
						}
						const FUnrealCanvasNodeKind* KindDef = Context.Manifest->FindKind(FName(*KindString));
						return KindDef && KindDef->HasTrait(UnrealCanvasKindTraits::IsConstant);
					}();

					const bool bMultiline = OutPinDataType == NameText && !bConstantSource;
					Spec.Type = bMultiline ? EUnrealCanvasParamType::TextArea : EUnrealCanvasParamType::Text;
					Spec.RawType = bMultiline ? TEXT("textArea") : TEXT("text");
				}
				// Everything else stays Unknown, which renders read-only. vector2 / vector3 land here on
				// purpose: their value is an object and no control in this build edits one, so a tile shows
				// what it holds rather than an editor that would write the wrong shape. Called out as a
				// regression against the web's VectorFieldsRow.
			}
		}

		if (!Spec.Default.IsValid())
		{
			Spec.Default = ResolveDefaultValue(Context, SourceNodeJson, Control, OutPinDataType);
		}

		return Spec;
	}

	TSharedPtr<FJsonValue> ResolveDefaultValue(
		const FUnrealCanvasPinControlContext& Context,
		const TSharedPtr<FJsonObject>& SourceNodeJson,
		const FUnrealCanvasPinControl& Control,
		FName OutPinDataType)
	{
		if (Control.Kind == EUnrealCanvasPinControlKind::Model)
		{
			if (!Context.Registry)
			{
				return nullptr;
			}

			const TArray<FString> Allowlist = ReadModelAllowlist(SourceNodeJson);
			const TArray<FUnrealCanvasModelPickerEntry> Entries =
				Context.Registry->GetModelPickerEntries(Control.Category, Context.bStrictApproval);

			// Prefer a SELECTABLE offer, exactly as the web's resolveModelPickerDefault does: landing on
			// a retired or unapproved model would leave the user holding a control they cannot agree
			// with, and a run that can only fail. Fall back to the first offer when every one is blocked,
			// because naming the model the node will use beats naming none.
			const FUnrealCanvasModelPickerEntry* Fallback = nullptr;
			for (const FUnrealCanvasModelPickerEntry& Entry : Entries)
			{
				if (Allowlist.Num() > 0 && !Allowlist.Contains(Entry.Id))
				{
					continue;
				}
				if (!Fallback)
				{
					Fallback = &Entry;
				}
				if (Entry.bSelectable)
				{
					return MakeShared<FJsonValueString>(Entry.Id);
				}
			}

			return Fallback
				? TSharedPtr<FJsonValue>(MakeShared<FJsonValueString>(Fallback->Id))
				: TSharedPtr<FJsonValue>();
		}

		if (Control.Kind == EUnrealCanvasPinControlKind::Spec)
		{
			if (Control.Spec.Default.IsValid())
			{
				return Control.Spec.Default;
			}
			// Not a fall-through to the typed zeros below: `seed` declares no default and rests at -1
			// (re-roll), so resolving it to 0 would pin every unset seed to a FIXED 0 while every seed
			// control on screen showed -1.
			const TOptional<double> Numeric = Control.Spec.NumericDefault();
			if (Numeric.IsSet())
			{
				return MakeShared<FJsonValueNumber>(Numeric.GetValue());
			}
		}

		bool bFromSpec = false;
		const TArray<FUnrealCanvasParamOption> Options = EffectiveChoiceOptions(SourceNodeJson, Control, bFromSpec);
		if (Options.Num() > 0)
		{
			return MakeShared<FJsonValueString>(Options[0].Value);
		}

		// The typed zeros the constant ADAPTERS already emit when unset, so a tile can never display a
		// value the run would not use.
		static const FName NameFloat(TEXT("float"));
		static const FName NameInt(TEXT("int"));
		static const FName NameBoolean(TEXT("boolean"));

		if (OutPinDataType == NameFloat || OutPinDataType == NameInt)
		{
			return MakeShared<FJsonValueNumber>(0.0);
		}
		if (OutPinDataType == NameBoolean)
		{
			return MakeShared<FJsonValueBoolean>(false);
		}

		// vector2 / vector3 are deliberately absent: their zero is an OBJECT the web builds with
		// normalizeVectorValue, no static source in the corpus is vector-typed, and inventing a second
		// spelling of that shape here would be a guess. A text source genuinely has no default.
		return nullptr;
	}
}

#undef LOCTEXT_NAMESPACE
