// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeMint.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * The minter's claim is that a node created here is indistinguishable from a node created in the
 * web UI, so nothing below is asserted against a shape typed into this file. Two real artifacts
 * answer the two halves.
 *
 * The real MANIFEST -- the file the web generates by calling its own factory -- says what one kind's
 * node must contain, so these tests mint EVERY kind it publishes rather than a chosen few. The real
 * CORPUS says what the node ENVELOPE is: the keys that appear on every node the web has ever
 * written, which is the one piece of Unreal Canvas knowledge the minter holds itself
 * (`ApplyFreshRunState`) and therefore the one piece that can rot without a build error.
 *
 * Both are opt-in by environment variable and both report their skip, because a green run that
 * silently checked nothing is precisely the failure this suite exists to catch.
 */
namespace
{
	/** Load the checked-in manifest. Returns a skip reason, or empty when OutManifest is loaded. */
	FString LoadRealManifest(FAutomationTestBase& Test, FUnrealCanvasNodeKindManifest& OutManifest)
	{
		const FString Repo = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_GIT_REPO"));
		if (Repo.IsEmpty())
		{
			return TEXT("SKIP: set UNREALCANVAS_GIT_REPO to the Unreal Canvas git worktree to mint against the real manifest.");
		}
		const FString Path = FPaths::Combine(
			Repo, UE::UnrealCanvas::ExternalNames::ServerCrateFolderName, TEXT("src/routes/meta/node-kinds.json"));
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *Path))
		{
			return FString::Printf(TEXT("SKIP: UNREALCANVAS_GIT_REPO is set but %ls is not readable."), *Path);
		}
		FText Error;
		if (!OutManifest.ParseFromJson(Json, Error))
		{
			Test.AddError(FString::Printf(
				TEXT("the checked-in manifest does not parse: %ls"), *Error.ToString()));
		}
		return FString();
	}

	TSharedPtr<FJsonObject> GetObject(const TSharedPtr<FJsonObject>& Owner, const TCHAR* Field)
	{
		const TSharedPtr<FJsonObject>* Found = nullptr;
		return (Owner.IsValid() && Owner->TryGetObjectField(Field, Found) && Found) ? *Found : nullptr;
	}

	bool IsGuid(const FString& Value)
	{
		FGuid Unused;
		return FGuid::Parse(Value, Unused);
	}

	/** The pin ids a node carries, in order. */
	TArray<FString> PinIdsOf(const UnrealCanvasNodeMint::FMintedNode& Node)
	{
		TArray<FString> Ids;
		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		if (Node.IsValid() && Node.NodeJson->TryGetArrayField(TEXT("pins"), Pins) && Pins)
		{
			for (const TSharedPtr<FJsonValue>& Pin : *Pins)
			{
				const TSharedPtr<FJsonObject> Object = Pin.IsValid() ? Pin->AsObject() : nullptr;
				Ids.Add(Object.IsValid() ? Object->GetStringField(TEXT("id")) : FString());
			}
		}
		return Ids;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeMintEnvelopeTest, "UnrealCanvas.NodeMint.Envelope", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeMintEnvelopeTest::RunTest(const FString& Parameters)
{
	FUnrealCanvasNodeKindManifest Manifest;
	const FString Skip = LoadRealManifest(*this, Manifest);
	if (!Skip.IsEmpty())
	{
		AddInfo(Skip);
		return true;
	}
	if (!Manifest.IsValid())
	{
		return false;
	}

	// The envelope, DERIVED rather than restated: the keys carried by every single node the web has
	// written are the keys every node this editor writes must carry. Falls back to the recorded list
	// when the corpus is unavailable, and says which of the two it used -- "14 keys" asserted from a
	// comment is a different claim from "14 keys" asserted from 2900 real nodes.
	TSet<FString> RequiredKeys;
	int32 CorpusNodes = 0;
	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (!StorageRoot.IsEmpty())
	{
		const FString CanvasDir = FPaths::Combine(StorageRoot, TEXT("canvases"));
		TArray<FString> Files;
		IFileManager::Get().FindFiles(
			Files, *FPaths::Combine(CanvasDir, TEXT("*.json")), /*Files*/ true, /*Directories*/ false);

		TMap<FString, int32> KeyCounts;
		for (const FString& File : Files)
		{
			FString Json;
			if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(CanvasDir, File)))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Canvas;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
			const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
			if (!FJsonSerializer::Deserialize(Reader, Canvas) || !Canvas.IsValid()
				|| !Canvas->TryGetArrayField(TEXT("nodes"), Nodes) || !Nodes)
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& NodeValue : *Nodes)
			{
				const TSharedPtr<FJsonObject> Node = NodeValue.IsValid() ? NodeValue->AsObject() : nullptr;
				if (!Node.IsValid())
				{
					continue;
				}
				++CorpusNodes;
				for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Node->Values)
				{
					KeyCounts.FindOrAdd(*Pair.Key)++;
				}
			}
		}
		for (const TPair<FString, int32>& Pair : KeyCounts)
		{
			if (Pair.Value == CorpusNodes)
			{
				RequiredKeys.Add(*Pair.Key);
			}
		}
	}

	if (CorpusNodes > 0)
	{
		TArray<FString> Sorted = RequiredKeys.Array();
		Sorted.Sort();
		AddInfo(FString::Printf(TEXT("Envelope derived from %d corpus nodes: %ls"),
			CorpusNodes, *FString::Join(Sorted, TEXT(" "))));
	}
	else
	{
		AddInfo(TEXT("SKIP (partial): UNREALCANVAS_STORAGE_ROOT unset, so the envelope is the recorded one "
					 "(2900 nodes / 334 canvases) rather than one derived here and now."));
		for (const TCHAR* Key : { TEXT("id"), TEXT("kind"), TEXT("name"), TEXT("position"), TEXT("pins"),
								  TEXT("params"), TEXT("status"), TEXT("activeResultIndex"),
								  TEXT("results"), TEXT("versions"), TEXT("activeVersionIndex"),
								  TEXT("maximized"), TEXT("width"), TEXT("height") })
		{
			RequiredKeys.Add(Key);
		}
	}

	// Every creatable kind, not a sample: the envelope is a claim about all of them, and a kind whose
	// manifest entry lost its default width would fail here rather than on a canvas months from now.
	int32 Minted = 0;
	for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
	{
		if (!UnrealCanvasNodeMint::IsCreatable(Kind))
		{
			continue;
		}
		const UnrealCanvasNodeMint::FMintedNode Node = UnrealCanvasNodeMint::MakeNode(Kind, 100, 200);
		if (!TestTrue(*FString::Printf(TEXT("%ls mints"), *Kind.Kind.ToString()), Node.IsValid()))
		{
			continue;
		}
		++Minted;
		for (const FString& Key : RequiredKeys)
		{
			if (!Node.NodeJson->HasField(Key))
			{
				AddError(FString::Printf(
					TEXT("minted '%ls' has no '%ls', which every node in the corpus carries"),
					*Kind.Kind.ToString(), *Key));
			}
		}
		TestTrue(*FString::Printf(TEXT("%ls gets a guid id"), *Kind.Kind.ToString()), IsGuid(Node.NodeId));

		const TSharedPtr<FJsonObject> Position = GetObject(Node.NodeJson, TEXT("position"));
		if (Position.IsValid())
		{
			TestEqual(*FString::Printf(TEXT("%ls lands where asked"), *Kind.Kind.ToString()),
				Position->GetNumberField(TEXT("y")), 200.0);
		}
	}
	TestTrue(TEXT("the manifest offers something to mint"), Minted > 0);
	AddInfo(FString::Printf(
		TEXT("Minted %d of %d kinds; the rest are hidden, manual-only, or unbuildable by the web factory."),
		Minted, Manifest.GetKinds().Num()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeMintPinIdsTest, "UnrealCanvas.NodeMint.PinIds", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeMintPinIdsTest::RunTest(const FString& Parameters)
{
	FUnrealCanvasNodeKindManifest Manifest;
	const FString Skip = LoadRealManifest(*this, Manifest);
	if (!Skip.IsEmpty())
	{
		AddInfo(Skip);
		return true;
	}
	if (!Manifest.IsValid())
	{
		return false;
	}

	// Both halves of the pin-id contract, over every kind at once. A pin whose id the manifest FIXES
	// must come out with exactly that string, because the app looks those up by literal value; a pin
	// whose id it leaves empty must come out with a fresh guid that DIFFERS between two independent
	// mints, since publishing one would give every node of that kind an id belonging to one node in
	// one canvas.
	int32 Fixed = 0;
	int32 Minted = 0;
	for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
	{
		if (Kind.Pins.IsEmpty())
		{
			continue;
		}
		const TArray<FString> IdsA = PinIdsOf(UnrealCanvasNodeMint::MakeNode(Kind, 0, 0));
		const TArray<FString> IdsB = PinIdsOf(UnrealCanvasNodeMint::MakeNode(Kind, 0, 0));
		if (!TestEqual(*FString::Printf(TEXT("%ls mints its whole pin surface"), *Kind.Kind.ToString()),
				IdsA.Num(), Kind.Pins.Num())
			|| IdsB.Num() != Kind.Pins.Num())
		{
			continue;
		}
		for (int32 Index = 0; Index < Kind.Pins.Num(); ++Index)
		{
			const FUnrealCanvasManifestPin& Spec = Kind.Pins[Index];
			const FString What = FString::Printf(TEXT("%ls.%ls"), *Kind.Kind.ToString(), *Spec.Name);
			if (!Spec.Id.IsEmpty())
			{
				++Fixed;
				TestEqual(*FString::Printf(TEXT("%ls keeps its literal id"), *What), IdsA[Index], Spec.Id);
			}
			else
			{
				++Minted;
				TestTrue(*FString::Printf(TEXT("%ls gets a guid"), *What), IsGuid(IdsA[Index]));
				TestNotEqual(*FString::Printf(TEXT("%ls differs between two mints"), *What),
					IdsA[Index], IdsB[Index]);
			}
		}
	}
	// Both counts, because either one collapsing to zero would leave the loop above asserting nothing
	// while still reporting green.
	TestTrue(TEXT("the manifest publishes some fixed pin ids"), Fixed > 0);
	TestTrue(TEXT("and some per-node ones"), Minted > 0);
	AddInfo(FString::Printf(TEXT("%d fixed pin ids checked, %d minted."), Fixed, Minted));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeMintGeneratedParamsTest, "UnrealCanvas.NodeMint.GeneratedParams", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeMintGeneratedParamsTest::RunTest(const FString& Parameters)
{
	FUnrealCanvasNodeKindManifest Manifest;
	const FString Skip = LoadRealManifest(*this, Manifest);
	if (!Skip.IsEmpty())
	{
		AddInfo(Skip);
		return true;
	}
	if (!Manifest.IsValid())
	{
		return false;
	}

	// The CORRELATION is the whole reason generated params are published as a template and not as a
	// list of key names: a container writes one child-canvas id into two params of different shapes,
	// and a client that minted a guid per key would produce a container pointing at a canvas its own
	// version list does not name. Asserted structurally rather than against a fixture -- every string
	// under a templated key must be one of the ids the mint REPORTED, and none may still look like a
	// marker -- so a kind that grows a third correlated param is covered the day it appears.
	int32 Checked = 0;
	for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
	{
		if (!Kind.GeneratedParams.IsValid())
		{
			continue;
		}
		const UnrealCanvasNodeMint::FMintedNode Node = UnrealCanvasNodeMint::MakeNode(Kind, 0, 0);
		if (!TestTrue(*FString::Printf(TEXT("%ls mints"), *Kind.Kind.ToString()), Node.IsValid()))
		{
			continue;
		}
		++Checked;

		const TSharedPtr<FJsonObject> Params = GetObject(Node.NodeJson, TEXT("params"));
		if (!TestTrue(*FString::Printf(TEXT("%ls mints params"), *Kind.Kind.ToString()), Params.IsValid()))
		{
			continue;
		}
		const TSet<FString> Reported(Node.ChildCanvasIds);
		TestTrue(*FString::Printf(TEXT("%ls reports the canvases it now references"),
			*Kind.Kind.ToString()), Reported.Num() > 0);

		// Only the keys the template names; the rest are ordinary defaults and somebody else's test.
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Kind.GeneratedParams->Values)
		{
			const TSharedPtr<FJsonValue> Found = Params->TryGetField(Pair.Key);
			if (!Found.IsValid())
			{
				AddError(FString::Printf(TEXT("%ls did not mint '%ls'"), *Kind.Kind.ToString(), *Pair.Key));
				continue;
			}
			TArray<FString> Values;
			if (Found->Type == EJson::String)
			{
				Values.Add(Found->AsString());
			}
			else if (Found->Type == EJson::Array)
			{
				for (const TSharedPtr<FJsonValue>& Element : Found->AsArray())
				{
					Values.Add(Element.IsValid() ? Element->AsString() : FString());
				}
			}
			const FString What = FString::Printf(TEXT("%ls.%ls"), *Kind.Kind.ToString(), *Pair.Key);
			for (const FString& Value : Values)
			{
				TestFalse(*FString::Printf(TEXT("%ls leaves no marker unsubstituted"), *What),
					Value.StartsWith(TEXT("$")));
				TestTrue(*FString::Printf(TEXT("%ls holds a reported child canvas id"), *What),
					Reported.Contains(Value));
			}
		}
	}
	TestTrue(TEXT("some kind mints a child canvas"), Checked > 0);
	AddInfo(FString::Printf(TEXT("%d kinds mint child canvases."), Checked));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeMintDuplicateTest, "UnrealCanvas.NodeMint.Duplicate", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeMintDuplicateTest::RunTest(const FString& Parameters)
{
	FUnrealCanvasNodeKindManifest Manifest;
	const FString Skip = LoadRealManifest(*this, Manifest);
	if (!Skip.IsEmpty())
	{
		AddInfo(Skip);
		return true;
	}
	if (!Manifest.IsValid())
	{
		return false;
	}

	// The subject is CHOSEN from the manifest, not named: any creatable non-container kind carrying
	// both a fixed pin id and a per-node one, which is the only shape that exercises both halves of
	// the re-minting rule at once. Naming a kind here would put a node-kind literal in the tests for a
	// module whose whole point is having none, and it would go stale the day that kind's pin surface
	// changes for unrelated reasons.
	const FUnrealCanvasNodeKind* Subject = nullptr;
	for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
	{
		const bool bHasFixed = Kind.Pins.ContainsByPredicate(
			[](const FUnrealCanvasManifestPin& Pin) { return !Pin.Id.IsEmpty(); });
		const bool bHasMinted = Kind.Pins.ContainsByPredicate(
			[](const FUnrealCanvasManifestPin& Pin) { return Pin.Id.IsEmpty(); });
		if (UnrealCanvasNodeMint::IsCreatable(Kind) && !Kind.HasTrait(UnrealCanvasKindTraits::HasChildCanvas)
			&& bHasFixed && bHasMinted)
		{
			Subject = &Kind;
			break;
		}
	}
	if (!TestNotNull(TEXT("the manifest describes a kind with both fixed and minted pin ids"), Subject) || Subject == nullptr)
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("Duplicating a '%ls'."), *Subject->Kind.ToString()));

	// Put it in the state that makes duplication interesting: mid-run, with history, carrying an
	// opinion somebody formed about the ORIGINAL, and carrying a field this editor does not model.
	const UnrealCanvasNodeMint::FMintedNode Source = UnrealCanvasNodeMint::MakeNode(*Subject, 10, 20, TEXT("Hero shot"));
	if (!TestTrue(TEXT("the subject mints"), Source.IsValid()))
	{
		return false;
	}
	Source.NodeJson->SetStringField(TEXT("status"), TEXT("running"));
	Source.NodeJson->SetNumberField(TEXT("progress"), 0.4);
	Source.NodeJson->SetNumberField(TEXT("runStartedAt"), 1750000000000.0);
	Source.NodeJson->SetNumberField(TEXT("runDuration"), 1234);
	Source.NodeJson->SetStringField(TEXT("errorMessage"), TEXT("a previous failure"));
	Source.NodeJson->SetArrayField(TEXT("results"),
		{ MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()) });
	Source.NodeJson->SetArrayField(TEXT("versions"),
		{ MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()) });

	const TSharedRef<FJsonObject> Identity = MakeShared<FJsonObject>();
	Identity->SetStringField(TEXT("createdBy"), TEXT("someone-else"));
	Identity->SetStringField(TEXT("createdAt"), TEXT("2026-01-01T00:00:00Z"));
	Source.NodeJson->SetObjectField(TEXT("identity"), Identity);

	const TSharedRef<FJsonObject> Facets = MakeShared<FJsonObject>();
	Facets->SetArrayField(TEXT("tags"), { MakeShared<FJsonValueString>(TEXT("hero")) });
	Facets->SetNumberField(TEXT("rating"), 5);
	Source.NodeJson->SetObjectField(TEXT("facets"), Facets);

	Source.NodeJson->SetBoolField(TEXT("somethingThisEditorDoesNotModel"), true);

	const TArray<FString> SourcePinIds = PinIdsOf(Source);

	TMap<FString, FString> Remap;
	FText Refusal;
	const UnrealCanvasNodeMint::FMintedNode Copy = UnrealCanvasNodeMint::Reminted(
		Source.NodeJson, Subject, Manifest.GetDuplicationPolicy(), 300, 400, Remap, Refusal);
	if (!TestTrue(TEXT("a plain node duplicates"), Copy.IsValid()))
	{
		AddError(Refusal.ToString());
		return false;
	}

	TestNotEqual(TEXT("the copy has its own node id"), Copy.NodeId, Source.NodeId);
	const TSharedPtr<FJsonObject> Position = GetObject(Copy.NodeJson, TEXT("position"));
	if (TestTrue(TEXT("the copy has a position"), Position.IsValid()))
	{
		TestEqual(TEXT("and it lands where it was asked to"), Position->GetNumberField(TEXT("x")), 300.0);
	}

	// KEPT. This is the assertion that would have caught the first draft of this minter, which cleared
	// both and handed back an empty node -- see ClearTransientRunState for why the web keeps them and
	// why keeping them aliases nothing.
	TestEqual(TEXT("results come across"), Copy.NodeJson->GetArrayField(TEXT("results")).Num(), 1);
	TestEqual(TEXT("versions come across"), Copy.NodeJson->GetArrayField(TEXT("versions")).Num(), 1);
	TestTrue(TEXT("a field this editor does not model survives"),
		Copy.NodeJson->HasField(TEXT("somethingThisEditorDoesNotModel")));
	TestEqual(TEXT("the title comes across"),
		Copy.NodeJson->GetStringField(TEXT("name")), FString(TEXT("Hero shot")));

	// SHED, because they describe a run belonging to the original.
	TestEqual(TEXT("the copy is idle"),
		Copy.NodeJson->GetStringField(TEXT("status")), FString(TEXT("idle")));
	for (const TCHAR* Gone : { TEXT("progress"), TEXT("runStartedAt"), TEXT("runDuration"), TEXT("errorMessage") })
	{
		TestFalse(*FString::Printf(TEXT("%ls is dropped"), Gone), Copy.NodeJson->HasField(Gone));
	}

	// SHED BY POLICY -- the part that must arrive from the manifest rather than live as a list in C++.
	TestFalse(TEXT("the original's identity is not claimed by the copy"),
		Copy.NodeJson->HasField(TEXT("identity")));
	const TSharedPtr<FJsonObject> CopiedFacets = GetObject(Copy.NodeJson, TEXT("facets"));
	if (TestTrue(TEXT("facets survive as a block"), CopiedFacets.IsValid()))
	{
		TestTrue(TEXT("tags are copied"), CopiedFacets->HasField(TEXT("tags")));
		TestFalse(TEXT("a rating of the original does not transfer"), CopiedFacets->HasField(TEXT("rating")));
	}

	// Pin ids: the literals survive, the per-node ones do not, and only the changed ones are reported
	// -- the report is what lets a multi-node paste rebuild the edges between the pasted nodes.
	const TArray<FString> CopyPinIds = PinIdsOf(Copy);
	if (TestEqual(TEXT("the pin surface is unchanged in size"), CopyPinIds.Num(), SourcePinIds.Num()))
	{
		int32 ExpectedRemaps = 0;
		for (int32 Index = 0; Index < Subject->Pins.Num(); ++Index)
		{
			const FString What = FString::Printf(
				TEXT("%ls.%ls"), *Subject->Kind.ToString(), *Subject->Pins[Index].Name);
			if (Subject->Pins[Index].Id.IsEmpty())
			{
				++ExpectedRemaps;
				TestNotEqual(*FString::Printf(TEXT("%ls is re-minted"), *What),
					CopyPinIds[Index], SourcePinIds[Index]);
				const FString* Reported = Remap.Find(SourcePinIds[Index]);
				if (TestNotNull(*FString::Printf(TEXT("%ls is reported for edge remapping"), *What), Reported))
				{
					TestEqual(*FString::Printf(TEXT("%ls's report names the new id"), *What),
						*Reported, CopyPinIds[Index]);
				}
			}
			else
			{
				TestEqual(*FString::Printf(TEXT("%ls keeps the id the app looks up by value"), *What),
					CopyPinIds[Index], SourcePinIds[Index]);
			}
		}
		TestEqual(TEXT("nothing unchanged is reported as remapped"), Remap.Num(), ExpectedRemaps);
	}

	// A canvas port names its pin after ITSELF, and both sides resolve the port through that equality
	// rather than through the pin list -- so the duplicate's pin has to follow the NEW node id instead
	// of taking a free guid. Synthesised rather than minted because a port kind publishes no default
	// pins at all (its surface is reconciled from the parent container), which is exactly why this
	// rule has to be read off the node record and cannot be read off the kind.
	const FUnrealCanvasNodeKind* PortKind = nullptr;
	for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
	{
		if (Kind.HasTrait(UnrealCanvasKindTraits::IsCanvasPort))
		{
			PortKind = &Kind;
			break;
		}
	}
	if (TestNotNull(TEXT("the manifest describes a canvas port kind"), PortKind) && PortKind != nullptr)
	{
		const UnrealCanvasNodeMint::FMintedNode Port = UnrealCanvasNodeMint::MakeNode(*PortKind, 0, 0);
		const TSharedRef<FJsonObject> PortPin = MakeShared<FJsonObject>();
		PortPin->SetStringField(TEXT("id"), Port.NodeId);
		PortPin->SetStringField(TEXT("name"), TEXT("value"));
		PortPin->SetStringField(TEXT("dataType"), TEXT("any"));
		PortPin->SetStringField(TEXT("direction"), TEXT("input"));
		Port.NodeJson->SetArrayField(TEXT("pins"), { MakeShared<FJsonValueObject>(PortPin) });

		TMap<FString, FString> PortRemap;
		FText PortRefusal;
		const UnrealCanvasNodeMint::FMintedNode PortCopy = UnrealCanvasNodeMint::Reminted(
			Port.NodeJson, PortKind, Manifest.GetDuplicationPolicy(), 0, 0, PortRemap, PortRefusal);
		if (TestTrue(TEXT("a canvas port duplicates"), PortCopy.IsValid()))
		{
			const TArray<FString> Ids = PinIdsOf(PortCopy);
			if (TestEqual(TEXT("the port still has its one pin"), Ids.Num(), 1))
			{
				TestEqual(TEXT("whose id follows the new node id"), Ids[0], PortCopy.NodeId);
			}
		}
		else
		{
			AddError(PortRefusal.ToString());
		}
	}

	// And a container is refused rather than half-copied. Driven off the trait so this holds for any
	// kind that grows a child canvas -- and so that lifting the limitation makes this fail loudly
	// instead of quietly continuing to assert a behaviour that is gone.
	const FUnrealCanvasNodeKind* Container = nullptr;
	for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
	{
		if (Kind.HasTrait(UnrealCanvasKindTraits::HasChildCanvas))
		{
			Container = &Kind;
			break;
		}
	}
	if (TestNotNull(TEXT("the manifest describes a container kind"), Container) && Container != nullptr)
	{
		const UnrealCanvasNodeMint::FMintedNode Made = UnrealCanvasNodeMint::MakeNode(*Container, 0, 0);
		TMap<FString, FString> ContainerRemap;
		FText ContainerRefusal;
		const UnrealCanvasNodeMint::FMintedNode Refused = UnrealCanvasNodeMint::Reminted(
			Made.NodeJson, Container, Manifest.GetDuplicationPolicy(), 0, 0, ContainerRemap, ContainerRefusal);
		TestFalse(TEXT("duplicating a container is refused"), Refused.IsValid());
		TestFalse(TEXT("and the refusal says why"), ContainerRefusal.IsEmpty());
		TestEqual(TEXT("a refusal reports no remaps"), ContainerRemap.Num(), 0);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
