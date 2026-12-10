// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasParamControl.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasServiceRegistry.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasParamControl"

namespace UnrealCanvasParamDisplay
{
	const FSlateColor WarningColor(FLinearColor(1.f, 0.66f, 0.f));

	/** See Truncate. */
	static constexpr int32 MaxInlineValueChars = 160;

	FText Truncate(const FString& Value)
	{
		if (Value.Len() <= MaxInlineValueChars)
		{
			return FText::FromString(Value);
		}
		return FText::FromString(Value.Left(MaxInlineValueChars) + TEXT("…"));
	}

	FString JsonValueToString(const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid())
		{
			return FString();
		}

		switch (Value->Type)
		{
		case EJson::String:
			return Value->AsString();

		case EJson::Boolean:
			return Value->AsBool() ? TEXT("true") : TEXT("false");

		case EJson::Number:
		{
			const double Number = Value->AsNumber();
			if (FMath::IsNearlyEqual(Number, FMath::RoundToDouble(Number)) && FMath::Abs(Number) < 1e15)
			{
				return FString::Printf(TEXT("%lld"), static_cast<int64>(FMath::RoundToDouble(Number)));
			}
			return FString::SanitizeFloat(Number);
		}

		case EJson::Null:
			return TEXT("null");

		case EJson::Array:
			return FString::Printf(TEXT("[%d item(s)]"), Value->AsArray().Num());

		case EJson::Object:
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (Value->TryGetObject(Object) && Object)
			{
				return FString::Printf(TEXT("{%d field(s)}"), (*Object)->Values.Num());
			}
			return TEXT("{}");
		}

		default:
			return FString();
		}
	}

	FString LabelForOption(const FUnrealCanvasParamSpec& Spec, const FString& Value)
	{
		for (const FUnrealCanvasParamOption& Option : Spec.Options)
		{
			if (Option.Value.Equals(Value, ESearchCase::CaseSensitive))
			{
				return Option.Label.IsEmpty() ? Option.Value : Option.Label;
			}
		}
		return Value;
	}

	TSharedPtr<FJsonValue> ResolveValue(
		const FUnrealCanvasParamSpec& Spec, const TSharedPtr<FJsonObject>& Params, bool& bOutIsDefault)
	{
		TSharedPtr<FJsonValue> Value = Params.IsValid() ? Params->TryGetField(Spec.Key) : nullptr;
		bOutIsDefault = !Value.IsValid();

		if (!Value.IsValid())
		{
			const TOptional<double> Numeric = Spec.NumericDefault();
			if (Numeric.IsSet())
			{
				Value = MakeShared<FJsonValueNumber>(Numeric.GetValue());
			}
			else if (Spec.Default.IsValid())
			{
				Value = Spec.Default;
			}
		}
		return Value;
	}

	FString FormatParamValue(
		const FUnrealCanvasParamSpec& Spec, const TSharedPtr<FJsonObject>& Params, bool& bOutIsDefault)
	{
		const TSharedPtr<FJsonValue> Value = ResolveValue(Spec, Params, bOutIsDefault);
		if (!Value.IsValid())
		{
			return FString();
		}

		switch (Spec.Type)
		{
		case EUnrealCanvasParamType::Seed:
			if (Value->Type == EJson::Number && FMath::RoundToInt(Value->AsNumber()) == UnrealCanvasSeedRandomSentinel)
			{
				return TEXT("random (re-rolled each run)");
			}
			break;

		case EUnrealCanvasParamType::Toggle:
			if (Value->Type == EJson::Boolean)
			{
				return Value->AsBool() ? TEXT("on") : TEXT("off");
			}
			break;

		case EUnrealCanvasParamType::AspectRatio:
			if (Value->Type == EJson::String && UnrealCanvasAspectRatio::IsAuto(Value->AsString()))
			{
				// All three spellings of Auto read the same way, because they mean the same thing --
				// see UnrealCanvasAspectRatio. Showing the raw `adaptive`/`match` would make one provider's
				// models look like they offer an option the others don't.
				return FString::Printf(TEXT("Auto — match input (%s)"), *Value->AsString());
			}
			break;

		default:
			break;
		}

		const FString Raw = JsonValueToString(Value);
		if (Spec.Options.Num() > 0 && Value->Type == EJson::String)
		{
			return LabelForOption(Spec, Raw);
		}
		return Raw;
	}
}

