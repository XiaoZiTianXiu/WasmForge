// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRunRequest.h"

#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasGraphEdges.h"
#include "UnrealCanvasImageDecode.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasServiceRegistry.h"
#include "Misc/SecureHash.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasRunRequest"

namespace
{
	using FCanonicalWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

	/**
	 * The one param key no service schema declares and every one of them reads.
	 *
	 * Every adapter on the web side ends with `resolvedParams["prompt"] = prompt` unconditionally,
	 * because the schema BODY templates read `{{params.prompt}}` while the ParamSpec list — which is
	 * the details panel's contract, not the request's — almost never declares it (one schema in the
	 * live registry does). So it is stamped here for the same reason, and a node pin carrying this
	 * name feeds it rather than being treated as media.
	 */
	const TCHAR* const PromptKey = TEXT("prompt");

	/** The paste bake: what a pin was resolving to before the copy dropped its feeding wire,
	 *  keyed by pin NAME. `_`-prefixed on the web side so it stays out of the cache hash while still
	 *  persisting with the document, which is why it reads as a param rather than as pin state. */
	const TCHAR* const SeveredInputsKey = TEXT("_severedInputs");

	/** The body templates identify the model from params, not from the route's `schema_id`. Two names,
	 *  because the node param key that holds a model is not uniform across kinds -- see
	 *  StampModelWireForms. */
	const TCHAR* const ModelIdKey = TEXT("modelId");
	const TCHAR* const ModelKey = TEXT("model");

	/**
	 * Put the model identity on the wire under both names the schemas read.
	 *
	 * The same shape of gap as the duration one below, and found by the same sweep. The node param key
	 * holding a model is `modelId` for image/mesh/splat and `model` for video/audio -- the manifest
	 * carries it per kind and Build reads it to resolve the schema in the first place -- and the web's
	 * adapters spread the node's whole param object onto the request, so whichever key that node used
	 * is the one that reaches the template. Schema authors then read whichever name their own kind
	 * happens to use: 27 live schemas read `{{params.modelId}}`, and three Luma video schemas read
	 * `{{params.model}}`, which this client stamped nothing for until now.
	 *
	 * Gap-filled rather than stamped over, and that distinction is load-bearing: `model` is a name two
	 * live schemas DECLARE as an ordinary provider enum of their own (Topaz's enhancement model
	 * `"Standard V2"`, Marble's `"marble-1.1"`), so a stamp that won would send them an Unreal Canvas registry
	 * id as their model setting. A declared spec is the author saying what the name means on their
	 * schema, and it outranks a convention.
	 *
	 * The two names are not always the same value. `modelId` is provider-facing, which for a
	 * Scenario-routed schema is `scenarioModelId` rather than the registry id (both web generator
	 * adapters resolve it as `svc.scenarioModelId ?? svc.id`), while `model` carries what the NODE
	 * stored, which is always the registry id. No schema in the live registry both declares a
	 * `scenarioModelId` and reads `{{params.modelId}}`, so today the distinction is unobservable; it is
	 * mirrored anyway, because the first schema that does both would otherwise get a wrong model id,
	 * and a wrong model reads as a quality regression rather than as a bug.
	 */
	void StampModelWireForms(
		const FUnrealCanvasServiceSchema& Schema,
		const TSet<FString>& DeclaredKeys,
		const TSharedRef<FJsonObject>& Params)
	{
		if (!DeclaredKeys.Contains(ModelIdKey))
		{
			FString ProviderId;
			if (Schema.Raw.IsValid())
			{
				Schema.Raw->TryGetStringField(TEXT("scenarioModelId"), ProviderId);
			}
			Params->SetStringField(ModelIdKey, ProviderId.IsEmpty() ? Schema.Id : ProviderId);
		}
		if (!DeclaredKeys.Contains(ModelKey))
		{
			Params->SetStringField(ModelKey, Schema.Id);
		}
	}

	/** The duration axis, and the second name the same value goes out under. See
	 *  StampDurationWireForms for why there are two. */
	const TCHAR* const DurationKey = TEXT("duration");
	const TCHAR* const DurationStrKey = TEXT("durationStr");

	/**
	 * Put the duration axis on the wire under BOTH names the schemas read, as a number and a string.
	 *
	 * `durations` is authored as an array of strings so the details-panel dropdown has natural option
	 * labels, and the server's template engine preserves a whole-placeholder's JSON type
	 * (`services/template.rs:187`) — so the param's type here decides the type on the wire. The
	 * providers disagree about which they want: 12 schemas read `{{params.duration}}` and need a
	 * NUMBER (Scenario accepts a string, queues the job and then never runs it, which the user sees as
	 * "the video never completes"), 10 read `{{params.durationStr}}` and need a STRING enum (GenMedia
	 * Veo answers `param "duration_seconds": expected string (enum), got <nil>` without it — a missing
	 * placeholder renders as JSON null, never as an omitted key). The web resolves this by sending
	 * both on every video request (`VideoGeneratorAdapter.ts:786-795`), and so does this. Neither name
	 * is declared by any schema's `params[]`, so each schema reads the one it wants and ignores the
	 * other; a schema that declares `duration` itself keeps its own spec and only gains the string.
	 *
	 * The string form is the AUTHORED value, verbatim — three axes spell their values `"5s"`/`"9s"`/
	 * `"10s"` and that suffix is part of the provider's enum, so normalising it would produce a value
	 * the provider does not accept. The numeric form parses the leading digits out of exactly those,
	 * matching the web's `parseInt(duration, 10)`, and falls back to the web's 5 when there is nothing
	 * to parse.
	 */
	void StampDurationWireForms(const TSharedRef<FJsonObject>& Params)
	{
		const TSharedPtr<FJsonValue> Value = Params->TryGetField(DurationKey);
		if (!Value.IsValid() || Value->Type == EJson::Null)
		{
			// Every non-video schema lands here: no duration axis, no duration param, nothing to derive.
			// Deliberately not defaulted to 5 — a schema with no duration reads neither placeholder, and
			// inventing the param would put it in the fingerprint of every image and mesh run.
			return;
		}

		FString AsString;
		int32 Seconds = 0;
		if (Value->Type == EJson::Number)
		{
			Seconds = FMath::TruncToInt(Value->AsNumber());
			AsString = FString::FromInt(Seconds);
		}
		else
		{
			AsString = Value->AsString();
			Seconds = FCString::Atoi(*AsString);
		}

		Params->SetNumberField(DurationKey, Seconds > 0 ? Seconds : 5);
		Params->SetStringField(DurationStrKey, AsString);
	}

