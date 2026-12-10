// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasParamSpec.h"

#include "Dom/JsonObject.h"
#include "UnrealCanvasJsonRead.h"

using namespace UnrealCanvasJson;

namespace
{
	/** The DSL's type discriminators, spelled exactly as the schemas spell them. This is the ONE
	 *  place in this plugin that names them: everything downstream switches on the enum. */
	EUnrealCanvasParamType ParseType(const FString& Raw)
	{
		static const TMap<FString, EUnrealCanvasParamType> Types = {
			{ TEXT("aspectRatio"),    EUnrealCanvasParamType::AspectRatio },
			{ TEXT("resolution"),     EUnrealCanvasParamType::Resolution },
			{ TEXT("count"),          EUnrealCanvasParamType::Count },
			{ TEXT("slider"),         EUnrealCanvasParamType::Slider },
			{ TEXT("number"),         EUnrealCanvasParamType::Number },
			{ TEXT("seed"),           EUnrealCanvasParamType::Seed },
			{ TEXT("negativePrompt"), EUnrealCanvasParamType::NegativePrompt },
			{ TEXT("toggle"),         EUnrealCanvasParamType::Toggle },
			{ TEXT("select"),         EUnrealCanvasParamType::Select },
			{ TEXT("text"),           EUnrealCanvasParamType::Text },
			{ TEXT("textArea"),       EUnrealCanvasParamType::TextArea },
		};

		const EUnrealCanvasParamType* Found = Types.Find(Raw);
		return Found ? *Found : EUnrealCanvasParamType::Unknown;
	}


	/**
	 * `options`, in both spellings the DSL uses: bare strings (`aspectRatio`) and `{value,label}`
	 * objects (`select`, `resolution`). Normalised to one shape here so no renderer has to know
	 * which type it is looking at -- a bare string is its own label.
	 */
	void ReadOptions(const FJsonObject& Obj, TArray<FUnrealCanvasParamOption>& Out, bool& bOutValuesAreNumbers)
	{
		bOutValuesAreNumbers = false;

		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Obj.TryGetArrayField(TEXT("options"), Array) || !Array)
		{
			return;
		}

		// Every declared value has to be a number for the set to count as numeric. A mixed list is
		// the schema being ambiguous, and quoting is the recoverable half of that guess: a provider
		// that wanted a string gets one, where a provider that wanted a number would have been sent
		// `Atod` of whatever the odd entry was.
		bool bAllNumbers = true;

		for (const TSharedPtr<FJsonValue>& Entry : *Array)
		{
			if (!Entry.IsValid())
			{
				continue;
			}

			FString AsString;
			if (Entry->TryGetString(AsString))
			{
				// A bare option is its own value, and `aspectRatio`'s are always strings.
				bAllNumbers = false;
				Out.Add({ AsString, AsString });
				continue;
			}

			const TSharedPtr<FJsonObject>* AsObject = nullptr;
			if (Entry->TryGetObject(AsObject) && AsObject)
			{
				FUnrealCanvasParamOption Option;
				const TSharedPtr<FJsonValue> RawValue = (**AsObject).TryGetField(TEXT("value"));
				bAllNumbers &= RawValue.IsValid() && RawValue->Type == EJson::Number;
				Option.Value = ReadString(**AsObject, TEXT("value"));
				Option.Label = ReadString(**AsObject, TEXT("label"));
				if (Option.Label.IsEmpty())
				{
					Option.Label = Option.Value;
				}
				// A value-less option cannot be selected or stored, so it is noise rather than a
				// choice; dropping it keeps the control honest about what it offers.
				if (!Option.Value.IsEmpty())
				{
					Out.Add(MoveTemp(Option));
				}
			}
		}

		bOutValuesAreNumbers = bAllNumbers && Out.Num() > 0;
	}
}

// ── FUnrealCanvasVisibility ────────────────────────────────────────────────────────

