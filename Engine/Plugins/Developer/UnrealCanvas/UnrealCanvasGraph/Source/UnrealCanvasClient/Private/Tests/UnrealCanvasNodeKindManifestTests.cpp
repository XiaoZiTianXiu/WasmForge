// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeKindManifest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/UnrealCanvasTestManifest.h"

/**
 * The manifest is generated on the other side of a language AND version-control boundary, so the
 * parser is exercised against a hand-written fixture that stands in for the real artifact. The
 * fixture is deliberately small but structurally complete: every branch the parser has (optional
 * flags, header colour, generated params, both matrices, the named rules) appears at least once.
 */
namespace
{
	const FString FixtureManifest = UnrealCanvasTest::AtCurrentSchemaVersion(TEXT(R"JSON(
{
  "schemaVersion": 2,
  "generator": "test fixture",
  "categories": ["Input", "Generate"],
  "dataTypes": [
    { "name": "image", "color": "#4B94E8" },
    { "name": "text",  "color": "#EE6AB9" },
    { "name": "any",   "color": "#C0C0C0" }
  ],
  "compatibility": {
    "wiring":     { "image": ["image", "any"], "text": ["text", "any"], "any": ["image", "text", "any"] },
    "suggestion": { "image": ["image", "any"], "text": ["text", "any"], "any": ["image", "text", "any"] },
    "bundleRule": "bothBundlesAndExactElementType",
    "objectRefCovariance": "sourceChainMustContainTargetLeaf"
  },
  "kinds": [
    {
      "kind": "textInput",
      "label": "Text Input",
      "color": "#fde68a",
      "category": "Input",
      "name": "Text Input",
      "width": 240,
      "pins": [
        { "name": "text", "dataType": "text", "direction": "output", "promoted": true }
      ],
      "params": { "text": "" }
    },
    {
      "kind": "imageGenerator",
      "label": "Image Generator",
      "color": "#7cb9e8",
      "category": "Generate",
      "headerColor": "#0d2016",
      "name": "Image Generator",
      "width": 240,
      "height": 288,
      "pins": [
        { "name": "prompt", "dataType": "text", "direction": "input", "promoted": true },
        { "name": "image", "dataType": "image", "direction": "output", "promoted": true },
        { "name": "Image[]", "dataType": "image", "direction": "input", "promoted": true, "bundle": true }
      ],
      "params": { "modelId": "gemini-3-1-flash-image", "numOutputs": 1 }
    },
    {
      "kind": "subgraph",
      "label": "Graph",
      "color": "#a0a0a0",
      "category": "Generate",
      "name": "Graph",
      "pins": [],
      "params": { "exposedNodes": [] },
      "traits": ["hasChildCanvas"],
      "generatedParams": { "subgraphId": "$1", "subgraphVersions": ["$1"] }
    }
  ],
  "duplicationPolicy": {
    "identity.createdAt": "regenerate",
    "facets.tags": "copy",
    "facets.rating": "clear",
    "facets.somethingFromTheFuture": "escalate"
  }
}
)JSON"));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeKindManifestParseTest, "UnrealCanvas.NodeKindManifest.Parse", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeKindManifestParseTest::RunTest(const FString& Parameters)
{
	FUnrealCanvasNodeKindManifest Manifest;
	FText Error;
	TestTrue(TEXT("fixture parses"), Manifest.ParseFromJson(FixtureManifest, Error));
	TestTrue(TEXT("manifest is valid"), Manifest.IsValid());
	TestEqual(TEXT("category count"), Manifest.GetCategories().Num(), 2);
	TestEqual(TEXT("categories keep manifest order"), Manifest.GetCategories()[0], FName("Input"));
	TestEqual(TEXT("kind count"), Manifest.GetKinds().Num(), 3);

	const FUnrealCanvasNodeKind* Generator = Manifest.FindKind(FName("imageGenerator"));
	if (!Generator)
	{
		AddError(TEXT("imageGenerator missing from parsed manifest"));
		return false;
	}
	TestEqual(TEXT("label"), Generator->Label, FString(TEXT("Image Generator")));
	TestEqual(TEXT("category"), Generator->Category, FName("Generate"));
	TestTrue(TEXT("header colour present"), Generator->bHasHeaderColor);
	TestEqual(TEXT("default width"), Generator->DefaultWidth, 240.f);
	TestEqual(TEXT("default height"), Generator->DefaultHeight, 288.f);
	TestEqual(TEXT("pin count"), Generator->Pins.Num(), 3);

	// Direction is stored as one flag, so both states need pinning -- an inverted test here would
	// wire every graph backwards.
	TestFalse(TEXT("prompt is an input"), Generator->Pins[0].bOutput);
	TestTrue(TEXT("image is an output"), Generator->Pins[1].bOutput);
	TestTrue(TEXT("Image[] is a bundle"), Generator->Pins[2].bBundle);
	TestEqual(TEXT("bundle pin keeps the ELEMENT type"), Generator->Pins[2].DataType, FName("image"));

	// Params are carried verbatim: this is what lets a node created here read back unchanged in the
	// web UI, so it is asserted rather than assumed.
	if (TestTrue(TEXT("default params present"), Generator->DefaultParams.IsValid()))
	{
		TestEqual(TEXT("modelId default"),
			Generator->DefaultParams->GetStringField(TEXT("modelId")),
			FString(TEXT("gemini-3-1-flash-image")));
	}

	const FUnrealCanvasNodeKind* Subgraph = Manifest.FindKind(FName("subgraph"));
	if (Subgraph)
	{
		TestTrue(TEXT("generated params parsed"), Subgraph->GeneratedParams.IsValid());
		if (Subgraph->GeneratedParams.IsValid())
		{
			TestEqual(TEXT("generated param count"), Subgraph->GeneratedParams->Values.Num(), 2);
			// The template, not just the key: what a minting client needs from `subgraphVersions` is
			// that it is an ARRAY holding the SAME marker as `subgraphId`, so one substituted guid
			// lands in both. A key list carried neither fact.
			TestEqual(TEXT("child canvas id is a marker, not a default"),
				Subgraph->GeneratedParams->GetStringField(TEXT("subgraphId")), FString(TEXT("$1")));
			const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
			if (Subgraph->GeneratedParams->TryGetArrayField(TEXT("subgraphVersions"), Versions) && Versions)
			{
				TestEqual(TEXT("version list holds one entry"), Versions->Num(), 1);
				TestEqual(TEXT("and it is the SAME marker, so both resolve to one canvas"),
					(*Versions)[0]->AsString(), FString(TEXT("$1")));
			}
			else
			{
				AddError(TEXT("subgraphVersions is not an array in the parsed template"));
			}
		}
		TestFalse(TEXT("generated params carry no value"),
			Subgraph->DefaultParams.IsValid() && Subgraph->DefaultParams->HasField(TEXT("subgraphId")));
	}
	else
	{
		AddError(TEXT("subgraph missing from parsed manifest"));
	}

	{
		// Three understood verbs parse; the fourth is a verb from a hypothetical newer web build, and
		// the assertion is that it is DROPPED rather than mapped onto the nearest one this build has.
		// Dropping makes the field fall through to "copy" -- stale, which is recoverable, instead of
		// silently deleting a field on every duplicate, which is not.
		const TMap<FString, EUnrealCanvasDuplicationVerb>& Policy = Manifest.GetDuplicationPolicy();
		TestEqual(TEXT("understood duplication rules"), Policy.Num(), 3);
		const EUnrealCanvasDuplicationVerb* Rating = Policy.Find(TEXT("facets.rating"));
		TestTrue(TEXT("rating is cleared"), Rating && *Rating == EUnrealCanvasDuplicationVerb::Clear);
		const EUnrealCanvasDuplicationVerb* Tags = Policy.Find(TEXT("facets.tags"));
		TestTrue(TEXT("tags are copied"), Tags && *Tags == EUnrealCanvasDuplicationVerb::Copy);
		const EUnrealCanvasDuplicationVerb* Created = Policy.Find(TEXT("identity.createdAt"));
		TestTrue(TEXT("createdAt is regenerated"), Created && *Created == EUnrealCanvasDuplicationVerb::Regenerate);
		TestNull(TEXT("a verb from the future is dropped, not guessed at"),
			Policy.Find(TEXT("facets.somethingFromTheFuture")));
	}

	TestEqual(TEXT("kinds in a category"), Manifest.GetKindsInCategory(FName("Generate")).Num(), 2);
	TestEqual(TEXT("unknown kind"), Manifest.FindKind(FName("notAKind")), static_cast<const FUnrealCanvasNodeKind*>(nullptr));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeKindManifestConnectTest, "UnrealCanvas.NodeKindManifest.Connect", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeKindManifestConnectTest::RunTest(const FString& Parameters)
{
	FUnrealCanvasNodeKindManifest Manifest;
	FText Error;
	if (!Manifest.ParseFromJson(FixtureManifest, Error))
	{
		AddError(FString::Printf(TEXT("fixture failed to parse: %ls"), *Error.ToString()));
		return false;
	}

	TestTrue(TEXT("image -> image"), Manifest.CanConnect(FName("image"), FName("image")));
	TestFalse(TEXT("image -> text"), Manifest.CanConnect(FName("image"), FName("text")));
	TestTrue(TEXT("any wildcards a scalar"), Manifest.CanConnect(FName("any"), FName("text")));

	// The bundle rule is the one place C++ implements behaviour rather than reading a table, so it
	// gets pinned in all four arity combinations.
	TestTrue(TEXT("bundle -> bundle, same element"),
		Manifest.CanConnect(FName("image"), FName("image"), /*bSourceBundle*/ true, /*bTargetBundle*/ true));
	TestFalse(TEXT("bundle -> bundle, different element"),
		Manifest.CanConnect(FName("image"), FName("text"), true, true));
	TestFalse(TEXT("bundle -> scalar"), Manifest.CanConnect(FName("image"), FName("image"), true, false));
	TestFalse(TEXT("scalar -> bundle"), Manifest.CanConnect(FName("image"), FName("image"), false, true));

	// `any` wildcards the element type too, in either direction. This assertion used to say the
	// opposite -- on the reasoning that an array's element type is load-bearing, which sounds right and
	// is not what the web does. `bundleRule` is `bothBundlesAndElementTypeOrAny`: the element types are
	// run through the SAME wiring matrix as scalars, and `any` wildcards there. The rule's other spelling
	// (`bothBundlesAndExactElementType`, still accepted so the pending web-side rename lands
	// non-breaking) is simply a misnomer for the same behaviour.
	//
	// This mattered rather more than a table entry usually does: a freshly minted Bundle feeder's output
	// is `any` until its first member locks the type, so refusing `any[] -> image[]` refused the wire
	// from every new feeder to the receptacle it was created for -- which is 266 nodes of the real
	// corpus, and the reason a reference image could not be wired in Slate at all.
	TestTrue(TEXT("an `any` bundle source wildcards the element type"),
		Manifest.CanConnect(FName("any"), FName("image"), true, true));
	TestTrue(TEXT("and so does an `any` bundle target"),
		Manifest.CanConnect(FName("image"), FName("any"), true, true));

	TestTrue(TEXT("objectRef covariance: source IS-A target"),
		FUnrealCanvasNodeKindManifest::CanConnectObjectRef({TEXT("/Script/Engine.StaticMeshActor"), TEXT("/Script/Engine.Actor")},
			{TEXT("/Script/Engine.Actor")}));
	TestFalse(TEXT("objectRef covariance: unrelated"),
		FUnrealCanvasNodeKindManifest::CanConnectObjectRef({TEXT("/Script/Engine.Actor")},
			{TEXT("/Script/Engine.StaticMeshActor")}));
	TestTrue(TEXT("objectRef covariance: unknown ancestry is permissive"),
		FUnrealCanvasNodeKindManifest::CanConnectObjectRef({}, {TEXT("/Script/Engine.Actor")}));

	TestEqual(TEXT("pin colour comes from the manifest"),
		Manifest.GetPinColor(FName("image")), FLinearColor(FColor::FromHex(TEXT("#4B94E8"))));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeKindManifestRejectsTest, "UnrealCanvas.NodeKindManifest.RejectsMismatch", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeKindManifestRejectsTest::RunTest(const FString& Parameters)
{
	// A manifest this build only half-understands must fail loudly. These two cases are the whole
	// reason the schema version and the rule names are in the document at all: without them a
	// TypeScript-side change lands as subtly wrong rendering or wiring, with no build error
	// anywhere, which is the failure mode every git<->P4 contract in this product has produced.
	{
		FUnrealCanvasNodeKindManifest Manifest;
		FText Error;
		FString Future = FixtureManifest;
		// Built from the constant rather than typed, because the fixture's version moves with it and a
		// hardcoded search string turns into a silent no-op the first time it does -- leaving a test
		// that parses a perfectly valid manifest and reports that rejection works.
		const FString Current = FString::Printf(
			TEXT("\"schemaVersion\": %d"), FUnrealCanvasNodeKindManifest::SupportedSchemaVersion);
		if (!TestTrue(TEXT("fixture states the supported schema version"), Future.Contains(Current)))
		{
			return false;
		}
		Future.ReplaceInline(*Current, TEXT("\"schemaVersion\": 99"));
		TestFalse(TEXT("future schema version is rejected"), Manifest.ParseFromJson(Future, Error));
		TestFalse(TEXT("rejection explains itself"), Error.IsEmpty());
		TestFalse(TEXT("rejected manifest is not usable"), Manifest.IsValid());
	}

	{
		FUnrealCanvasNodeKindManifest Manifest;
		FText Error;
		FString Renamed = FixtureManifest;
		Renamed.ReplaceInline(TEXT("bothBundlesAndExactElementType"), TEXT("someNewBundleRule"));
		TestFalse(TEXT("unimplemented wiring rule is rejected"), Manifest.ParseFromJson(Renamed, Error));
	}

	{
		FUnrealCanvasNodeKindManifest Manifest;
		FText Error;
		TestFalse(TEXT("malformed JSON is rejected"), Manifest.ParseFromJson(TEXT("{ not json"), Error));
	}

	{
		// A previously-good manifest must survive a failed reload rather than being half-replaced.
		FUnrealCanvasNodeKindManifest Manifest;
		FText Error;
		TestTrue(TEXT("good manifest loads"), Manifest.ParseFromJson(FixtureManifest, Error));
		TestFalse(TEXT("bad reload fails"), Manifest.ParseFromJson(TEXT("{}"), Error));
		TestTrue(TEXT("previous manifest survives a failed reload"), Manifest.IsValid());
		TestEqual(TEXT("kinds intact"), Manifest.GetKinds().Num(), 3);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeKindManifestRealArtifactTest, "UnrealCanvas.NodeKindManifest.RealArtifact", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeKindManifestRealArtifactTest::RunTest(const FString& Parameters)
{
	// A fixture proves the PARSER; it does not prove the document that actually ships. This runs the
	// generated artifact -- the same bytes the server compiles in and serves at
	// /api/meta/node-kinds -- through the parser, so a real-world shape the fixture does not cover
	// (a kind with no pins, deeply nested default params, a colour case the hex reader dislikes) is
	// caught here rather than on first launch.
	//
	// The artifact lives in the git repo, which is a different version-control system on a
	// machine-specific path, so this is opt-in via UNREALCANVAS_GIT_REPO and reports honestly when unset
	// rather than passing silently. It stays a STRING test: no path ever reaches the parser itself.
	const FString RepoRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_GIT_REPO"));
	if (RepoRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_GIT_REPO to the Unreal Canvas git repo root to check the real artifact."));
		return true;
	}

	const FString ArtifactPath =
		FPaths::Combine(RepoRoot, UE::UnrealCanvas::ExternalNames::ServerCrateFolderName, TEXT("src/routes/meta/node-kinds.json"));
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *ArtifactPath))
	{
		AddInfo(FString::Printf(TEXT("SKIP: UNREALCANVAS_GIT_REPO is set but %ls is not readable."), *ArtifactPath));
		return true;
	}

	FUnrealCanvasNodeKindManifest Manifest;
	FText Error;
	if (!TestTrue(TEXT("the shipping artifact parses"), Manifest.ParseFromJson(Json, Error)))
	{
		AddError(FString::Printf(TEXT("%ls: %ls"), *ArtifactPath, *Error.ToString()));
		return false;
	}

	// Referential integrity, mirroring the Rust-side test on the same file: every kind names a
	// declared category and every pin names a declared data type, so a client can drive its palette
	// and its wire colours off the manifest alone without a fallback branch.
	TSet<FName> Categories(Manifest.GetCategories());
	TSet<FName> DataTypes;
	for (const FUnrealCanvasPinDataType& Type : Manifest.GetDataTypes())
	{
		DataTypes.Add(Type.Name);
	}

	int32 PinCount = 0;
	for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
	{
		if (!Categories.Contains(Kind.Category))
		{
			AddError(FString::Printf(TEXT("kind '%ls' is in undeclared category '%ls'"),
				*Kind.Kind.ToString(), *Kind.Category.ToString()));
		}
		if (Kind.Label.IsEmpty())
		{
			AddError(FString::Printf(TEXT("kind '%ls' has no label"), *Kind.Kind.ToString()));
		}
		for (const FUnrealCanvasManifestPin& Pin : Kind.Pins)
		{
			++PinCount;
			if (!DataTypes.Contains(Pin.DataType))
			{
				AddError(FString::Printf(TEXT("kind '%ls' pin '%ls' has undeclared data type '%ls'"),
					*Kind.Kind.ToString(), *Pin.Name, *Pin.DataType.ToString()));
			}
			if (Pin.Name.IsEmpty())
			{
				AddError(FString::Printf(TEXT("kind '%ls' has an unnamed pin"), *Kind.Kind.ToString()));
			}
		}
	}

	// Every trait this build ACTS on must still be published by somebody. A rename or a dropped
	// allow-list entry on the web side would otherwise arrive as an FName that matches nothing:
	// HasTrait answers false, the container grid stops excluding that class of node, and nothing
	// anywhere reports a problem. Counted rather than asserted per kind, so no kind is named here.
	const TArray<FName> ActedOn = {
		UnrealCanvasKindTraits::HasChildCanvas,
		UnrealCanvasKindTraits::IsCanvasPort,
		UnrealCanvasKindTraits::IsConstant,
		UnrealCanvasKindTraits::NoExecution,
		UnrealCanvasKindTraits::StaticValueSource,
	};

	TArray<FString> TraitCensus;
	for (const FName Trait : ActedOn)
	{
		int32 Count = 0;
		for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
		{
			Count += Kind.HasTrait(Trait) ? 1 : 0;
		}
		if (Count == 0)
		{
			AddError(FString::Printf(
				TEXT("no kind declares trait '%ls'. Either it was renamed in nodeKindManifest.ts's ")
				TEXT("PUBLISHED_TRAITS, or UNREALCANVAS_GIT_REPO points at an artifact generated before ")
				TEXT("traits existed."),
				*Trait.ToString()));
		}
		TraitCensus.Add(FString::Printf(TEXT("%ls=%d"), *Trait.ToString(), Count));
	}

	AddInfo(FString::Printf(TEXT("%d kinds, %d categories, %d data types, %d default pins."),
		Manifest.GetKinds().Num(), Manifest.GetCategories().Num(), Manifest.GetDataTypes().Num(), PinCount));
	AddInfo(FString::Printf(TEXT("traits: %ls"), *FString::Join(TraitCensus, TEXT(" "))));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