	/**
	 * Collect the `{{params.x}}` / `{{inputs.x}}` placeholders a submit template REQUIRES.
	 *
	 * Required means unguarded. A placeholder the schema wraps in `{ "$if": …, "value": … }` — the one
	 * conditional the template engine has — drops its whole key when the predicate is falsy, so it is
	 * optional by construction; anywhere else, a placeholder with no value renders as JSON **null**
	 * and the null goes to the provider. That is the whole reason to collect them: a request that
	 * omits a required placeholder does not fail to send, it sends a wrong body, and the two ways that
	 * surfaces are a 400 (recoverable, and how the durationStr gap above was found) and a provider
	 * that quietly ignores the field (not recoverable, and not distinguishable from success).
	 *
	 * Walks values rather than schema structure, so it covers the url and headers as well as the body —
	 * Scenario's submit URL interpolates `{{params.modelId}}` into the path.
	 */
	void CollectRequiredPlaceholders(
		const TSharedPtr<FJsonValue>& Value,
		TSet<FString>& OutParams,
		TSet<FString>& OutInputs)
	{
		if (!Value.IsValid())
		{
			return;
		}

		switch (Value->Type)
		{
		case EJson::Object:
		{
			const TSharedPtr<FJsonObject>& Object = Value->AsObject();
			if (!Object.IsValid())
			{
				return;
			}
			// Guarded subtree: neither the predicate nor the value is required, because the engine's
			// answer to "the predicate has no value" is to omit the key rather than to send a null.
			if (Object->HasField(TEXT("$if")))
			{
				return;
			}
			for (const auto& Pair : Object->Values)
			{
				CollectRequiredPlaceholders(Pair.Value, OutParams, OutInputs);
			}
			return;
		}
		case EJson::Array:
			for (const TSharedPtr<FJsonValue>& Element : Value->AsArray())
			{
				// Through the same object rule: an array element may itself be an `$if` block
				// (`template.rs:106`), and it is guarded for the same reason a property value is.
				CollectRequiredPlaceholders(Element, OutParams, OutInputs);
			}
			return;
		case EJson::String:
			break;
		default:
			return;
		}

		const FString Text = Value->AsString();
		int32 Cursor = 0;
		while (true)
		{
			const int32 Open = Text.Find(TEXT("{{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Cursor);
			if (Open == INDEX_NONE)
			{
				return;
			}
			const int32 Close = Text.Find(TEXT("}}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open + 2);
			if (Close == INDEX_NONE)
			{
				return;
			}

			const FString Path = Text.Mid(Open + 2, Close - Open - 2).TrimStartAndEnd();
			// Only the two scopes a request supplies. `{{submit.id}}` in a poll url and the response
			// scopes are the server's to fill and say nothing about what this request must carry.
			if (Path.StartsWith(TEXT("params."), ESearchCase::CaseSensitive))
			{
				OutParams.Add(Path.RightChop(7));
			}
			else if (Path.StartsWith(TEXT("inputs."), ESearchCase::CaseSensitive))
			{
				OutInputs.Add(Path.RightChop(7));
			}
			Cursor = Close + 2;
		}
	}

	/**
	 * Schema defaults, then the node's own value for each DECLARED spec.
	 *
	 * Undeclared node params are deliberately not forwarded: they are this editor's business (bundle
	 * strategies, face layout) or another provider's leftovers, and a body template reads only what it
	 * declares anyway.
	 */
	TSharedRef<FJsonObject> SeedParamsFromSpecs(
		const TArray<FUnrealCanvasParamSpec>& Specs,
		const TSharedPtr<FJsonObject>& NodeParams)
	{
		TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
		for (const FUnrealCanvasParamSpec& Spec : Specs)
		{
			if (Spec.Default.IsValid())
			{
				Params->SetField(Spec.Key, Spec.Default);
			}
		}
		for (const FUnrealCanvasParamSpec& Spec : Specs)
		{
			const TSharedPtr<FJsonValue> Value = NodeParams.IsValid() ? NodeParams->TryGetField(Spec.Key) : nullptr;
			if (Value.IsValid() && Value->Type != EJson::Null)
			{
				Params->SetField(Spec.Key, Value);
			}
		}
		return Params;
	}

	/** The keys a schema's own param list claims, which is what makes a stamp below a gap-fill rather
	 *  than an override. */
	TSet<FString> DeclaredKeysOf(const TArray<FUnrealCanvasParamSpec>& Specs)
	{
		TSet<FString> Keys;
		Keys.Reserve(Specs.Num());
		for (const FUnrealCanvasParamSpec& Spec : Specs)
		{
			Keys.Add(Spec.Key);
		}
		return Keys;
	}

	/**
	 * Replace the `match` aspect-ratio sentinel with a ratio the provider advertises.
	 *
	 * The third gap of the same shape as the two above, and the one that actually reaches the user:
	 * the registry DEFAULTS every image generator that takes an image to `match`
	 * (`ApplyAutoAspectRatioDefaults`), so a freshly placed node dispatches the sentinel without
	 * anyone having chosen it, and the provider answers
	 * `param "aspect_ratio": value "match" not in allowed set [1:1 21:9 ...]` — a 400 that reads as
	 * "this model does not work".
	 *
	 * Driven off the SPEC rather than a fixed key name, because the key is the schema author's:
	 * every live one spells it `aspectRatio`, but the type is what makes a param an aspect ratio and
	 * gating on the name would miss the first one that disagrees.
	 *
	 * InputImageSize is asked only for the sentinel: reading it means reading an image file, which a
	 * request whose ratio is already concrete has no use for.
	 */
	void StampAspectRatioWireForm(
		const TArray<FUnrealCanvasParamSpec>& Specs,
		const TSharedRef<FJsonObject>& Params,
		TFunctionRef<FIntPoint()> InputImageSize)
	{
		TOptional<FIntPoint> InputSize;
		for (const FUnrealCanvasParamSpec& Spec : Specs)
		{
			if (Spec.Type != EUnrealCanvasParamType::AspectRatio)
			{
				continue;
			}

			const TSharedPtr<FJsonValue> Value = Params->TryGetField(Spec.Key);
			if (!Value.IsValid() || Value->Type != EJson::String)
			{
				continue;
			}

			TArray<FString> Allowed;
			Allowed.Reserve(Spec.Options.Num());
			for (const FUnrealCanvasParamOption& Option : Spec.Options)
			{
				Allowed.Add(Option.Value);
			}

			if (Value->AsString() == UnrealCanvasAspectRatio::MatchInput && !InputSize.IsSet())
			{
				InputSize = InputImageSize();
			}
			Params->SetStringField(Spec.Key, UnrealCanvasAspectRatio::ResolveForDispatch(Value->AsString(), Allowed, InputSize.Get(FIntPoint::ZeroValue)));
		}
	}

	/** The params the templates read and (mostly) no spec declares, stamped last so nothing above can
	 *  shadow them -- except where a spec DOES declare the name, which is the author overruling the
	 *  convention and is handled inside each stamp. Kept as one function because "what does an Unreal Canvas
	 *  request always carry" has to have a single answer: the registry sweep in the tests asks it of
	 *  every schema through this exact path, and an audit that assembled its own params would be
	 *  auditing itself. */
	void FinalizeWireParams(
		const FUnrealCanvasServiceSchema& Schema,
		const TArray<FUnrealCanvasParamSpec>& Specs,
		const TSharedRef<FJsonObject>& Params,
		const FString& Prompt,
		TFunctionRef<FIntPoint()> InputImageSize)
	{
		StampModelWireForms(Schema, DeclaredKeysOf(Specs), Params);
		Params->SetStringField(PromptKey, Prompt);
		StampDurationWireForms(Params);
		StampAspectRatioWireForm(Specs, Params, InputImageSize);
	}

	/** True when the object has this field with a value the template engine would treat as present.
	 *  Null counts as absent, because that is exactly what a missing placeholder renders as — a param
	 *  explicitly set to null supplies nothing. */
	/** Every character a digit, and at least one. `FString::IsNumeric` also accepts signs and decimal
	 *  points, none of which is an array index. */
	bool IsIndexSegment(const FString& Segment)
	{
		return !Segment.IsEmpty()
			&& Segment.FindLastCharByPredicate([](TCHAR Char) { return !FChar::IsDigit(Char); }) == INDEX_NONE;
	}

	/** SuppliesField's walk, from Segments[At] down. */
	bool SuppliesValue(const TSharedPtr<FJsonValue>& Value, const TArray<FString>& Segments, int32 At)
	{
		if (!Value.IsValid() || Value->Type == EJson::Null)
		{
			return false;
		}
		if (!Segments.IsValidIndex(At))
		{
			return true;
		}

		const FString& Segment = Segments[At];

		if (Segment == TEXT("*"))
		{
			// An array is enough, and the remaining segments are deliberately not walked: the server
			// SKIPS elements the remainder does not resolve against rather than failing, so a wildcard
			// over an array always renders to an array -- possibly empty, never null. Requiring the
			// elements to resolve would report a request the server renders fine as unsupplied.
			const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
			return Value->TryGetArray(Array) && Array != nullptr;
		}

		if (IsIndexSegment(Segment))
		{
			const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
			if (!Value->TryGetArray(Array) || Array == nullptr)
			{
				return false;
			}
			const int32 Index = FCString::Atoi(*Segment);
			return Array->IsValidIndex(Index) && SuppliesValue((*Array)[Index], Segments, At + 1);
		}

		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value->TryGetObject(Object) || Object == nullptr)
		{
			return false;
		}
		return SuppliesValue((*Object)->TryGetField(Segment), Segments, At + 1);
	}

	/**
	 * Does this scope supply the value a placeholder names?
	 *
	 * A PATH walk rather than a flat key lookup, because a placeholder is a path. Five live schemas
	 * read `{{inputs.image.0}}`, and asking an object for a field literally called `image.0` reports
	 * every one of them unsupplied however well-formed the request is -- a warning stamped on requests
	 * that are correct, which is worse than no warning at all because it teaches the reader to ignore
	 * the field.
	 *
	 * Mirrors the server's own resolver (`services/path.rs`): a digits-only segment indexes an array,
	 * `*` fans out over one, anything else is an object field, and a `[N]` subscript is the same thing
	 * as a `.N` segment. "Supplied" is unchanged -- it still means "resolves to something that is not
	 * null"; the walk changes what can be found, not what counts as having been found.
	 */
	bool SuppliesField(const TSharedPtr<FJsonObject>& Object, const FString& Path)
	{
		if (!Object.IsValid())
		{
			return false;
		}

		TArray<FString> Segments;
		Path.Replace(TEXT("["), TEXT(".")).Replace(TEXT("]"), TEXT("")).ParseIntoArray(Segments, TEXT("."), true);
		if (Segments.Num() == 0)
		{
			return false;
		}

		return SuppliesValue(Object->TryGetField(Segments[0]), Segments, 1);
	}

	/** Field names in a stable order. `FJsonObject::Values` is a TMap, so iterating it directly makes
	 *  a serialisation depend on string hashing — and this one feeds a fingerprint that decides
	 *  whether a reopened editor re-attaches to a running generation or starts a second one. */
	TArray<FString> SortedFieldNames(const TSharedPtr<FJsonObject>& Object)
	{
		TArray<FString> Names;
		if (!Object.IsValid())
		{
			return Names;
		}
		Names.Reserve(Object->Values.Num());
		for (const auto& Pair : Object->Values)
		{
			// Through operator* rather than the key type: FJsonObject's key is FString in one build
			// configuration and UE::FSharedString in another, and both spell it this way.
			Names.Emplace(*Pair.Key);
		}
		Names.Sort();
		return Names;
	}

	/** Writes a value with object keys in sorted order. Scalars go through the writer's own overloads
	 *  so number and string spelling stay identical to everything else this module emits. */
	void WriteCanonical(
		const TSharedPtr<FJsonValue>& Value,
		const FString& Identifier,
		const TSharedRef<FCanonicalWriter>& Writer)
	{
		const bool bNamed = !Identifier.IsEmpty();

		if (!Value.IsValid() || Value->Type == EJson::Null)
		{
			bNamed ? Writer->WriteNull(Identifier) : Writer->WriteNull();
			return;
		}

		switch (Value->Type)
		{
		case EJson::Object:
		{
			const TSharedPtr<FJsonObject>& Object = Value->AsObject();
			bNamed ? Writer->WriteObjectStart(Identifier) : Writer->WriteObjectStart();
			for (const FString& Key : SortedFieldNames(Object))
			{
				WriteCanonical(Object->TryGetField(Key), Key, Writer);
			}
			Writer->WriteObjectEnd();
			return;
		}
		case EJson::Array:
		{
			bNamed ? Writer->WriteArrayStart(Identifier) : Writer->WriteArrayStart();
			for (const TSharedPtr<FJsonValue>& Element : Value->AsArray())
			{
				WriteCanonical(Element, FString(), Writer);
			}
			Writer->WriteArrayEnd();
			return;
		}
		case EJson::Boolean:
			bNamed ? Writer->WriteValue(Identifier, Value->AsBool()) : Writer->WriteValue(Value->AsBool());
			return;
		case EJson::Number:
			bNamed ? Writer->WriteValue(Identifier, Value->AsNumber()) : Writer->WriteValue(Value->AsNumber());
			return;
		default:
			bNamed ? Writer->WriteValue(Identifier, Value->AsString()) : Writer->WriteValue(Value->AsString());
			return;
		}
	}

	FString CanonicalString(const TSharedRef<FJsonObject>& Object)
	{
		FString Out;
		const TSharedRef<FCanonicalWriter> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		WriteCanonical(MakeShared<FJsonValueObject>(Object), FString(), Writer);
		Writer->Close();
		return Out;
	}

	/** Hex SHA-1 of a string's UTF-8 bytes. UTF-8 rather than the FString's own encoding because a
	 *  prompt is user text and routinely carries non-ASCII; hashing UTF-16 code units would make the
	 *  value depend on the platform's TCHAR width. */
	FString HashUtf8(const FString& Text)
	{
		FTCHARToUTF8 Utf8(*Text);

		FSHA1 Sha;
		Sha.Update(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		Sha.Final();

		uint8 Digest[FSHA1::DigestSize];
		Sha.GetHash(Digest);
		return BytesToHex(Digest, FSHA1::DigestSize).ToLower();
	}

	/** A wire data type as a media family. Lives in UnrealCanvasFileTypes now that the LLM route asks the same
	 *  question; unqualified here so the twenty-odd call sites below read as they did. */
	using UnrealCanvasFileTypes::KindFromDataType;

	/** What a body template asks of `inputs`: which keys it reads, and which of those it subscripts. */
	struct FBodyInputReads
	{
		TSet<FString> Keys;

		/** Read with an index or a wildcard (`inputs.image.0`), and therefore an ARRAY on the wire
		 *  whatever the declaration says. Always a subset of Keys. */
		TSet<FString> Indexed;
	};

	/**
	 * The `inputs.<key>` references in a schema's body template.
	 *
	 * This is what decides the WIRE key for a pin, and it has to, because a schema's declared
	 * `apiKey` is not reliably the key its body reads. All four GenMedia image models declare
	 * `apiKey: "references"` on their image pin and then read `{{inputs.image}}`; sending
	 * `references` would be accepted, ignored, and produce a generation from the prompt alone —
	 * the "unrelated image" symptom, with no error anywhere. Reading what the template actually
	 * asks for is the only source that cannot be wrong about itself.
	 *
	 * The same scan answers the SHAPE question for the same reason. `maxImageSlots` says how many
	 * references a model takes and says nothing about whether one arrives as a string or as a
	 * one-element array, and five live schemas (`model_topaz-image-upscale`, both Magnific
	 * upscalers, `model_sc-upscale-flux`, `model_seedvr-2-upscale-image`) declare a single image slot
	 * and then read `{{inputs.image.0}}`. Sent as a scalar, that placeholder resolves to null and the
	 * provider is asked to upscale nothing.
	 */
	FBodyInputReads CollectBodyInputKeys(const TSharedPtr<FJsonObject>& Raw)
	{
		FBodyInputReads Reads;
		TSet<FString>& Keys = Reads.Keys;
		if (!Raw.IsValid())
		{
			return Reads;
		}

		FString Serialized;
		const TSharedRef<FCanonicalWriter> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Serialized);
		FJsonSerializer::Serialize(Raw.ToSharedRef(), Writer);

		static const FString Marker = TEXT("inputs.");
		int32 Cursor = 0;
		while (true)
		{
			const int32 Found = Serialized.Find(Marker, ESearchCase::CaseSensitive, ESearchDir::FromStart, Cursor);
			if (Found == INDEX_NONE)
			{
				break;
			}

			int32 End = Found + Marker.Len();
			while (End < Serialized.Len() && (FChar::IsAlnum(Serialized[End]) || Serialized[End] == TEXT('_')))
			{
				++End;
			}

			const int32 Start = Found + Marker.Len();
			if (End > Start)
			{
				const FString Key = Serialized.Mid(Start, End - Start);
				Keys.Add(Key);

				// A SUBSCRIPTED read is the schema saying the key is an array: `.0`, `.*` and `[0]` are
				// the three spellings the path resolver accepts, and each of them returns nothing at all
				// when the value underneath is a scalar string (services/path.rs -- `descend` on a string
				// is None, and the renderer turns a None whole-placeholder into JSON null). A plain
				// `inputs.<key>.<name>` is an object field read and is deliberately not counted.
				const bool bDot = End + 1 < Serialized.Len() && Serialized[End] == TEXT('.')
					&& (FChar::IsDigit(Serialized[End + 1]) || Serialized[End + 1] == TEXT('*'));
				if (bDot || (End < Serialized.Len() && Serialized[End] == TEXT('[')))
				{
					Reads.Indexed.Add(Key);
				}
			}
			Cursor = End;
		}

		return Reads;
	}

	/** Body keys nothing in `Slots` currently targets. */
	TArray<FString> UnclaimedBodyKeys(const TSet<FString>& BodyKeys, const TArray<FUnrealCanvasSchemaInput>& Slots)
	{
		TArray<FString> Unclaimed;
		for (const FString& Key : BodyKeys)
		{
			if (!Slots.ContainsByPredicate([&Key](const FUnrealCanvasSchemaInput& S) { return S.WireKey == Key; }))
			{
				Unclaimed.Add(Key);
			}
		}
		Unclaimed.Sort();
		return Unclaimed;
	}

	/**
	 * The schema's input surface, in the order a value with nothing but a data type should fill it.
	 *
	 * FOUR declaration styles are live at once, and no schema uses all of them: `pins` (the current
	 * one), `imageSlots` (25 of 82, mostly direct-provider mesh and upscale models),
	 * `splatMetadata.input` (the splat family's single input, which is the ONLY declaration two of
	 * those three schemas carry), and -- for one schema -- nothing at all. They are read into one list
	 * so the routing below never asks which style it is looking at, which is also what makes the
	 * multiview mesh models work with no special case: their four named slots come out in declared
	 * order and the node's four image pins fill them in pin order, which is exactly the
	 * front/back/left/right pairing those models need.
	 *
	 * The body template is then used to correct the list, because it is the only part of a schema that
	 * cannot be wrong about itself. Three corrections, each measured across the whole live registry
	 * rather than reasoned about:
	 *
	 *  - **A key the body reads that nothing declares is an input.** `model_skintokens` declares no
	 *    pins, no image slots and no metadata, and reads `{{inputs.mesh}}`; without this its mesh --
	 *    the entire input to a rig -- is dropped and it rigs nothing. Six schemas have such keys.
	 *  - **A declared slot the body never reads is misnamed, and is renamed when there is exactly one
	 *    candidate.** The three `images` mesh models declare a slot called `image` and read
	 *    `{{inputs.images}}`. Only those three retarget; nothing else in the registry has both a stray
	 *    slot and a single unclaimed key, which is the guard doing its job -- `luma-agents-ray-3-2`
	 *    has a stray `keyframe` and TWO candidates, so it reports rather than guessing.
	 *  - **A key the body SUBSCRIPTS is an array.** Five upscalers declare one image slot and read
	 *    `{{inputs.image.0}}`, which resolves to null against the scalar string a single slot would
	 *    otherwise send -- an upscale request carrying no image. Found by planning every live schema as
	 *    a node with every pin filled and asking what the template still had no value for; see
	 *    UnrealCanvas.CanvasCatalogue.Live, which is where a sixth would be caught.
	 */
	TArray<FUnrealCanvasSchemaInput> BuildSchemaInputSlots(const FUnrealCanvasServiceSchema& Schema)
	{
		const FBodyInputReads Reads = CollectBodyInputKeys(Schema.Raw);
		const TSet<FString>& BodyKeys = Reads.Keys;

		TArray<FUnrealCanvasSchemaInput> Slots;
		Slots.Reserve(Schema.Pins.Num() + Schema.ImageSlots.Num());

		for (const FUnrealCanvasServicePin& Pin : Schema.Pins)
		{
			FUnrealCanvasSchemaInput Slot;
			Slot.DataType = Pin.DataType;
			Slot.bArray = Pin.bVariadic;
			Slot.Capacity = Pin.GetCapacity();
			Slot.bRequired = Pin.bRequired;

			// Declared key first, pin id second, and only because the body asked for it. This ordering
			// is the whole reason the scan exists: all four GenMedia image models declare
			// `apiKey: "references"` and read `{{inputs.image}}`, so `apiKey ?? id` -- which is what
			// the video adapters use and what reading the schema alone suggests -- sends the reference
			// set under a key the request ignores.
			if (!Pin.ApiKey.IsEmpty() && BodyKeys.Contains(Pin.ApiKey))
			{
				Slot.WireKey = Pin.ApiKey;
			}
			else if (BodyKeys.Contains(Pin.Id))
			{
				Slot.WireKey = Pin.Id;
			}
			else
			{
				Slot.WireKey = Pin.ApiKey.IsEmpty() ? Pin.Id : Pin.ApiKey;
			}

			// A node pin is named for the schema pin's id ("a service schema's pin id becomes the NODE
			// pin's name"), and renamed ports carry the semantic instead -- the web reads both.
			Slot.MatchNames.Add(Pin.Id);
			if (!Pin.Semantic.IsNone())
			{
				Slot.MatchNames.AddUnique(Pin.Semantic.ToString());
			}

			Slots.Add(MoveTemp(Slot));
		}

		for (const FUnrealCanvasImageSlot& ImageSlot : Schema.ImageSlots)
		{
			if (Slots.ContainsByPredicate([&ImageSlot](const FUnrealCanvasSchemaInput& S) { return S.WireKey == ImageSlot.Key; }))
			{
				// Declared both ways (model_triposplat does). One slot, not two.
				continue;
			}

			FUnrealCanvasSchemaInput Slot;
			Slot.WireKey = ImageSlot.Key;
			Slot.MatchNames.Add(ImageSlot.Key);
			Slot.DataType = FName(TEXT("image"));
			Slot.bRequired = ImageSlot.bRequired;
			Slots.Add(MoveTemp(Slot));
		}

		// `splatMetadata.input` -- the splat family's one input, declared nowhere else on two of the
		// three splat schemas. Text-typed for the text-to-world model, which is what makes a prompt
		// reach `{{inputs.prompt}}` there while staying a param everywhere else.
		{
			const TSharedPtr<FJsonObject>* SplatMeta = nullptr;
			const TSharedPtr<FJsonObject>* SplatInput = nullptr;
			if (Schema.Raw.IsValid()
				&& Schema.Raw->TryGetObjectField(TEXT("splatMetadata"), SplatMeta) && SplatMeta
				&& (*SplatMeta)->TryGetObjectField(TEXT("input"), SplatInput) && SplatInput)
			{
				const FString Name = UnrealCanvasJson::ReadString(*SplatInput, TEXT("name"));
				if (!Name.IsEmpty()
					&& !Slots.ContainsByPredicate([&Name](const FUnrealCanvasSchemaInput& S) { return S.WireKey == Name; }))
				{
					FUnrealCanvasSchemaInput Slot;
					Slot.WireKey = Name;
					Slot.MatchNames.Add(Name);
					Slot.DataType = FName(*UnrealCanvasJson::ReadString(*SplatInput, TEXT("dataType")));
					Slots.Add(MoveTemp(Slot));
				}
			}
		}

		// Correction 1: rename the single stray slot when there is a single unclaimed key for it.
		{
			TArray<FString> Unclaimed = UnclaimedBodyKeys(BodyKeys, Slots);
			TArray<FUnrealCanvasSchemaInput*> Strays;
			for (FUnrealCanvasSchemaInput& Slot : Slots)
			{
				if (!BodyKeys.Contains(Slot.WireKey))
				{
					Strays.Add(&Slot);
				}
			}
			if (Strays.Num() == 1 && Unclaimed.Num() == 1)
			{
				Strays[0]->WireKey = Unclaimed[0];
			}
		}

		// Correction 2: a key the body reads that still has no slot becomes one. Left untyped on
		// purpose -- nothing declares what it takes, so only an exact name match may fill it, and a
		// pin that merely has the right media type must not be volunteered into it.
		TArray<FString> Orphans = UnclaimedBodyKeys(BodyKeys, Slots);
		for (const FString& Key : Orphans)
		{
			FUnrealCanvasSchemaInput Slot;
			Slot.WireKey = Key;
			Slot.MatchNames.Add(Key);
			Slots.Add(MoveTemp(Slot));
		}

		// `maxImageSlots` above the number of declared slots means the first one collects an array --
		// this is how every image model takes its reference set (the node's `Image 1..N` bundle
		// members all land under one key), and it is why an image request carries an array even with a
		// single reference wired.
		//
		// Refused outright when orphan keys survived, because then the schema demonstrably spreads its
		// references across SEPARATE keys and collapsing them into one array produces a body the
		// provider cannot read. Live registry: 12 schemas collapse, and the two that refuse are
		// `luma-agents-uni-1{,-max}` with their `image2`/`image3`/`image4`/`source` -- out of this
		// slice, and now reported as unroutable pins rather than sent as a malformed array.
		if (Schema.MaxImageSlots > 1 && Orphans.Num() == 0)
		{
			FUnrealCanvasSchemaInput* FirstImage = Slots.FindByPredicate(
				[](const FUnrealCanvasSchemaInput& S) { return KindFromDataType(S.DataType) == EUnrealCanvasMediaKind::Image; });
			if (FirstImage && !FirstImage->bArray)
			{
				FirstImage->bArray = true;
				FirstImage->Capacity = FMath::Max(Schema.MaxImageSlots, FirstImage->Capacity);
			}
		}

		// Correction 3: a key the body SUBSCRIPTS is an array, whatever it was declared as.
		//
		// Last, and after the collapse, because it is the weakest claim about a slot and the strongest
		// about its shape: it says nothing about how many values belong there -- capacity is left where
		// the declaration put it -- only that the one value that does has to arrive wrapped. Marking it
		// earlier would be indistinguishable, and this way the collapse's own capacity is never
		// second-guessed by a rule that has no opinion on it.
		for (FUnrealCanvasSchemaInput& Slot : Slots)
		{
			if (Reads.Indexed.Contains(Slot.WireKey))
			{
				Slot.bArray = true;
			}
		}

		return Slots;
	}

	/**
	 * The pixel size of the first image a request sends, in the schema's declared input order: what a
	 * `match` aspect ratio matches, as the web's `resolveMatchAspectRatio` does. Zero when no image is
	 * sent or the first one cannot be read -- the web does not fall through to the next image either.
	 */
	FIntPoint FirstInputImageSize(const FUnrealCanvasServiceSchema& Schema, const TSharedPtr<FJsonObject>& Inputs)
	{
		if (!Inputs.IsValid())
		{
			return FIntPoint::ZeroValue;
		}

		for (const FUnrealCanvasSchemaInput& Slot : BuildSchemaInputSlots(Schema))
		{
			if (KindFromDataType(Slot.DataType) != EUnrealCanvasMediaKind::Image)
			{
				continue;
			}

			FString Path;
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (Inputs->TryGetArrayField(Slot.WireKey, Values) && Values && Values->Num() > 0 && (*Values)[0].IsValid())
			{
				(*Values)[0]->TryGetString(Path);
			}
			else
			{
				Inputs->TryGetStringField(Slot.WireKey, Path);
			}

			if (!Path.IsEmpty())
			{
				FIntPoint Size;
				if (UnrealCanvasImageDecode::ReadImageSize(Path, Size))
				{
					return Size;
				}
				// A URL, a moved file, or a format this build has no reader for: the ratio falls back,
				// and this is the one place that says why.
				UE_LOGF(LogUnrealCanvasClient, Verbose, "Auto aspect ratio: could not read the size of '%ls'; using the fallback ratio", *Path);
				return FIntPoint::ZeroValue;
			}
		}

		return FIntPoint::ZeroValue;
	}

	/**
	 * An input pin of the node being run, in document order, WITH where its value comes from.
	 *
	 * Named for the wire and not for the pin, because UnrealCanvasSchemaPins.cpp has its own anonymous-namespace
	 * flattening of the same JSON -- five schema facts rather than a source -- and both were called
	 * `FNodeInputPin`. Two anonymous-namespace types are only distinct while they stay in different
	 * translation units, and unity partitioning is not a property either file controls: this collided the
	 * first time an unrelated edit to another file in this module pushed the two into the same blob, and
	 * it failed as a redefinition thirty errors deep in a file nobody had touched.
	 */
	struct FRoutedInput
	{
		FString Id;
		FString Name;
		FName DataType;

		/** Where the value comes from, when a wire feeds this pin. */
		FString SourceNodeId;
		FString SourcePinId;

		/** The pin's OWN value, when no wire feeds it. A list because a bundle receptacle holds an
		 *  array: `pins[].value` on an unwired `Image[]` is the reference set itself. */
		TArray<FString> Literals;

		bool IsWired() const { return !SourceNodeId.IsEmpty(); }
	};

	/** One pin's `value` field flattened to strings. Scalars become one entry, an array becomes one per
	 *  element, and anything that is not a string-ish scalar is skipped -- an object on a pin value is
	 *  not something a service input can carry, and coercing it would send `{}` as a prompt. */
	TArray<FString> FlattenPinValue(const TSharedPtr<FJsonValue>& Value)
	{
		TArray<FString> Out;
		if (!Value.IsValid())
		{
			return Out;
		}

		auto AddScalar = [&Out](const TSharedPtr<FJsonValue>& Entry)
		{
			if (!Entry.IsValid())
			{
				return;
			}
			switch (Entry->Type)
			{
			case EJson::String:
			case EJson::Number:
			case EJson::Boolean:
			{
				FString Text;
				if (Entry->TryGetString(Text) && !Text.IsEmpty())
				{
					Out.Add(MoveTemp(Text));
				}
				break;
			}
			default:
				break;
			}
		};

		if (Value->Type == EJson::Array)
		{
			for (const TSharedPtr<FJsonValue>& Entry : Value->AsArray())
			{
				AddScalar(Entry);
			}
		}
		else
		{
			AddScalar(Value);
		}
		return Out;
	}

	/**
	 * Every input pin that HAS a value, in document order, each saying where its value comes from.
	 *
	 * The precedence is the web's, from `resolveNodeInputs`: **live edge, then `pins[].value`, then the
	 * paste bake in `params._severedInputs`.** Only the first of the three was implemented here, and
	 * the two that were missing are not edge cases in the corpus -- 41 imageGenerator nodes keep their
	 * prompt on `pins[].value` with no `params.prompt` at all, 14 keep their reference set on an unwired
	 * `Image[]` receptacle, and 48 nodes carry a bake. Every one of those ran here as an EMPTY input:
	 * generation succeeded, from no prompt or with no references, which is the failure mode that looks
	 * like success. A pin value is not a leftover -- for the `llm` kind it is the ONLY place the prompt
	 * and the image list are ever written.
	 *
	 * A pin with neither a wire nor a value is still left out, and for the original reason: it has
	 * nothing to say and the schema's own default is the right answer for it.
	 *
	 * Duplicate pin NAMES are the one hazard, and real documents have them (a stale `imageSlots` pinId
	 * makes a reconciler mint a second positional pin). A wired pin's value must win over an unwired
	 * namesake, or the routing below would fill the slot from a pin the user never connected -- so a
	 * name already claimed by a wire takes no literal. The web guards the same case the same way.
	 */
	TArray<FRoutedInput> CollectRoutedInputs(
		const FUnrealCanvasBoardDoc& Doc,
		const FString& NodeId,
		const TSharedPtr<FJsonObject>& NodeJson)
	{
		const TMap<FString, FUnrealCanvasEdgeEnd> IncomingByPinId = UnrealCanvasGraphEdges::IncomingByPinId(Doc, NodeId);

		TArray<FRoutedInput> Routed;
		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		if (!NodeJson.IsValid() || !NodeJson->TryGetArrayField(TEXT("pins"), Pins) || !Pins)
		{
			return Routed;
		}

		// The paste bake, keyed by pin NAME -- pin ids are regenerated on paste, so they cannot key it.
		const TSharedPtr<FJsonObject>* Severed = nullptr;
		{
			const TSharedPtr<FJsonObject>* NodeParams = nullptr;
			if (NodeJson->TryGetObjectField(TEXT("params"), NodeParams) && NodeParams)
			{
				(*NodeParams)->TryGetObjectField(SeveredInputsKey, Severed);
			}
		}

		// Two passes so a wire always outranks an unwired namesake, whatever order the pins appear in.
		TSet<FString> WiredNames;
		for (const TSharedPtr<FJsonObject>& Pin : UnrealCanvasJson::ReadObjectArray(NodeJson, TEXT("pins")))
		{
			if (UnrealCanvasJson::ReadString(Pin, TEXT("direction")) != TEXT("input"))
			{
				continue;
			}
			if (const FUnrealCanvasEdgeEnd* Source = IncomingByPinId.Find(UnrealCanvasJson::ReadString(Pin, TEXT("id"))))
			{
				FRoutedInput Entry;
				Entry.Id = UnrealCanvasJson::ReadString(Pin, TEXT("id"));
				Entry.Name = UnrealCanvasJson::ReadString(Pin, TEXT("name"));
				Entry.DataType = FName(*UnrealCanvasJson::ReadString(Pin, TEXT("dataType")));
				Entry.SourceNodeId = Source->NodeId;
				Entry.SourcePinId = Source->PinId;
				WiredNames.Add(Entry.Name);
				Routed.Add(MoveTemp(Entry));
			}
		}

		for (const TSharedPtr<FJsonObject>& Pin : UnrealCanvasJson::ReadObjectArray(NodeJson, TEXT("pins")))
		{
			if (UnrealCanvasJson::ReadString(Pin, TEXT("direction")) != TEXT("input"))
			{
				continue;
			}

			const FString PinId = UnrealCanvasJson::ReadString(Pin, TEXT("id"));
			if (IncomingByPinId.Contains(PinId))
			{
				continue; // Already collected as wired, above.
			}

			const FString PinName = UnrealCanvasJson::ReadString(Pin, TEXT("name"));
			if (WiredNames.Contains(PinName))
			{
				continue;
			}

			TArray<FString> Literals = FlattenPinValue(Pin->TryGetField(TEXT("value")));
			if (Literals.Num() == 0 && Severed)
			{
				// Below the pin's own value, deliberately: a value on the pin is the user overriding
				// what the node was pasted with.
				const TSharedPtr<FJsonObject>* Baked = nullptr;
				if ((*Severed)->TryGetObjectField(PinName, Baked) && Baked)
				{
					Literals = FlattenPinValue((*Baked)->TryGetField(TEXT("value")));
				}
			}
			if (Literals.Num() == 0)
			{
				continue;
			}

			FRoutedInput Entry;
			Entry.Id = PinId;
			Entry.Name = PinName;
			Entry.DataType = FName(*UnrealCanvasJson::ReadString(Pin, TEXT("dataType")));
			Entry.Literals = MoveTemp(Literals);
			Routed.Add(MoveTemp(Entry));
		}

		return Routed;
	}

	/** What an upstream node offers on one of its output pins. */
	struct FUpstreamValue
	{
		FString Path;
		FString Text;

		bool IsEmpty() const { return Path.IsEmpty() && Text.IsEmpty(); }
	};

	/** The active version's `metadata._outputValues` entry for one output pin, if the document has
	 *  one. This is the pin-accurate answer: a mesh generation records `mesh` and `screenshot`
	 *  separately, and a wire drawn from the screenshot pin must not deliver the .glb. */
	FString ReadOutputValueForPin(const TSharedPtr<FJsonObject>& SourceNode, const FString& PinName)
	{
		if (PinName.IsEmpty())
		{
			return FString();
		}

		int32 ActiveIndex = INDEX_NONE;
		for (const FUnrealCanvasVersionRef& Ref : FUnrealCanvasNodeResult::ListVersions(SourceNode))
		{
			if (Ref.bIsActive)
			{
				ActiveIndex = Ref.Index;
				break;
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
		if (!SourceNode->TryGetArrayField(TEXT("versions"), Versions) || !Versions || !Versions->IsValidIndex(ActiveIndex))
		{
			return FString();
		}

		const TSharedPtr<FJsonObject>* Version = nullptr;
		const TSharedPtr<FJsonObject>* Metadata = nullptr;
		const TSharedPtr<FJsonObject>* OutputValues = nullptr;
		if (!(*Versions)[ActiveIndex]->TryGetObject(Version) || !Version
			|| !(*Version)->TryGetObjectField(TEXT("metadata"), Metadata) || !Metadata
			|| !(*Metadata)->TryGetObjectField(TEXT("_outputValues"), OutputValues) || !OutputValues)
		{
			return FString();
		}

		FString Value;
		(*OutputValues)->TryGetStringField(PinName, Value);
		return Value;
	}

	/** The display name of one of a node's pins, given its id. Falls back to the id, which is what a
	 *  document written before pins carried names effectively used. */
	FString FindPinName(const TSharedPtr<FJsonObject>& NodeJson, const FString& PinId)
	{
		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		if (!NodeJson.IsValid() || !NodeJson->TryGetArrayField(TEXT("pins"), Pins) || !Pins)
		{
			return PinId;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Pins)
		{
			const TSharedPtr<FJsonObject>* Pin = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Pin) && Pin
				&& UnrealCanvasJson::ReadString(*Pin, TEXT("id")) == PinId)
			{
				const FString Name = UnrealCanvasJson::ReadString(*Pin, TEXT("name"));
				return Name.IsEmpty() ? PinId : Name;
			}
		}
		return PinId;
	}

	/** Resolve what one edge delivers: a file of the wanted family, or text. */
	FUpstreamValue ResolveEdgeValue(
		const FUnrealCanvasBoardDoc& Doc,
		const FString& CanvasId,
		const FUnrealCanvasResultCache& Cache,
		const FUnrealCanvasExternalInputs& External,
		const FRoutedInput& Input,
		EUnrealCanvasMediaKind WantedKind)
	{
		FUpstreamValue Out;

		// An external input outranks the document, and for a `canvasInput` node it is the ONLY value
		// there is: the child canvas records that a value arrives on that pin and nothing about what
		// it is. Checked before the source node is even looked up, because the answer does not depend
		// on it -- and a `canvasInput` node has no result to fall back to anyway.
		if (const FString* Supplied = External.ByPinId.Find(Input.SourcePinId))
		{
			// Same discrimination `_outputValues` gets: a recorded string is a file when it looks like
			// one. There is no separate field for it in either UI, and inventing one here would be a
			// shape the web never writes.
			const bool bIsFile = UnrealCanvasFileTypes::KindFromPath(*Supplied) != EUnrealCanvasMediaKind::Unknown;

			if (WantedKind == EUnrealCanvasMediaKind::Text)
			{
				if (!bIsFile)
				{
					Out.Text = *Supplied;
					return Out;
				}
			}
			else if (bIsFile)
			{
				const FString Rebased = Cache.IsConfigured() ? Cache.ResolveRecordedPath(*Supplied) : *Supplied;
				if (UnrealCanvasFileTypes::KindFromPath(Rebased) == WantedKind)
				{
					Out.Path = Rebased;
					return Out;
				}
			}

			// Wrong family for this pin. Falling through rather than returning empty, so a document
			// that DOES have something to say still gets to say it -- which is what happens when a
			// `canvasInput` id is reused by an ordinary node.
		}

		const TSharedPtr<FJsonObject> SourceNode = Doc.FindNodeById(Input.SourceNodeId);
		if (!SourceNode.IsValid())
		{
			return Out;
		}

		const FString SourcePinName = FindPinName(SourceNode, Input.SourcePinId);
		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::Resolve(SourceNode, CanvasId, Cache);

		// Pin-accurate first, whole-node second. `_outputValues` is keyed by pin name and is the only
		// record that distinguishes a node's several outputs from each other.
		const FString PinValue = ReadOutputValueForPin(SourceNode, SourcePinName);
		const bool bPinValueIsFile = !PinValue.IsEmpty() && UnrealCanvasFileTypes::KindFromPath(PinValue) != EUnrealCanvasMediaKind::Unknown;

		if (WantedKind == EUnrealCanvasMediaKind::Text)
		{
			Out.Text = (!PinValue.IsEmpty() && !bPinValueIsFile) ? PinValue : Result.Text;
			return Out;
		}

		if (bPinValueIsFile)
		{
			const FString Rebased = Cache.IsConfigured() ? Cache.ResolveRecordedPath(PinValue) : PinValue;
			if (UnrealCanvasFileTypes::KindFromPath(Rebased) == WantedKind)
			{
				Out.Path = Rebased;
				return Out;
			}
		}

		// A generation records several files per version (a mesh's .glb next to its .npy), so the
		// family the target pin asked for is the selector, not position.
		for (const FString& File : Result.Files)
		{
			if (UnrealCanvasFileTypes::KindFromPath(File) == WantedKind)
			{
				Out.Path = File;
				return Out;
			}
		}

		return Out;
	}

	/**
	 * Resolve what a pin's OWN value delivers, for a pin no wire feeds.
	 *
	 * The same file/text discrimination every other value in this file gets -- a recorded string is a
	 * file when it looks like one -- and the same rebase through the cache, because a pin value written
	 * on one machine names a blob path that another machine keeps somewhere else. Deliberately NOT the
	 * upstream-result walk: there is no upstream here, only what the document says the pin holds.
	 *
	 * Empty when the literal is the wrong family for the pin, which is a real document state rather than
	 * damage: an `Image[]` value surviving on a node whose port was later rewired to text is a value with
	 * nowhere to go, and the caller reports it as such.
	 */
	FUpstreamValue ResolveLiteralValue(
		const FUnrealCanvasResultCache& Cache,
		const FString& Literal,
		EUnrealCanvasMediaKind WantedKind)
	{
		FUpstreamValue Out;
		if (Literal.IsEmpty())
		{
			return Out;
		}

		const bool bIsFile = UnrealCanvasFileTypes::KindFromPath(Literal) != EUnrealCanvasMediaKind::Unknown;

		if (WantedKind == EUnrealCanvasMediaKind::Text)
		{
			// A path IS legitimate text on a text pin -- a `filePath` param, a prompt someone pasted a
			// filename into -- so it is not filtered out here. Only the media branch cares about family.
			Out.Text = Literal;
			return Out;
		}

		if (bIsFile)
		{
			const FString Rebased = Cache.IsConfigured() ? Cache.ResolveRecordedPath(Literal) : Literal;
			if (UnrealCanvasFileTypes::KindFromPath(Rebased) == WantedKind)
			{
				Out.Path = Rebased;
			}
		}
		return Out;
	}
}

TArray<FUnrealCanvasResolvedInput> FUnrealCanvasRunRequest::ResolveNodeInputs(
	const FUnrealCanvasBoardDoc& Doc,
	const FString& CanvasId,
	const FString& NodeId,
	const FUnrealCanvasResultCache& Cache,
	const FUnrealCanvasExternalInputs& External)
{
	TArray<FUnrealCanvasResolvedInput> Out;

	const TSharedPtr<FJsonObject> NodeJson = Doc.FindNodeById(NodeId);
	if (!NodeJson.IsValid())
	{
		return Out;
	}

	for (const FRoutedInput& Input : CollectRoutedInputs(Doc, NodeId, NodeJson))
	{
		// The pin's OWN declared type picks the family, never the schema's -- an `Image[]` receptacle
		// resolves as images whether the model it feeds calls them references or start frames.
		const EUnrealCanvasMediaKind WantedKind = KindFromDataType(Input.DataType);

		FUnrealCanvasResolvedInput Resolved;
		Resolved.PinId = Input.Id;
		Resolved.PinName = Input.Name;
		Resolved.DataType = Input.DataType;
		Resolved.bWired = Input.IsWired();
		Resolved.Literals = Input.Literals;

		auto Take = [WantedKind, &Resolved](const FUpstreamValue& Value)
		{
			const FString One = (WantedKind == EUnrealCanvasMediaKind::Text) ? Value.Text : Value.Path;
			if (!One.IsEmpty())
			{
				Resolved.Values.Add(One);
			}
		};

		if (Input.IsWired())
		{
			// One wire, one value. A bundle receptacle fed by a feeder still arrives as one path here --
			// the feeder is the thing that holds the set, and its own pins are what carry the members.
			Take(ResolveEdgeValue(Doc, CanvasId, Cache, External, Input, WantedKind));
		}
		else
		{
			// Everything the pin holds, so a reference list kept on an unwired receptacle routes exactly
			// as one arriving down a wire does and neither caller has to know which shape was used.
			for (const FString& Literal : Input.Literals)
			{
				Take(ResolveLiteralValue(Cache, Literal, WantedKind));
			}
		}

		Out.Add(MoveTemp(Resolved));
	}

	return Out;
}

const FUnrealCanvasExternalInputs& FUnrealCanvasExternalInputs::None()
{
	static const FUnrealCanvasExternalInputs Empty;
	return Empty;
}

void FUnrealCanvasRunRequest::ResolveWireValue(
	const FUnrealCanvasBoardDoc& Doc,
	const FString& CanvasId,
	const FUnrealCanvasResultCache& Cache,
	const FUnrealCanvasExternalInputs& External,
	const FString& SourceNodeId,
	const FString& SourcePinId,
	FName TargetDataType,
	FString& OutPath,
	FString& OutText)
{
	FRoutedInput Input;
	Input.SourceNodeId = SourceNodeId;
	Input.SourcePinId = SourcePinId;
	Input.DataType = TargetDataType;

	const FUpstreamValue Value =
		ResolveEdgeValue(Doc, CanvasId, Cache, External, Input, KindFromDataType(TargetDataType));

	OutPath = Value.Path;
	OutText = Value.Text;
}

TArray<FUnrealCanvasRunOutputPin> FUnrealCanvasRunRequest::MapOutputPins(const TSharedPtr<FJsonObject>& NodeJson)
{
	TArray<FUnrealCanvasRunOutputPin> Mapped;

	const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
	if (!NodeJson.IsValid() || !NodeJson->TryGetArrayField(TEXT("pins"), Pins) || !Pins)
	{
		return Mapped;
	}

	struct FOutputPin { FString Id; FString Name; FString DataType; };
	TArray<FOutputPin> Outputs;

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

		FOutputPin Entry;
		Entry.Id = UnrealCanvasJson::ReadString(*Pin, TEXT("id"));
		Entry.Name = UnrealCanvasJson::ReadString(*Pin, TEXT("name"));
		Entry.DataType = UnrealCanvasJson::ReadString(*Pin, TEXT("dataType"));
		if (!Entry.Name.IsEmpty())
		{
			Outputs.Add(MoveTemp(Entry));
		}
	}

	// Pass 1: the pin's own name. On every service-backed kind the primary output pin is named for
	// its data type, and that name IS the execution's output key.
	TSet<FString> Claimed;
	for (const FOutputPin& Pin : Outputs)
	{
		Mapped.Add(FUnrealCanvasRunOutputPin{ Pin.Name, Pin.Id, Pin.Name });
		Claimed.Add(Pin.Name);
	}

	// Pass 2: a data-type alias for a pin named something else, but only where exactly one pin could
	// claim that type. Two image-typed outputs (`screenshot` and `annotated` on a mesh node) would be
	// a coin flip, and the wrong side of it writes one pin's file onto the other.
	for (const FOutputPin& Pin : Outputs)
	{
		if (Pin.DataType.IsEmpty() || Pin.DataType == Pin.Name || Claimed.Contains(Pin.DataType))
		{
			continue;
		}

		const int32 SameType = Outputs.FilterByPredicate(
			[&Pin](const FOutputPin& Other) { return Other.DataType == Pin.DataType; }).Num();
		if (SameType != 1)
		{
			continue;
		}

		Mapped.Add(FUnrealCanvasRunOutputPin{ Pin.DataType, Pin.Id, Pin.Name });
		Claimed.Add(Pin.DataType);
	}

	return Mapped;
}

TArray<FUnrealCanvasSchemaInput> FUnrealCanvasRunRequest::BuildSchemaInputs(const FUnrealCanvasServiceSchema& Schema)
{
	// A forwarder rather than a move, because the derivation reads a file-local body-template scanner
	// and a data-type-to-media-family helper that are nobody else's business.
	return BuildSchemaInputSlots(Schema);
}

TSharedRef<FJsonObject> FUnrealCanvasRunRequest::BuildWireParams(
	const FUnrealCanvasServiceSchema& Schema,
	const TSharedPtr<FJsonObject>& Overrides,
	const FString& Prompt,
	const TSharedPtr<FJsonObject>& Inputs)
{
	const TArray<FUnrealCanvasParamSpec> Specs = Schema.GetEffectiveParams();
	TSharedRef<FJsonObject> Params = SeedParamsFromSpecs(Specs, Overrides);
	FinalizeWireParams(Schema, Specs, Params, Prompt, [&Schema, &Inputs]() { return FirstInputImageSize(Schema, Inputs); });
	return Params;
}

TSharedRef<FJsonObject> FUnrealCanvasRunRequest::BuildDefaultWireParams(const FUnrealCanvasServiceSchema& Schema)
{
	return BuildWireParams(Schema, nullptr, FString());
}

FString FUnrealCanvasRunRequest::ComputeFingerprint(
	const FString& SchemaId,
	const TSharedPtr<FJsonObject>& Params,
	const TSharedPtr<FJsonObject>& Inputs)
{
	// An absent object hashes as `{}` rather than being skipped, so a request that gains its first
	// input is a different fingerprint from one that never had any -- which is the whole job.
	const auto Canonical = [](const TSharedPtr<FJsonObject>& Object)
	{
		return CanonicalString(Object.IsValid() ? Object.ToSharedRef() : MakeShared<FJsonObject>());
	};

	return HashUtf8(SchemaId + TEXT("\n") + Canonical(Params) + TEXT("\n") + Canonical(Inputs));
}

TArray<FString> FUnrealCanvasRunRequest::FindUnsuppliedTemplateFields(
	const FUnrealCanvasServiceSchema& Schema,
	const TSharedPtr<FJsonObject>& Params,
	const TSharedPtr<FJsonObject>& Inputs)
{
	TArray<FString> Unsupplied;
	if (!Schema.Raw.IsValid())
	{
		return Unsupplied;
	}

	const TSharedPtr<FJsonObject>* Transport = nullptr;
	if (!Schema.Raw->TryGetObjectField(TEXT("transport"), Transport) || !Transport)
	{
		return Unsupplied;
	}

	// Only the sections that become the outbound request. `poll`, `resolveItems` and `outputs` read
	// the RESPONSE scopes, so a params placeholder there is the server's business after the provider
	// has already answered, and reporting one as a missing request field would be wrong.
	static const TCHAR* const RequestSections[] = { TEXT("submit"), TEXT("worker"), TEXT("inputs") };

	TSet<FString> WantedParams;
	TSet<FString> WantedInputs;
	for (const TCHAR* const Section : RequestSections)
	{
		if (const TSharedPtr<FJsonValue> Value = (*Transport)->TryGetField(Section))
		{
			CollectRequiredPlaceholders(Value, WantedParams, WantedInputs);
		}
	}

	// Sorted so a diagnostic string is stable across runs; these come out of TSets.
	TArray<FString> ParamNames = WantedParams.Array();
	TArray<FString> InputNames = WantedInputs.Array();
	ParamNames.Sort();
	InputNames.Sort();

	for (const FString& Name : ParamNames)
	{
		if (!SuppliesField(Params, Name))
		{
			Unsupplied.Add(FString::Printf(TEXT("params.%s"), *Name));
		}
	}
	for (const FString& Name : InputNames)
	{
		if (!SuppliesField(Inputs, Name))
		{
			Unsupplied.Add(FString::Printf(TEXT("inputs.%s"), *Name));
		}
	}

	return Unsupplied;
}

bool FUnrealCanvasRunRequest::Build(
	const FUnrealCanvasBoardDoc& Doc,
	const FString& CanvasId,
	const FString& NodeId,
	const FUnrealCanvasNodeKindManifest& Manifest,
	const FUnrealCanvasServiceRegistry& Registry,
	const FUnrealCanvasResultCache& Cache,
	const FUnrealCanvasExternalInputs& External,
	FUnrealCanvasRunRequest& OutRequest,
	FText& OutError)
{
	OutRequest = FUnrealCanvasRunRequest();
	OutError = FText::GetEmpty();

	const TSharedPtr<FJsonObject> NodeJson = Doc.FindNodeById(NodeId);
	if (!NodeJson.IsValid())
	{
		OutError = FText::Format(LOCTEXT("NoSuchNode", "This canvas has no node with id {0}."), FText::FromString(NodeId));
		return false;
	}

	const FString KindName = UnrealCanvasJson::ReadString(NodeJson, TEXT("kind"));
	const FUnrealCanvasNodeKind* KindDef = Manifest.FindKind(FName(*KindName));
	if (!KindDef)
	{
		OutError = FText::Format(
			LOCTEXT("UnknownKind", "'{0}' is not a node kind this build's manifest knows about."),
			FText::FromString(KindName));
		return false;
	}

	// The gate that keeps this function honest about its scope. A kind with no service category is
	// not dispatched through /api/services at all -- `llm` is the one that matters, and it has
	// neither a category nor a model param key, so there is nothing here to resolve and guessing
	// would produce a request no route accepts.
	if (KindDef->ServiceCategory.IsNone() || KindDef->ModelParamKey.IsEmpty())
	{
		OutError = FText::Format(
			LOCTEXT("NotServiceBacked", "'{0}' nodes are not dispatched through the service registry."),
			FText::FromString(KindDef->Label.IsEmpty() ? KindName : KindDef->Label));
		return false;
	}

	const TSharedPtr<FJsonObject>* NodeParams = nullptr;
	NodeJson->TryGetObjectField(TEXT("params"), NodeParams);

	// The model param key is not uniform across kinds (`modelId` here, `model` there), which is
	// exactly why the manifest carries it rather than this reading a fixed name.
	FString SchemaId = NodeParams ? UnrealCanvasJson::ReadString(*NodeParams, *KindDef->ModelParamKey) : FString();
	if (SchemaId.IsEmpty())
	{
		SchemaId = UnrealCanvasJson::ReadString(KindDef->DefaultParams, *KindDef->ModelParamKey);
	}
	if (SchemaId.IsEmpty())
	{
		OutError = FText::Format(
			LOCTEXT("NoModel", "This node has no model selected (`{0}` is unset and its kind declares no default)."),
			FText::FromString(KindDef->ModelParamKey));
		return false;
	}

	const FUnrealCanvasServiceSchema* Schema = Registry.FindService(SchemaId);
	if (!Schema)
	{
		OutError = FText::Format(
			LOCTEXT("UnknownSchema", "No service schema named '{0}' -- the model may have been retired or renamed."),
			FText::FromString(SchemaId));
		return false;
	}

	OutRequest.CanvasId = CanvasId;
	OutRequest.NodeId = NodeId;
	OutRequest.SchemaId = Schema->Id;

	// ── Params ───────────────────────────────────────────────────────────────
	// Schema defaults, then the node's own value for each DECLARED spec. Undeclared node params are
	// deliberately not forwarded: they are this editor's business (bundle strategies, face layout)
	// or another provider's leftovers, and a body template reads only what it declares anyway.
	const TArray<FUnrealCanvasParamSpec> Specs = Schema->GetEffectiveParams();
	TSharedRef<FJsonObject> Params = SeedParamsFromSpecs(Specs, NodeParams ? *NodeParams : nullptr);
	const TSet<FString> SpecKeys = DeclaredKeysOf(Specs);

	FString Prompt = NodeParams ? UnrealCanvasJson::ReadString(*NodeParams, PromptKey) : FString();

	// ── Inputs ───────────────────────────────────────────────────────────────
	TArray<FUnrealCanvasSchemaInput> Slots = BuildSchemaInputSlots(*Schema);

	// Resolution and routing are separate passes on purpose: what arrives at a pin is a fact about the
	// document, and where it can GO is a fact about the model. The `llm` node reads the first half and
	// has no second half at all.
	for (const FUnrealCanvasResolvedInput& Input : ResolveNodeInputs(Doc, CanvasId, NodeId, Cache, External))
	{
		const EUnrealCanvasMediaKind WantedKind = KindFromDataType(Input.DataType);

		/** Where this pin's next value goes: a slot naming the pin outright, else the first of the same
		 *  media family with room. Asked per value rather than once per pin, so a receptacle carrying
		 *  three references fills three slots instead of overfilling one.
		 *
		 *  Name before family so a named pin cannot lose its slot to an earlier unnamed one, and family
		 *  skipped for untyped slots, which only ever accept an exact name. */
		auto FindTarget = [&Slots, &Input, WantedKind]() -> FUnrealCanvasSchemaInput*
		{
			if (FUnrealCanvasSchemaInput* Named = Slots.FindByPredicate([&Input](const FUnrealCanvasSchemaInput& Slot)
				{ return Slot.HasRoom() && Slot.MatchNames.Contains(Input.PinName); }))
			{
				return Named;
			}
			if (WantedKind == EUnrealCanvasMediaKind::Unknown)
			{
				return nullptr;
			}
			return Slots.FindByPredicate([WantedKind](const FUnrealCanvasSchemaInput& Slot)
				{ return Slot.HasRoom() && KindFromDataType(Slot.DataType) == WantedKind; });
		};

		// A text pin named for a declared param feeds that param rather than an input slot. This is how
		// a Prompt node -- or a prompt typed on the pin -- reaches the body everywhere else: the web
		// reads `inputs[key] ?? params[key]` for every declared spec and for `prompt`, and a node pin's
		// name is that key.
		//
		// A slot that names the pin outright still wins, which is why the claim is tested first: the
		// `worldlabs-world-text` schema declares its prompt as an INPUT and reads `{{inputs.prompt}}`,
		// so letting the param rule take the name would leave the one schema whose only input is a
		// prompt with no prompt.
		const bool bSlotClaimsName = Slots.ContainsByPredicate([&Input](const FUnrealCanvasSchemaInput& Slot)
			{ return Slot.HasRoom() && Slot.MatchNames.Contains(Input.PinName); });

		if (!bSlotClaimsName && WantedKind == EUnrealCanvasMediaKind::Text
			&& (Input.PinName == PromptKey || SpecKeys.Contains(Input.PinName)))
		{
			if (Input.Values.Num() == 0)
			{
				OutRequest.UnmappedPins.Add(FUnrealCanvasRunUnmappedPin{
					Input.PinName, Input.DataType,
					Input.bWired ? TEXT("its upstream node has no text to give")
									: TEXT("the text recorded on it is empty") });
				continue;
			}

			// First value only. A text pin is a scalar in both shapes -- an array on one would be a
			// document nothing writes, and joining would invent a separator the provider never sees.
			if (Input.PinName == PromptKey)
			{
				Prompt = Input.Values[0];
			}
			else
			{
				Params->SetStringField(Input.PinName, Input.Values[0]);
			}
			continue;
		}

		/** Reported, never dropped. A mesh node carries the pins its KIND declares, which is a superset of
		 *  what any one model takes -- and a value with nowhere to go is the failure this whole class of
		 *  bug is made of, because the generation still succeeds without it.
		 *
		 *  Three wordings because they are three different things to the user: an unrecognised data type
		 *  names the type, since no media family describes it; "declares no image input" is a wiring
		 *  mistake; "has no image input left" is a count to reduce. */
		auto ReportNoSlot = [&Slots, &Schema, &Input, WantedKind, &OutRequest]()
		{
			FString Reason;
			if (WantedKind == EUnrealCanvasMediaKind::Unknown)
			{
				Reason = FString::Printf(TEXT("'%s' declares no input of type '%s'"),
					*Schema->GetDisplayLabel(), *Input.DataType.ToString());
			}
			else if (Slots.ContainsByPredicate([WantedKind](const FUnrealCanvasSchemaInput& Slot)
				{ return KindFromDataType(Slot.DataType) == WantedKind; }))
			{
				Reason = FString::Printf(TEXT("'%s' has no %s input left to put it in"),
					*Schema->GetDisplayLabel(), *UnrealCanvasFileTypes::ToString(WantedKind));
			}
			else
			{
				Reason = FString::Printf(TEXT("'%s' declares no %s input for it"),
					*Schema->GetDisplayLabel(), *UnrealCanvasFileTypes::ToString(WantedKind));
			}

			OutRequest.UnmappedPins.Add(FUnrealCanvasRunUnmappedPin{ Input.PinName, Input.DataType, Reason });
		};

		// Routing before resolution, deliberately. A pin the model cannot take at all is a report, not a
		// failure, and asking its upstream for a value first would turn "this model takes no video" into
		// "the video node has not run" -- a different problem, and a worse message, for a pin whose value
		// was never going to be sent either way.
		if (!FindTarget())
		{
			ReportNoSlot();
			continue;
		}

		if (Input.Values.Num() == 0)
		{
			// Hard failure, not an omission: dispatching without a reference image the document says is
			// there generates something plausible from the prompt alone, which is indistinguishable from
			// success until the user looks closely. True of a wire whose upstream has not run, and just
			// as true of a recorded path whose file has moved or whose port was later rewired.
			OutError = Input.bWired
				? FText::Format(
					LOCTEXT("UnresolvedInput", "The node wired to '{0}' has no {1} result yet -- run it first."),
					FText::FromString(Input.PinName),
					FText::FromString(UnrealCanvasFileTypes::ToString(WantedKind)))
				: FText::Format(
					LOCTEXT("UnresolvedPinValue", "'{0}' holds a value that is not {1} this build can find: {2}"),
					FText::FromString(Input.PinName),
					FText::FromString(UnrealCanvasFileTypes::ToString(WantedKind)),
					FText::FromString(FString::Join(Input.Literals, TEXT(", "))));
			return false;
		}

		for (const FString& Value : Input.Values)
		{
			FUnrealCanvasSchemaInput* Target = FindTarget();
			if (!Target)
			{
				// Once per pin, not once per value: a five-reference receptacle feeding a model that takes
				// two has one thing wrong with it, and saying it three times reads as three problems.
				ReportNoSlot();
				break;
			}

			Target->Values.Add(Value);
		}
	}

	TSharedRef<FJsonObject> Inputs = MakeShared<FJsonObject>();
	for (const FUnrealCanvasSchemaInput& Slot : Slots)
	{
		if (Slot.Values.Num() == 0)
		{
			continue;
		}

		if (Slot.bArray)
		{
			TArray<TSharedPtr<FJsonValue>> Array;
			Array.Reserve(Slot.Values.Num());
			for (const FString& Path : Slot.Values)
			{
				Array.Add(MakeShared<FJsonValueString>(Path));
			}
			Inputs->SetArrayField(Slot.WireKey, Array);
		}
		else
		{
			Inputs->SetStringField(Slot.WireKey, Slot.Values[0]);
		}
	}

	FinalizeWireParams(*Schema, Specs, Params, Prompt, [Schema, &Inputs]() { return FirstInputImageSize(*Schema, Inputs); });

	OutRequest.Params = Params;
	OutRequest.Inputs = Inputs;
	OutRequest.OutputPins = MapOutputPins(NodeJson);
	OutRequest.UnsuppliedTemplateFields = FindUnsuppliedTemplateFields(*Schema, Params, Inputs);

	// Fingerprint over the same three things the web hashes -- through the shared static, so the
	// Canvas builder cannot drift into a second digest of the same request.
	OutRequest.Fingerprint = ComputeFingerprint(Schema->Id, Params, Inputs);

	return true;
}

TSharedRef<FJsonObject> FUnrealCanvasRunRequest::ToExecuteJson(const FString& ExecutionId) const
{
	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("schema_id"), SchemaId);
	Body->SetStringField(TEXT("execution_id"), ExecutionId);
	Body->SetStringField(TEXT("canvas_id"), CanvasId);
	Body->SetStringField(TEXT("node_id"), NodeId);
	Body->SetObjectField(TEXT("params"), Params.IsValid() ? Params : MakeShared<FJsonObject>());
	Body->SetObjectField(TEXT("inputs"), Inputs.IsValid() ? Inputs : MakeShared<FJsonObject>());
	Body->SetStringField(TEXT("fingerprint"), Fingerprint);
	return Body;
}

FString FUnrealCanvasRunRequest::ToCompactString(const TSharedRef<FJsonObject>& Object)
{
	return CanonicalString(Object);
}

FText UnrealCanvasRunRequestText::DescribeUnmappedPins(const TArray<FUnrealCanvasRunUnmappedPin>& Pins)
{
	if (Pins.Num() == 0)
	{
		return FText::GetEmpty();
	}

	TArray<FString> Names;
	for (const FUnrealCanvasRunUnmappedPin& Pin : Pins)
	{
		Names.Add(FString::Printf(TEXT("%s (%s)"), *Pin.PinName, *Pin.Reason));
	}

	return FText::Format(
		LOCTEXT("UnmappedPinsFmt", "This model has nowhere to put {0}|plural(one=an input,other=inputs) that {0}|plural(one=is,other=are) connected: {1}"),
		Pins.Num(),
		FText::FromString(FString::Join(Names, TEXT(", "))));
}

#undef LOCTEXT_NAMESPACE