FUnrealCanvasVisibility FUnrealCanvasVisibility::Parse(const TSharedPtr<FJsonValue>& Value)
{
	FUnrealCanvasVisibility Out;

	const TSharedPtr<FJsonObject>* Obj = nullptr;
	if (!Value.IsValid() || !Value->TryGetObject(Obj) || !Obj)
	{
		return Out; // Always.
	}

	const FJsonObject& Node = **Obj;

	const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
	if (Node.TryGetArrayField(TEXT("anyPinConnected"), Pins) && Pins)
	{
		Out.Op = EOp::AnyPinConnected;
		for (const TSharedPtr<FJsonValue>& Pin : *Pins)
		{
			FString Name;
			if (Pin.IsValid() && Pin->TryGetString(Name))
			{
				Out.PinNames.Add(Name);
			}
		}
		return Out;
	}

	const TSharedPtr<FJsonObject>* Equals = nullptr;
	if (Node.TryGetObjectField(TEXT("paramEquals"), Equals) && Equals)
	{
		Out.Op = EOp::ParamEquals;
		Out.ParamKey = ReadString(**Equals, TEXT("key"));
		// May legitimately be a string, a number, a bool or null -- kept as the JSON value so the
		// comparison stays type-strict.
		Out.ParamValue = (*Equals)->TryGetField(TEXT("value"));
		return Out;
	}

	auto ParseChildren = [&Out, &Node](const TCHAR* Field, EOp Op) -> bool
	{
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Node.TryGetArrayField(Field, Array) || !Array)
		{
			return false;
		}
		Out.Op = Op;
		for (const TSharedPtr<FJsonValue>& Child : *Array)
		{
			Out.Children.Add(Parse(Child));
		}
		return true;
	};

	if (ParseChildren(TEXT("and"), EOp::And) || ParseChildren(TEXT("or"), EOp::Or))
	{
		return Out;
	}

	if (const TSharedPtr<FJsonValue> Negated = Node.TryGetField(TEXT("not")))
	{
		Out.Op = EOp::Not;
		Out.Children.Add(Parse(Negated));
		return Out;
	}

	return Out; // Unrecognised shape: visible. See the header.
}

// ── FUnrealCanvasParamSpec ─────────────────────────────────────────────────────────

bool FUnrealCanvasParamSpec::Parse(const TSharedPtr<FJsonValue>& Value, FUnrealCanvasParamSpec& Out)
{
	const TSharedPtr<FJsonObject>* Obj = nullptr;
	if (!Value.IsValid() || !Value->TryGetObject(Obj) || !Obj)
	{
		return false;
	}

	const FJsonObject& Spec = **Obj;

	Out = FUnrealCanvasParamSpec();
	Out.Key = ReadString(Spec, TEXT("key"));
	if (Out.Key.IsEmpty())
	{
		// Nothing can be read or written without a key, so there is no degraded mode to offer.
		return false;
	}

	Out.RawType = ReadString(Spec, TEXT("type"));
	Out.Type = ParseType(Out.RawType);
	Out.Label = ReadString(Spec, TEXT("label"));
	Out.Tooltip = ReadString(Spec, TEXT("tooltip"));
	Out.Placeholder = ReadString(Spec, TEXT("placeholder"));
	Out.Min = ReadNumber(Spec, TEXT("min"));
	Out.Max = ReadNumber(Spec, TEXT("max"));
	Out.Step = ReadNumber(Spec, TEXT("step"));
	Out.Default = Spec.TryGetField(TEXT("default"));
	Out.bInteger = ReadFlag(Spec, TEXT("integer"));

	if (const TOptional<double> RowCount = ReadNumber(Spec, TEXT("rows")); RowCount.IsSet())
	{
		Out.Rows = FMath::RoundToInt(RowCount.GetValue());
	}
	if (const TOptional<double> Height = ReadNumber(Spec, TEXT("minHeight")); Height.IsSet())
	{
		Out.MinHeight = FMath::RoundToInt(Height.GetValue());
	}

	bool bOptionValuesAreNumbers = false;
	ReadOptions(Spec, Out.Options, bOptionValuesAreNumbers);
	Out.bNumericSelect = ReadFlag(Spec, TEXT("numeric")) || bOptionValuesAreNumbers;

	Out.Visibility = FUnrealCanvasVisibility::Parse(Spec.TryGetField(TEXT("visibleIf")));

	return true;
}

bool FUnrealCanvasParamSpec::IsNumeric() const
{
	switch (Type)
	{
	case EUnrealCanvasParamType::Slider:
	case EUnrealCanvasParamType::Count:
	case EUnrealCanvasParamType::Number:
		return true;
	case EUnrealCanvasParamType::Select:
		return bNumericSelect;
	default:
		return false;
	}
}

