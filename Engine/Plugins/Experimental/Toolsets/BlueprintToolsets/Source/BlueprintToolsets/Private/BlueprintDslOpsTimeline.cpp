// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslOps.h"

#include "Algo/Transform.h"
#include "Curves/CurveFloat.h"
#include "Engine/Blueprint.h"
#include "Engine/TimelineTemplate.h"
#include "GraphDsl/DslNumberText.h"
#include "K2Node_Timeline.h"
#include "Kismet2/BlueprintEditorUtils.h"

// Timeline track operations behind the (tracks ...) section of a timeline statement.

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		// The timeline template behind a timeline node, or null with OutError set.
		UTimelineTemplate* TemplateOf(const UEdGraphNode* Node, UBlueprint*& OutBlueprint, FString& OutError)
		{
			const UK2Node_Timeline* Timeline = Cast<UK2Node_Timeline>(Node);
			OutBlueprint = Timeline ? FBlueprintEditorUtils::FindBlueprintForNode(Timeline) : nullptr;
			if (!Timeline || !OutBlueprint)
			{
				OutError = FString::Printf(TEXT("\"%s\" is not a timeline node of a Blueprint."), Node ? *Node->GetName() : TEXT("None"));
				return nullptr;
			}
			UTimelineTemplate* Template = OutBlueprint->FindTimelineTemplateByVariableName(Timeline->TimelineName);
			if (!Template)
			{
				OutError = FString::Printf(TEXT("The timeline node \"%s\" names the timeline \"%s\", which %s does not have; add it with AddTimeline."),
					*Timeline->GetName(), *Timeline->TimelineName.ToString(), *OutBlueprint->GetName());
			}
			return Template;
		}

		// A float as text prints it, so a key read back compares equal to the one written.
		float Canonical(float Value)
		{
			return static_cast<float>(CanonicalFloat(Value));
		}

		TArray<TPair<float, float>> KeysOf(const UCurveFloat* Curve)
		{
			TArray<TPair<float, float>> Keys;
			if (Curve)
			{
				for (const FRichCurveKey& Key : Curve->FloatCurve.GetConstRefOfKeys())
				{
					Keys.Emplace(Canonical(Key.Time), Canonical(Key.Value));
				}
			}
			return Keys;
		}

		// Display rows follow the track arrays: a removed track's row goes and later rows of its type shift down.
		void RemoveDisplayRow(UTimelineTemplate& Template, int32 TrackType, int32 TrackIndex)
		{
			for (int32 Row = 0; Row < Template.GetNumDisplayTracks(); ++Row)
			{
				const FTTTrackId Id = Template.GetDisplayTrackId(Row);
				if (Id.TrackType == TrackType && Id.TrackIndex == TrackIndex)
				{
					Template.RemoveDisplayTrack(Row);
					return;
				}
			}
		}
	}

	FBlueprintDslOpResult FBlueprintDslOps::GetTimelineTracks(const UEdGraphNode* Node, FBlueprintDslTimelineTracks& OutTracks)
	{
		FBlueprintDslOpResult Result;
		UBlueprint* Blueprint = nullptr;
		const UTimelineTemplate* Template = TemplateOf(Node, Blueprint, Result.Error);
		if (!Template)
		{
			return Result;
		}
		OutTracks = FBlueprintDslTimelineTracks();
		OutTracks.Length = Canonical(Template->TimelineLength);
		OutTracks.bLengthFromLastKeyframe = Template->LengthMode == ETimelineLengthMode::TL_LastKeyFrame;
		for (const FTTFloatTrack& Track : Template->FloatTracks)
		{
			OutTracks.FloatTracks.Add({ Track.GetTrackName().ToString(), KeysOf(Track.CurveFloat) });
		}
		for (const FTTEventTrack& Track : Template->EventTracks)
		{
			FBlueprintDslTimelineTracks::FEventTrack& Event = OutTracks.EventTracks.Add_GetRef({ Track.GetTrackName().ToString(), {} });
			for (const TPair<float, float>& Key : KeysOf(Track.CurveKeys))
			{
				Event.Times.Add(Key.Key);
			}
		}
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SetTimelineTracks(UEdGraphNode* Node, const FBlueprintDslTimelineTracks& Tracks)
	{
		FBlueprintDslOpResult Result;
		UBlueprint* Blueprint = nullptr;
		UTimelineTemplate* Template = TemplateOf(Node, Blueprint, Result.Error);
		if (!Template)
		{
			return Result;
		}
		if (!Blueprint->GeneratedClass)
		{
			Result.Error = FString::Printf(TEXT("%s has no generated class to own new timeline curves; compile it first."), *Blueprint->GetName());
			return Result;
		}

		// Names are unique across every track kind of a timeline.
		TSet<FName> Listed;
		TSet<FName> ListedFloat;
		TSet<FName> ListedEvent;
		auto CheckName = [&Result, &Listed](const FString& Name)
		{
			if (!UE::BlueprintReferences::CheckNameLength(Name, Result.Error))
			{
				return false;
			}
			const FName TrackName(*Name);
			if (Name.IsEmpty() || TrackName.IsNone())
			{
				Result.Error = TEXT("A timeline track needs a name.");
				return false;
			}
			if (Listed.Contains(TrackName))
			{
				Result.Error = FString::Printf(TEXT("(tracks ...) lists the track `%s` twice; track names are unique within a timeline."), *Name);
				return false;
			}
			Listed.Add(TrackName);
			return true;
		};
		for (const FBlueprintDslTimelineTracks::FFloatTrack& Track : Tracks.FloatTracks)
		{
			if (!CheckName(Track.Name))
			{
				return Result;
			}
			ListedFloat.Add(FName(*Track.Name));
		}
		for (const FBlueprintDslTimelineTracks::FEventTrack& Track : Tracks.EventTracks)
		{
			if (!CheckName(Track.Name))
			{
				return Result;
			}
			ListedEvent.Add(FName(*Track.Name));
		}
		// A track's pin sits beside the node's own pins (Play, Update, Direction, ...), so a track must not take one of their names.
		TSet<FName> TrackPins;
		Algo::Transform(Template->FloatTracks, TrackPins, &FTTTrackBase::GetTrackName);
		Algo::Transform(Template->EventTracks, TrackPins, &FTTTrackBase::GetTrackName);
		Algo::Transform(Template->VectorTracks, TrackPins, &FTTTrackBase::GetTrackName);
		Algo::Transform(Template->LinearColorTracks, TrackPins, &FTTTrackBase::GetTrackName);
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Listed.Contains(Pin->PinName) && !TrackPins.Contains(Pin->PinName))
			{
				Result.Error = FString::Printf(TEXT("`%s` is a pin of the timeline node itself, so a track of that name would be ambiguous; give the track another name, such as `%sTrack`."),
					*Pin->PinName.ToString(), *Pin->PinName.ToString());
				return Result;
			}
		}
		for (const FTTVectorTrack& Track : Template->VectorTracks)
		{
			if (Listed.Contains(Track.GetTrackName()))
			{
				Result.Error = FString::Printf(TEXT("`%s` is a vector track of this timeline; (tracks ...) spells float and event tracks, so give the track another name."),
					*Track.GetTrackName().ToString());
				return Result;
			}
		}
		for (const FTTLinearColorTrack& Track : Template->LinearColorTracks)
		{
			if (Listed.Contains(Track.GetTrackName()))
			{
				Result.Error = FString::Printf(TEXT("`%s` is a color track of this timeline; (tracks ...) spells float and event tracks, so give the track another name."),
					*Track.GetTrackName().ToString());
				return Result;
			}
		}

		// An external curve is an asset other timelines may play too, so its keys change only in that asset.
		auto RefuseExternal = [&Result](const TCHAR* Kind, const FString& Name, const UCurveFloat& Asset)
		{
			Result.Error = FString::Printf(TEXT("The %s track `%s` plays the curve asset %s, which other timelines may share; list the track with the asset's keys as a read shows them, and edit the asset itself to change them."),
				Kind, *Name, *Asset.GetPathName());
			return Result;
		};
		for (const FBlueprintDslTimelineTracks::FFloatTrack& Wanted : Tracks.FloatTracks)
		{
			const FName TrackName(*Wanted.Name);
			const FTTFloatTrack* Have = Template->FloatTracks.FindByPredicate([TrackName](const FTTFloatTrack& Track) { return Track.GetTrackName() == TrackName; });
			TArray<TPair<float, float>> WantedKeys;
			for (const TPair<float, float>& Key : Wanted.Keys)
			{
				WantedKeys.Emplace(Canonical(Key.Key), Canonical(Key.Value));
			}
			if (Have && Have->bIsExternalCurve && Have->CurveFloat && KeysOf(Have->CurveFloat) != WantedKeys)
			{
				return RefuseExternal(TEXT("float"), Wanted.Name, *Have->CurveFloat);
			}
		}
		for (const FBlueprintDslTimelineTracks::FEventTrack& Wanted : Tracks.EventTracks)
		{
			const FName TrackName(*Wanted.Name);
			const FTTEventTrack* Have = Template->EventTracks.FindByPredicate([TrackName](const FTTEventTrack& Track) { return Track.GetTrackName() == TrackName; });
			if (!Have || !Have->bIsExternalCurve || !Have->CurveKeys)
			{
				continue;
			}
			const TArray<TPair<float, float>> HaveKeys = KeysOf(Have->CurveKeys);
			bool bSameTimes = HaveKeys.Num() == Wanted.Times.Num();
			for (int32 Key = 0; bSameTimes && Key < HaveKeys.Num(); ++Key)
			{
				bSameTimes = HaveKeys[Key].Key == Canonical(Wanted.Times[Key]);
			}
			if (!bSameTimes)
			{
				return RefuseExternal(TEXT("event"), Wanted.Name, *Have->CurveKeys);
			}
		}

		// A write that changes nothing leaves the template and its node untouched.
		FBlueprintDslTimelineTracks Current;
		GetTimelineTracks(Node, Current);
		auto SameFloat = [](const FBlueprintDslTimelineTracks::FFloatTrack& A, const FBlueprintDslTimelineTracks::FFloatTrack& B)
		{
			return A.Name.Equals(B.Name, ESearchCase::CaseSensitive) && A.Keys == B.Keys;
		};
		const bool bSameLength = Tracks.bLengthFromLastKeyframe ? Current.bLengthFromLastKeyframe
			: !Tracks.Length.IsSet() || (Canonical(*Tracks.Length) == Current.Length.Get(0.f) && !Current.bLengthFromLastKeyframe);
		bool bUnchanged = bSameLength
			&& Tracks.FloatTracks.Num() == Current.FloatTracks.Num() && Tracks.EventTracks.Num() == Current.EventTracks.Num();
		for (int32 Index = 0; bUnchanged && Index < Tracks.FloatTracks.Num(); ++Index)
		{
			FBlueprintDslTimelineTracks::FFloatTrack Wanted = Tracks.FloatTracks[Index];
			for (TPair<float, float>& Key : Wanted.Keys)
			{
				Key = { Canonical(Key.Key), Canonical(Key.Value) };
			}
			bUnchanged = SameFloat(Wanted, Current.FloatTracks[Index]);
		}
		for (int32 Index = 0; bUnchanged && Index < Tracks.EventTracks.Num(); ++Index)
		{
			const FBlueprintDslTimelineTracks::FEventTrack& Wanted = Tracks.EventTracks[Index];
			const FBlueprintDslTimelineTracks::FEventTrack& Have = Current.EventTracks[Index];
			bUnchanged = Wanted.Name.Equals(Have.Name, ESearchCase::CaseSensitive) && Wanted.Times.Num() == Have.Times.Num();
			for (int32 Key = 0; bUnchanged && Key < Wanted.Times.Num(); ++Key)
			{
				bUnchanged = Canonical(Wanted.Times[Key]) == Have.Times[Key];
			}
		}
		if (bUnchanged)
		{
			Result.bSuccess = true;
			return Result;
		}

		Node->Modify();
		Template->Modify();
		if (Tracks.bLengthFromLastKeyframe)
		{
			Template->LengthMode = ETimelineLengthMode::TL_LastKeyFrame;
		}
		else if (Tracks.Length.IsSet())
		{
			Template->LengthMode = ETimelineLengthMode::TL_TimelineLength;
			Template->TimelineLength = *Tracks.Length;
		}
		/** The text holds only times and values: a key at a time the curve has keeps that key's interpolation and
		 *  tangents, and a new key takes the modes of the key before it (or after it, when first), as the curve editor
		 *  gives a key it adds. */
		auto SetKeys = [](UCurveFloat& Curve, const TArray<TPair<float, float>>& Keys)
		{
			TArray<TPair<float, float>> Wanted;
			for (const TPair<float, float>& Key : Keys)
			{
				Wanted.Emplace(Canonical(Key.Key), Canonical(Key.Value));
			}
			if (KeysOf(&Curve) == Wanted)
			{
				return;
			}
			// The timeline editor creates its curves without RF_Transactional, so Modify would not record them for undo.
			Curve.SetFlags(RF_Transactional);
			Curve.Modify();
			const FRichCurve Before = Curve.FloatCurve;
			FRichCurve& After = Curve.FloatCurve;
			After.Reset();
			TArray<FKeyHandle> Added;
			for (const TPair<float, float>& Key : Keys)
			{
				const FKeyHandle Handle = After.AddKey(Key.Key, Key.Value);
				const FRichCurveKey* Kept = Before.GetConstRefOfKeys().FindByPredicate([&Key](const FRichCurveKey& Have) { return Have.Time == Key.Key; });
				if (Kept)
				{
					FRichCurveKey& Rebuilt = After.GetKey(Handle);
					Rebuilt = *Kept;
					Rebuilt.Value = Key.Value;
				}
				else
				{
					Added.Add(Handle);
				}
			}
			for (const FKeyHandle Handle : Added)
			{
				FKeyHandle Neighbor = After.GetPreviousKey(Handle);
				if (!After.IsKeyHandleValid(Neighbor))
				{
					Neighbor = After.GetNextKey(Handle);
				}
				if (!After.IsKeyHandleValid(Neighbor))
				{
					continue;
				}
				const ERichCurveTangentMode TangentMode = After.GetKeyTangentMode(Neighbor);
				After.SetKeyInterpMode(Handle, After.GetKeyInterpMode(Neighbor), /*bAutoSetTangents*/ false);
				After.SetKeyTangentMode(Handle, TangentMode, /*bAutoSetTangents*/ false);
				if (TangentMode == RCTM_User || TangentMode == RCTM_Break)
				{
					// The editor starts a key with set tangents on the slope of the curve it is added to.
					constexpr float SlopeDelta = 0.001f;
					FRichCurveKey& NewKey = After.GetKey(Handle);
					const float Slope = (Before.Eval(NewKey.Time + SlopeDelta) - Before.Eval(NewKey.Time - SlopeDelta)) / (2.f * SlopeDelta);
					NewKey.ArriveTangent = Slope;
					NewKey.LeaveTangent = Slope;
				}
			}
			After.AutoSetTangents();
		};
		// New curves are public: timeline instances in a level reference them.
		auto NewCurve = [Blueprint](bool bEventCurve)
		{
			UCurveFloat* Curve = NewObject<UCurveFloat>(Blueprint->GeneratedClass, NAME_None, RF_Public | RF_Transactional);
			Curve->bIsEventCurve = bEventCurve;
			return Curve;
		};

		// Remove unlisted tracks from the back, so earlier indices stay valid; a name listed as the other kind moves to it.
		for (int32 Index = Template->FloatTracks.Num() - 1; Index >= 0; --Index)
		{
			if (!ListedFloat.Contains(Template->FloatTracks[Index].GetTrackName()))
			{
				RemoveDisplayRow(*Template, FTTTrackBase::TT_FloatInterp, Index);
				Template->FloatTracks.RemoveAt(Index);
			}
		}
		for (int32 Index = Template->EventTracks.Num() - 1; Index >= 0; --Index)
		{
			if (!ListedEvent.Contains(Template->EventTracks[Index].GetTrackName()))
			{
				RemoveDisplayRow(*Template, FTTTrackBase::TT_Event, Index);
				Template->EventTracks.RemoveAt(Index);
			}
		}

		for (const FBlueprintDslTimelineTracks::FFloatTrack& Wanted : Tracks.FloatTracks)
		{
			const FName TrackName(*Wanted.Name);
			FTTFloatTrack* Track = Template->FloatTracks.FindByPredicate([TrackName](const FTTFloatTrack& Have) { return Have.GetTrackName() == TrackName; });
			if (!Track)
			{
				FTTFloatTrack Added;
				Added.SetTrackName(TrackName, Template);
				Added.CurveFloat = NewCurve(/*bEventCurve*/ false);
				Template->AddDisplayTrack(FTTTrackId(FTTTrackBase::TT_FloatInterp, Template->FloatTracks.Num()));
				Track = &Template->FloatTracks.Add_GetRef(MoveTemp(Added));
			}
			if (!Track->CurveFloat)
			{
				Track->CurveFloat = NewCurve(/*bEventCurve*/ false);
				Track->bIsExternalCurve = false;
			}
			SetKeys(*Track->CurveFloat, Wanted.Keys);
		}
		for (const FBlueprintDslTimelineTracks::FEventTrack& Wanted : Tracks.EventTracks)
		{
			const FName TrackName(*Wanted.Name);
			FTTEventTrack* Track = Template->EventTracks.FindByPredicate([TrackName](const FTTEventTrack& Have) { return Have.GetTrackName() == TrackName; });
			if (!Track)
			{
				FTTEventTrack Added;
				Added.SetTrackName(TrackName, Template);
				Added.CurveKeys = NewCurve(/*bEventCurve*/ true);
				Template->AddDisplayTrack(FTTTrackId(FTTTrackBase::TT_Event, Template->EventTracks.Num()));
				Track = &Template->EventTracks.Add_GetRef(MoveTemp(Added));
			}
			if (!Track->CurveKeys)
			{
				Track->CurveKeys = NewCurve(/*bEventCurve*/ true);
				Track->bIsExternalCurve = false;
			}
			TArray<TPair<float, float>> Keys;
			for (const float Time : Wanted.Times)
			{
				Keys.Emplace(Time, 0.f);
			}
			SetKeys(*Track->CurveKeys, Keys);
		}

		// The node's pins follow the tracks: a float track is a data output, an event track an exec output.
		Node->ReconstructNode();
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		Result.bSuccess = true;
		return Result;
	}
}