/** Named, not anonymous: UnrealCanvasGraphEditor builds with unity on, and two anonymous namespaces in one
 *  merged translation unit collide on the first name they happen to share. */
namespace UnrealCanvasParamControlLocal
{
	/** The label a select option shows. Auto aspect ratios are spelled out for the same reason the
	 *  read-only row spells them out -- `adaptive` in a dropdown reads as a provider quirk. */
	FText OptionLabel(const FUnrealCanvasParamSpec& Spec, const FUnrealCanvasParamOption& Option)
	{
		if (Spec.Type == EUnrealCanvasParamType::AspectRatio && UnrealCanvasAspectRatio::IsAuto(Option.Value))
		{
			return FText::Format(LOCTEXT("AutoOption", "Auto — match input ({0})"),
				FText::FromString(Option.Value));
		}
		return FText::FromString(Option.Label.IsEmpty() ? Option.Value : Option.Label);
	}

	/** A numeric param's step, floored so a spin box never gets a delta of zero (which makes it
	 *  un-draggable) and integers never get a fractional one. */
	double StepFor(const FUnrealCanvasParamSpec& Spec)
	{
		const double Declared = Spec.Step.Get(0.0);
		if (Spec.bInteger || Spec.Type == EUnrealCanvasParamType::Count)
		{
			return FMath::Max(1.0, FMath::RoundToDouble(Declared));
		}
		return Declared > 0.0 ? Declared : 0.01;
	}
}

FString SUnrealCanvasParamControl::ControlKindFor(const FUnrealCanvasParamSpec& Spec)
{
	switch (Spec.Type)
	{
	case EUnrealCanvasParamType::Select:
	case EUnrealCanvasParamType::Resolution:
	case EUnrealCanvasParamType::AspectRatio:
		// Options-driven, and an options list is the whole reason these are one control: a
		// `resolution` with no options declared has nothing to pick from and is not a dropdown.
		return Spec.Options.Num() > 0 ? TEXT("select") : TEXT("readOnly");

	case EUnrealCanvasParamType::Toggle:
		return TEXT("toggle");

	case EUnrealCanvasParamType::Slider:
	case EUnrealCanvasParamType::Number:
	case EUnrealCanvasParamType::Count:
		return TEXT("number");

	case EUnrealCanvasParamType::Seed:
		return TEXT("seed");

	case EUnrealCanvasParamType::Text:
		return TEXT("text");

	case EUnrealCanvasParamType::TextArea:
	case EUnrealCanvasParamType::NegativePrompt:
		return TEXT("textArea");

	default:
		// Unknown stays read-only on purpose. Offering to edit a param whose type we could not read
		// means guessing what JSON to write, and a wrong guess is a request the provider rejects --
		// worse than a labelled row that says the schema is broken.
		return TEXT("readOnly");
	}
}

void SUnrealCanvasParamControl::Construct(const FArguments& InArgs)
{
	Spec = InArgs._Spec;
	Binding = InArgs._Binding;
	bEditable = InArgs._bEditable && Binding.IsValid();

	ChildSlot
	[
		BuildControl()
	];
}

TSharedRef<SWidget> SUnrealCanvasParamControl::BuildControl()
{
	const FString Kind = ControlKindFor(Spec);

	TSharedRef<SWidget> Control =
		Kind == TEXT("select")   ? BuildSelect() :
		Kind == TEXT("toggle")   ? BuildToggle() :
		Kind == TEXT("number")   ? BuildNumber() :
		Kind == TEXT("seed")     ? BuildSeed() :
		Kind == TEXT("text")     ? BuildText(/*bMultiLine*/ false) :
		Kind == TEXT("textArea") ? BuildText(/*bMultiLine*/ true) :
		                           BuildReadOnly();

	// Disabled, not replaced -- see the class comment. A read-only document still shows what it holds.
	Control->SetEnabled(bEditable);

	// Tagged so a check can find the control for a specific key regardless of which surface hosts it;
	// the details panel adds its own row tag on top for the value-reading path. On the widget the
	// builder nominated when it wrapped its input -- see `TagTarget`.
	const TSharedRef<SWidget> Tagged = TagTarget.IsValid() ? TagTarget.ToSharedRef() : Control;
	Tagged->AddMetadata(MakeShared<FTagMetaData>(FName(*FString::Printf(TEXT("UnrealCanvas.Param.%s"), *Spec.Key))));
	return Control;
}

