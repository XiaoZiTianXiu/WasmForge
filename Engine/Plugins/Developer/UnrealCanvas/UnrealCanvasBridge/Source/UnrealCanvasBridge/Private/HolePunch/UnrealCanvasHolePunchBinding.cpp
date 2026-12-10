// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasHolePunchBinding.h"

#include "HAL/IConsoleManager.h"
#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "HolePunch/UnrealCanvasPunchMediaKinds.h"
#include "HolePunch/UnrealCanvasPunchMeshViews.h"
#include "HolePunch/UnrealCanvasPunchStill.h"
#include "UnrealCanvasViewportSharedOutput.h"

#include "CodecTypeFormat.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "HAL/PlatformTime.h"
#include "IElectraCodecFactory.h"
#include "IElectraCodecFactoryModule.h"
#include "IImageWrapperModule.h"
#include "Misc/FrameRate.h"
#include "Misc/Paths.h"
#include "Misc/Variant.h"
#include "Modules/ModuleManager.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasHolePunch, Log, All);

/** Wall-clock delay applied to the overlay geometry so it stays in phase with
 *  CEF's paint→texture path (the rect channel outruns it slightly). Seconds,
 *  NOT frames/updates — invariant to editor fps and t.MaxFPS caps. Default
 *  ~half a 60Hz web frame, the empirically-good value from spike testing. */
static TAutoConsoleVariable<float> CVarUnrealCanvasHolePunchDelaySeconds(
	TEXT("UnrealCanvas.HolePunch.DelaySeconds"),
	0.008f,
	TEXT("Wall-clock delay (seconds) applied to the hole-punch overlay geometry (0.0-0.1)."));

float UUnrealCanvasHolePunchBinding::GetConfiguredDelay()
{
	return FMath::Clamp(CVarUnrealCanvasHolePunchDelaySeconds.GetValueOnGameThread(), 0.0f, 0.1f);
}

/** Parse a CSS "rgb(r, g, b)" / "rgba(r, g, b, a)" string into linear color. */
static bool ParseCssRgb(const FString& Css, FLinearColor& Out)
{
	FString Digits;
	TArray<int32> Values;
	for (const TCHAR C : Css)
	{
		if (FChar::IsDigit(C))
		{
			Digits.AppendChar(C);
		}
		else if (!Digits.IsEmpty())
		{
			Values.Add(FCString::Atoi(*Digits));
			Digits.Reset();
		}
	}
	if (!Digits.IsEmpty())
	{
		Values.Add(FCString::Atoi(*Digits));
	}
	if (Values.Num() < 3)
	{
		return false;
	}
	Out = FLinearColor::FromSRGBColor(FColor(
		static_cast<uint8>(FMath::Clamp(Values[0], 0, 255)),
		static_cast<uint8>(FMath::Clamp(Values[1], 0, 255)),
		static_cast<uint8>(FMath::Clamp(Values[2], 0, 255))));
	return true;
}

/** A number, or keys [[t, v], ...] (FUnrealCanvasPunchKeyedValue). False when the field is
 *  neither; keys that are not two finite numbers are left out. */
static bool ParseKeyedValue(const FJsonObject& Obj, const TCHAR* Field, FUnrealCanvasPunchKeyedValue& Out)
{
	const TSharedPtr<FJsonValue> Value = Obj.TryGetField(Field);
	if (!Value.IsValid())
	{
		return false;
	}
	if (Value->Type == EJson::Number)
	{
		const double Number = Value->AsNumber();
		Out.Constant = FMath::IsFinite(Number) ? Number : 1.0;
		return true;
	}
	const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
	if (!Value->TryGetArray(Keys))
	{
		return false;
	}
	constexpr int32 MaxKeys = 256;
	for (const TSharedPtr<FJsonValue>& Key : *Keys)
	{
		const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
		double Seconds = 0.0, KeyValue = 0.0;
		if (Out.Keys.Num() < MaxKeys && Key.IsValid() && Key->TryGetArray(Pair) && Pair->Num() == 2
			&& (*Pair)[0].IsValid() && (*Pair)[0]->TryGetNumber(Seconds) && FMath::IsFinite(Seconds)
			&& (*Pair)[1].IsValid() && (*Pair)[1]->TryGetNumber(KeyValue) && FMath::IsFinite(KeyValue))
		{
			Out.Keys.Add(FUnrealCanvasPunchKeyedValue::FKey{Seconds, KeyValue});
		}
	}
	Out.Keys.StableSort([](const FUnrealCanvasPunchKeyedValue::FKey& A, const FUnrealCanvasPunchKeyedValue::FKey& B)
	{
		return A.Seconds < B.Seconds;
	});
	return true;
}

/** The media fields every surface can carry, the primary and each extra one:
 *  its key, autoplay, zoom ({"s":scale,"x":px,"y":px}), a preview's plan, its
 *  trim window ({"start":s,"end":s}), its sync group and offset, its timeline
 *  window ({"start":s,"end":s}), opacity and volume, the
 *  rounded corners of a surface the punch covers to its edges, and the page's
 *  boxes over it ([{"x","y","w","h"}] in CSS pixels from its top left
 *  corner), which need its size parsed first. */
static void ParseMediaSurfaceFields(const FJsonObject& Obj, FUnrealCanvasHolePunchRect& Out)
{
	double CornerRadius = 0.0;
	FString CornerBg;
	if (Obj.TryGetNumberField(TEXT("radius"), CornerRadius) && CornerRadius > 0.0
		&& Obj.TryGetStringField(TEXT("cornerBg"), CornerBg) && ParseCssRgb(CornerBg, Out.CornerColor))
	{
		Out.CornerRadius = static_cast<float>(CornerRadius);
		Out.bHasCornerColor = true;
	}
	Obj.TryGetStringField(TEXT("key"), Out.Key);
	Obj.TryGetBoolField(TEXT("autoplay"), Out.bAutoplay);
	Obj.TryGetStringField(TEXT("plan"), Out.Plan);
	Obj.TryGetStringField(TEXT("group"), Out.Group);
	if (!Obj.TryGetNumberField(TEXT("offset"), Out.Offset) || !FMath::IsFinite(Out.Offset))
	{
		Out.Offset = 0.0;
	}
	const TSharedPtr<FJsonObject>* Range = nullptr;
	if (Obj.TryGetObjectField(TEXT("range"), Range))
	{
		(*Range)->TryGetNumberField(TEXT("start"), Out.RangeStart);
		(*Range)->TryGetNumberField(TEXT("end"), Out.RangeEnd);
	}
	const TSharedPtr<FJsonObject>* Window = nullptr;
	if (Obj.TryGetObjectField(TEXT("window"), Window)
		&& (*Window)->TryGetNumberField(TEXT("start"), Out.WindowStart) && FMath::IsFinite(Out.WindowStart)
		&& (*Window)->TryGetNumberField(TEXT("end"), Out.WindowEnd) && FMath::IsFinite(Out.WindowEnd))
	{
		Out.bHasWindow = true;
	}
	ParseKeyedValue(Obj, TEXT("opacity"), Out.Opacity);
	FUnrealCanvasPunchKeyedValue Volume;
	if (ParseKeyedValue(Obj, TEXT("volume"), Volume))
	{
		Out.Volume = MoveTemp(Volume);
	}
	const TSharedPtr<FJsonObject>* Zoom = nullptr;
	if (Obj.TryGetObjectField(TEXT("zoom"), Zoom))
	{
		double Scale = 1.0, X = 0.0, Y = 0.0;
		(*Zoom)->TryGetNumberField(TEXT("s"), Scale);
		(*Zoom)->TryGetNumberField(TEXT("x"), X);
		(*Zoom)->TryGetNumberField(TEXT("y"), Y);
		Out.ZoomScale = FMath::Clamp(static_cast<float>(Scale), 0.01f, 64.0f);
		Out.ZoomOffset = FVector2D(X, Y);
	}
	const TArray<TSharedPtr<FJsonValue>>* Covers = nullptr;
	if (Obj.TryGetArrayField(TEXT("covers"), Covers) && Out.Size.X > 0.0 && Out.Size.Y > 0.0)
	{
		constexpr int32 MaxCovers = 16;
		for (const TSharedPtr<FJsonValue>& Value : *Covers)
		{
			const TSharedPtr<FJsonObject>* Box = nullptr;
			double X = 0.0, Y = 0.0, W = 0.0, H = 0.0;
			if (Out.Covers.Num() < MaxCovers && Value.IsValid() && Value->TryGetObject(Box)
				&& (*Box)->TryGetNumberField(TEXT("x"), X) && (*Box)->TryGetNumberField(TEXT("y"), Y)
				&& (*Box)->TryGetNumberField(TEXT("w"), W) && (*Box)->TryGetNumberField(TEXT("h"), H)
				&& FMath::IsFinite(X) && FMath::IsFinite(Y) && FMath::IsFinite(W) && FMath::IsFinite(H) && W > 0.0 && H > 0.0)
			{
				Out.Covers.Emplace(FVector2f(FVector2D(X, Y) / Out.Size), FVector2f(FVector2D(X + W, Y + H) / Out.Size));
			}
		}
	}
}

