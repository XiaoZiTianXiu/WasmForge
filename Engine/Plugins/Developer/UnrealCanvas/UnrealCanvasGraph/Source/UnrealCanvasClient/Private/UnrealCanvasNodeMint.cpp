// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeMint.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "Misc/Guid.h"

namespace UnrealCanvasNodeMint
{
	FString NewId()
	{
		return FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
	}

	/** One pin entry, in the shape the web writes it. */
	TSharedRef<FJsonObject> MintPin(const FUnrealCanvasManifestPin& Pin)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		// Key order matches the web factory's object literal, which costs nothing and keeps a canvas
		// this editor created textually comparable to one the web created.
		Json->SetStringField(TEXT("id"), Pin.Id.IsEmpty() ? NewId() : Pin.Id);
		Json->SetStringField(TEXT("name"), Pin.Name);
		Json->SetStringField(TEXT("dataType"), Pin.DataType.ToString());
		Json->SetStringField(TEXT("direction"), Pin.bOutput ? TEXT("output") : TEXT("input"));

		// promoted and hidden are written even when false: the web's `pin()` helper spreads defaults
		// into every pin, so both keys are present on all 2917 pins of the reference corpus. Emitting
		// only the true ones would be a smaller file and a different document.
		Json->SetBoolField(TEXT("promoted"), Pin.bPromoted);
		Json->SetBoolField(TEXT("hidden"), Pin.bHidden);

		// The rest are present-only-when-set, again matching the web.
		if (!Pin.Label.IsEmpty())
		{
			Json->SetStringField(TEXT("label"), Pin.Label);
		}
		if (Pin.bBundle)
		{
			Json->SetBoolField(TEXT("bundle"), true);
		}
		if (Pin.bStructural)
		{
			Json->SetBoolField(TEXT("structural"), true);
		}
		if (Pin.bSystemManaged)
		{
			Json->SetBoolField(TEXT("systemManaged"), true);
		}
		if (Pin.bPrimary)
		{
			Json->SetBoolField(TEXT("primary"), true);
		}
		if (Pin.RefClassChain.Num() > 0)
		{
			TArray<TSharedPtr<FJsonValue>> Chain;
			for (const FString& ClassPath : Pin.RefClassChain)
			{
				Chain.Add(MakeShared<FJsonValueString>(ClassPath));
			}
			Json->SetArrayField(TEXT("refClassChain"), Chain);
		}
		if (Pin.DefaultValue.IsValid())
		{
			Json->SetField(TEXT("value"), UnrealCanvasJson::CloneValue(Pin.DefaultValue));
		}
		return Json;
	}
}

namespace
{
	using UnrealCanvasNodeMint::NewId;

	// Deep copy comes from UnrealCanvasJson (UnrealCanvasJsonRead.h): a minted node must not share structure with
	// the manifest it came from -- the manifest is cached and shared, and editing a node's params would
	// edit the kind. The clipboard needs exactly the same guarantee against the live document, which is
	// why the helper is no longer private to this file.
	using UnrealCanvasJson::CloneObject;
	using UnrealCanvasJson::CloneValue;