TSharedPtr<FJsonValue> SUnrealCanvasParamControl::CurrentValue() const
{
	TSharedPtr<FJsonObject> Params;
	if (Binding.Get)
	{
		const TSharedPtr<FJsonValue> Stored = Binding.Get();
		if (Stored.IsValid())
		{
			return Stored;
		}
	}
	bool bUnused = false;
	return UnrealCanvasParamDisplay::ResolveValue(Spec, Params, bUnused);
}

bool SUnrealCanvasParamControl::Commit(const TSharedPtr<FJsonValue>& Value)
{
	if (!bEditable || !Binding.Set)
	{
		return false;
	}
	// The no-op test lives in UnrealCanvasBoardEdits, not here: a control that filtered its own writes
	// would be a second opinion on what counts as a change, and the two would disagree the first time
	// a param stored as a string met a control that deals in numbers.
	return Binding.Set(Value);
}

// ── select ───────────────────────────────────────────────────────────────────

TSharedPtr<FUnrealCanvasParamOption> SUnrealCanvasParamControl::FindOption(const FString& Value) const
{
	for (const TSharedPtr<FUnrealCanvasParamOption>& Option : Options)
	{
		if (Option.IsValid() && Option->Value.Equals(Value, ESearchCase::CaseSensitive))
		{
			return Option;
		}
	}
	return nullptr;
}

FText SUnrealCanvasParamControl::SelectedOptionLabel() const
{
	const TSharedPtr<FJsonValue> Value = CurrentValue();
	if (!Value.IsValid())
	{
		return LOCTEXT("SelectUnset", "(unset)");
	}
	const FString Raw = UnrealCanvasParamDisplay::JsonValueToString(Value);
	const TSharedPtr<FUnrealCanvasParamOption> Option = FindOption(Raw);
	return Option.IsValid()
		? UnrealCanvasParamControlLocal::OptionLabel(Spec, *Option)
		: FText::FromString(Raw);
}

TArray<FUnrealCanvasParamOption> SUnrealCanvasParamControl::OptionsFor(
	const FUnrealCanvasParamSpec& Spec, const TSharedPtr<FJsonValue>& Current)
{
	TArray<FUnrealCanvasParamOption> Out = Spec.Options;

	// A stored value no option claims gets an entry of its own rather than being silently dropped.
	// This is a real state, not a corruption: a model switch leaves the previous model's `size` in the
	// document, and a combo that showed the first option instead would be lying about what will run.
	const FString Raw = Current.IsValid() ? UnrealCanvasParamDisplay::JsonValueToString(Current) : FString();
	if (!Raw.IsEmpty()
		&& !Out.ContainsByPredicate([&Raw](const FUnrealCanvasParamOption& Option)
			{ return Option.Value.Equals(Raw, ESearchCase::CaseSensitive); }))
	{
		Out.Insert(FUnrealCanvasParamOption{ Raw, FString::Printf(TEXT("%s — not offered by this model"), *Raw) }, 0);
	}
	return Out;
}

TSharedRef<SWidget> SUnrealCanvasParamControl::BuildSelect()
{
	const TSharedPtr<FJsonValue> Value = CurrentValue();

	const TArray<FUnrealCanvasParamOption> Resolved = OptionsFor(Spec, Value);
	Options.Reserve(Resolved.Num());
	for (const FUnrealCanvasParamOption& Option : Resolved)
	{
		Options.Add(MakeShared<FUnrealCanvasParamOption>(Option));
	}

	const FString RawCurrent = Value.IsValid() ? UnrealCanvasParamDisplay::JsonValueToString(Value) : FString();

	return SNew(SComboBox<TSharedPtr<FUnrealCanvasParamOption>>)
		.OptionsSource(&Options)
		.InitiallySelectedItem(FindOption(RawCurrent))
		.ToolTipText(FText::FromString(Spec.Key))
		.OnGenerateWidget_Lambda([this](TSharedPtr<FUnrealCanvasParamOption> Option)
		{
			// Tagged by INDEX rather than by value: an option value can hold `:` or `.` (`16:9`,
			// `gpt-image-1.5`), and those are the characters the store's query grammar spends. The index
			// is stable because the list is built once, and the debug channel publishes the same list in
			// the same order -- so a check reads the value it is about to pick rather than guessing it.
			const int32 Index = Options.IndexOfByKey(Option);
			return SNew(STextBlock)
				.Text(Option.IsValid()
					? UnrealCanvasParamControlLocal::OptionLabel(Spec, *Option)
					: FText::GetEmpty())
				.AddMetaData<FTagMetaData>(FTagMetaData(
					FName(*FString::Printf(TEXT("UnrealCanvas.ParamOption.%s.%d"), *Spec.Key, Index))));
		})
		.OnSelectionChanged_Lambda([this](TSharedPtr<FUnrealCanvasParamOption> Option, ESelectInfo::Type SelectInfo)
		{
			// Direct only: SComboBox fires this when it restores its own selection during a rebuild,
			// and treating that as a user choice would commit a value nobody picked.
			if (SelectInfo == ESelectInfo::Direct || !Option.IsValid())
			{
				return;
			}
			// bNumericSelect is the whole reason a select cannot just write its string: the control
			// deals in option values, and some schemas need the number on the wire.
			Commit(Spec.bNumericSelect
				? StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueNumber>(FCString::Atod(*Option->Value)))
				: StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueString>(Option->Value)));
		})
		[
			SNew(STextBlock).Text(this, &SUnrealCanvasParamControl::SelectedOptionLabel)
		];
}

