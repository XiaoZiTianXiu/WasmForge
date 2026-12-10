// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasServiceRegistry.h"

#include "Dom/JsonObject.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasJsonRead.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

using namespace UnrealCanvasJson;

#define LOCTEXT_NAMESPACE "UnrealCanvasServiceRegistry"

namespace UnrealCanvasAspectRatio
{
	const FString MatchInput = TEXT("match");

	/** Sentinel first, then the two provider-native spellings. */
	static const TArray<FString>& Spellings()
	{
		static const TArray<FString> Values = { MatchInput, TEXT("auto"), TEXT("adaptive") };
		return Values;
	}

	bool IsAuto(const FString& Value)
	{
		return Spellings().Contains(Value);
	}

	FString Harmonize(const FString& Value, const TArray<FString>& Allowed)
	{
		if (!IsAuto(Value) || Allowed.Contains(Value))
		{
			return Value;
		}
		const FString* Native = Allowed.FindByPredicate([](const FString& Candidate) { return IsAuto(Candidate); });
		return Native ? *Native : Value;
	}

	/** The `W:H` option nearest Size's shape, or empty when no option parses as one. The first of two
	 *  equally near options wins, as on the web. */
	static FString NearestRatio(FIntPoint Size, const TArray<FString>& Allowed)
	{
		const double Target = double(Size.X) / double(Size.Y);
		FString Nearest;
		double NearestDistance = TNumericLimits<double>::Max();
		for (const FString& Option : Allowed)
		{
			FString Width;
			FString Height;
			if (!Option.Split(TEXT(":"), &Width, &Height))
			{
				continue;
			}
			const double W = FCString::Atod(*Width);
			const double H = FCString::Atod(*Height);
			if (W <= 0.0 || H <= 0.0)
			{
				continue;
			}
			const double Distance = FMath::Abs(W / H - Target);
			if (Distance < NearestDistance)
			{
				NearestDistance = Distance;
				Nearest = Option;
			}
		}
		return Nearest;
	}

	FString ResolveForDispatch(const FString& Value, const TArray<FString>& Allowed, FIntPoint InputSize)
	{
		// Only the sentinel. `auto` and `adaptive` are values their own providers declared, and
		// rewriting one of those would be replacing a working instruction with a guess.
		if (Value != MatchInput)
		{
			return Value;
		}

		if (InputSize.X > 0 && InputSize.Y > 0)
		{
			FString Nearest = NearestRatio(InputSize, Allowed);
			if (!Nearest.IsEmpty())
			{
				return Nearest;
			}
		}

		static const FString Square(TEXT("1:1"));
		if (Allowed.Contains(Square))
		{
			return Square;
		}

		const FString* Concrete = Allowed.FindByPredicate(
			[](const FString& Candidate) { return !IsAuto(Candidate); });

		// Nothing concrete on offer: the sentinel goes out as-is rather than being invented away. A
		// 400 naming the value is a better failure than a ratio the provider never advertised.
		return Concrete ? *Concrete : Value;
	}
}

namespace
{
	const FName CategoryImageGenerator(TEXT("image-generator"));
	const FName CategoryVideoGenerator(TEXT("video-generator"));

	/** The wire type an image input carries. Named once; the capability checks below compare against
	 *  it rather than against a pin id or a semantic, so a new image-typed pin is picked up for free. */
	const FName DataTypeImage(TEXT("image"));

	const FName ApprovalUnreviewed(TEXT("Unreviewed"));

	EUnrealCanvasLifecycleStatus ParseLifecycleStatus(const FString& Raw)
	{
		if (Raw == TEXT("retired"))
		{
			return EUnrealCanvasLifecycleStatus::Retired;
		}
		if (Raw == TEXT("deprecated"))
		{
			return EUnrealCanvasLifecycleStatus::Deprecated;
		}
		return EUnrealCanvasLifecycleStatus::Active;
	}

	/** A synthesized `select` spec over a legacy enum array: the value IS the label, as the video
	 *  editor renders them. */
	FUnrealCanvasParamSpec MakeEnumSpec(const TCHAR* Key, const TCHAR* Label, const TArray<FString>& Values, int32 DefaultIndex)
	{
		FUnrealCanvasParamSpec Spec;
		Spec.Key = Key;
		Spec.Type = EUnrealCanvasParamType::Select;
		Spec.RawType = TEXT("select");
		Spec.Label = Label;
		for (const FString& Value : Values)
		{
			Spec.Options.Add({ Value, Value });
		}
		if (Values.IsValidIndex(DefaultIndex))
		{
			Spec.Default = MakeShared<FJsonValueString>(Values[DefaultIndex]);
		}
		return Spec;
	}

