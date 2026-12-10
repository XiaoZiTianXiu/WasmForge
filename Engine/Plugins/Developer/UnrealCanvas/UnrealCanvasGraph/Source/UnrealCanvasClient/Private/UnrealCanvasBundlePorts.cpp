// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBundlePorts.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardEdits.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasNodeMint.h"

namespace
{
	/** Where the web's reconcile pass persists a feeder's member cap. See ResolveMemberCap. */
	const TCHAR* const BundleCapParam = TEXT("_bundleCap");

	/** The strategy strings the document stores. Only `bound` is tested for; anything else is inline,
	 *  which matches the web, where the field is typed to those two values. */
	const TCHAR* const BoundStrategy = TEXT("bound");

	/** A pin name's trailing integer cannot be longer than this and still be a member index. Not a
	 *  Unreal Canvas rule -- it is what keeps MaxIndex() + 1 from overflowing on a hand-edited document. */
	constexpr int32 MaxMemberIndexDigits = 9;

	/**
	 * The five pin facts every rule in this file asks about.
	 *
	 * It exists so the feeder capability test can run over a NODE's pins and over a KIND's default pin
	 * surface without being written twice -- and being written twice is exactly how the two would come
	 * to disagree about which kind mints a feeder, which is the one question whose answer has to match.
	 */
	struct FPinFacts
	{
		FString Id;
		FString Name;
		FName DataType;
		bool bOutput = false;
		bool bBundle = false;
	};

	FPinFacts FactsFromJson(const TSharedPtr<FJsonObject>& PinJson)
	{
		FPinFacts Facts;
		if (!PinJson.IsValid())
		{
			return Facts;
		}
		Facts.Id = UnrealCanvasJson::ReadString(PinJson, TEXT("id"));
		Facts.Name = UnrealCanvasJson::ReadString(PinJson, TEXT("name"));
		const FString DataType = UnrealCanvasJson::ReadString(PinJson, TEXT("dataType"));
		Facts.DataType = DataType.IsEmpty() ? NAME_None : FName(*DataType);
		// Direction is a STRING field, and input is the one spelling that is tested for -- matching
		// UUnrealCanvasBoardGraphNode::InitFromJson, so a pin this file calls an output is one the graph also
		// draws as an output. A document with no direction at all is not a case either has to invent an
		// answer for: all 8074 pins of the reference corpus carry it.
		Facts.bOutput = UnrealCanvasJson::ReadString(PinJson, TEXT("direction")) != TEXT("input");
		Facts.bBundle = UnrealCanvasJson::ReadFlag(PinJson, TEXT("bundle"));
		return Facts;
	}

	FPinFacts FactsFromManifest(const FUnrealCanvasManifestPin& Pin)
	{
		FPinFacts Facts;
		// Deliberately no id: the manifest fixes one for only a handful of pins (see FUnrealCanvasManifestPin
		// ::Id), and nothing that reads a kind's default surface needs one -- the ids the splice wires
		// come off the MINTED node, which has real ones.
		Facts.Name = Pin.Name;
		Facts.DataType = Pin.DataType;
		Facts.bOutput = Pin.bOutput;
		Facts.bBundle = Pin.bBundle;
		return Facts;
	}

	TArray<FPinFacts> NodePinFacts(const TSharedPtr<FJsonObject>& NodeJson)
	{
		TArray<FPinFacts> Facts;
		for (const TSharedPtr<FJsonObject>& Pin : UnrealCanvasJson::ReadObjectArray(NodeJson, TEXT("pins")))
		{
			Facts.Add(FactsFromJson(Pin));
		}
		return Facts;
	}

	TArray<FPinFacts> KindPinFacts(const FUnrealCanvasNodeKind& Kind)
	{
		TArray<FPinFacts> Facts;
		for (const FUnrealCanvasManifestPin& Pin : Kind.Pins)
		{
			Facts.Add(FactsFromManifest(Pin));
		}
		return Facts;
	}