TOptional<double> FUnrealCanvasParamSpec::NumericDefault() const
{
	auto DeclaredDefault = [this]() -> TOptional<double>
	{
		double Number = 0.0;
		if (Default.IsValid() && Default->TryGetNumber(Number))
		{
			return Number;
		}
		return TOptional<double>();
	};

	switch (Type)
	{
	case EUnrealCanvasParamType::Count:
	case EUnrealCanvasParamType::Slider:
		// Both always declare one; an absent default here is a malformed schema, and answering
		// "unset" is more honest than inventing a floor these types do not have.
		return DeclaredDefault();

	case EUnrealCanvasParamType::Number:
		if (const TOptional<double> Declared = DeclaredDefault(); Declared.IsSet())
		{
			return Declared;
		}
		return Min.IsSet() ? Min.GetValue() : 0.0;

	case EUnrealCanvasParamType::Seed:
		return static_cast<double>(UnrealCanvasSeedRandomSentinel);

	default:
		return TOptional<double>();
	}
}

bool FUnrealCanvasParamSpec::IsVisible(const FUnrealCanvasVisibilityContext& Context) const
{
	return UnrealCanvasParamSpec::Evaluate(Visibility, Context);
}

bool UnrealCanvasParamSpec::Evaluate(const FUnrealCanvasVisibility& Visibility, const FUnrealCanvasVisibilityContext& Context)
{
	// Recursion on the gate tree, kept local so the header exposes one question.
	struct FLocal
	{
		static bool Eval(const FUnrealCanvasVisibility& Vis, const FUnrealCanvasVisibilityContext& Ctx)
		{
			switch (Vis.Op)
			{
			case FUnrealCanvasVisibility::EOp::Always:
				return true;

			case FUnrealCanvasVisibility::EOp::AnyPinConnected:
				for (const FString& Name : Vis.PinNames)
				{
					if (Ctx.ConnectedPinNames.Contains(Name))
					{
						return true;
					}
				}
				return false;

			case FUnrealCanvasVisibility::EOp::ParamEquals:
				return UnrealCanvasParamSpec::Matches(
					Ctx.Params.IsValid() ? Ctx.Params->TryGetField(Vis.ParamKey) : nullptr,
					Vis.ParamValue);

			case FUnrealCanvasVisibility::EOp::And:
				for (const FUnrealCanvasVisibility& Child : Vis.Children)
				{
					if (!Eval(Child, Ctx))
					{
						return false;
					}
				}
				return true;

			case FUnrealCanvasVisibility::EOp::Or:
				for (const FUnrealCanvasVisibility& Child : Vis.Children)
				{
					if (Eval(Child, Ctx))
					{
						return true;
					}
				}
				return false;

			case FUnrealCanvasVisibility::EOp::Not:
				// `{not: <anything>}` with no operand parses to a single Always child, so this
				// cannot silently invert nothing.
				return Vis.Children.Num() > 0 ? !Eval(Vis.Children[0], Ctx) : true;
			}
			return true;
		}
	};

	return FLocal::Eval(Visibility, Context);
}


// ── Free functions ───────────────────────────────────────────────────────────

namespace UnrealCanvasParamSpec
{
	TArray<FUnrealCanvasParamSpec> ParseArray(const TArray<TSharedPtr<FJsonValue>>& Array)
	{
		TArray<FUnrealCanvasParamSpec> Out;
		Out.Reserve(Array.Num());
		for (const TSharedPtr<FJsonValue>& Entry : Array)
		{
			FUnrealCanvasParamSpec Spec;
			if (FUnrealCanvasParamSpec::Parse(Entry, Spec))
			{
				Out.Add(MoveTemp(Spec));
			}
		}
		return Out;
	}

	TSharedPtr<FJsonObject> FillDefaults(
		const TArray<FUnrealCanvasParamSpec>& Specs,
		const TSharedPtr<FJsonObject>& Params)
	{
		// A copy: this feeds visibility evaluation, and a gate must never be able to write to the
		// document it is reading.
		TSharedRef<FJsonObject> Out = Params.IsValid()
			? MakeShared<FJsonObject>(*Params)
			: MakeShared<FJsonObject>();

		for (const FUnrealCanvasParamSpec& Spec : Specs)
		{
			if (!Spec.Default.IsValid())
			{
				continue;
			}
			if (!Out->HasField(Spec.Key))
			{
				Out->SetField(Spec.Key, Spec.Default);
			}
		}

		return Out;
	}