	void ParsePins(const FJsonObject& Obj, TArray<FUnrealCanvasServicePin>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Obj.TryGetArrayField(TEXT("pins"), Array) || !Array)
		{
			return;
		}

		for (const TSharedPtr<FJsonValue>& Entry : *Array)
		{
			const TSharedPtr<FJsonObject>* PinObj = nullptr;
			if (!Entry.IsValid() || !Entry->TryGetObject(PinObj) || !PinObj)
			{
				continue;
			}

			FUnrealCanvasServicePin Pin;
			Pin.Id = ReadString(**PinObj, TEXT("id"));
			Pin.Label = ReadString(**PinObj, TEXT("label"));
			Pin.DataType = FName(*ReadString(**PinObj, TEXT("dataType")));
			Pin.Semantic = FName(*ReadString(**PinObj, TEXT("semantic")));
			Pin.ApiKey = ReadString(**PinObj, TEXT("apiKey"));
			Pin.bRequired = ReadFlag(**PinObj, TEXT("required"));

			const TSharedPtr<FJsonObject>* Variadic = nullptr;
			if ((*PinObj)->TryGetObjectField(TEXT("variadic"), Variadic) && Variadic)
			{
				Pin.bVariadic = true;
				Pin.VariadicMin = ReadInt(**Variadic, TEXT("min")).Get(0);
				Pin.VariadicMax = ReadInt(**Variadic, TEXT("max")).Get(1);

				// `?? max(1, min)`, not `?? min`: the web's bootstrap materialises at least one slot for a
				// family that declares no opening count, so defaulting to a min of 0 would open the family
				// with nothing in it and leave the user no pin to drag onto.
				Pin.VariadicDefaultCount =
					ReadInt(**Variadic, TEXT("defaultCount")).Get(FMath::Max(1, Pin.VariadicMin));

				// Presence is the whole signal -- the payload inside describes the paired param family, which
				// is the server's business. What a client needs from it is that such a family is INLINE-ONLY.
				Pin.bPerSlotIndex = (*Variadic)->HasField(TEXT("perSlotIndex"));

				// A conditional cap. First matching predicate wins, `max` when none do -- and a narrowed max
				// of ZERO is the interesting value, not an edge case: luma-agents-ray-3-2 declares
				// `keyframe` with max 0 unless `lumaVideoMode` is "edit", which is how the schema says "this
				// family does not exist outside edit mode". A client that read only `max` would open two
				// keyframe slots on every Ray 3.2 node in generate mode.
				const TArray<TSharedPtr<FJsonValue>>* MaxWhen = nullptr;
				if ((*Variadic)->TryGetArrayField(TEXT("maxWhen"), MaxWhen) && MaxWhen)
				{
					for (const TSharedPtr<FJsonValue>& Value : *MaxWhen)
					{
						const TSharedPtr<FJsonObject>* Rule = nullptr;
						if (!Value.IsValid() || !Value->TryGetObject(Rule) || !Rule)
						{
							continue;
						}

						FUnrealCanvasVariadicMaxRule Parsed;
						Parsed.Max = ReadInt(**Rule, TEXT("max")).Get(Pin.VariadicMax);
						Parsed.Predicate = FUnrealCanvasVisibility::Parse((*Rule)->TryGetField(TEXT("predicate")));
						Pin.MaxWhen.Add(MoveTemp(Parsed));
					}
				}
			}

			TSharedPtr<FJsonValue> VisibleIf = (*PinObj)->TryGetField(TEXT("visibleIf"));
			Pin.Visibility = FUnrealCanvasVisibility::Parse(VisibleIf);

			// A pin with no id cannot be matched to a node pin or a request field, so it would be
			// invisible to every consumer -- drop it rather than carry a nameless entry.
			if (!Pin.Id.IsEmpty())
			{
				Out.Add(MoveTemp(Pin));
			}
		}
	}

	void ParseImageSlots(const FJsonObject& Obj, TArray<FUnrealCanvasImageSlot>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Obj.TryGetArrayField(TEXT("imageSlots"), Array) || !Array)
		{
			return;
		}

		for (const TSharedPtr<FJsonValue>& Entry : *Array)
		{
			const TSharedPtr<FJsonObject>* SlotObj = nullptr;
			if (!Entry.IsValid() || !Entry->TryGetObject(SlotObj) || !SlotObj)
			{
				continue;
			}
			FUnrealCanvasImageSlot Slot;
			Slot.Key = ReadString(**SlotObj, TEXT("key"));
			Slot.Label = ReadString(**SlotObj, TEXT("label"));
			Slot.bRequired = ReadFlag(**SlotObj, TEXT("required"));
			Out.Add(MoveTemp(Slot));
		}
	}

	bool ParseService(const FString& Id, const TSharedPtr<FJsonValue>& Value, FUnrealCanvasServiceSchema& Out)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Obj) || !Obj)
		{
			return false;
		}

		// The map key is authoritative for the id: the payload keys services by id, and a schema whose
		// own `id` field disagreed would be unreachable by the key every node stores.
		Out.Id = Id;
		Out.Label = ReadString(**Obj, TEXT("label"));
		Out.Category = FName(*ReadString(**Obj, TEXT("category")));
		Out.Provider = ReadString(**Obj, TEXT("provider"));
		Out.ModelId = ReadString(**Obj, TEXT("modelId"));
		Out.AuthId = ReadString(**Obj, TEXT("auth"));

		const TArray<TSharedPtr<FJsonValue>>* Params = nullptr;
		if ((*Obj)->TryGetArrayField(TEXT("params"), Params) && Params)
		{
			Out.Params = UnrealCanvasParamSpec::ParseArray(*Params);
		}

		Out.Durations = ReadStringArray(**Obj, TEXT("durations"));
		Out.Resolutions = ReadStringArray(**Obj, TEXT("resolutions"));
		Out.AspectRatios = ReadStringArray(**Obj, TEXT("aspectRatios"));
		Out.bSupportsLoop = ReadFlag(**Obj, TEXT("supportsLoop"));

		ParseImageSlots(**Obj, Out.ImageSlots);
		Out.MaxImageSlots = ReadInt(**Obj, TEXT("maxImageSlots")).Get(0);
		ParsePins(**Obj, Out.Pins);

		Out.Raw = *Obj;
		return !Out.Category.IsNone();
	}
}

