// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UnrealCanvasBridge::Tests::PunchContentState
{
	const TCHAR* ChestRect = TEXT("{\"seq\":1,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,\"view\":\"mesh\",\"file\":\"C:/blobs/aa/aa/aa11/chest.glb\",\"hash\":\"aa11\"}");
	const TCHAR* ChestSig = TEXT("mesh|C:/blobs/aa/aa/aa11/chest.glb|aa11");
	const TCHAR* FishRect = TEXT("{\"seq\":2,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,\"view\":\"mesh\",\"file\":\"C:/blobs/bb/bb/bb22/fish.glb\",\"hash\":\"bb22\"}");
	const TCHAR* FishSig = TEXT("mesh|C:/blobs/bb/bb/bb22/fish.glb|bb22");
	const TCHAR* NoTargetRect = TEXT("{\"seq\":3,\"x\":0,\"y\":0,\"w\":0,\"h\":0,\"dpr\":1,\"vis\":false,\"view\":\"\",\"file\":\"\",\"hash\":\"\"}");
	const TCHAR* NoFileRect = TEXT("{\"seq\":4,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,\"view\":\"mesh\",\"file\":\"\",\"hash\":\"\"}");
	// A Windows path, so the reply's file has to survive JSON escaping.
	const TCHAR* ClipARect = TEXT("{\"seq\":5,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,\"view\":\"video\",\"file\":\"C:\\\\clips\\\\a.mp4\",\"hash\":\"cc33\"}");
	const TCHAR* ClipAFile = TEXT("C:\\clips\\a.mp4");
	const TCHAR* ClipASig = TEXT("video|C:\\clips\\a.mp4|cc33");
	const TCHAR* ClipBRect = TEXT("{\"seq\":6,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,\"view\":\"video\",\"file\":\"C:/clips/b.mp4\",\"hash\":\"dd44\"}");
	const TCHAR* CarryToClipB = TEXT("{\"op\":\"carry\",\"files\":[\"C:/clips/b.mp4\"]}");

	/** A string field of a GetContentState reply, "" when the reply is empty or lacks it. */
	FString FieldOf(const FString& Json, const TCHAR* Name)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FString Value;
		if (FJsonSerializer::Deserialize(Reader, Object) && Object.IsValid())
		{
			Object->TryGetStringField(Name, Value);
		}
		return Value;
	}

	/** A GetContentState reply's `surfaces`, each as "file=state", in order and comma-joined. */
	FString SurfaceStatesOf(const FString& Json)
	{
		TArray<FString> States;
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		const TArray<TSharedPtr<FJsonValue>>* Surfaces = nullptr;
		if (FJsonSerializer::Deserialize(Reader, Object) && Object.IsValid() && Object->TryGetArrayField(TEXT("surfaces"), Surfaces))
		{
			for (const TSharedPtr<FJsonValue>& Surface : *Surfaces)
			{
				const TSharedPtr<FJsonObject>* Entry = nullptr;
				FString File;
				FString State;
				if (Surface.IsValid() && Surface->TryGetObject(Entry) && (*Entry)->TryGetStringField(TEXT("file"), File)
					&& (*Entry)->TryGetStringField(TEXT("state"), State))
				{
					States.Add(File + TEXT("=") + State);
				}
			}
		}
		return FString::Join(States, TEXT(","));
	}

	// The selected card's viewport picture, with an unselected asset editor card and a mesh card beside it.
	const TCHAR* ExtrasRect = TEXT("{\"seq\":7,\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"dpr\":1,\"vis\":true,"
		"\"view\":\"live\",\"file\":\"UnrealCanvasViewport.1\",\"hash\":\"\","
		"\"extra\":[{\"x\":200,\"y\":0,\"w\":50,\"h\":50,\"vis\":true,\"view\":\"live\",\"file\":\"UnrealCanvasWindow.1.a.4\",\"hash\":\"\"},"
		"{\"x\":300,\"y\":0,\"w\":50,\"h\":50,\"vis\":true,\"view\":\"mesh\",\"file\":\"C:/blobs/bb/bb/bb22/fish.glb\",\"hash\":\"bb22\"}]}");
	const TCHAR* WindowFile = TEXT("UnrealCanvasWindow.1.a.4");
	const TCHAR* WindowSig = TEXT("live|UnrealCanvasWindow.1.a.4|");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchContentState,
	"UnrealCanvas.HolePunch.ContentState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchContentState::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::PunchContentState;

	TStrongObjectPtr<UUnrealCanvasHolePunchBinding> Binding(NewObject<UUnrealCanvasHolePunchBinding>());
	TestEqual(TEXT("No target answers nothing"), Binding->GetContentState(), FString());

	Binding->SetRect(ChestRect);
	const FString Pending = Binding->GetContentState();
	TestEqual(TEXT("A new target is pending"), FieldOf(Pending, TEXT("state")), FString(TEXT("pending")));
	TestEqual(TEXT("The reply names the target's view"), FieldOf(Pending, TEXT("view")), FString(TEXT("mesh")));
	TestEqual(TEXT("The reply names the target's file"), FieldOf(Pending, TEXT("file")), FString(TEXT("C:/blobs/aa/aa/aa11/chest.glb")));
	TestEqual(TEXT("The reply names the target's hash"), FieldOf(Pending, TEXT("hash")), FString(TEXT("aa11")));

	Binding->SetContentReadySignature(ChestSig);
	TestEqual(TEXT("Applied content is ready"), FieldOf(Binding->GetContentState(), TEXT("state")), FString(TEXT("ready")));

	Binding->SetRect(FishRect);
	TestEqual(TEXT("Another target is pending, not the last one's ready"), FieldOf(Binding->GetContentState(), TEXT("state")), FString(TEXT("pending")));

	Binding->SetContentFailedSignature(FishSig);
	TestEqual(TEXT("A failed attempt is failed"), FieldOf(Binding->GetContentState(), TEXT("state")), FString(TEXT("failed")));

	// A tier can come back to a target without trying it again (a remount gap
	// sends no target for a frame): only a new attempt clears the failure.
	Binding->SetRect(NoTargetRect);
	Binding->SetRect(FishRect);
	TestEqual(TEXT("A failed target back with no new attempt is still failed"), FieldOf(Binding->GetContentState(), TEXT("state")), FString(TEXT("failed")));
	Binding->ClearContentFailedSignature(ChestSig);
	TestEqual(TEXT("Another target's attempt leaves the failure"), FieldOf(Binding->GetContentState(), TEXT("state")), FString(TEXT("failed")));
	Binding->ClearContentFailedSignature(FishSig);
	TestEqual(TEXT("A new attempt is pending"), FieldOf(Binding->GetContentState(), TEXT("state")), FString(TEXT("pending")));
	Binding->SetContentFailedSignature(FishSig);
	TestEqual(TEXT("The new attempt failing is failed again"), FieldOf(Binding->GetContentState(), TEXT("state")), FString(TEXT("failed")));
	Binding->SetContentReadySignature(FishSig);
	TestEqual(TEXT("Content ready after a failure is ready"), FieldOf(Binding->GetContentState(), TEXT("state")), FString(TEXT("ready")));

	Binding->SetRect(ClipARect);
	TestEqual(TEXT("A Windows path comes back intact"), FieldOf(Binding->GetContentState(), TEXT("file")), FString(ClipAFile));
	Binding->SetContentReadySignature(ClipASig);
	Binding->MediaControl(CarryToClipB);
	Binding->SetRect(ClipBRect);
	TestEqual(TEXT("A carried switch holds the old picture, so it is ready"), FieldOf(Binding->GetContentState(), TEXT("state")), FString(TEXT("ready")));

	Binding->SetRect(NoFileRect);
	TestEqual(TEXT("A view with no file answers nothing"), Binding->GetContentState(), FString());
	Binding->SetRect(NoTargetRect);
	TestEqual(TEXT("Losing the target answers nothing"), Binding->GetContentState(), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchSurfaceContentState,
	"UnrealCanvas.HolePunch.SurfaceContentState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchSurfaceContentState::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::PunchContentState;

	TStrongObjectPtr<UUnrealCanvasHolePunchBinding> Binding(NewObject<UUnrealCanvasHolePunchBinding>());
	TestTrue(TEXT("The build says it reports every surface"), Binding->GetPunchFeatures().Contains(TEXT("\"surfaceContentState\"")));

	Binding->SetRect(ExtrasRect);
	const FString WindowEntry = FString(WindowFile) + TEXT("=");
	const FString FishEntry = TEXT("C:/blobs/bb/bb/bb22/fish.glb=");
	TestEqual(TEXT("Every extra surface is reported, pending at first"), SurfaceStatesOf(Binding->GetContentState()),
		WindowEntry + TEXT("pending,") + FishEntry + TEXT("pending"));
	TestEqual(TEXT("The primary is still the reply's own target"), FieldOf(Binding->GetContentState(), TEXT("file")), FString(TEXT("UnrealCanvasViewport.1")));

	FUnrealCanvasHolePunchRect WindowSurface;
	int32 WindowSlot = INDEX_NONE;
	for (int32 Slot = 2; Slot < 4; ++Slot)
	{
		if (Binding->GetSurfaceInSlot(Slot, WindowSurface) && WindowSurface.File == WindowFile)
		{
			WindowSlot = Slot;
		}
	}
	if (!TestTrue(TEXT("The window has a slot"), WindowSlot != INDEX_NONE))
	{
		return false;
	}
	const uint64 Tier = 7;

	Binding->SetSlotContentState(WindowSlot, Tier, WindowSig, true);
	TestEqual(TEXT("A slot holding its surface ready is ready"), SurfaceStatesOf(Binding->GetContentState()),
		WindowEntry + TEXT("ready,") + FishEntry + TEXT("pending"));

	Binding->SetSlotContentFailed(WindowSlot, Tier, WindowSig);
	TestEqual(TEXT("A tier that gave up reports its surface failed"), SurfaceStatesOf(Binding->GetContentState()),
		WindowEntry + TEXT("failed,") + FishEntry + TEXT("pending"));
	TestTrue(TEXT("A failed surface is left to the page"), Binding->IsSurfaceInSlotFailed(WindowSlot));
	TestFalse(TEXT("A failed surface is not ready"), Binding->IsSurfaceInSlotReady(WindowSlot));

	// A remount gap or F11: the tier closes, and a new one reopens the same picture, pending until its first frame.
	Binding->ClearSlotContentState(WindowSlot, Tier);
	Binding->SetSlotContentState(WindowSlot, Tier + 1, WindowSig, false);
	TestTrue(TEXT("The failure outlasts the tier closing and reopening the surface"), Binding->IsSurfaceInSlotFailed(WindowSlot));
	TestEqual(TEXT("And is still reported"), SurfaceStatesOf(Binding->GetContentState()),
		WindowEntry + TEXT("failed,") + FishEntry + TEXT("pending"));

	Binding->SetSlotContentState(WindowSlot, Tier + 1, WindowSig, true);
	TestFalse(TEXT("The sender's first frame ends the failure"), Binding->IsSurfaceInSlotFailed(WindowSlot));
	TestTrue(TEXT("And the surface is drawn again"), Binding->IsSurfaceInSlotReady(WindowSlot));
	Binding->SetSlotContentState(WindowSlot, Tier + 1, WindowSig, false);
	TestFalse(TEXT("A later reopen is pending, not failed"), Binding->IsSurfaceInSlotFailed(WindowSlot));

	Binding->SetSlotContentFailed(WindowSlot, Tier + 1, TEXT("live|UnrealCanvasWindow.1.a.3|"));
	TestFalse(TEXT("Another picture's failure is not this surface's"), Binding->IsSurfaceInSlotFailed(WindowSlot));
	TestEqual(TEXT("Nor is it reported for it"), SurfaceStatesOf(Binding->GetContentState()),
		WindowEntry + TEXT("pending,") + FishEntry + TEXT("pending"));

	// Another surface showing the same content says nothing of a tier that dropped its player.
	Binding->SetSlotContentFailed(WindowSlot, Tier + 1, WindowSig);
	Binding->SetContentReadySignature(WindowSig);
	TestTrue(TEXT("Shown on the primary, it is still failed on the extra surface that gave up on it"), Binding->IsSurfaceInSlotFailed(WindowSlot));
	const int32 OtherSlot = WindowSlot + 10;
	Binding->SetSlotContentState(OtherSlot, Tier + 2, WindowSig, true);
	TestTrue(TEXT("Shown in another slot, it is still failed in this one"), Binding->IsSurfaceInSlotFailed(WindowSlot));

	// A failure a surface still shows is kept however many come after it; the oldest no surface shows go first.
	for (int32 Index = 0; Index < 20; ++Index)
	{
		Binding->SetSlotContentFailed(OtherSlot, Tier + 2, FString::Printf(TEXT("live|UnrealCanvasWindow.1.b.%d|"), Index));
	}
	TestTrue(TEXT("The shown failure outlives later ones"), Binding->IsSurfaceInSlotFailed(WindowSlot));

	Binding->SetSlotContentState(WindowSlot, Tier + 1, WindowSig, true);
	TestFalse(TEXT("It ends when its own slot shows it"), Binding->IsSurfaceInSlotFailed(WindowSlot));
	return true;
}

#endif // WITH_AUTOMATION_TESTS
