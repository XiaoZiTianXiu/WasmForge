// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeKindManifest.h"

#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasJsonRead.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

using namespace UnrealCanvasJson;

#define LOCTEXT_NAMESPACE "UnrealCanvasNodeKindManifest"

namespace UnrealCanvasKindTraits
{
	// Spelled exactly as PUBLISHED_TRAITS spells them in `src/lib/nodes/nodeKindManifest.ts`. The
	// gen test there asserts every name in that list still lands on some kind, so a rename fails on
	// the web side rather than turning into a silently-false HasTrait here.
	const FName HasChildCanvas(TEXT("hasChildCanvas"));
	const FName IsCanvasPort(TEXT("isCanvasPort"));
	const FName IsConstant(TEXT("isConstant"));
	const FName NoExecution(TEXT("noExecution"));
	const FName StaticValueSource(TEXT("staticValueSource"));
}

namespace UnrealCanvasPinTypes
{
	const FName Any(TEXT("any"));
	const FName ObjectRef(TEXT("objectRef"));
}

namespace
{
	/**
	 * The wiring rules this build implements. The manifest NAMES its rules rather than encoding
	 * them, so a change on the TypeScript side lands here as a load error instead of two clients
	 * quietly disagreeing about what may connect to what.
	 *
	 * TWO accepted names for the bundle rule, and the reason is a caught defect rather than
	 * indecision. `bothBundlesAndExactElementType` is a MISNOMER: the web's actual runtime rule
	 * (`bundleOutputConnectsToPort`, `wireShape.ts`) is
	 * `src === "any" || tgt === "any" || src === tgt` -- the `any` wildcard DOES apply to bundle
	 * element types, and it has to, because a freshly minted Bundle node's output is `any` and an
	 * Append Bundles member pin is `any` until its type locks. Implementing the name literally, as
	 * this did, refused the one gesture the whole bundle model is built on.
	 *
	 * So the name is wrong on the web side and gets renamed there. Accepting both spellings here is
	 * what makes that rename a non-breaking change: an editor built before it still loads the
	 * renamed manifest, instead of every deployed Slate build refusing to open a canvas the day the
	 * web PR lands. The old name is honoured, not implemented -- both map to the same behaviour.
	 */
	const TCHAR* const ExpectedBundleRules[] = {
		TEXT("bothBundlesAndElementTypeOrAny"),
		TEXT("bothBundlesAndExactElementType"),
	};
	const TCHAR* const ExpectedObjectRefRule = TEXT("sourceChainMustContainTargetLeaf");

	bool IsKnownBundleRule(const FString& Rule)
	{
		for (const TCHAR* const Known : ExpectedBundleRules)
		{
			if (Rule == Known)
			{
				return true;
			}
		}
		return false;
	}

	/** Web colours are sRGB hex. FLinearColor's FColor constructor does the sRGB -> linear
	 *  conversion Slate expects, so a colour drawn here matches the same colour in the web UI. */
	FLinearColor ParseHexColor(const FString& Hex, const FLinearColor& Fallback)
	{
		if (Hex.IsEmpty())
		{
			return Fallback;
		}
		return FLinearColor(FColor::FromHex(Hex));
	}

	/** Read one `source -> [targets]` matrix out of the compatibility block. */
	bool ReadMatrix(
		const TSharedPtr<FJsonObject>& Compatibility,
		const TCHAR* Field,
		TMap<FName, TSet<FName>>& OutMatrix,
		FText& OutError)
	{
		const TSharedPtr<FJsonObject>* Matrix = nullptr;
		if (!Compatibility->TryGetObjectField(Field, Matrix) || !Matrix)
		{
			OutError = FText::Format(
				LOCTEXT("MissingMatrix", "Manifest compatibility block has no '{0}' matrix."),
				FText::FromString(Field));
			return false;
		}

		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Entry : (*Matrix)->Values)
		{
			const TArray<TSharedPtr<FJsonValue>>* Targets = nullptr;
			if (!Entry.Value->TryGetArray(Targets) || !Targets)
			{
				continue;
			}

			TSet<FName>& Accepted = OutMatrix.Add(FName(*Entry.Key));
			for (const TSharedPtr<FJsonValue>& Target : *Targets)
			{
				FString TargetName;
				if (Target->TryGetString(TargetName))
				{
					Accepted.Add(FName(*TargetName));
				}
			}
		}