// ── FUnrealCanvasServiceSchema ─────────────────────────────────────────────────────

int32 FUnrealCanvasServicePin::GetEffectiveMax(const FUnrealCanvasVisibilityContext& Context) const
{
	if (!bVariadic)
	{
		return 1;
	}

	// First match wins, matching the web's `effectiveMax` -- the rules are an ordered list, not a set,
	// so a schema can narrow progressively and a client that took the smallest or the last would
	// disagree with the UI the schema was authored against.
	for (const FUnrealCanvasVariadicMaxRule& Rule : MaxWhen)
	{
		if (UnrealCanvasParamSpec::Evaluate(Rule.Predicate, Context))
		{
			return Rule.Max;
		}
	}

	return VariadicMax;
}

bool FUnrealCanvasServiceSchema::AcceptsImageInput() const
{
	return ImageSlots.Num() > 0
		|| MaxImageSlots > 0
		|| Pins.ContainsByPredicate([](const FUnrealCanvasServicePin& Pin) { return Pin.DataType == DataTypeImage; });
}

int32 FUnrealCanvasServiceSchema::GetMaxReferenceImages() const
{
	int32 PinCapacity = 0;
	for (const FUnrealCanvasServicePin& Pin : Pins)
	{
		if (Pin.DataType == DataTypeImage)
		{
			PinCapacity += Pin.GetCapacity();
		}
	}
	return FMath::Max3(MaxImageSlots, ImageSlots.Num(), PinCapacity);
}

TArray<FUnrealCanvasParamSpec> FUnrealCanvasServiceSchema::GetLegacyVideoParams() const
{
	TArray<FUnrealCanvasParamSpec> Specs;

	if (Durations.Num() > 0)
	{
		Specs.Add(MakeEnumSpec(TEXT("duration"), TEXT("Duration"), Durations, 0));
	}
	if (Resolutions.Num() > 0)
	{
		// SECOND entry, not the first -- deliberately. Video resolution lists are authored
		// low-to-high and the middle rung is the sane default; the web does `resolutions[1] ??
		// resolutions[0]` and a client that opened at [0] would quietly default every video node one
		// step lower than the web does.
		Specs.Add(MakeEnumSpec(TEXT("resolution"), TEXT("Resolution"), Resolutions, Resolutions.Num() > 1 ? 1 : 0));
	}
	if (AspectRatios.Num() > 0)
	{
		FUnrealCanvasParamSpec Spec;
		Spec.Key = TEXT("aspectRatio");
		Spec.Type = EUnrealCanvasParamType::AspectRatio;
		Spec.RawType = TEXT("aspectRatio");
		// No label: `aspectRatio` is one of the types whose label the renderer owns.
		for (const FString& Ratio : AspectRatios)
		{
			Spec.Options.Add({ Ratio, Ratio });
		}
		Spec.Default = MakeShared<FJsonValueString>(AspectRatios[0]);
		Specs.Add(MoveTemp(Spec));
	}
	if (bSupportsLoop)
	{
		FUnrealCanvasParamSpec Spec;
		Spec.Key = TEXT("loop");
		Spec.Type = EUnrealCanvasParamType::Toggle;
		Spec.RawType = TEXT("toggle");
		Spec.Label = TEXT("Loop");
		Spec.Default = MakeShared<FJsonValueBoolean>(false);
		Specs.Add(MoveTemp(Spec));
	}

	return Specs;
}