	/** The pin entry with this id, or null. The live object, so a caller can edit it in place. */
	TSharedPtr<FJsonObject> FindPinById(const TSharedPtr<FJsonObject>& NodeJson, const FString& PinId)
	{
		for (const TSharedPtr<FJsonObject>& Pin : UnrealCanvasJson::ReadObjectArray(NodeJson, TEXT("pins")))
		{
			if (UnrealCanvasJson::ReadString(Pin, TEXT("id")) == PinId)
			{
				return Pin;
			}
		}
		return nullptr;
	}

	/** Families over a pin-facts list, in first-appearance order. The one implementation behind both
	 *  UnrealCanvasBundlePorts::FindMemberFamilies and the kind-surface test. */
	TArray<UnrealCanvasBundlePorts::FMemberFamily> FamiliesFrom(const TArray<FPinFacts>& Pins)
	{
		using namespace UnrealCanvasBundlePorts;

		TArray<FMemberFamily> Families;
		TMap<FString, int32> ByKey;
		for (const FPinFacts& Pin : Pins)
		{
			if (Pin.bOutput)
			{
				continue;
			}
			FString Stem;
			TCHAR Separator = TEXT('_');
			int32 Index = 0;
			if (!ParseMemberName(Pin.Name, Stem, Separator, Index))
			{
				continue;
			}

			// Stem AND separator: `Image 1` and `Image_1` would be two families on one node, and a key of
			// the stem alone would silently merge them and then rename half of them on the next grow.
			const FString Key = Stem + FString::Chr(Separator);
			int32 FamilyIndex = INDEX_NONE;
			if (const int32* Found = ByKey.Find(Key))
			{
				FamilyIndex = *Found;
			}
			else
			{
				FMemberFamily Family;
				Family.Stem = Stem;
				Family.Separator = Separator;
				FamilyIndex = Families.Add(MoveTemp(Family));
				ByKey.Add(Key, FamilyIndex);
			}

			// Any bundle member makes the family a bundle-merging one. A real family is homogeneous, so
			// this is only ever reading the same answer off whichever member happens to carry it.
			Families[FamilyIndex].bMemberBundle |= Pin.bBundle;
			Families[FamilyIndex].Members.Add({ Pin.Id, Pin.Name, Index });
		}

		for (FMemberFamily& Family : Families)
		{
			Family.Members.Sort([](const FMemberPin& A, const FMemberPin& B) { return A.Index < B.Index; });
		}
		return Families;
	}

	/** The feeder capability test: a bundle OUTPUT plus an indexed input family of SCALARS. Both halves
	 *  are load-bearing -- see UnrealCanvasBundlePorts::IsScalarFeeder for what each one excludes. */
	bool ScalarFeederFrom(const TArray<FPinFacts>& Pins, UnrealCanvasBundlePorts::FMemberFamily& OutFamily)
	{
		bool bBundleOutput = false;
		for (const FPinFacts& Pin : Pins)
		{
			if (Pin.bOutput && Pin.bBundle)
			{
				bBundleOutput = true;
				break;
			}
		}
		if (!bBundleOutput)
		{
			return false;
		}

		const TArray<UnrealCanvasBundlePorts::FMemberFamily> Families = FamiliesFrom(Pins);
		for (const UnrealCanvasBundlePorts::FMemberFamily& Family : Families)
		{
			if (Family.IsValid() && !Family.bMemberBundle)
			{
				OutFamily = Family;
				return true;
			}
		}
		return false;
	}

	/** The bundle output pin's id, or empty. */
	FString FindBundleOutputPinId(const TSharedPtr<FJsonObject>& NodeJson)
	{
		for (const TSharedPtr<FJsonObject>& Pin : UnrealCanvasJson::ReadObjectArray(NodeJson, TEXT("pins")))
		{
			const FPinFacts Facts = FactsFromJson(Pin);
			if (Facts.bOutput && Facts.bBundle)
			{
				return Facts.Id;
			}
		}
		return FString();
	}