/** Three numbers in a JSON array field, as a camera's location or rotation is sent. */
static bool TryGetTripleField(const FJsonObject& Obj, const TCHAR* Field, double (&Out)[3])
{
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Obj.TryGetArrayField(Field, Values) || Values->Num() != 3)
	{
		return false;
	}
	for (int32 Index = 0; Index < 3; ++Index)
	{
		if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetNumber(Out[Index]) || !FMath::IsFinite(Out[Index]))
		{
			return false;
		}
	}
	return true;
}

/** The page's camera for the content (`cam`: {"loc","rot","look"}), all or nothing. */
static void ParseCamera(const FJsonObject& Obj, FUnrealCanvasHolePunchRect& Out)
{
	const TSharedPtr<FJsonObject>* Camera = nullptr;
	double Location[3];
	double Rotation[3];
	double LookAt[3];
	if (!Obj.TryGetObjectField(TEXT("cam"), Camera)
		|| !TryGetTripleField(**Camera, TEXT("loc"), Location)
		|| !TryGetTripleField(**Camera, TEXT("rot"), Rotation)
		|| !TryGetTripleField(**Camera, TEXT("look"), LookAt))
	{
		return;
	}
	Out.bHasCamera = true;
	Out.CameraLocation = FVector(Location[0], Location[1], Location[2]);
	Out.CameraRotation = FRotator(Rotation[0], Rotation[1], Rotation[2]);
	Out.CameraLookAt = FVector(LookAt[0], LookAt[1], LookAt[2]);
}

/** The camera of the page's view standing in for this one (`standInCam`: {"loc","look"}), all or nothing. */
static void ParseStandInCamera(const FJsonObject& Obj, FUnrealCanvasHolePunchRect& Out)
{
	const TSharedPtr<FJsonObject>* Camera = nullptr;
	double Location[3];
	double LookAt[3];
	if (!Obj.TryGetObjectField(TEXT("standInCam"), Camera)
		|| !TryGetTripleField(**Camera, TEXT("loc"), Location)
		|| !TryGetTripleField(**Camera, TEXT("look"), LookAt))
	{
		return;
	}
	Out.bHasStandInCamera = true;
	Out.StandInCameraLocation = FVector(Location[0], Location[1], Location[2]);
	Out.StandInCameraLookAt = FVector(LookAt[0], LookAt[1], LookAt[2]);
}

TOptional<FUnrealCanvasPunchLight> FUnrealCanvasPunchLight::Parse(const FJsonObject& Obj)
{
	const TSharedPtr<FJsonObject>* Light = nullptr;
	double Intensity = 0.0;
	double Yaw = 0.0;
	double Pitch = 0.0;
	if (!Obj.TryGetObjectField(TEXT("light"), Light)
		|| !(*Light)->TryGetNumberField(TEXT("intensity"), Intensity) || !FMath::IsFinite(Intensity)
		|| !(*Light)->TryGetNumberField(TEXT("yaw"), Yaw) || !FMath::IsFinite(Yaw)
		|| !(*Light)->TryGetNumberField(TEXT("pitch"), Pitch) || !FMath::IsFinite(Pitch))
	{
		return {};
	}
	FUnrealCanvasPunchLight Out;
	Out.Key.Intensity = static_cast<float>(FMath::Clamp(Intensity, 0.0, 20.0));
	Out.Key.Yaw = static_cast<float>(FMath::Clamp(Yaw, -180.0, 180.0));
	Out.Key.Pitch = static_cast<float>(FMath::Clamp(Pitch, -90.0, 90.0));
	(*Light)->TryGetBoolField(TEXT("floor"), Out.bFloor);
	return Out;
}

static TArray<TSharedPtr<FJsonValue>> MakeTripleValue(double X, double Y, double Z)
{
	return { MakeShared<FJsonValueNumber>(X), MakeShared<FJsonValueNumber>(Y), MakeShared<FJsonValueNumber>(Z) };
}