TArray<FUnrealCanvasParamSpec> FUnrealCanvasServiceSchema::GetEffectiveParams() const
{
	TArray<FUnrealCanvasParamSpec> Effective = GetLegacyVideoParams();

	for (const FUnrealCanvasParamSpec& Spec : Params)
	{
		const int32 Existing = Effective.IndexOfByPredicate(
			[&Spec](const FUnrealCanvasParamSpec& Candidate) { return Candidate.Key == Spec.Key; });
		if (Existing != INDEX_NONE)
		{
			Effective[Existing] = Spec;
		}
		else
		{
			Effective.Add(Spec);
		}
	}

	return Effective;
}

// ── FUnrealCanvasServiceRegistry ───────────────────────────────────────────────────

bool FUnrealCanvasServiceRegistry::ParseFromJson(const FString& Json, FText& OutError)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = LOCTEXT("BadJson", "Service registry response is not valid JSON.");
		return false;
	}

	const TSharedPtr<FJsonObject>* ServicesObj = nullptr;
	if (!Root->TryGetObjectField(TEXT("services"), ServicesObj) || !ServicesObj)
	{
		OutError = LOCTEXT("NoServices", "Service registry response has no 'services' object.");
		return false;
	}

	TArray<FUnrealCanvasServiceSchema> Parsed;
	int32 Skipped = 0;
	Parsed.Reserve((*ServicesObj)->Values.Num());
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Entry : (*ServicesObj)->Values)
	{
		FUnrealCanvasServiceSchema Schema;
		if (ParseService(*Entry.Key, Entry.Value, Schema))
		{
			Parsed.Add(MoveTemp(Schema));
		}
		else
		{
			// One malformed schema (they are partly agent-authored) must not blank the catalog.
			++Skipped;
			UE_LOGF(LogUnrealCanvasClient, Warning,
				"[UnrealCanvasClient] Service registry: skipping unreadable schema '%ls'.", *Entry.Key);
		}
	}

	if (Parsed.Num() == 0)
	{
		OutError = LOCTEXT("NoUsableServices", "Service registry contained no readable service schemas.");
		return false;
	}

	TMap<FString, bool> ParsedAuth;
	const TSharedPtr<FJsonObject>* AuthStatusObj = nullptr;
	if (Root->TryGetObjectField(TEXT("authStatus"), AuthStatusObj) && AuthStatusObj)
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Entry : (*AuthStatusObj)->Values)
		{
			const TSharedPtr<FJsonObject>* StatusObj = nullptr;
			if (Entry.Value.IsValid() && Entry.Value->TryGetObject(StatusObj) && StatusObj)
			{
				ParsedAuth.Add(*Entry.Key, ReadFlag(**StatusObj, TEXT("available")));
			}
		}
	}

	TMap<FString, FUnrealCanvasLifecycleEntry> ParsedLifecycle;
	const TSharedPtr<FJsonObject>* LifecycleObj = nullptr;
	if (Root->TryGetObjectField(TEXT("lifecycle"), LifecycleObj) && LifecycleObj)
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Entry : (*LifecycleObj)->Values)
		{
			const TSharedPtr<FJsonObject>* EntryObj = nullptr;
			if (!Entry.Value.IsValid() || !Entry.Value->TryGetObject(EntryObj) || !EntryObj)
			{
				continue;
			}
			FUnrealCanvasLifecycleEntry Lc;
			Lc.Status = ParseLifecycleStatus(ReadString(**EntryObj, TEXT("status")));
			Lc.RetiresAt = ReadString(**EntryObj, TEXT("retiresAt"));
			Lc.ReplacedBy = ReadStringArray(**EntryObj, TEXT("replacedBy"));
			Lc.Reason = ReadString(**EntryObj, TEXT("reason"));
			ParsedLifecycle.Add(*Entry.Key, MoveTemp(Lc));
		}
	}

	TMap<FString, FName> ParsedApproval;
	const TSharedPtr<FJsonObject>* PoliciesObj = nullptr;
	if (Root->TryGetObjectField(TEXT("effectivePolicies"), PoliciesObj) && PoliciesObj)
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Entry : (*PoliciesObj)->Values)
		{
			const TSharedPtr<FJsonObject>* PolicyObj = nullptr;
			if (!Entry.Value.IsValid() || !Entry.Value->TryGetObject(PolicyObj) || !PolicyObj)
			{
				continue;
			}
			const FString Status = ReadString(**PolicyObj, TEXT("approvalStatus"));
			if (!Status.IsEmpty())
			{
				ParsedApproval.Add(*Entry.Key, FName(*Status));
			}
		}
	}

	Services = MoveTemp(Parsed);
	AuthAvailable = MoveTemp(ParsedAuth);
	Lifecycle = MoveTemp(ParsedLifecycle);
	ApprovalStatus = MoveTemp(ParsedApproval);

	ServiceIndex.Reset();
	for (int32 Index = 0; Index < Services.Num(); ++Index)
	{
		ServiceIndex.Add(Services[Index].Id, Index);
	}

	ApplyAutoAspectRatioDefaults();

	UE_LOGF(LogUnrealCanvasClient, Log,
		"[UnrealCanvasClient] Service registry: %d schemas (%d unreadable), %d auth profiles, %d lifecycle entries.",
		Services.Num(), Skipped, AuthAvailable.Num(), Lifecycle.Num());
	return true;
}