// ── toggle ───────────────────────────────────────────────────────────────────

TSharedRef<SWidget> SUnrealCanvasParamControl::BuildToggle()
{
	return SNew(SCheckBox)
		.ToolTipText(FText::FromString(Spec.Key))
		.IsChecked_Lambda([this]
		{
			const TSharedPtr<FJsonValue> Value = CurrentValue();
			const bool bOn = Value.IsValid() && Value->Type == EJson::Boolean && Value->AsBool();
			return bOn ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		})
		.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
		{
			Commit(MakeShared<FJsonValueBoolean>(NewState == ECheckBoxState::Checked));
		});
}

// ── numeric ──────────────────────────────────────────────────────────────────

double SUnrealCanvasParamControl::NumberValue() const
{
	if (PendingNumber.IsSet())
	{
		return PendingNumber.GetValue();
	}
	const TSharedPtr<FJsonValue> Value = CurrentValue();
	if (Value.IsValid() && Value->Type == EJson::Number)
	{
		return Value->AsNumber();
	}
	// A param stored as a string ("4") still has to open the spinner somewhere sensible; parsing it
	// beats showing 0, and the first commit writes it back as the number the schema asked for.
	if (Value.IsValid() && Value->Type == EJson::String)
	{
		return FCString::Atod(*Value->AsString());
	}
	return Spec.Min.Get(0.0);
}

TSharedPtr<FJsonValue> SUnrealCanvasParamControl::MakeNumberValue(double Number) const
{
	const bool bInteger = Spec.bInteger
		|| Spec.Type == EUnrealCanvasParamType::Count
		|| Spec.Type == EUnrealCanvasParamType::Seed;
	return MakeShared<FJsonValueNumber>(bInteger ? FMath::RoundToDouble(Number) : Number);
}

void SUnrealCanvasParamControl::OnNumberChanged(double NewValue)
{
	PendingNumber = NewValue;
}

void SUnrealCanvasParamControl::OnNumberCommitted(double NewValue, ETextCommit::Type /*CommitType*/)
{
	PendingNumber.Reset();
	Commit(MakeNumberValue(NewValue));
}

TSharedRef<SWidget> SUnrealCanvasParamControl::BuildNumber()
{
	// TOptional straight through: `min` genuinely means "unbounded below" when a schema omits it, and
	// substituting a sentinel would clamp a param the provider does not clamp. Slider bounds mirror
	// the hard bounds, so an unbounded param drags freely instead of being pinned to a made-up range.
	return SNew(SSpinBox<double>)
		.ToolTipText(FText::FromString(Spec.Key))
		.MinValue(Spec.Min)
		.MaxValue(Spec.Max)
		.MinSliderValue(Spec.Min)
		.MaxSliderValue(Spec.Max)
		.Delta(UnrealCanvasParamControlLocal::StepFor(Spec))
		.MinDesiredWidth(70.f)
		.Value(this, &SUnrealCanvasParamControl::NumberValue)
		.OnValueChanged(this, &SUnrealCanvasParamControl::OnNumberChanged)
		.OnValueCommitted(this, &SUnrealCanvasParamControl::OnNumberCommitted);
}