	/**
	 * The append half of PlanScalarDrop: a feeder already occupies the receptacle and absorbs the drop.
	 *
	 * `Inbound` is the edge end feeding the receptacle -- so the feeder is a node the document already
	 * holds, and everything this returns is either an id off it or a pin to add to it.
	 */
	UnrealCanvasBundlePorts::FScalarDropPlan PlanAppend(const FUnrealCanvasBoardDoc& Doc, const FUnrealCanvasEdgeEnd& Inbound)
	{
		using namespace UnrealCanvasBundlePorts;

		FScalarDropPlan Plan;

		const TSharedPtr<FJsonObject> Feeder = Doc.FindNodeById(Inbound.NodeId);
		FMemberFamily Family;
		if (!Feeder.IsValid() || !IsScalarFeeder(Feeder, Family))
		{
			// Refuse rather than fall through to Create. Whatever is on the receptacle, a second feeder
			// edge into an input that takes one edge would evict it, and the user's existing references
			// would come off without anything on screen saying so.
			return Plan;
		}

		const TMap<FString, FUnrealCanvasEdgeEnd> Wired = UnrealCanvasGraphEdges::IncomingByPinId(Doc, Inbound.NodeId);
		const TOptional<int32> Cap = ResolveMemberCap(Feeder);

		for (const FMemberPin& Member : Family.Members)
		{
			if (!Wired.Contains(Member.PinId))
			{
				Plan.MemberPinId = Member.PinId;
				break;
			}
		}

		if (Plan.MemberPinId.IsEmpty())
		{
			// Every member taken. Grow one if the cap allows -- this is where the web refuses instead,
			// having kept a spare in reserve; see PlanScalarDrop's header for why the two differ here and
			// still land on the same document.
			if (Cap.IsSet() && Family.Members.Num() >= Cap.GetValue())
			{
				return Plan;
			}
			const int32 NextIndex = Family.MaxIndex() + 1;
			const TSharedPtr<FJsonObject> Grown = GrowMember(Feeder, Family);
			if (!Grown.IsValid())
			{
				return Plan;
			}
			Plan.MemberPinId = UnrealCanvasJson::ReadString(Grown, TEXT("id"));
			Plan.AppendPins.Add(Grown);
			// Into the local family too, so the spare below names itself consecutively and copies a pin
			// that is actually on the node. GrowMember is built for exactly this -- see there.
			Family.Members.Add({ Plan.MemberPinId, UnrealCanvasJson::ReadString(Grown, TEXT("name")), NextIndex });
		}

		// One trailing empty on the way out. Not tidiness: that pin is how a user drops a second
		// reference onto the feeder node directly, and it is the invariant the web's reconcile maintains,
		// so leaving the family full would also make the next reconcile grow one anyway.
		int32 FreeAfterDrop = 0;
		for (const FMemberPin& Member : Family.Members)
		{
			if (Member.PinId != Plan.MemberPinId && !Wired.Contains(Member.PinId))
			{
				++FreeAfterDrop;
			}
		}
		if (FreeAfterDrop == 0 && (!Cap.IsSet() || Family.Members.Num() < Cap.GetValue()))
		{
			if (const TSharedPtr<FJsonObject> Spare = GrowMember(Feeder, Family))
			{
				Plan.AppendPins.Add(Spare);
			}
		}

		Plan.Action = EDropAction::Append;
		Plan.FeederNodeId = Inbound.NodeId;
		return Plan;
	}