void UUnrealCanvasHolePunchBinding::SetRect(const FString& RectJson)
{
	TSharedPtr<FJsonObject> Obj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RectJson);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
	{
		UE_LOGF(LogUnrealCanvasHolePunch, Warning, "Unparseable rect payload: %ls", *RectJson.Left(256));
		return;
	}

	FUnrealCanvasHolePunchRect R;
	R.Pos.X = Obj->GetNumberField(TEXT("x"));
	R.Pos.Y = Obj->GetNumberField(TEXT("y"));
	R.Size.X = Obj->GetNumberField(TEXT("w"));
	R.Size.Y = Obj->GetNumberField(TEXT("h"));
	R.Dpr = static_cast<float>(Obj->GetNumberField(TEXT("dpr")));
	R.Seq = static_cast<int64>(Obj->GetNumberField(TEXT("seq")));
	R.bVisible = Obj->GetBoolField(TEXT("vis"));
	R.ReceivedAt = FPlatformTime::Seconds();
	R.ReceivedFrame = GFrameCounter;

	FString Bg;
	if (Obj->TryGetStringField(TEXT("bg"), Bg) && !Bg.IsEmpty())
	{
		R.bHasBg = ParseCssRgb(Bg, R.BgColor);
	}
	Obj->TryGetStringField(TEXT("view"), R.View);
	Obj->TryGetStringField(TEXT("file"), R.File);
	Obj->TryGetStringField(TEXT("hash"), R.Hash);
	Obj->TryGetStringField(TEXT("src"), R.SrcFile);
	Obj->TryGetBoolField(TEXT("maxed"), R.bMaximized);
	Obj->TryGetBoolField(TEXT("recenter"), R.bRecenter);
	Obj->TryGetStringField(TEXT("file2"), R.File2);
	Obj->TryGetStringField(TEXT("hash2"), R.Hash2);
	Obj->TryGetStringField(TEXT("mode"), R.Mode);
	Obj->TryGetStringField(TEXT("nav"), R.Nav);
	Obj->TryGetStringField(TEXT("link"), R.Link);
	Obj->TryGetStringField(TEXT("label"), R.Label);
	ParseMediaSurfaceFields(*Obj, R);
	ParseCamera(*Obj, R);
	ParseStandInCamera(*Obj, R);
	R.Light = FUnrealCanvasPunchLight::Parse(*Obj);

	TArray<FUnrealCanvasHolePunchRect> NewSurfaces;
	const TArray<TSharedPtr<FJsonValue>>* Extra = nullptr;
	if (Obj->TryGetArrayField(TEXT("extra"), Extra))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Extra)
		{
			const TSharedPtr<FJsonObject>* SurfaceObj = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(SurfaceObj))
			{
				continue;
			}
			FUnrealCanvasHolePunchRect& Surface = NewSurfaces.AddDefaulted_GetRef();
			Surface.Pos = FVector2D((*SurfaceObj)->GetNumberField(TEXT("x")), (*SurfaceObj)->GetNumberField(TEXT("y")));
			Surface.Size = FVector2D((*SurfaceObj)->GetNumberField(TEXT("w")), (*SurfaceObj)->GetNumberField(TEXT("h")));
			(*SurfaceObj)->TryGetBoolField(TEXT("vis"), Surface.bVisible);
			(*SurfaceObj)->TryGetStringField(TEXT("view"), Surface.View);
			(*SurfaceObj)->TryGetStringField(TEXT("file"), Surface.File);
			(*SurfaceObj)->TryGetStringField(TEXT("hash"), Surface.Hash);
			(*SurfaceObj)->TryGetStringField(TEXT("src"), Surface.SrcFile);
			(*SurfaceObj)->TryGetStringField(TEXT("mode"), Surface.Mode);
			(*SurfaceObj)->TryGetStringField(TEXT("nav"), Surface.Nav);
			(*SurfaceObj)->TryGetStringField(TEXT("link"), Surface.Link);
			(*SurfaceObj)->TryGetStringField(TEXT("label"), Surface.Label);
			ParseMediaSurfaceFields(**SurfaceObj, Surface);
			Surface.Dpr = R.Dpr;
			Surface.bRecenter = R.bRecenter;
			Surface.Seq = R.Seq;
			Surface.ReceivedAt = R.ReceivedAt;
			Surface.ReceivedFrame = R.ReceivedFrame;
		}
	}
	double Wipe = 0.5;
	if (Obj->TryGetNumberField(TEXT("wipe"), Wipe))
	{
		R.Wipe = FMath::Clamp(static_cast<float>(Wipe), 0.0f, 1.0f);
	}

	bool bContentChanged = false;
	bool bLightChanged = false;
	{
		FScopeLock ScopeLock(&Lock);

		if (R.bVisible && !Latest.bVisible)
		{
			VisibleSinceAt = R.ReceivedAt;
		}
		bLightChanged = !(R.Light == Latest.Light);

		// Low-frequency diagnostic: content identity transitions are the
		// events every punch bug reduces to — log them all.
		if (R.File != Latest.File || R.View != Latest.View || R.Hash != Latest.Hash)
		{
			bContentChanged = true;
			UE_LOGF(LogUnrealCanvasHolePunch, Log, "content change: '%ls|%ls|%ls' -> '%ls|%ls|%ls' (seq %lld)",
				*Latest.View, *Latest.File, *Latest.Hash.Left(12), *R.View, *R.File, *R.Hash.Left(12), R.Seq);
		}

		// Cadence stats: compare the logged Hz against the probe's JS-side
		// status().sendHz. A persistent gap = frames queuing in the IPC hop.
		if (CadenceWindowStart == 0.0)
		{
			CadenceWindowStart = R.ReceivedAt;
		}
		if (++CadenceCount >= LogEveryN)
		{
			const double Elapsed = R.ReceivedAt - CadenceWindowStart;
			UE_LOGF(LogUnrealCanvasHolePunch, Log, "receive cadence: %.1f Hz over %d frames (seq %lld)",
				Elapsed > 0.0 ? CadenceCount / Elapsed : 0.0, CadenceCount, R.Seq);
			CadenceWindowStart = R.ReceivedAt;
			CadenceCount = 0;
		}

		// A switch announced with {"op":"carry"}: readiness moves to the new
		// signature without restarting the reveal, or the maximized curtain
		// would drop over the picture the media tier is holding.
		// Only the 2D media tier holds a picture across a switch, and it does so
		// whenever the old signature was ready (it had reported its file).
		if (bContentChanged && !CarryFiles.IsEmpty() && R.ReceivedAt - CarryAt < CarryAnnounceSeconds
			&& FUnrealCanvasPunchMediaKinds::Contains(R.View) && R.View == Latest.View
			&& CarryFiles.ContainsByPredicate([&R](const FString& F) { return FPaths::IsSamePath(F, R.File); })
			&& !ContentReadySig.IsEmpty() && ContentReadySig == MakeSignature(Latest))
		{
			ContentReadySig = MakeSignature(R);
			UE_LOGF(LogUnrealCanvasHolePunch, Log, "content change keeps content-ready (announced carry)");
		}
		// A carry announces the next switch only, matched or not, the same rule
		// the media tier applies to its own copy.
		if (bContentChanged)
		{
			CarryFiles.Reset();
		}

		Latest = R;
		SurfaceSlots.Assign(NewSurfaces, R.ReceivedAt);
		Surfaces = MoveTemp(NewSurfaces);
		Ring[WriteCount % RingSize] = R;
		SurfaceRing[WriteCount % RingSize] = Surfaces;
		++WriteCount;
	}
	PruneLinkCameras();
	PruneSyncGroups();

	// Outside the lock: the handler runs cache resolves / component swaps.
	if (bContentChanged)
	{
		OnContentChanged.Broadcast();
	}
	if (bLightChanged)
	{
		OnLightChanged.Broadcast();
	}
}

void UUnrealCanvasHolePunchBinding::GetFrame(FWebJSResponse Response)
{
	// Game thread (CEF dispatch). Answered when the capture finishes.
	RequestFrame([Response](const FString& Frame) { Response.Success(Frame); });
}

void UUnrealCanvasHolePunchBinding::RequestFrame(TFunction<void(const FString&)> Done)
{
	// Whichever tier owns the current view answers, with a JPEG data URL. No capture flash, no disk.
	const FString View = GetLatest().View;
	const FUnrealCanvasHolePunchFrameHandler& Handler =
		FUnrealCanvasPunchMediaKinds::Contains(View) ? MediaFrameHandler : FrameHandler;
	if (Handler.IsBound())
	{
		Handler.Execute(MoveTemp(Done));
	}
	else
	{
		Done(FString());
	}
}

void UUnrealCanvasHolePunchBinding::RenderStill(const FString& RequestJson, FWebJSResponse Response)
{
	// Game thread (CEF dispatch). Answered once the content is converted and drawn, seconds later for a new mesh.
	FUnrealCanvasPunchStillRequest Request;
	if (!FUnrealCanvasPunchStillRequest::Parse(RequestJson, Request))
	{
		Response.Success(TEXT("{\"error\":\"The request names no content.\"}"));
		return;
	}
	UE::UnrealCanvas::PunchStill::Render(Request, [Response](const FString& Result) { Response.Success(Result); });
}

FString UUnrealCanvasHolePunchBinding::MediaControl(const FString& CommandJson)
{
	// Game thread (CEF dispatch). Parsed only when it can matter: the
	// transport polls this many times a second.
	TSharedPtr<FJsonObject> Command;
	if (CommandJson.Contains(TEXT("\"key\"")) || CommandJson.Contains(TEXT("\"carry\"")) || CommandJson.Contains(TEXT("\"group\"")))
	{
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(CommandJson), Command);
	}

	// A sync group is driven as a whole, never through one of its surfaces.
	FString GroupOp;
	if (Command.IsValid() && Command->TryGetStringField(TEXT("op"), GroupOp) && GroupOp == TEXT("group"))
	{
		return RunGroupControl(*Command);
	}

	// A command naming a surface goes to the tier that shows it. One whose
	// surface is not punched now gets no answer, so a player that lost the
	// punch to another surface does not drive that surface's clip.
	const FUnrealCanvasHolePunchRect Primary = GetLatest();
	FString Key;
	if (Command.IsValid() && Command->TryGetStringField(TEXT("key"), Key) && !Key.IsEmpty())
	{
		if (Key != Primary.Key)
		{
			for (const FUnrealCanvasHolePunchRect& Surface : GetSurfaces())
			{
				if (Surface.Key == Key && FUnrealCanvasPunchMediaKinds::Contains(Surface.View))
				{
					return RunMediaControl(Surface.SurfaceSlot, CommandJson);
				}
			}
			return FString();
		}
		// The primary has left video (a mesh now): its media tier has nothing.
		if (!FUnrealCanvasPunchMediaKinds::Contains(Primary.View))
		{
			return FString();
		}
	}

	// An announced switch of the primary, for SetRect. An extra surface's
	// carry is its own tier's business (routed above).
	FString Op;
	if (Command.IsValid() && Command->TryGetStringField(TEXT("op"), Op) && Op == TEXT("carry"))
	{
		TArray<FString> Files;
		Command->TryGetStringArrayField(TEXT("files"), Files);
		UE_LOGF(LogUnrealCanvasHolePunch, Log, "carry announced for %d file(s)", Files.Num());
		FScopeLock ScopeLock(&Lock);
		CarryFiles = MoveTemp(Files);
		CarryAt = FPlatformTime::Seconds();
	}

	FString State = RunMediaControl(0, CommandJson);

	// A wipe's second clip takes the same command, and its state rides along
	// under "b" so the web can tell when both sides are ready or on a TMV. A
	// Merge preview's still foreground has no player to ask.
	if (!Primary.File2.IsEmpty() && !HasStillForeground(Primary))
	{
		const FString StateB = RunMediaControl(1, CommandJson);
		if (State.EndsWith(TEXT("}")) && !StateB.IsEmpty())
		{
			State = State.LeftChop(1) + TEXT(",\"b\":") + StateB + TEXT("}");
		}
	}
	return State;
}