TSharedRef<SWidget> SUnrealCanvasParamControl::BuildSeed()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		[
			BuildNumber()
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(4.f, 0.f, 0.f, 0.f)
		[
			SNew(SButton)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Param.SeedRandom")))
			.Text(LOCTEXT("SeedRandom", "Random"))
			.ToolTipText(LOCTEXT("SeedRandomTip",
				"Store -1, which means the seed is re-rolled on every run rather than pinned."))
			.OnClicked_Lambda([this]
			{
				PendingNumber.Reset();
				Commit(MakeShared<FJsonValueNumber>(static_cast<double>(UnrealCanvasSeedRandomSentinel)));
				return FReply::Handled();
			})
		];
}

// ── text ─────────────────────────────────────────────────────────────────────

FText SUnrealCanvasParamControl::TextValue() const
{
	const TSharedPtr<FJsonValue> Value = CurrentValue();
	return Value.IsValid() ? FText::FromString(UnrealCanvasParamDisplay::JsonValueToString(Value)) : FText::GetEmpty();
}

void SUnrealCanvasParamControl::OnTextCommitted(const FText& NewText, ETextCommit::Type CommitType)
{
	if (CommitType == ETextCommit::OnCleared)
	{
		// Escape. The user abandoned the edit; the box reverts itself from the bound attribute.
		return;
	}
	Commit(MakeShared<FJsonValueString>(NewText.ToString()));
}

TSharedRef<SWidget> SUnrealCanvasParamControl::BuildText(bool bMultiLine)
{
	if (!bMultiLine)
	{
		return SNew(SEditableTextBox)
			.Text(this, &SUnrealCanvasParamControl::TextValue)
			.HintText(FText::FromString(Spec.Placeholder))
			.ToolTipText(FText::FromString(Spec.Key))
			.OnTextCommitted(this, &SUnrealCanvasParamControl::OnTextCommitted);
	}

	// Rows and MinHeight are both optional in the DSL and mean the same thing in different units, so
	// whichever is declared wins and the fallback is three rows -- what the web opens a textArea at.
	constexpr float RowHeight = 17.f;
	const float MinHeight = Spec.MinHeight > 0
		? static_cast<float>(Spec.MinHeight)
		: (Spec.Rows > 0 ? Spec.Rows * RowHeight : 3.f * RowHeight);

	const TSharedRef<SMultiLineEditableTextBox> Box =
		SNew(SMultiLineEditableTextBox)
		.Text(this, &SUnrealCanvasParamControl::TextValue)
		.HintText(FText::FromString(Spec.Placeholder))
		.ToolTipText(FText::FromString(Spec.Key))
		.AutoWrapText(true)
		// Enter inserts a newline in a prompt; the commit happens when focus leaves. Anything else
		// would make it impossible to type a two-line prompt.
		.OnTextCommitted(this, &SUnrealCanvasParamControl::OnTextCommitted);

	// The tag belongs on the box, not on the sizing wrapper -- see `TagTarget`.
	TagTarget = Box;

	return SNew(SBox)
		.MinDesiredHeight(MinHeight)
		[
			Box
		];
}

// ── read-only ────────────────────────────────────────────────────────────────

TSharedRef<SWidget> SUnrealCanvasParamControl::BuildReadOnly()
{
	bool bIsDefault = false;
	TSharedPtr<FJsonObject> Params;
	if (Binding.Get)
	{
		const TSharedPtr<FJsonValue> Stored = Binding.Get();
		if (Stored.IsValid())
		{
			Params = MakeShared<FJsonObject>();
			Params->SetField(Spec.Key, Stored);
		}
	}

	const FString ValueText = UnrealCanvasParamDisplay::FormatParamValue(Spec, Params, bIsDefault);

	FText Display = ValueText.IsEmpty()
		? LOCTEXT("ReadOnlyUnset", "(unset)")
		: UnrealCanvasParamDisplay::Truncate(ValueText);

	if (Spec.Type == EUnrealCanvasParamType::Unknown)
	{
		Display = FText::Format(LOCTEXT("ReadOnlyUnknownType", "{0}  — unrecognised type '{1}'"),
			Display, FText::FromString(Spec.RawType));
	}
	else if (Spec.Options.Num() == 0)
	{
		Display = FText::Format(LOCTEXT("ReadOnlyNoOptions", "{0}  — no options declared"), Display);
	}

	return SNew(STextBlock)
		.Text(Display)
		.AutoWrapText(true)
		.ToolTipText(FText::FromString(ValueText))
		.ColorAndOpacity(UnrealCanvasParamDisplay::WarningColor);
}

#undef LOCTEXT_NAMESPACE