	/**
	 * Replace every `$n` marker with the guid assigned to it, minting one on first sight.
	 *
	 * The reuse is the whole point -- see FUnrealCanvasNodeKind::GeneratedParams. Whole-string match only:
	 * the web's templater marks a value that IS a guid, never a guid embedded in a longer string, so
	 * substring substitution here could only ever fire on something the template did not mean.
	 */
	TSharedPtr<FJsonValue> Substitute(const TSharedPtr<FJsonValue>& Value, TMap<FString, FString>& Minted)
	{
		if (!Value.IsValid())
		{
			return MakeShared<FJsonValueNull>();
		}
		switch (Value->Type)
		{
		case EJson::String:
		{
			const FString Str = Value->AsString();
			if (Str.Len() >= 2 && Str[0] == TCHAR('$') && FCString::IsNumeric(*Str.Mid(1)))
			{
				const FString& Id = Minted.FindOrAdd(Str, NewId());
				return MakeShared<FJsonValueString>(Id);
			}
			return Value;
		}
		case EJson::Object:
		{
			TSharedRef<FJsonObject> Copy = MakeShared<FJsonObject>();
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Value->AsObject()->Values)
			{
				Copy->SetField(Pair.Key, Substitute(Pair.Value, Minted));
			}
			return MakeShared<FJsonValueObject>(Copy);
		}
		case EJson::Array:
		{
			TArray<TSharedPtr<FJsonValue>> Copy;
			for (const TSharedPtr<FJsonValue>& Element : Value->AsArray())
			{
				Copy.Add(Substitute(Element, Minted));
			}
			return MakeShared<FJsonValueArray>(Copy);
		}
		default:
			return Value;
		}
	}

	void SetPosition(const TSharedRef<FJsonObject>& Node, int32 X, int32 Y)
	{
		TSharedRef<FJsonObject> Position = MakeShared<FJsonObject>();
		Position->SetNumberField(TEXT("x"), X);
		Position->SetNumberField(TEXT("y"), Y);
		Node->SetObjectField(TEXT("position"), Position);
	}

	/**
	 * The run-state fields every Unreal Canvas node carries, at the values a brand-new node has.
	 *
	 * This is the only Unreal Canvas knowledge in this file that does not come from the manifest, and it is
	 * here rather than in the manifest because it is not a per-kind fact -- it is the node record
	 * itself. Each key is present on every node of the reference corpus (2900 nodes, 334 canvases),
	 * and UnrealCanvasNodeMintTests re-derives that from the corpus rather than trusting this comment.
	 *
	 * For MINTING only. A duplicate takes ClearTransientRunState instead, because a duplicate KEEPS
	 * its results -- see there.
	 */
	void ApplyFreshRunState(const TSharedRef<FJsonObject>& Node)
	{
		Node->SetStringField(TEXT("status"), TEXT("idle"));
		Node->SetNumberField(TEXT("activeResultIndex"), 0);
		Node->SetArrayField(TEXT("results"), {});
		Node->SetArrayField(TEXT("versions"), {});
		Node->SetNumberField(TEXT("activeVersionIndex"), 0);
		Node->SetBoolField(TEXT("maximized"), false);
	}

	/**
	 * What a DUPLICATE sheds: the fields describing a run, and nothing else.
	 *
	 * `results` and `versions` deliberately survive, so a copied node arrives showing the same images
	 * the original shows. That was not the obvious answer -- a copy pointing at the original's result
	 * files looks like an aliasing bug -- but it is the web's, for a reason that holds here too: since
	 * the blob cutover those files are CONTENT-ADDRESSED (`blobs/<sha>/…`), so two nodes naming one
	 * file is not two owners of one file, it is one file with the same content on both. The index
	 * entries a re-run writes are keyed `{canvas}/{node}/{version}`, and the duplicate's node id is
	 * fresh, so neither node can write over the other's history.
	 *
	 * Clearing them instead would be a quiet regression rather than a safe conservatism: Ctrl+D on a
	 * finished generator would hand back an empty node, and the user would have to run it again to
	 * get back a picture they already had.
	 */
	void ClearTransientRunState(const TSharedRef<FJsonObject>& Node)
	{
		Node->SetStringField(TEXT("status"), TEXT("idle"));
		for (const TCHAR* Key : { TEXT("errorMessage"), TEXT("statusMessage"), TEXT("runStartedAt"),
								  TEXT("runDuration"), TEXT("progress"), TEXT("liveResult"),
								  TEXT("fitnessHint") })
		{
			Node->RemoveField(Key);
		}
	}

	/**
	 * Apply the manifest's duplication policy to a cloned node.
	 *
	 * Paths are dotted and exactly two deep in every rule published today ("facets.rating"), which is
	 * what the walk below assumes; a deeper path would need a real pointer walk, and the parse-time
	 * warning on an unknown VERB is the analogous guard for the value side. A container left empty by
	 * its clears is removed, matching the web, which stores `undefined` rather than `{}`.
	 */
	void ApplyDuplicationPolicy(
		const TSharedRef<FJsonObject>& Node, const TMap<FString, EUnrealCanvasDuplicationVerb>& Policy)
	{
		TSet<FString> TouchedContainers;
		for (const TPair<FString, EUnrealCanvasDuplicationVerb>& Rule : Policy)
		{
			// Copy is the default for anything not named, so it is also a no-op for anything that is.
			if (Rule.Value == EUnrealCanvasDuplicationVerb::Copy)
			{
				continue;
			}
			FString Container, Field;
			if (!Rule.Key.Split(TEXT("."), &Container, &Field))
			{
				Node->RemoveField(Rule.Key);
				continue;
			}
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (Node->TryGetObjectField(Container, Object) && Object)
			{
				(*Object)->RemoveField(Field);
				TouchedContainers.Add(Container);
			}
		}
		for (const FString& Container : TouchedContainers)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (Node->TryGetObjectField(Container, Object) && Object && (*Object)->Values.Num() == 0)
			{
				Node->RemoveField(Container);
			}
		}
	}
}