FString UUnrealCanvasHolePunchBinding::RunMediaControl(int32 Slot, const FString& CommandJson) const
{
	const FUnrealCanvasHolePunchMediaControlHandler* Handler = MediaControlHandlers.Find(Slot);
	return Handler && Handler->IsBound() ? Handler->Execute(CommandJson) : FString();
}

UUnrealCanvasHolePunchBinding::FGroupMembers UUnrealCanvasHolePunchBinding::GetGroupMembers(const FString& Group) const
{
	FGroupMembers Out;
	if (Group.IsEmpty())
	{
		return Out;
	}
	// Slot 1, a wipe's B side, follows slot 0 and is never a member.
	FScopeLock ScopeLock(&Lock);
	auto Add = [&Out, &Group](const FUnrealCanvasHolePunchRect& R, int32 Slot)
	{
		if (R.Group == Group && FUnrealCanvasPunchMediaKinds::Contains(R.View))
		{
			Out.Add(FGroupMember{Slot, R.Key, R.Offset, R.bHasWindow, R.WindowStart, R.WindowEnd});
		}
	};
	Add(Latest, 0);
	for (const FUnrealCanvasHolePunchRect& Surface : Surfaces)
	{
		Add(Surface, Surface.SurfaceSlot);
	}
	return Out;
}

/** The members' slots, as the group counts them. */
static TArray<int32, TInlineAllocator<16>> SlotsOf(const UUnrealCanvasHolePunchBinding::FGroupMembers& Members)
{
	TArray<int32, TInlineAllocator<16>> Slots;
	for (const UUnrealCanvasHolePunchBinding::FGroupMember& Member : Members)
	{
		Slots.Add(Member.Slot);
	}
	return Slots;
}

/** Runs the group up to Now for the members. One with a window whose tier has not reported yet
 *  stands in with the rect's window (FUnrealCanvasPunchSyncGroup::ExpectMember). */
static FUnrealCanvasPunchSyncGroup::FClock AdvanceGroup(FUnrealCanvasPunchSyncGroup& Group,
	const UUnrealCanvasHolePunchBinding::FGroupMembers& Members, double Now)
{
	for (const UUnrealCanvasHolePunchBinding::FGroupMember& Member : Members)
	{
		if (Member.bHasWindow)
		{
			Group.ExpectMember(Member.Slot, Member.WindowStart, Member.WindowEnd);
		}
	}
	return Group.Advance(Now, SlotsOf(Members));
}

FUnrealCanvasPunchSyncGroup& UUnrealCanvasHolePunchBinding::FindOrAddSyncGroup(const FString& Id)
{
	if (FUnrealCanvasPunchSyncGroup* Existing = SyncGroups.Find(Id))
	{
		return *Existing;
	}
	UE_LOGF(LogUnrealCanvasHolePunch, Log, "sync group '%ls' formed", *Id);
	FUnrealCanvasPunchSyncGroup& Added = SyncGroups.Add(Id, FUnrealCanvasPunchSyncGroup(Id));
	Added.LastNamedAt = FPlatformTime::Seconds();
	return Added;
}

bool UUnrealCanvasHolePunchBinding::GetGroupClock(const FString& Group, FUnrealCanvasPunchSyncGroup::FClock& Out)
{
	const FGroupMembers Members = GetGroupMembers(Group);
	if (Members.IsEmpty())
	{
		return false;
	}
	Out = AdvanceGroup(FindOrAddSyncGroup(Group), Members, FPlatformTime::Seconds());
	return true;
}

bool UUnrealCanvasHolePunchBinding::PeekGroupClock(const FString& Group, FUnrealCanvasPunchSyncGroup::FClock& Out) const
{
	const FUnrealCanvasPunchSyncGroup* Found = SyncGroups.Find(Group);
	if (!Found)
	{
		return false;
	}
	Out = Found->Peek(FPlatformTime::Seconds());
	return true;
}

void UUnrealCanvasHolePunchBinding::ReportGroupMember(const FString& Group, int32 Slot, const FUnrealCanvasPunchSyncGroup::FReport& Report)
{
	if (FUnrealCanvasPunchSyncGroup* Found = SyncGroups.Find(Group))
	{
		Found->Report(Slot, Report);
	}
}

void UUnrealCanvasHolePunchBinding::ForgetGroupMember(int32 Slot, uint64 Client)
{
	for (TPair<FString, FUnrealCanvasPunchSyncGroup>& Pair : SyncGroups)
	{
		Pair.Value.Forget(Slot, Client);
	}
}

void UUnrealCanvasHolePunchBinding::PruneSyncGroups()
{
	TSet<FString> Named;
	{
		FScopeLock ScopeLock(&Lock);
		auto Note = [&Named](const FUnrealCanvasHolePunchRect& R)
		{
			if (!R.Group.IsEmpty() && FUnrealCanvasPunchMediaKinds::Contains(R.View))
			{
				Named.Add(R.Group);
			}
		};
		Note(Latest);
		for (const FUnrealCanvasHolePunchRect& Surface : Surfaces)
		{
			Note(Surface);
		}
	}
	const double Now = FPlatformTime::Seconds();
	for (const FString& Id : Named)
	{
		FindOrAddSyncGroup(Id).LastNamedAt = Now;
	}
	for (auto It = SyncGroups.CreateIterator(); It; ++It)
	{
		if (!Named.Contains(It.Key()) && Now - It.Value().LastNamedAt > SurfaceGraceSeconds)
		{
			UE_LOGF(LogUnrealCanvasHolePunch, Log, "sync group '%ls' dropped: no surface names it", *It.Key());
			It.RemoveCurrent();
		}
	}
}

FString UUnrealCanvasHolePunchBinding::RunGroupControl(const FJsonObject& Command)
{
	FString Id;
	FString Action;
	Command.TryGetStringField(TEXT("group"), Id);
	Command.TryGetStringField(TEXT("action"), Action);
	if (Id.IsEmpty())
	{
		return FString();
	}

	const FGroupMembers Members = GetGroupMembers(Id);
	const double Now = FPlatformTime::Seconds();
	const bool bChange = Action == TEXT("play") || Action == TEXT("pause") || Action == TEXT("seek");

	// A state query (the web polls it) changes nothing: the clock as it stands.
	// Running it here with the members of the moment would let a payload that
	// drops the surfaces for a frame or two stop the clock. Any other action is
	// read the same way.
	if (!bChange)
	{
		const FUnrealCanvasPunchSyncGroup* Found = SyncGroups.Find(Id);
		return Found && !Members.IsEmpty() ? GroupStateJson(Id, *Found, Found->Peek(Now), Members) : FString();
	}

	// Kept even when no surface names the group yet, for SurfaceGraceSeconds, so a
	// play sent just before the rect that names the group still applies. The
	// members' own ticks run the clock (Advance changes nothing without members).
	FUnrealCanvasPunchSyncGroup* Group = &FindOrAddSyncGroup(Id);

	// Brought up to now first, so a pause stops it where it is.
	AdvanceGroup(*Group, Members, Now);

	// A timeline's length and end, kept until a command changes them.
	double Length = 0.0;
	if (Command.TryGetNumberField(TEXT("length"), Length))
	{
		Group->SetLength(Length, Now);
	}
	bool bLoop = true;
	if (Command.TryGetBoolField(TEXT("loop"), bLoop))
	{
		Group->SetLooping(bLoop);
	}

	if (Action == TEXT("play"))
	{
		Group->Play(Now);
	}
	else if (Action == TEXT("pause"))
	{
		Group->Pause(Now);
	}
	else if (Action == TEXT("seek"))
	{
		// Frame maths stays on the web side: a frame step arrives as a seek to a time.
		double Seconds = 0.0;
		if (Command.TryGetNumberField(TEXT("time"), Seconds) && FMath::IsFinite(Seconds))
		{
			Group->Seek(Seconds, Now);
		}
	}
	UE_LOGF(LogUnrealCanvasHolePunch, Log, "sync group '%ls' %ls (%d member(s))", *Id, *Action, Members.Num());
	const FUnrealCanvasPunchSyncGroup::FClock Clock = AdvanceGroup(*Group, Members, Now);
	return Members.IsEmpty() ? FString() : GroupStateJson(Id, *Group, Clock, Members);
}