		return true;
	}

	FUnrealCanvasManifestPin ParsePin(const TSharedPtr<FJsonObject>& PinObj)
	{
		FUnrealCanvasManifestPin Pin;
		Pin.Name = ReadString(PinObj, TEXT("name"));
		// Absent for most pins, and absent MEANS something -- see FUnrealCanvasManifestPin::Id.
		Pin.Id = ReadString(PinObj, TEXT("id"));
		Pin.Label = ReadString(PinObj, TEXT("label"));
		Pin.DataType = FName(*ReadString(PinObj, TEXT("dataType")));
		// One direction field, two states: the manifest spells it out, we store the less common one.
		Pin.bOutput = ReadString(PinObj, TEXT("direction")) == TEXT("output");
		Pin.bPromoted = ReadFlag(PinObj, TEXT("promoted"));
		Pin.bHidden = ReadFlag(PinObj, TEXT("hidden"));
		Pin.bBundle = ReadFlag(PinObj, TEXT("bundle"));
		Pin.bStructural = ReadFlag(PinObj, TEXT("structural"));
		Pin.bSystemManaged = ReadFlag(PinObj, TEXT("systemManaged"));
		Pin.bPrimary = ReadFlag(PinObj, TEXT("primary"));

		const TArray<TSharedPtr<FJsonValue>>* Chain = nullptr;
		if (PinObj->TryGetArrayField(TEXT("refClassChain"), Chain) && Chain)
		{
			for (const TSharedPtr<FJsonValue>& Class : *Chain)
			{
				FString ClassPath;
				if (Class->TryGetString(ClassPath))
				{
					Pin.RefClassChain.Add(ClassPath);
				}
			}
		}

		if (const TSharedPtr<FJsonValue>* Value = PinObj->Values.Find(TEXT("value")))
		{
			Pin.DefaultValue = *Value;
		}

		return Pin;
	}
}