	/** The create half: mint a feeder and stamp it with the element type this drop locks it to. */
	UnrealCanvasBundlePorts::FScalarDropPlan PlanCreate(
		const FUnrealCanvasNodeKindManifest& Manifest, FName SourceType, int32 FeederX, int32 FeederY)
	{
		using namespace UnrealCanvasBundlePorts;

		FScalarDropPlan Plan;

		const FUnrealCanvasNodeKind* Kind = FindScalarFeederKind(Manifest);
		if (!Kind)
		{
			return Plan;
		}

		// Deliberately NOT gated on UnrealCanvasNodeMint::IsCreatable. A spliced node is the editor expressing
		// the user's gesture, not an entry they picked out of a palette, so "hidden from creation
		// surfaces" does not apply -- and the web reaches straight for its own factory here too.
		UnrealCanvasNodeMint::FMintedNode Minted = UnrealCanvasNodeMint::MakeNode(*Kind, FeederX, FeederY);
		if (!Minted.IsValid() || Minted.ChildCanvasIds.Num() > 0)
		{
			return Plan;
		}

		// The kind passed the capability test on its DEFAULT surface; re-asking it of the minted node is
		// what turns that into real pin ids, and it is the only place they can come from.
		FMemberFamily Family;
		const FString OutPinId = FindBundleOutputPinId(Minted.NodeJson);
		if (!IsScalarFeeder(Minted.NodeJson, Family) || OutPinId.IsEmpty())
		{
			return Plan;
		}

		// Stamp the element type the web's own type-lock resolves for this shape onto the members and the
		// output alike -- see PlanScalarDrop's header. Before the grow below, so the spare inherits it
		// from its template rather than needing a second opinion about it.
		if (!SourceType.IsNone() && SourceType != UnrealCanvasPinTypes::Any)
		{
			TSet<FString> Stamp{ OutPinId };
			for (const FMemberPin& Member : Family.Members)
			{
				Stamp.Add(Member.PinId);
			}
			for (const TSharedPtr<FJsonObject>& Pin : UnrealCanvasJson::ReadObjectArray(Minted.NodeJson, TEXT("pins")))
			{
				if (Stamp.Contains(UnrealCanvasJson::ReadString(Pin, TEXT("id"))))
				{
					Pin->SetStringField(TEXT("dataType"), SourceType.ToString());
				}
			}
		}

		Plan.MemberPinId = Family.Members[0].PinId;

		// The minted surface carries a single member and this drop fills it, so grow the same trailing
		// empty the append path maintains. Nothing to bound it against: a node this editor just minted
		// has no `_bundleCap`, and no cap in the corpus is smaller than 4.
		if (Family.Members.Num() < 2)
		{
			if (const TSharedPtr<FJsonObject> Spare = GrowMember(Minted.NodeJson, Family))
			{
				UnrealCanvasBoardEdits::AppendPin(Minted.NodeJson, Spare);
			}
		}

		Plan.Action = EDropAction::Create;
		Plan.FeederNodeJson = Minted.NodeJson;
		Plan.FeederNodeId = Minted.NodeId;
		Plan.FeederOutPinId = OutPinId;
		return Plan;
	}
}

namespace UnrealCanvasBundlePorts
{
	FString FMemberFamily::NameForIndex(int32 Index) const
	{
		return FString::Printf(TEXT("%s%s%d"), *Stem, *FString::Chr(Separator), Index);
	}

	int32 FMemberFamily::MaxIndex() const
	{
		int32 Max = 0;
		for (const FMemberPin& Member : Members)
		{
			Max = FMath::Max(Max, Member.Index);
		}
		return Max;
	}

	EStrategy ResolveStrategy(const TSharedPtr<FJsonObject>& NodeJson, const FString& PortName)
	{
		const TSharedPtr<FJsonObject>* Params = nullptr;
		if (!NodeJson.IsValid() || !NodeJson->TryGetObjectField(TEXT("params"), Params) || !Params)
		{
			return EStrategy::Inline;
		}

		const TSharedPtr<FJsonObject>* BundlePorts = nullptr;
		if ((*Params)->TryGetObjectField(TEXT("bundlePorts"), BundlePorts) && BundlePorts)
		{
			const TSharedPtr<FJsonObject>* Port = nullptr;
			if ((*BundlePorts)->TryGetObjectField(PortName, Port) && Port)
			{
				const FString Explicit = UnrealCanvasJson::ReadString(*Port, TEXT("strategy"));
				if (!Explicit.IsEmpty())
				{
					return Explicit == BoundStrategy ? EStrategy::Bound : EStrategy::Inline;
				}
			}
		}

		const FString NodeDefault = UnrealCanvasJson::ReadString(*Params, TEXT("bundleDefault"));
		if (!NodeDefault.IsEmpty())
		{
			return NodeDefault == BoundStrategy ? EStrategy::Bound : EStrategy::Inline;
		}
		return EStrategy::Inline;
	}