namespace UnrealCanvasNodeMint
{
	bool IsCreatable(const FUnrealCanvasNodeKind& Kind)
	{
		return !Kind.bHidden && Kind.ManualCreationOnly.IsEmpty() && Kind.FactoryError.IsEmpty();
	}

	FMintedNode MakeNode(const FUnrealCanvasNodeKind& Kind, int32 X, int32 Y, const FString& NameOverride)
	{
		FMintedNode Result;
		Result.NodeId = NewId();

		// Written in the web factory's own key order (`baseNode`). FJsonObject iterates its TMap in
		// insertion order, so this is what a serialised Unreal Canvas node from this editor looks like, and
		// matching costs nothing while making a canvas written here textually comparable to one
		// written there.
		TSharedRef<FJsonObject> Node = MakeShared<FJsonObject>();
		Node->SetStringField(TEXT("id"), Result.NodeId);
		Node->SetStringField(TEXT("kind"), Kind.Kind.ToString());
		Node->SetStringField(TEXT("name"), NameOverride.IsEmpty() ? Kind.DefaultName : NameOverride);
		SetPosition(Node, X, Y);

		TArray<TSharedPtr<FJsonValue>> Pins;
		for (const FUnrealCanvasManifestPin& Pin : Kind.Pins)
		{
			Pins.Add(MakeShared<FJsonValueObject>(MintPin(Pin)));
		}
		Node->SetArrayField(TEXT("pins"), Pins);

		// Defaults first, then the mints on top -- the two key sets are disjoint by construction (the
		// manifest generator splits one params object into them), so the order is documentation
		// rather than precedence.
		TSharedPtr<FJsonObject> Params = CloneObject(Kind.DefaultParams);
		if (!Params.IsValid())
		{
			Params = MakeShared<FJsonObject>();
		}
		if (Kind.GeneratedParams.IsValid())
		{
			TMap<FString, FString> Minted;
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Kind.GeneratedParams->Values)
			{
				Params->SetField(Pair.Key, Substitute(Pair.Value, Minted));
			}
			// Every guid this kind mints names a canvas that does not exist yet. Reported rather than
			// created here: this module has no server and no container, and inventing one would put
			// storage policy in a header-only-testable file.
			Minted.GenerateValueArray(Result.ChildCanvasIds);
		}
		Node->SetObjectField(TEXT("params"), Params);
		ApplyFreshRunState(Node);

		if (Kind.DefaultWidth > 0.f)
		{
			Node->SetNumberField(TEXT("width"), Kind.DefaultWidth);
		}
		if (Kind.DefaultHeight > 0.f)
		{
			Node->SetNumberField(TEXT("height"), Kind.DefaultHeight);
		}
		if (Kind.bCompact)
		{
			Node->SetBoolField(TEXT("compact"), true);
		}