FString UUnrealCanvasHolePunchBinding::GroupStateJson(const FString& Id, const FUnrealCanvasPunchSyncGroup& Group,
	const FUnrealCanvasPunchSyncGroup::FClock& Clock, const FGroupMembers& Members) const
{
	const TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
	State->SetStringField(TEXT("group"), Id);
	State->SetNumberField(TEXT("time"), Clock.Time);
	State->SetBoolField(TEXT("playing"), Group.IsPlaying());
	State->SetBoolField(TEXT("running"), Clock.Phase == FUnrealCanvasPunchSyncGroup::EPhase::Running);
	State->SetNumberField(TEXT("length"), Group.GetLength());
	State->SetBoolField(TEXT("ready"), Group.AreMembersReady());

	// One call for every member, each one's state from its own tier, as a
	// command naming its key would answer.
	TArray<TSharedPtr<FJsonValue>> MemberStates;
	TArray<TSharedPtr<FJsonValue>> FailedKeys;
	const FString StateCommand = TEXT("{\"op\":\"state\"}");
	for (const FGroupMember& Member : Members)
	{
		TSharedPtr<FJsonObject> MemberState;
		const FString Json = RunMediaControl(Member.Slot, StateCommand);
		if (Json.IsEmpty() || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), MemberState) || !MemberState.IsValid())
		{
			// No tier yet for this surface.
			MemberState = MakeShared<FJsonObject>();
			MemberState->SetBoolField(TEXT("ready"), false);
		}
		const FUnrealCanvasPunchSyncGroup::FReport* Report = Group.FindReport(Member.Slot);
		bool bFailed = false;
		MemberState->TryGetBoolField(TEXT("failed"), bFailed);
		bFailed = bFailed || (Report && Report->bFailed);
		MemberState->SetStringField(TEXT("key"), Member.Key);
		MemberState->SetNumberField(TEXT("offset"), Member.Offset);
		MemberState->SetBoolField(TEXT("failed"), bFailed);
		MemberStates.Add(MakeShared<FJsonValueObject>(MemberState));
		if (bFailed)
		{
			FailedKeys.Add(MakeShared<FJsonValueString>(Member.Key));
		}
	}
	State->SetArrayField(TEXT("members"), MemberStates);
	State->SetArrayField(TEXT("failedKeys"), FailedKeys);

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(State, Writer);
	return Out;
}

void UUnrealCanvasHolePunchBinding::Focus()
{
	// Game thread (CEF dispatch).
	OnFocusRequested.Broadcast();
}

FString UUnrealCanvasHolePunchBinding::GetViewKinds()
{
	// Registered conversion kinds + the uasset reference view (which displays
	// through the handler pool and needs no conversion) + the 2D media tier's
	// kinds, which resolve through a UMediaPlayer rather than the cache.
	FString Json = TEXT("[\"uasset\"");
	for (const FString& Kind : UUnrealCanvasAssetConversionCache::GetRegisteredKinds())
	{
		Json += FString::Printf(TEXT(",\"%s\""), *Kind);
	}
	for (const FString& Kind : FUnrealCanvasPunchMediaKinds::Get())
	{
		// Without SharedMemoryMedia on this RHI a live picture would never open, so the page keeps its own.
		if (Kind == FUnrealCanvasPunchMediaKinds::LiveViewKind && !FUnrealCanvasViewportSharedOutput::IsSupported())
		{
			continue;
		}
		Json += FString::Printf(TEXT(",\"%s\""), *Kind);
	}
	Json += TEXT("]");
	return Json;
}

FString UUnrealCanvasHolePunchBinding::GetViewExtensions()
{
	TArray<FString> Entries;
	for (const FString& Kind : UUnrealCanvasAssetConversionCache::GetRegisteredKinds())
	{
		if (const FUnrealCanvasConversionKindDesc* Desc = UUnrealCanvasAssetConversionCache::FindConversionKind(Kind))
		{
			for (const FString& Extension : Desc->Extensions)
			{
				Entries.Add(FString::Printf(TEXT("\"%s.%s\""), *Kind, *Extension));
			}
		}
	}
	return TEXT("[") + FString::Join(Entries, TEXT(",")) + TEXT("]");
}

FString UUnrealCanvasHolePunchBinding::GetVideoDecoders()
{
	IElectraCodecFactoryModule* CodecFactory = FModuleManager::Get().GetModulePtr<IElectraCodecFactoryModule>(TEXT("ElectraCodecFactory"));
	if (!CodecFactory)
	{
		return TEXT("null");
	}

	// What the video generators deliver: H.264 High profile, 1080p30. The
	// platform decoders match on the sample entry, profile, level, size and
	// rate, never on codec-specific data, so none is given.
	Electra::FCodecTypeFormat::FVideo Video;
	Video.Width = 1920;
	Video.Height = 1080;
	Video.FrameRate = FFrameRate(30, 1);
	Video.Profile.Profile = 100;
	Video.Profile.Level = 40;
	Electra::FCodecTypeFormat H264;
	H264.Type = Electra::FCodecTypeFormat::EType::Video;
	H264.FourCC = (uint32('a') << 24) | (uint32('v') << 16) | (uint32('c') << 8) | uint32('1');
	H264.Properties.Set<Electra::FCodecTypeFormat::FVideo>(Video);

	TMap<FString, FVariant> FormatInfo;
	const bool bDecodesH264 = CodecFactory->GetBestDecoderFactoryForFormat(FormatInfo, H264, TMap<FString, FVariant>()).IsValid();
	UE_CLOGF(!bDecodesH264, LogUnrealCanvasHolePunch, Warning,
		"Electra has no H.264 decoder, so the punch cannot play generated videos. On Linux the editor needs libav (Engine/Source/ThirdParty/libav/README).");
	return bDecodesH264 ? TEXT("[\"h264\"]") : TEXT("[]");
}

FString UUnrealCanvasHolePunchBinding::GetPunchFeatures()
{
	return TEXT("[\"meshWipe\",\"surfaces\",\"videoSurfaces\",\"videoZoom\",\"videoPlans\",\"videoBlend\",\"videoPlanTurns\",\"videoSync\",\"contentState\",\"covers\",\"liveSurfaces\",\"videoTimeline\",\"stills\",\"sceneCovers\",\"conversionProgress\",\"cameraNav\",\"surfaceContentState\"]");
}

FString UUnrealCanvasHolePunchBinding::GetConversionProgress(const FString& RequestJson)
{
	FUnrealCanvasConversionProgress Progress;
	TSharedPtr<FJsonObject> Request;
	FString View;
	FString Hash;
	if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(RequestJson), Request) && Request.IsValid()
		&& Request->TryGetStringField(TEXT("view"), View) && Request->TryGetStringField(TEXT("hash"), Hash) && GEditor)
	{
		if (const UUnrealCanvasAssetConversionCache* Cache = GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>())
		{
			Progress = Cache->GetConversionProgress(View, Hash.ToLower());
		}
	}
	const TCHAR* Stage = TEXT("none");
	switch (Progress.Stage)
	{
	case FUnrealCanvasConversionProgress::EStage::Queued:
		Stage = TEXT("queued");
		break;
	case FUnrealCanvasConversionProgress::EStage::Importing:
		Stage = TEXT("importing");
		break;
	case FUnrealCanvasConversionProgress::EStage::Cached:
		Stage = TEXT("cached");
		break;
	default:
		break;
	}

	const TSharedRef<FJsonObject> Answer = MakeShared<FJsonObject>();
	Answer->SetStringField(TEXT("stage"), Stage);
	Answer->SetNumberField(TEXT("ahead"), Progress.Ahead);
	Answer->SetNumberField(TEXT("elapsed"), FMath::RoundToDouble(Progress.ElapsedSeconds * 10.0) / 10.0);
	Answer->SetNumberField(TEXT("estimate"), FMath::RoundToDouble(Progress.EstimatedSeconds * 10.0) / 10.0);
	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(Answer, Writer);
	return Out;
}