	bool ParseMemberName(const FString& PinName, FString& OutStem, TCHAR& OutSeparator, int32& OutIndex)
	{
		const int32 End = PinName.Len();
		int32 DigitStart = End;
		while (DigitStart > 0 && FChar::IsDigit(PinName[DigitStart - 1]))
		{
			--DigitStart;
		}
		if (DigitStart == End || End - DigitStart > MaxMemberIndexDigits)
		{
			return false;
		}
		// At least one character of stem and one of separator have to precede the digits, so index 1 is
		// the earliest a separator can sit: `_1` is not a member of anything.
		if (DigitStart < 2)
		{
			return false;
		}

		const TCHAR Separator = PinName[DigitStart - 1];
		if (Separator != TEXT('_') && Separator != TEXT(' '))
		{
			return false;
		}

		OutStem = PinName.Left(DigitStart - 1);
		OutSeparator = Separator;
		OutIndex = FCString::Atoi(*PinName.Mid(DigitStart));
		return true;
	}

	TArray<FMemberFamily> FindMemberFamilies(const TSharedPtr<FJsonObject>& NodeJson)
	{
		return FamiliesFrom(NodePinFacts(NodeJson));
	}

	bool IsBoundReceptacle(const TSharedPtr<FJsonObject>& NodeJson, const TSharedPtr<FJsonObject>& PinJson)
	{
		const FPinFacts Facts = FactsFromJson(PinJson);
		if (Facts.bOutput || !Facts.bBundle)
		{
			return false;
		}
		return ResolveStrategy(NodeJson, Facts.Name) == EStrategy::Bound;
	}

	FName ReceptacleElementType(const TSharedPtr<FJsonObject>& PinJson)
	{
		const FString DataType = UnrealCanvasJson::ReadString(PinJson, TEXT("dataType"));
		if (DataType.IsEmpty())
		{
			return NAME_None;
		}
		const FName Type(*DataType);
		return Type == UnrealCanvasPinTypes::Any ? NAME_None : Type;
	}

	bool IsScalarFeeder(const TSharedPtr<FJsonObject>& NodeJson, FMemberFamily& OutFamily)
	{
		return ScalarFeederFrom(NodePinFacts(NodeJson), OutFamily);
	}