bool FUnrealCanvasNodeKindManifest::ParseFromJson(const FString& Json, FText& OutError)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FText::Format(
			LOCTEXT("ParseFailed", "Node-kind manifest is not valid JSON: {0}"),
			FText::FromString(Reader->GetErrorMessage()));
		return false;
	}

	int32 Version = 0;
	if (!Root->TryGetNumberField(TEXT("schemaVersion"), Version) || Version != SupportedSchemaVersion)
	{
		// Refuse rather than guess. Half-understanding a manifest produces an editor that silently
		// mis-renders or mis-wires nodes, which is far more expensive to diagnose than a hard stop
		// naming both halves of the pin.
		OutError = FText::Format(
			LOCTEXT("SchemaMismatch",
				"Node-kind manifest is schema version {0}; this build understands {1}. Update "
				"FUnrealCanvasNodeKindManifest::SupportedSchemaVersion and NODE_KIND_MANIFEST_SCHEMA_VERSION "
				"together."),
			FText::AsNumber(Version),
			FText::AsNumber(SupportedSchemaVersion));
		return false;
	}

	// Nothing is written into `this` until every field has parsed, so a failed load leaves the
	// previously-good manifest intact rather than half-replacing it.
	TArray<FName> ParsedCategories;
	TArray<FUnrealCanvasPinDataType> ParsedDataTypes;
	TArray<FUnrealCanvasNodeKind> ParsedKinds;
	TMap<FName, TSet<FName>> ParsedWiring;
	TMap<FName, TSet<FName>> ParsedSuggestion;

	const TArray<TSharedPtr<FJsonValue>>* CategoryValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("categories"), CategoryValues) || !CategoryValues)
	{
		OutError = LOCTEXT("MissingCategories", "Node-kind manifest has no 'categories' array.");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Category : *CategoryValues)
	{
		FString CategoryName;
		if (Category->TryGetString(CategoryName))
		{
			ParsedCategories.Add(FName(*CategoryName));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* DataTypeValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("dataTypes"), DataTypeValues) || !DataTypeValues)
	{
		OutError = LOCTEXT("MissingDataTypes", "Node-kind manifest has no 'dataTypes' array.");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *DataTypeValues)
	{
		const TSharedPtr<FJsonObject>* TypeObj = nullptr;
		if (!Value->TryGetObject(TypeObj) || !TypeObj)
		{
			continue;
		}
		FUnrealCanvasPinDataType DataType;
		DataType.Name = FName(*ReadString(*TypeObj, TEXT("name")));
		DataType.Color = ParseHexColor(ReadString(*TypeObj, TEXT("color")), FLinearColor::White);
		ParsedDataTypes.Add(DataType);
	}

	const TSharedPtr<FJsonObject>* Compatibility = nullptr;
	if (!Root->TryGetObjectField(TEXT("compatibility"), Compatibility) || !Compatibility)
	{
		OutError = LOCTEXT("MissingCompatibility", "Node-kind manifest has no 'compatibility' block.");
		return false;
	}
	if (!ReadMatrix(*Compatibility, TEXT("wiring"), ParsedWiring, OutError) ||
		!ReadMatrix(*Compatibility, TEXT("suggestion"), ParsedSuggestion, OutError))
	{
		return false;
	}

	const FString BundleRule = ReadString(*Compatibility, TEXT("bundleRule"));
	const FString ObjectRefRule = ReadString(*Compatibility, TEXT("objectRefCovariance"));
	if (!IsKnownBundleRule(BundleRule) || ObjectRefRule != ExpectedObjectRefRule)
	{
		OutError = FText::Format(
			LOCTEXT("UnknownRules",
				"Node-kind manifest names wiring rules this build does not implement "
				"(bundle '{0}', objectRef '{1}'). Implement them in FUnrealCanvasNodeKindManifest before loading."),
			FText::FromString(BundleRule),
			FText::FromString(ObjectRefRule));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* KindValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("kinds"), KindValues) || !KindValues)
	{
		OutError = LOCTEXT("MissingKinds", "Node-kind manifest has no 'kinds' array.");
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *KindValues)
	{
		const TSharedPtr<FJsonObject>* KindObj = nullptr;
		if (!Value->TryGetObject(KindObj) || !KindObj)
		{
			continue;
		}

		FUnrealCanvasNodeKind Kind;
		Kind.Kind = FName(*ReadString(*KindObj, TEXT("kind")));
		Kind.Label = ReadString(*KindObj, TEXT("label"));
		Kind.Category = FName(*ReadString(*KindObj, TEXT("category")));
		Kind.Color = ParseHexColor(ReadString(*KindObj, TEXT("color")), FLinearColor::White);

		const FString HeaderColor = ReadString(*KindObj, TEXT("headerColor"));
		if (!HeaderColor.IsEmpty())
		{
			Kind.HeaderColor = ParseHexColor(HeaderColor, FLinearColor::Black);
			Kind.bHasHeaderColor = true;
		}

		Kind.bHidden = ReadFlag(*KindObj, TEXT("hidden"));
		Kind.bHiddenSettingGated = ReadFlag(*KindObj, TEXT("hiddenSettingGated"));
		Kind.ManualCreationOnly = ReadString(*KindObj, TEXT("manualCreationOnly"));

		// Absent for the ~70 kinds with no model picker, which is not an error.
		const FString ServiceCategory = ReadString(*KindObj, TEXT("serviceCategory"));
		if (!ServiceCategory.IsEmpty())
		{
			Kind.ServiceCategory = FName(*ServiceCategory);
		}
		Kind.ModelParamKey = ReadString(*KindObj, TEXT("modelParamKey"));

		Kind.DefaultName = ReadString(*KindObj, TEXT("name"));
		Kind.bCompact = ReadFlag(*KindObj, TEXT("compact"));
		Kind.FactoryError = ReadString(*KindObj, TEXT("factoryError"));

		double Number = 0.0;
		if ((*KindObj)->TryGetNumberField(TEXT("width"), Number))
		{
			Kind.DefaultWidth = static_cast<float>(Number);
		}
		if ((*KindObj)->TryGetNumberField(TEXT("height"), Number))
		{
			Kind.DefaultHeight = static_cast<float>(Number);
		}

		const TArray<TSharedPtr<FJsonValue>>* PinValues = nullptr;
		if ((*KindObj)->TryGetArrayField(TEXT("pins"), PinValues) && PinValues)
		{
			for (const TSharedPtr<FJsonValue>& PinValue : *PinValues)
			{
				const TSharedPtr<FJsonObject>* PinObj = nullptr;
				if (PinValue->TryGetObject(PinObj) && PinObj)
				{
					Kind.Pins.Add(ParsePin(*PinObj));
				}
			}
		}

		// Kept as raw JSON, not flattened into typed fields: these are the exact defaults the web
		// factory writes, and a node created here must produce a document the web UI reads back
		// unchanged. Interpreting them would be the first step towards diverging from it.
		const TSharedPtr<FJsonObject>* ParamsObj = nullptr;
		if ((*KindObj)->TryGetObjectField(TEXT("params"), ParamsObj) && ParamsObj)
		{
			Kind.DefaultParams = *ParamsObj;
		}

		const TArray<TSharedPtr<FJsonValue>>* TraitValues = nullptr;
		if ((*KindObj)->TryGetArrayField(TEXT("traits"), TraitValues) && TraitValues)
		{
			for (const TSharedPtr<FJsonValue>& TraitValue : *TraitValues)
			{
				FString TraitName;
				if (TraitValue->TryGetString(TraitName) && !TraitName.IsEmpty())
				{
					// Every name is kept, including ones this build has no use for. Filtering here would
					// make "the editor ignores this trait" indistinguishable from "the manifest stopped
					// publishing it", and the second is a contract break worth being able to see.
					Kind.Traits.Add(FName(*TraitName));
				}
			}
		}

		// Published only on kinds that own a child canvas, so an empty string here is the normal case
		// for ~70 kinds rather than a missing field. Read verbatim, like the traits above: the web's
		// gen test asserts it appears on every container kind and on nothing else, so second-guessing
		// it here would only hide a contract break behind a C++ opinion.
		const FString ChildSurface = ReadString(*KindObj, TEXT("childSurface"));
		if (!ChildSurface.IsEmpty())
		{
			Kind.ChildSurface = FName(*ChildSurface);
		}

		const TSharedPtr<FJsonObject>* GeneratedObj = nullptr;
		if ((*KindObj)->TryGetObjectField(TEXT("generatedParams"), GeneratedObj) && GeneratedObj)
		{
			Kind.GeneratedParams = *GeneratedObj;
		}

		ParsedKinds.Add(MoveTemp(Kind));
	}

	if (ParsedKinds.Num() == 0)
	{
		OutError = LOCTEXT("EmptyKinds", "Node-kind manifest describes no node kinds.");
		return false;
	}

	// Optional, and NOT an error when missing: several servers run on a given machine and the
	// one this editor is pointed at may predate the block. A manifest without it leaves bValid false,
	// and the graph view then keeps the Engine's own backdrop rather than inventing Unreal Canvas's colours
	// locally. Everything below is read leniently for the same reason -- a surfaces block this build
	// cannot fully use must degrade to "don't paint", never to "refuse the whole manifest", because
	// kinds and wiring are what the editor actually cannot work without.
	FUnrealCanvasSurfaces ParsedSurfaces;
	const TSharedPtr<FJsonObject>* SurfacesObj = nullptr;
	if (Root->TryGetObjectField(TEXT("surfaces"), SurfacesObj) && SurfacesObj)
	{
		const TSharedPtr<FJsonObject>* BackgroundsObj = nullptr;
		if ((*SurfacesObj)->TryGetObjectField(TEXT("backgrounds"), BackgroundsObj) && BackgroundsObj)
		{
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Entry : (*BackgroundsObj)->Values)
			{
				const TSharedPtr<FJsonObject>* StyleObj = nullptr;
				if (!Entry.Value->TryGetObject(StyleObj) || !StyleObj)
				{
					continue;
				}
				FUnrealCanvasSurfaceStyle Style;
				Style.Background = ParseHexColor(ReadString(*StyleObj, TEXT("background")), FLinearColor::Black);
				// Falls back to the fill rather than to a colour of its own: an invisible grid is a
				// far smaller lie than a grid drawn in a colour nobody chose.
				Style.DotColor = ParseHexColor(ReadString(*StyleObj, TEXT("dotColor")), Style.Background);
				ParsedSurfaces.Backgrounds.Add(FName(*Entry.Key), Style);
			}
		}

		const TSharedPtr<FJsonObject>* DotGridObj = nullptr;
		if ((*SurfacesObj)->TryGetObjectField(TEXT("dotGrid"), DotGridObj) && DotGridObj)
		{
			double Number = 0.0;
			if ((*DotGridObj)->TryGetNumberField(TEXT("gap"), Number))
			{
				ParsedSurfaces.DotGap = static_cast<float>(Number);
			}
			if ((*DotGridObj)->TryGetNumberField(TEXT("dotRadius"), Number))
			{
				ParsedSurfaces.DotRadius = static_cast<float>(Number);
			}
		}

		ParsedSurfaces.Unowned = FName(*ReadString(*SurfacesObj, TEXT("unowned")));
		ParsedSurfaces.FallbackChild = FName(*ReadString(*SurfacesObj, TEXT("fallbackChild")));

		// Both defaults must name a surface that actually has colours, or the two cases a client can
		// reach without consulting any kind -- a root tab, and a container kind it does not know --
		// would paint black.
		ParsedSurfaces.bValid =
			ParsedSurfaces.DotGap > 0.f &&
			ParsedSurfaces.Backgrounds.Contains(ParsedSurfaces.Unowned) &&
			ParsedSurfaces.Backgrounds.Contains(ParsedSurfaces.FallbackChild);

		if (!ParsedSurfaces.bValid)
		{
			UE_LOGF(LogUnrealCanvasClient, Warning,
				"[UnrealCanvasClient] Node-kind manifest carries a 'surfaces' block this build cannot use "
				"(%d backgrounds, unowned='%ls', fallbackChild='%ls', gap=%.1f). Keeping the default "
				"graph backdrop.",
				ParsedSurfaces.Backgrounds.Num(),
				*ParsedSurfaces.Unowned.ToString(),
				*ParsedSurfaces.FallbackChild.ToString(),
				ParsedSurfaces.DotGap);
			ParsedSurfaces = FUnrealCanvasSurfaces();
		}
	}

	// Duplication policy. An unrecognised verb is DROPPED rather than guessed at: an unknown entry
	// means the other side grew a fourth answer, and the three this build knows are not a superset of
	// it. Leaving the path out makes the field fall through to "copy" -- the same thing that happens
	// to a facet this build has never heard of, and the only failure mode that is merely stale rather
	// than actively wrong.
	TMap<FString, EUnrealCanvasDuplicationVerb> ParsedDuplication;
	const TSharedPtr<FJsonObject>* DuplicationObj = nullptr;
	if (Root->TryGetObjectField(TEXT("duplicationPolicy"), DuplicationObj) && DuplicationObj)
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*DuplicationObj)->Values)
		{
			const FString Verb = Pair.Value.IsValid() ? Pair.Value->AsString() : FString();
			if (Verb == TEXT("copy"))
			{
				ParsedDuplication.Add(*Pair.Key, EUnrealCanvasDuplicationVerb::Copy);
			}
			else if (Verb == TEXT("clear"))
			{
				ParsedDuplication.Add(*Pair.Key, EUnrealCanvasDuplicationVerb::Clear);
			}
			else if (Verb == TEXT("regenerate"))
			{
				ParsedDuplication.Add(*Pair.Key, EUnrealCanvasDuplicationVerb::Regenerate);
			}
			else
			{
				UE_LOGF(LogUnrealCanvasClient, Warning,
					"[UnrealCanvasClient] Duplication policy names a verb this build does not implement "
					"('%ls' for '%ls'). That field will be copied on duplicate.",
					*Verb, *Pair.Key);
			}
		}
	}

	SchemaVersion = Version;
	Categories = MoveTemp(ParsedCategories);
	DataTypes = MoveTemp(ParsedDataTypes);
	Kinds = MoveTemp(ParsedKinds);
	WiringMatrix = MoveTemp(ParsedWiring);
	SuggestionMatrix = MoveTemp(ParsedSuggestion);
	Surfaces = MoveTemp(ParsedSurfaces);
	DuplicationPolicy = MoveTemp(ParsedDuplication);

	KindIndex.Reset();
	for (int32 Index = 0; Index < Kinds.Num(); ++Index)
	{
		KindIndex.Add(Kinds[Index].Kind, Index);
	}

	PinColors.Reset();
	for (const FUnrealCanvasPinDataType& DataType : DataTypes)
	{
		PinColors.Add(DataType.Name, DataType.Color);
	}

	UE_LOGF(LogUnrealCanvasClient, Log,
		"[UnrealCanvasClient] Node-kind manifest v%d: %d kinds, %d categories, %d data types, %d surfaces, "
		"%d duplication rules.",
		SchemaVersion, Kinds.Num(), Categories.Num(), DataTypes.Num(), Surfaces.Backgrounds.Num(),
		DuplicationPolicy.Num());
	return true;
}