void FUnrealCanvasServiceRegistry::ApplyAutoAspectRatioDefaults()
{
	for (FUnrealCanvasServiceSchema& Schema : Services)
	{
		// "Auto" means "match the reference image", so a model with nothing to match must not offer
		// it -- and this is the same predicate the web's editor uses to HIDE the sentinel, so
		// offering it here would leave a dropdown displaying a value its own option list filters out.
		if (!Schema.AcceptsImageInput())
		{
			continue;
		}

		if (Schema.Category == CategoryImageGenerator)
		{
			for (FUnrealCanvasParamSpec& Spec : Schema.Params)
			{
				if (Spec.Type != EUnrealCanvasParamType::AspectRatio)
				{
					continue;
				}
				const bool bHasSentinel = Spec.Options.ContainsByPredicate(
					[](const FUnrealCanvasParamOption& Option) { return Option.Value == UnrealCanvasAspectRatio::MatchInput; });
				if (!bHasSentinel)
				{
					Spec.Options.Insert({ UnrealCanvasAspectRatio::MatchInput, UnrealCanvasAspectRatio::MatchInput }, 0);
				}
				// Defaulted, not merely offered: an image-to-image model should open matching its
				// input, which is what the web does for all of them.
				Spec.Default = MakeShared<FJsonValueString>(UnrealCanvasAspectRatio::MatchInput);
			}
			continue;
		}

		if (Schema.Category == CategoryVideoGenerator)
		{
			if (Schema.AspectRatios.Num() == 0)
			{
				continue;
			}
			// A provider-native Auto (`auto` on Fal, `adaptive` on Scenario) already handles this
			// server-side; stacking the sentinel next to it would offer the same thing twice.
			const bool bHasAuto = Schema.AspectRatios.ContainsByPredicate(
				[](const FString& Ratio) { return UnrealCanvasAspectRatio::IsAuto(Ratio); });
			if (!bHasAuto)
			{
				Schema.AspectRatios.Insert(UnrealCanvasAspectRatio::MatchInput, 0);
			}
		}
	}
}

const FUnrealCanvasServiceSchema* FUnrealCanvasServiceRegistry::FindService(const FString& Id) const
{
	const int32* Index = ServiceIndex.Find(Id);
	return Index ? &Services[*Index] : nullptr;
}

bool FUnrealCanvasServiceRegistry::IsAuthAvailable(const FString& AuthId) const
{
	const bool* Available = AuthAvailable.Find(AuthId);
	return Available ? *Available : true;
}

FUnrealCanvasLifecycleEntry FUnrealCanvasServiceRegistry::GetLifecycle(const FString& Id) const
{
	const FUnrealCanvasLifecycleEntry* Entry = Lifecycle.Find(Id);
	return Entry ? *Entry : FUnrealCanvasLifecycleEntry();
}