	const FUnrealCanvasNodeKind* FindScalarFeederKind(const FUnrealCanvasNodeKindManifest& Manifest)
	{
		for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
		{
			FMemberFamily Family;
			if (ScalarFeederFrom(KindPinFacts(Kind), Family))
			{
				return &Kind;
			}
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> GrowMember(const TSharedPtr<FJsonObject>& NodeJson, const FMemberFamily& Family)
	{
		if (!NodeJson.IsValid() || !Family.IsValid())
		{
			return nullptr;
		}

		// The highest member the NODE actually has, which is not necessarily the highest the family
		// names: a caller growing twice appends the first grown pin to its own copy of the family before
		// asking again, so that member is in the family and not yet in the document. Skipping the absent
		// ones is what makes the second grow copy a real pin and still name itself consecutively.
		TSharedPtr<FJsonObject> Template;
		for (int32 Index = Family.Members.Num() - 1; Index >= 0 && !Template.IsValid(); --Index)
		{
			Template = FindPinById(NodeJson, Family.Members[Index].PinId);
		}
		if (!Template.IsValid())
		{
			return nullptr;
		}

		TSharedPtr<FJsonObject> Grown = UnrealCanvasJson::CloneObject(Template);
		Grown->SetStringField(TEXT("id"), UnrealCanvasNodeMint::NewId());
		Grown->SetStringField(TEXT("name"), Family.NameForIndex(Family.MaxIndex() + 1));
		// A stored literal belongs to the pin nobody wired, not to its successor.
		Grown->RemoveField(TEXT("value"));
		return Grown;
	}

	TOptional<int32> ResolveMemberCap(const TSharedPtr<FJsonObject>& NodeJson)
	{
		const TSharedPtr<FJsonObject>* Params = nullptr;
		if (!NodeJson.IsValid() || !NodeJson->TryGetObjectField(TEXT("params"), Params) || !Params)
		{
			return TOptional<int32>();
		}
		const TOptional<int32> Cap = UnrealCanvasJson::ReadInt(**Params, BundleCapParam);
		if (Cap.IsSet() && Cap.GetValue() >= 0)
		{
			return Cap;
		}
		return TOptional<int32>();
	}

	FScalarDropPlan PlanScalarDrop(
		const FUnrealCanvasBoardDoc& Doc,
		const FUnrealCanvasNodeKindManifest& Manifest,
		const FUnrealCanvasEdgeEnd& Source,
		const FUnrealCanvasEdgeEnd& Target,
		FName EffectiveSourceType,
		int32 FeederX,
		int32 FeederY)
	{
		FScalarDropPlan Plan;

		const TSharedPtr<FJsonObject> SourceNode = Doc.FindNodeById(Source.NodeId);
		const TSharedPtr<FJsonObject> TargetNode = Doc.FindNodeById(Target.NodeId);
		if (!SourceNode.IsValid() || !TargetNode.IsValid())
		{
			return Plan;
		}

		const TSharedPtr<FJsonObject> SourcePin = FindPinById(SourceNode, Source.PinId);
		const TSharedPtr<FJsonObject> TargetPin = FindPinById(TargetNode, Target.PinId);
		if (!SourcePin.IsValid() || !TargetPin.IsValid())
		{
			return Plan;
		}

		// The source has to be a scalar output. A bundle output is the ordinary same-arity connect the
		// caller's own path already makes, and this must not shadow it.
		const FPinFacts SourceFacts = FactsFromJson(SourcePin);
		if (!SourceFacts.bOutput || SourceFacts.bBundle)
		{
			return Plan;
		}

		// The open-arity guard, standing in for the web's `effectivePinShape` resolve. A pin that
		// declares `any` has not committed to an arity, and a routing node is what that shape means in
		// practice -- splicing a feeder into someone's reroute wiring is the wrong answer, so decline
		// and let the arity rule refuse the wire visibly. See PlanScalarDrop's header for the measured
		// scope of the difference.
		if (SourceFacts.DataType.IsNone() || SourceFacts.DataType == UnrealCanvasPinTypes::Any)
		{
			return Plan;
		}

		if (!IsBoundReceptacle(TargetNode, TargetPin))
		{
			return Plan;
		}

		// Element-type guard: what the receptacle collects has to accept what the source produces. An
		// unresolved receptacle (`any`) accepts anything, which is the wildcard both clients apply.
		const FName ElementType = ReceptacleElementType(TargetPin);
		const FName SourceType = EffectiveSourceType.IsNone() ? SourceFacts.DataType : EffectiveSourceType;
		if (!ElementType.IsNone() && !Manifest.CanConnect(SourceType, ElementType))
		{
			return Plan;
		}

		const TMap<FString, FUnrealCanvasEdgeEnd> Incoming = UnrealCanvasGraphEdges::IncomingByPinId(Doc, Target.NodeId);
		if (const FUnrealCanvasEdgeEnd* Inbound = Incoming.Find(Target.PinId))
		{
			return PlanAppend(Doc, *Inbound);
		}
		return PlanCreate(Manifest, SourceType, FeederX, FeederY);
	}

	bool CanScalarDrop(
		const FUnrealCanvasBoardDoc& Doc,
		const FUnrealCanvasNodeKindManifest& Manifest,
		const FUnrealCanvasEdgeEnd& Source,
		const FUnrealCanvasEdgeEnd& Target,
		FName EffectiveSourceType)
	{
		return PlanScalarDrop(Doc, Manifest, Source, Target, EffectiveSourceType, 0, 0).IsValid();
	}
}