		Result.NodeJson = Node;
		return Result;
	}

	FMintedNode Reminted(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FUnrealCanvasNodeKind* Kind,
		const TMap<FString, EUnrealCanvasDuplicationVerb>& DuplicationPolicy,
		int32 X,
		int32 Y,
		TMap<FString, FString>& OutPinIdRemap,
		FText& OutRefusal)
	{
		FMintedNode Result;
		if (!NodeJson.IsValid())
		{
			OutRefusal = NSLOCTEXT("UnrealCanvasNodeMint", "NoNode", "There is no node to duplicate.");
			return Result;
		}

		// Containers are refused, not half-duplicated -- see UnrealCanvasNodeMint::Reminted's header for
		// why a shared child canvas and a dangling one are both worse than declining.
		if (Kind && Kind->HasTrait(UnrealCanvasKindTraits::HasChildCanvas))
		{
			OutRefusal = FText::Format(
				NSLOCTEXT("UnrealCanvasNodeMint", "NoContainerDuplicate",
					"Duplicating a {0} isn't supported here yet -- its child canvas would have to be "
					"copied too. Duplicate it in the web UI."),
				FText::FromString(Kind->Label));
			return Result;
		}

		// A full copy, so everything this editor does not model -- `tags`, `uiState`, `_activeResultId`
		// -- comes along. A duplicate that silently dropped fields would be a lossy edit wearing the
		// clothes of a harmless one. What a copy must NOT keep is decided below, by rules that are
		// published rather than invented here.
		TSharedPtr<FJsonObject> Copy = CloneObject(NodeJson);
		const FString OldNodeId = NodeJson->GetStringField(TEXT("id"));
		Result.NodeId = NewId();
		Copy->SetStringField(TEXT("id"), Result.NodeId);
		SetPosition(Copy.ToSharedRef(), X, Y);
		ClearTransientRunState(Copy.ToSharedRef());
		ApplyDuplicationPolicy(Copy.ToSharedRef(), DuplicationPolicy);

		// Which pin ids the kind FIXES, so they survive re-minting; everything else is per-node and
		// must not, or the copy's pins collide with the original's and every edge between them becomes
		// ambiguous. Keeping the fixed ones cannot collide in the same way: an edge names a pin by
		// (node id, pin id) and the node id is fresh, which is also why the web can get away with
		// several nodes all carrying the literal id "textinput-output".
		TSet<FString> FixedIds;
		if (Kind)
		{
			for (const FUnrealCanvasManifestPin& Pin : Kind->Pins)
			{
				if (!Pin.Id.IsEmpty())
				{
					FixedIds.Add(Pin.Id);
				}
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		if (Copy->TryGetArrayField(TEXT("pins"), Pins) && Pins)
		{
			for (const TSharedPtr<FJsonValue>& PinValue : *Pins)
			{
				const TSharedPtr<FJsonObject> Pin = PinValue.IsValid() ? PinValue->AsObject() : nullptr;
				if (!Pin.IsValid())
				{
					continue;
				}
				FString OldId;
				if (!Pin->TryGetStringField(TEXT("id"), OldId) || FixedIds.Contains(OldId))
				{
					continue;
				}
				// A canvas port names its pin after ITSELF (pin.id == node.id), and code on both sides
				// resolves the port through that equality rather than through the pin list. So the new
				// id has to be the new NODE id, not a free guid -- a fresh guid here severs the port
				// while leaving a pin that looks perfectly well-formed. Read off the node rather than
				// off the kind, because the convention is a property of the record.
				const FString NewPinId = (OldId == OldNodeId) ? Result.NodeId : NewId();
				Pin->SetStringField(TEXT("id"), NewPinId);
				OutPinIdRemap.Add(OldId, NewPinId);
			}
		}

		Result.NodeJson = Copy;
		return Result;
	}
}