FName FUnrealCanvasNodeKindManifest::ResolveChildSurface(FName ContainerKind) const
{
	if (const FUnrealCanvasNodeKind* Kind = FindKind(ContainerKind))
	{
		if (!Kind->ChildSurface.IsNone())
		{
			return Kind->ChildSurface;
		}
	}
	return Surfaces.FallbackChild;
}

const FUnrealCanvasNodeKind* FUnrealCanvasNodeKindManifest::FindKind(FName Kind) const
{
	const int32* Index = KindIndex.Find(Kind);
	return Index ? &Kinds[*Index] : nullptr;
}

TArray<const FUnrealCanvasNodeKind*> FUnrealCanvasNodeKindManifest::GetKindsInCategory(FName Category) const
{
	TArray<const FUnrealCanvasNodeKind*> Result;
	for (const FUnrealCanvasNodeKind& Kind : Kinds)
	{
		if (Kind.Category == Category)
		{
			Result.Add(&Kind);
		}
	}
	return Result;
}

FLinearColor FUnrealCanvasNodeKindManifest::GetPinColor(FName DataType) const
{
	const FLinearColor* Color = PinColors.Find(DataType);
	return Color ? *Color : FLinearColor::White;
}

bool FUnrealCanvasNodeKindManifest::CanConnect(
	FName SourceType,
	FName TargetType,
	bool bSourceBundle,
	bool bTargetBundle,
	bool bSuggestionSurface) const
{
	if (bSourceBundle || bTargetBundle)
	{
		// Arity is absolute -- a bundle never connects to a scalar directly. (The gesture a user makes
		// that LOOKS like it does is the Bundle splice, which inserts a feeder node and produces two
		// same-arity wires; see UnrealCanvasBundlePorts::PlanScalarDrop. It is not an exception to this rule.)
		if (bSourceBundle != bTargetBundle)
		{
			return false;
		}
		// Element type, with the `any` wildcard -- an UNRESOLVED side attaches to anything. A freshly
		// minted Bundle node's output is `any` and an Append Bundles member pin is `any` until its type
		// locks, so without this the two nodes that exist to build bundles could not be wired into one.
		// See ExpectedBundleRules on why the manifest's name for this says "exact".
		return SourceType == UnrealCanvasPinTypes::Any || TargetType == UnrealCanvasPinTypes::Any || SourceType == TargetType;
	}

	const TMap<FName, TSet<FName>>& Matrix = bSuggestionSurface ? SuggestionMatrix : WiringMatrix;
	const TSet<FName>* Accepted = Matrix.Find(SourceType);
	return Accepted && Accepted->Contains(TargetType);
}

bool FUnrealCanvasNodeKindManifest::CanConnectObjectRef(const TArray<FString>& SourceChain, const TArray<FString>& TargetChain)
{
	// Permissive when either side's ancestry is unknown: callers that only know data types (palette
	// summaries) must stay valid, and that is the web UI's rule too.
	if (SourceChain.Num() == 0 || TargetChain.Num() == 0)
	{
		return true;
	}
	// Covariance: the source IS-A target, i.e. the target's leaf class appears in the source's chain.
	return SourceChain.Contains(TargetChain[0]);
}

#undef LOCTEXT_NAMESPACE