FString UUnrealCanvasHolePunchBinding::GetContentState()
{
	FScopeLock ScopeLock(&Lock);
	if (Latest.View.IsEmpty() || Latest.File.IsEmpty())
	{
		return FString();
	}
	const FString Sig = MakeSignature(Latest);
	const TCHAR* State = TEXT("pending");
	bool bReady = false;
	if (!ContentFailedSig.IsEmpty() && ContentFailedSig == Sig)
	{
		State = TEXT("failed");
	}
	else if (!ContentReadySig.IsEmpty() && ContentReadySig == Sig)
	{
		State = TEXT("ready");
		bReady = true;
	}

	const TSharedRef<FJsonObject> Content = MakeShared<FJsonObject>();
	Content->SetStringField(TEXT("view"), Latest.View);
	Content->SetStringField(TEXT("file"), Latest.File);
	Content->SetStringField(TEXT("hash"), Latest.Hash);
	Content->SetStringField(TEXT("state"), State);
	if (bReady && LeaderCamera.bValid && !FUnrealCanvasPunchMediaKinds::Contains(Latest.View))
	{
		const TSharedRef<FJsonObject> Camera = MakeShared<FJsonObject>();
		Camera->SetArrayField(TEXT("loc"), MakeTripleValue(LeaderCamera.Location.X, LeaderCamera.Location.Y, LeaderCamera.Location.Z));
		Camera->SetArrayField(TEXT("rot"), MakeTripleValue(LeaderCamera.Rotation.Pitch, LeaderCamera.Rotation.Yaw, LeaderCamera.Rotation.Roll));
		Camera->SetArrayField(TEXT("look"), MakeTripleValue(LeaderCamera.LookAt.X, LeaderCamera.LookAt.Y, LeaderCamera.LookAt.Z));
		Content->SetObjectField(TEXT("camera"), Camera);
	}

	TArray<TSharedPtr<FJsonValue>> SurfaceStates;
	for (const FUnrealCanvasHolePunchRect& Surface : Surfaces)
	{
		if (Surface.View.IsEmpty() || Surface.File.IsEmpty())
		{
			continue;
		}
		const FString SurfaceSig = MakeSignature(Surface);
		const TCHAR* SurfaceState = TEXT("pending");
		if (IsSlotReadyFor(Surface.SurfaceSlot, SurfaceSig))
		{
			SurfaceState = TEXT("ready");
		}
		else if (IsSlotSigFailed(SurfaceSig))
		{
			SurfaceState = TEXT("failed");
		}
		const TSharedRef<FJsonObject> SurfaceContent = MakeShared<FJsonObject>();
		SurfaceContent->SetStringField(TEXT("view"), Surface.View);
		SurfaceContent->SetStringField(TEXT("file"), Surface.File);
		SurfaceContent->SetStringField(TEXT("hash"), Surface.Hash);
		SurfaceContent->SetStringField(TEXT("state"), SurfaceState);
		SurfaceStates.Add(MakeShared<FJsonValueObject>(SurfaceContent));
	}
	Content->SetArrayField(TEXT("surfaces"), SurfaceStates);

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(Content, Writer);
	return Out;
}

FString UUnrealCanvasHolePunchBinding::GetMeshViews()
{
	TArray<FString> Quoted;
	for (const FString& Id : UnrealCanvasPunchMeshViews::Supported())
	{
		Quoted.Add(FString::Printf(TEXT("\"%s\""), *Id));
	}
	return TEXT("[") + FString::Join(Quoted, TEXT(",")) + TEXT("]");
}

FString UUnrealCanvasHolePunchBinding::Capture()
{
	// Runs on the game thread (CEF dispatch); the handler reads the viewport
	// synchronously and returns the saved PNG path.
	const FString Path = CaptureHandler.IsBound() ? CaptureHandler.Execute() : FString();
	if (!Path.IsEmpty())
	{
		LastCaptureAt = FPlatformTime::Seconds();
	}
	return Path;
}

FUnrealCanvasHolePunchRect UUnrealCanvasHolePunchBinding::GetLatest() const
{
	FScopeLock ScopeLock(&Lock);
	return Latest;
}

TArray<FUnrealCanvasHolePunchRect> UUnrealCanvasHolePunchBinding::GetSurfaces() const
{
	FScopeLock ScopeLock(&Lock);
	return Surfaces;
}

/** The surface given `Slot` in a list of extra surfaces, null when none is. */
static const FUnrealCanvasHolePunchRect* FindSurfaceInSlot(const TArray<FUnrealCanvasHolePunchRect>& InSurfaces, int32 Slot)
{
	return InSurfaces.FindByPredicate([Slot](const FUnrealCanvasHolePunchRect& R) { return R.SurfaceSlot == Slot; });
}

static_assert(FUnrealCanvasPunchSurfaceSlots::KeepSeconds > UUnrealCanvasHolePunchBinding::SurfaceGraceSeconds,
	"A slot must outlive the tiers that keep a dropped surface, or another surface takes it from them");

void FUnrealCanvasPunchSurfaceSlots::Assign(TArray<FUnrealCanvasHolePunchRect>& InSurfaces, double Now)
{
	TArray<FString, TInlineAllocator<16>> Identities;
	TSet<FString> Named;
	for (int32 Index = 0; Index < InSurfaces.Num(); ++Index)
	{
		const FString& Key = InSurfaces[Index].Key;
		FString Identity = Key.IsEmpty() ? FString() : TEXT("key:") + Key;
		if (Identity.IsEmpty() || Named.Contains(Identity))
		{
			Identity = FString::Printf(TEXT("place:%d"), Index);
		}
		Named.Add(Identity);
		Identities.Add(MoveTemp(Identity));
	}

	// Freed before any is handed out, so a list that churns reuses low slots.
	for (auto It = Entries.CreateIterator(); It; ++It)
	{
		if (!Named.Contains(It.Key()) && Now - It.Value().LastNamedAt > KeepSeconds)
		{
			It.RemoveCurrent();
		}
	}

	for (int32 Index = 0; Index < InSurfaces.Num(); ++Index)
	{
		FEntry* Entry = Entries.Find(Identities[Index]);
		if (!Entry)
		{
			TSet<int32> Taken;
			for (const TPair<FString, FEntry>& Pair : Entries)
			{
				Taken.Add(Pair.Value.Slot);
			}
			int32 Free = 2;
			while (Taken.Contains(Free))
			{
				++Free;
			}
			Entry = &Entries.Add(Identities[Index], FEntry{Free, Now});
		}
		Entry->LastNamedAt = Now;
		InSurfaces[Index].SurfaceSlot = Entry->Slot;
	}
}

bool UUnrealCanvasHolePunchBinding::GetSurfaceInSlot(int32 Slot, FUnrealCanvasHolePunchRect& Out) const
{
	FScopeLock ScopeLock(&Lock);
	const FUnrealCanvasHolePunchRect* Found = FindSurfaceInSlot(Surfaces, Slot);
	if (!Found)
	{
		return false;
	}
	Out = *Found;
	return true;
}