	TArray<FUnrealCanvasParamSpec> FilterVisible(
		const TArray<FUnrealCanvasParamSpec>& Specs,
		const FUnrealCanvasVisibilityContext& Context)
	{
		TArray<FUnrealCanvasParamSpec> Out;
		Out.Reserve(Specs.Num());
		for (const FUnrealCanvasParamSpec& Spec : Specs)
		{
			if (Spec.IsVisible(Context))
			{
				Out.Add(Spec);
			}
		}
		return Out;
	}

	bool Matches(const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B)
	{
		// `undefined === anything` is false in JS, including `undefined === null`. A param that is
		// absent therefore satisfies no gate, which is what makes FillDefaults load-bearing.
		if (!A.IsValid() || !B.IsValid())
		{
			return false;
		}
		if (A->Type != B->Type)
		{
			return false;
		}

		switch (A->Type)
		{
		case EJson::Null:
			return true;
		case EJson::Boolean:
			return A->AsBool() == B->AsBool();
		case EJson::Number:
			return A->AsNumber() == B->AsNumber();
		case EJson::String:
			// Case-SENSITIVE: these are enum values on the wire, and FString::operator== would
			// happily equate "Auto" with "auto", which are different values to a provider.
			return A->AsString().Equals(B->AsString(), ESearchCase::CaseSensitive);
		default:
			// Objects and arrays compare by reference in JS (`{} === {}` is false), and no schema
			// gates on one. Refusing is the faithful answer.
			return false;
		}
	}

	const TCHAR* ToString(EUnrealCanvasParamType Type)
	{
		switch (Type)
		{
		case EUnrealCanvasParamType::AspectRatio:    return TEXT("aspectRatio");
		case EUnrealCanvasParamType::Resolution:     return TEXT("resolution");
		case EUnrealCanvasParamType::Count:          return TEXT("count");
		case EUnrealCanvasParamType::Slider:         return TEXT("slider");
		case EUnrealCanvasParamType::Number:         return TEXT("number");
		case EUnrealCanvasParamType::Seed:           return TEXT("seed");
		case EUnrealCanvasParamType::NegativePrompt: return TEXT("negativePrompt");
		case EUnrealCanvasParamType::Toggle:         return TEXT("toggle");
		case EUnrealCanvasParamType::Select:         return TEXT("select");
		case EUnrealCanvasParamType::Text:           return TEXT("text");
		case EUnrealCanvasParamType::TextArea:       return TEXT("textArea");
		default:                               return TEXT("unknown");
		}
	}

	FString VariadicFamilyRoot(const FString& PinName)
	{
		int32 Underscore = INDEX_NONE;
		if (!PinName.FindLastChar(TEXT('_'), Underscore))
		{
			return FString();
		}

		// A trailing underscore has no index after it, and a leading one leaves no root to name.
		const int32 IndexStart = Underscore + 1;
		if (IndexStart >= PinName.Len() || Underscore == 0)
		{
			return FString();
		}

		for (int32 i = IndexStart; i < PinName.Len(); ++i)
		{
			if (!FChar::IsDigit(PinName[i]))
			{
				return FString();
			}
		}

		return PinName.Left(Underscore);
	}

	bool InferSpecFromValue(const FString& Key, const TSharedPtr<FJsonValue>& Value, FUnrealCanvasParamSpec& Out)
	{
		if (Key.IsEmpty() || !Value.IsValid())
		{
			return false;
		}

		Out = FUnrealCanvasParamSpec();
		Out.Key = Key;
		Out.Label = Key;

		switch (Value->Type)
		{
		case EJson::String:
		{
			// A newline is the only evidence available that this value wants room. Deliberately not a
			// length test: a 200-character single-line prompt is still one line, and growing the control
			// on a threshold would make the panel reflow as the user types past it.
			const FString Text = Value->AsString();
			const bool bMultiline = Text.Contains(TEXT("\n"));
			Out.Type = bMultiline ? EUnrealCanvasParamType::TextArea : EUnrealCanvasParamType::Text;
			Out.RawType = bMultiline ? TEXT("textArea") : TEXT("text");
			return true;
		}

		case EJson::Number:
			Out.Type = EUnrealCanvasParamType::Number;
			Out.RawType = TEXT("number");
			Out.bInteger = false; // See the header: wide on purpose.
			return true;

		case EJson::Boolean:
			Out.Type = EUnrealCanvasParamType::Toggle;
			Out.RawType = TEXT("toggle");
			return true;

		default:
			// Array, Object, Null, None. No control in this build writes one of those shapes, and an
			// Unknown spec would render as an accusation rather than as a value. The caller keeps its
			// read-only row.
			return false;
		}
	}
}