FString FUnrealCanvasServiceRegistry::ResolveReplacement(const FString& Id) const
{
	const FUnrealCanvasServiceSchema* Deprecated = FindService(Id);
	const FName Category = Deprecated ? Deprecated->Category : FName();

	for (const FString& Candidate : GetLifecycle(Id).ReplacedBy)
	{
		const FUnrealCanvasServiceSchema* Successor = FindService(Candidate);
		// A cross-category successor would swap a video model onto an image node; a missing one would
		// leave the node pointing at nothing. Both are worse than leaving it deprecated.
		if (Successor && (Category.IsNone() || Successor->Category == Category))
		{
			return Candidate;
		}
	}
	return FString();
}

FName FUnrealCanvasServiceRegistry::GetApprovalStatus(const FString& Id) const
{
	const FName* Status = ApprovalStatus.Find(Id);
	return Status ? *Status : ApprovalUnreviewed;
}

EUnrealCanvasExecutability FUnrealCanvasServiceRegistry::GetExecutability(const FString& Id, bool bStrictApproval) const
{
	if (!FindService(Id))
	{
		return EUnrealCanvasExecutability::SchemaNotAvailable;
	}
	if (GetLifecycle(Id).Status == EUnrealCanvasLifecycleStatus::Retired)
	{
		return EUnrealCanvasExecutability::SchemaRetired;
	}
	if (!bStrictApproval)
	{
		return EUnrealCanvasExecutability::Allowed;
	}
	if (GetApprovalStatus(Id) == ApprovalUnreviewed)
	{
		return EUnrealCanvasExecutability::SchemaNotApproved;
	}
	return EUnrealCanvasExecutability::Allowed;
}

FString FUnrealCanvasServiceRegistry::DescribeExecutability(EUnrealCanvasExecutability Code)
{
	switch (Code)
	{
	case EUnrealCanvasExecutability::SchemaNotAvailable:
		return TEXT("not available on this server");
	case EUnrealCanvasExecutability::SchemaRetired:
		return TEXT("retired");
	case EUnrealCanvasExecutability::SchemaNotApproved:
		return TEXT("cannot run in this project");
	default:
		return FString();
	}
}

TArray<const FUnrealCanvasServiceSchema*> FUnrealCanvasServiceRegistry::GetServicesInCategory(
	FName Category,
	bool bIncludeUnavailable) const
{
	TArray<const FUnrealCanvasServiceSchema*> Out;
	for (const FUnrealCanvasServiceSchema& Schema : Services)
	{
		if (Schema.Category != Category)
		{
			continue;
		}
		if (!bIncludeUnavailable && !IsAuthAvailable(Schema.AuthId))
		{
			continue;
		}
		Out.Add(&Schema);
	}

	// Label then id -- the id tiebreak matters: two bindings of one model through different providers
	// can share a label, and an unstable order there would reshuffle the dropdown between opens.
	Out.Sort([](const FUnrealCanvasServiceSchema& A, const FUnrealCanvasServiceSchema& B)
	{
		const int32 ByLabel = A.GetDisplayLabel().Compare(B.GetDisplayLabel(), ESearchCase::IgnoreCase);
		return ByLabel != 0 ? ByLabel < 0 : A.Id < B.Id;
	});
	return Out;
}

TArray<FUnrealCanvasModelPickerEntry> FUnrealCanvasServiceRegistry::GetModelPickerEntries(
	FName Category,
	bool bStrictApproval,
	const FString& RecommendedId) const
{
	TArray<FUnrealCanvasModelPickerEntry> Out;
	for (const FUnrealCanvasServiceSchema* Schema : GetServicesInCategory(Category))
	{
		FUnrealCanvasModelPickerEntry Entry;
		Entry.Id = Schema->Id;
		Entry.Label = Schema->GetDisplayLabel();
		Entry.ApprovalStatus = GetApprovalStatus(Schema->Id);
		Entry.bRecommended = !RecommendedId.IsEmpty() && Schema->Id == RecommendedId;

		const EUnrealCanvasExecutability Executability = GetExecutability(Schema->Id, bStrictApproval);
		Entry.bSelectable = Executability == EUnrealCanvasExecutability::Allowed;
		Entry.UnselectableReason = DescribeExecutability(Executability);

		Out.Add(MoveTemp(Entry));
	}
	return Out;
}

#undef LOCTEXT_NAMESPACE