bool UUnrealCanvasHolePunchBinding::GetDelayedSurfaceInSlot(int32 Slot, float DelaySeconds, FUnrealCanvasHolePunchRect& Out) const
{
	FScopeLock ScopeLock(&Lock);
	const FUnrealCanvasHolePunchRect* Current = FindSurfaceInSlot(Surfaces, Slot);
	if (!Current)
	{
		return false;
	}
	// History counts only while the same surface held this slot: one without a
	// key goes by its place, and another tile's old rect must not pull it aside.
	const FString Sig = MakeSignature(*Current);
	Out = DelayGeometry(*Current, DelaySeconds, [this, Slot, Current, &Sig](int64 Entry) -> const FUnrealCanvasHolePunchRect*
	{
		const FUnrealCanvasHolePunchRect* Then = FindSurfaceInSlot(SurfaceRing[Entry % RingSize], Slot);
		return Then && Then->Label == Current->Label && MakeSignature(*Then) == Sig ? Then : nullptr;
	});
	return true;
}

TArray<FBox2f> UUnrealCanvasHolePunchBinding::GetDelayedCovers(int32 Slot, float DelaySeconds) const
{
	FUnrealCanvasHolePunchRect Own;
	if (Slot == 0)
	{
		Own = GetDelayed(DelaySeconds);
	}
	else if (!GetDelayedSurfaceInSlot(Slot, DelaySeconds, Own))
	{
		return TArray<FBox2f>();
	}
	TArray<FBox2f> Covers = Own.Covers;
	if (Own.Size.X <= 0.0 || Own.Size.Y <= 0.0)
	{
		return Covers;
	}

	TArray<int32> SlotsAbove;
	{
		FScopeLock ScopeLock(&Lock);
		// Extra surfaces stack in list order, the first at the bottom, all over the primary.
		const int32 OwnIndex = Slot == 0 ? INDEX_NONE
			: Surfaces.IndexOfByPredicate([Slot](const FUnrealCanvasHolePunchRect& Surface) { return Surface.SurfaceSlot == Slot; });
		if (Slot != 0 && OwnIndex == INDEX_NONE)
		{
			return Covers;
		}
		for (int32 Index = OwnIndex + 1; Index < Surfaces.Num(); ++Index)
		{
			SlotsAbove.Add(Surfaces[Index].SurfaceSlot);
		}
	}
	for (const int32 Above : SlotsAbove)
	{
		FUnrealCanvasHolePunchRect Over;
		if (!IsSurfaceInSlotFailed(Above) || !GetDelayedSurfaceInSlot(Above, DelaySeconds, Over) || !Over.bVisible)
		{
			continue;
		}
		// A timeline's track is drawn only inside its window and while not fully transparent, as its media tier draws it
		// (UpdateTimelineState); what lies under it shows through it when it is off, and before its timeline has a clock.
		if (!Over.Group.IsEmpty())
		{
			FUnrealCanvasPunchSyncGroup::FClock Clock;
			if (!PeekGroupClock(Over.Group, Clock)
				|| !FUnrealCanvasPunchSyncGroup::IsInWindow(Clock.Time, Over.bHasWindow, Over.WindowStart, Over.WindowEnd)
				|| Over.Opacity.Evaluate(FUnrealCanvasPunchSyncGroup::LocalSecondsAt(Clock.Time, Over.bHasWindow, Over.WindowStart)) <= 0.0)
			{
				continue;
			}
		}
		const FVector2D Min = (Over.Pos - Own.Pos) / Own.Size;
		const FVector2D Max = (Over.Pos + Over.Size - Own.Pos) / Own.Size;
		// One past the surface's edge is kept as a page cover is: the cutout clips it.
		if (Max.X > 0.0 && Max.Y > 0.0 && Min.X < 1.0 && Min.Y < 1.0)
		{
			Covers.Emplace(FVector2f(Min), FVector2f(Max));
		}
	}
	return Covers;
}

void UUnrealCanvasHolePunchBinding::SetSlotContentState(int32 Slot, uint64 Client, const FString& Sig, bool bReady)
{
	SlotContentStates.Add(Slot, FSlotContentState{Client, Sig, bReady});
	if (bReady)
	{
		const int32 Index = SlotFailures.IndexOfByPredicate([&Sig](const FSlotFailure& Failure) { return Failure.Sig == Sig; });
		if (Index != INDEX_NONE)
		{
			SlotFailures[Index].Slots.Remove(Slot);
			if (SlotFailures[Index].Slots.IsEmpty())
			{
				SlotFailures.RemoveAt(Index);
			}
		}
	}
}

void UUnrealCanvasHolePunchBinding::SetSlotContentFailed(int32 Slot, uint64 Client, const FString& Sig)
{
	SlotContentStates.Add(Slot, FSlotContentState{Client, Sig, /*bReady*/ false});
	int32 Index = SlotFailures.IndexOfByPredicate([&Sig](const FSlotFailure& Failure) { return Failure.Sig == Sig; });
	if (Index == INDEX_NONE)
	{
		Index = SlotFailures.Add(FSlotFailure{Sig, {}});
	}
	SlotFailures[Index].Slots.AddUnique(Slot);
	PruneSlotFailures();
}

bool UUnrealCanvasHolePunchBinding::IsSlotSigFailed(const FString& Sig) const
{
	// Any slot's failure counts, not only the asking slot's: a surface that moves to another slot (an unkeyed surface
	// reordered, a selection change) would otherwise be curtained grey for the whole open timeout again. A slot whose
	// tier does show the content is ready, which its callers also check, so this only ever hands the page a surface
	// Unreal draws nothing on yet.
	return SlotFailures.ContainsByPredicate([&Sig](const FSlotFailure& Failure) { return Failure.Sig == Sig; });
}

void UUnrealCanvasHolePunchBinding::PruneSlotFailures()
{
	TSet<FString> Shown;
	{
		FScopeLock ScopeLock(&Lock);
		for (const FUnrealCanvasHolePunchRect& Surface : Surfaces)
		{
			Shown.Add(MakeSignature(Surface));
		}
	}
	for (int32 Index = 0; SlotFailures.Num() > MaxSlotFailures && Index < SlotFailures.Num();)
	{
		if (Shown.Contains(SlotFailures[Index].Sig))
		{
			++Index;
		}
		else
		{
			SlotFailures.RemoveAt(Index);
		}
	}
}

void UUnrealCanvasHolePunchBinding::ClearSlotContentState(int32 Slot, uint64 Client)
{
	const FSlotContentState* State = SlotContentStates.Find(Slot);
	if (State && State->Client == Client)
	{
		SlotContentStates.Remove(Slot);
	}
}

uint64 UUnrealCanvasHolePunchBinding::GetSlotHolder(int32 Slot) const
{
	const FSlotContentState* State = SlotContentStates.Find(Slot);
	return State ? State->Client : 0;
}

bool UUnrealCanvasHolePunchBinding::IsSlotHeldBy(int32 Slot, uint64 Client) const
{
	const FSlotContentState* State = SlotContentStates.Find(Slot);
	return State && State->Client == Client;
}

bool UUnrealCanvasHolePunchBinding::IsSlotReadyFor(int32 Slot, const FString& Sig) const
{
	const FSlotContentState* State = SlotContentStates.Find(Slot);
	return State && State->bReady && State->Sig == Sig;
}

bool UUnrealCanvasHolePunchBinding::GetSurfaceSignatureInSlot(int32 Slot, FString& OutSig) const
{
	FScopeLock ScopeLock(&Lock);
	const FUnrealCanvasHolePunchRect* Found = FindSurfaceInSlot(Surfaces, Slot);
	if (!Found)
	{
		return false;
	}
	OutSig = MakeSignature(*Found);
	return true;
}

bool UUnrealCanvasHolePunchBinding::IsSurfaceInSlotReady(int32 Slot) const
{
	FString Sig;
	return GetSurfaceSignatureInSlot(Slot, Sig) && IsSlotReadyFor(Slot, Sig);
}

bool UUnrealCanvasHolePunchBinding::IsSurfaceInSlotFailed(int32 Slot) const
{
	FString Sig;
	return GetSurfaceSignatureInSlot(Slot, Sig) && IsSlotSigFailed(Sig) && !IsSlotReadyFor(Slot, Sig);
}

bool UUnrealCanvasHolePunchBinding::IsWipeContentReady() const
{
	return IsSlotReadyFor(1, MakeSignature(WipeSideB(GetLatest())));
}

FUnrealCanvasHolePunchRect UUnrealCanvasHolePunchBinding::WipeSideB(const FUnrealCanvasHolePunchRect& R)
{
	FUnrealCanvasHolePunchRect B = R;
	B.File = R.File2;
	B.Hash = R.Hash2;
	B.SrcFile.Reset();
	B.bHasCamera = false;
	B.bHasStandInCamera = false;
	if (B.File.IsEmpty())
	{
		B.View.Reset();
	}
	else if (B.View == TEXT("uasset"))
	{
		const FUnrealCanvasConversionKindDesc* Kind =
			UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(FPaths::GetExtension(B.File).ToLower());
		B.View = Kind ? Kind->Kind : FString();
	}
	return B;
}

void UUnrealCanvasHolePunchBinding::PruneLinkCameras()
{
	TSet<FString> Links;
	{
		FScopeLock ScopeLock(&Lock);
		Links.Add(Latest.Link);
		for (const FUnrealCanvasHolePunchRect& Surface : Surfaces)
		{
			Links.Add(Surface.Link);
		}
	}
	const double Now = FPlatformTime::Seconds();
	for (auto It = LinkCameras.CreateIterator(); It; ++It)
	{
		if (Links.Contains(It.Key()))
		{
			It.Value().LastNamedAt = Now;
		}
		else if (Now - It.Value().LastNamedAt > PruneGraceSeconds)
		{
			It.RemoveCurrent();
		}
	}
}

void UUnrealCanvasHolePunchBinding::PublishLinkCamera(const FString& Link, const FLeaderCamera& Camera, uint64 Publisher)
{
	FLinkCamera& Entry = LinkCameras.FindOrAdd(Link);
	Entry.Camera = Camera;
	Entry.Publisher = Publisher;
	Entry.Seq = ++LinkCameraSeq;
	Entry.LastNamedAt = FPlatformTime::Seconds();
}

bool UUnrealCanvasHolePunchBinding::IsStillFile(const FString& File)
{
	// The format reader goes by the extension after the last dot.
	return !File.IsEmpty()
		&& FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).GetImageFormatFromExtension(*File) != EImageFormat::Invalid;
}

bool UUnrealCanvasHolePunchBinding::HasStillForeground(const FUnrealCanvasHolePunchRect& R)
{
	return !R.Plan.IsEmpty() && IsStillFile(R.File2);
}

bool UUnrealCanvasHolePunchBinding::ShowsWipe() const
{
	FScopeLock ScopeLock(&Lock);
	return !Latest.File2.IsEmpty() && Latest.Plan.IsEmpty();
}

float UUnrealCanvasHolePunchBinding::GetWipeFraction() const
{
	FScopeLock ScopeLock(&Lock);
	return DraggedWipePair == Latest.File + TEXT("|") + Latest.File2 ? DraggedWipe : Latest.Wipe;
}

void UUnrealCanvasHolePunchBinding::SetDraggedWipeFraction(float Fraction)
{
	FScopeLock ScopeLock(&Lock);
	DraggedWipe = FMath::Clamp(Fraction, 0.0f, 1.0f);
	DraggedWipePair = Latest.File + TEXT("|") + Latest.File2;
}

void UUnrealCanvasHolePunchBinding::SetContentReadySignature(const FString& Sig)
{
	FScopeLock ScopeLock(&Lock);
	if (ContentReadySig != Sig)
	{
		ContentReadySig = Sig;
		ContentReadyAt = FPlatformTime::Seconds();
	}
	// A signature that became ready is no longer failed: a clip that showed a
	// frame on a reopen (the media tier does not clear its failure first).
	if (ContentFailedSig == Sig)
	{
		ContentFailedSig.Reset();
	}
}

void UUnrealCanvasHolePunchBinding::KeepContentReady(const FString& Sig)
{
	FScopeLock ScopeLock(&Lock);
	if (!ContentReadySig.IsEmpty())
	{
		ContentReadySig = Sig;
	}
}

void UUnrealCanvasHolePunchBinding::ClearContentReady()
{
	FScopeLock ScopeLock(&Lock);
	ContentReadySig.Reset();
}

bool UUnrealCanvasHolePunchBinding::IsContentReadyForLatest() const
{
	FScopeLock ScopeLock(&Lock);
	return !ContentReadySig.IsEmpty() && ContentReadySig == MakeSignature(Latest);
}

void UUnrealCanvasHolePunchBinding::SetContentFailedSignature(const FString& Sig)
{
	FScopeLock ScopeLock(&Lock);
	ContentFailedSig = Sig;
	// A signature marked ready ahead of its content (a carried switch keeps
	// readiness across the switch) must not stay ready, or the panel keeps the
	// punch up over an empty surface.
	if (ContentReadySig == Sig)
	{
		ContentReadySig.Reset();
	}
}

void UUnrealCanvasHolePunchBinding::ClearContentFailedSignature(const FString& Sig)
{
	FScopeLock ScopeLock(&Lock);
	if (ContentFailedSig == Sig)
	{
		ContentFailedSig.Reset();
	}
}

bool UUnrealCanvasHolePunchBinding::IsContentFailedForLatest() const
{
	FScopeLock ScopeLock(&Lock);
	return !ContentFailedSig.IsEmpty() && ContentFailedSig == MakeSignature(Latest);
}

FUnrealCanvasHolePunchRect UUnrealCanvasHolePunchBinding::GetDelayed(float DelaySeconds) const
{
	FScopeLock ScopeLock(&Lock);
	if (WriteCount == 0)
	{
		return FUnrealCanvasHolePunchRect();
	}
	return DelayGeometry(Latest, DelaySeconds, [this](int64 Entry) { return &Ring[Entry % RingSize]; });
}

FUnrealCanvasHolePunchRect UUnrealCanvasHolePunchBinding::DelayGeometry(const FUnrealCanvasHolePunchRect& Current, float DelaySeconds,
	TFunctionRef<const FUnrealCanvasHolePunchRect*(int64 Entry)> GeometryAt) const
{
	// Everything non-geometric (visibility, view/file/hash, bg, maximized)
	// comes from the CURRENT rect so hides and content changes apply
	// immediately; only geometry is phase-delayed, with the page's boxes
	// over the surface, which the delayed frame of the page draws. Entry
	// times are the primary's: every rect in an entry arrived in the same
	// payload.
	FUnrealCanvasHolePunchRect Out = Current;

	const double TargetTime = FPlatformTime::Seconds() - FMath::Clamp(DelaySeconds, 0.0f, 0.1f);
	const int64 Available = FMath::Min<int64>(WriteCount, RingSize);

	const FUnrealCanvasHolePunchRect* Newer = nullptr;
	double NewerAt = 0.0;
	for (int64 Back = 0; Back < Available; ++Back)
	{
		const int64 Entry = WriteCount - 1 - Back;
		const FUnrealCanvasHolePunchRect* E = GeometryAt(Entry);
		if (!E)
		{
			// The rect did not exist that far back.
			break;
		}
		const double At = Ring[Entry % RingSize].ReceivedAt;
		if (At <= TargetTime)
		{
			if (!Newer)
			{
				// Newest entry is already at/before the target time: no
				// interpolation needed, its geometry is current enough.
				return Out;
			}
			// Straddle found: interpolate geometry in time between E (older)
			// and *Newer.
			const double Span = NewerAt - At;
			const float Frac = Span > UE_DOUBLE_SMALL_NUMBER
				? static_cast<float>((NewerAt - TargetTime) / Span)
				: 0.0f; // 0 = Newer's geometry, 1 = E's
			Out.Pos = FMath::Lerp(Newer->Pos, E->Pos, Frac);
			Out.Size = FMath::Lerp(Newer->Size, E->Size, Frac);
			// Boxes don't interpolate: the page at the target time still showed E's.
			Out.Covers = E->Covers;
			return Out;
		}
		Newer = E;
		NewerAt = At;
	}

	// History doesn't reach back to the target time: use the oldest we have
	// (bounded staleness: the ring holds ~130ms at 60Hz arrivals).
	if (Newer)
	{
		Out.Pos = Newer->Pos;
		Out.Size = Newer->Size;
		Out.Covers = Newer->Covers;
	}
	return Out;
}
