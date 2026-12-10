// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasLiveMediaBudget.h"

#include "HAL/IConsoleManager.h"
#include "UnrealCanvasViewersModule.h"

namespace
{
	/** Eight rather than four because the corpus's busiest canvas has nine videos: a cap that leaves
	 *  most of a canvas showing placeholders reads as broken, and eight decoders idling on a paused
	 *  first frame is cheap next to eight decoding continuously. */
	int32 GUnrealCanvasLiveMediaMaxConcurrent = 8;

	FAutoConsoleVariableRef CVarUnrealCanvasLiveMediaMaxConcurrent(
		TEXT("UnrealCanvas.LiveMedia.MaxConcurrent"),
		GUnrealCanvasLiveMediaMaxConcurrent,
		TEXT("How many Unreal Canvas heavy viewers (video decoders, live viewports) may run at once. "
			 "Lowering it below the current holder count does not evict anyone; the excess drains as "
			 "widgets are destroyed."),
		ECVF_Default);

	FAutoConsoleCommand CmdUnrealCanvasLiveMediaStatus(
		TEXT("UnrealCanvas.LiveMedia.Status"),
		TEXT("Lists the Unreal Canvas heavy viewers currently holding a live-media slot."),
		FConsoleCommandDelegate::CreateLambda([]
		{
			const FUnrealCanvasLiveMediaBudget& Budget = FUnrealCanvasLiveMediaBudget::Get();
			const TArray<FString> Holders = Budget.DescribeHolders();

			const int32 Floor = Budget.GetPriorityFloor();
			UE_LOGF(LogUnrealCanvasViewers, Display, "Unreal Canvas live media: %d/%d slots in use%ls",
				Holders.Num(), FUnrealCanvasLiveMediaBudget::GetMaxConcurrent(),
				Floor > 0 ? *FString::Printf(TEXT(", nothing below priority %d may hold one"), Floor) : TEXT(""));

			for (const FString& Holder : Holders)
			{
				UE_LOGF(LogUnrealCanvasViewers, Display, "  %ls", *Holder);
			}
		}));
}

FUnrealCanvasLiveMediaBudget& FUnrealCanvasLiveMediaBudget::Get()
{
	static FUnrealCanvasLiveMediaBudget Instance;
	return Instance;
}

int32 FUnrealCanvasLiveMediaBudget::GetMaxConcurrent()
{
	return FMath::Max(1, GUnrealCanvasLiveMediaMaxConcurrent);
}

void FUnrealCanvasLiveMediaBudget::Compact()
{
	Holders.RemoveAll([](const TWeakPtr<IUnrealCanvasLiveMediaClient>& Holder) { return !Holder.IsValid(); });
}

int32 FUnrealCanvasLiveMediaBudget::GetPriorityFloor() const
{
	int32 Floor = 0;
	for (const int32 Pushed : PriorityFloors)
	{
		Floor = FMath::Max(Floor, Pushed);
	}

	return Floor;
}

void FUnrealCanvasLiveMediaBudget::PushPriorityFloor(int32 Floor)
{
	PriorityFloors.Add(Floor);
	Compact();

	// Revoked immediately rather than left to drain: the whole reason a floor was raised is that these
	// viewers are no longer visible, and "stops when something else asks" would keep every one of them
	// decoding for as long as the user looks at the maximized one.
	//
	// Iterated over a copy and by index from the end, because OnLiveMediaRevoked calls back into
	// Release, which mutates Holders underneath us.
	const int32 InForce = GetPriorityFloor();
	for (int32 Index = Holders.Num() - 1; Index >= 0; --Index)
	{
		const TSharedPtr<IUnrealCanvasLiveMediaClient> Holder = Holders[Index].Pin();
		if (!Holder.IsValid() || Holder->GetLiveMediaPriority() >= InForce)
		{
			continue;
		}

		Holders.RemoveAt(Index);
		Holder->OnLiveMediaRevoked();
	}
}

void FUnrealCanvasLiveMediaBudget::PopPriorityFloor(int32 Floor)
{
	// By value, so an unbalanced pop cannot silently remove someone else's floor.
	PriorityFloors.RemoveSingle(Floor);
}

bool FUnrealCanvasLiveMediaBudget::Request(const TSharedRef<IUnrealCanvasLiveMediaClient>& Client)
{
	Compact();

	if (Holds(&Client.Get()))
	{
		return true;
	}

	// Checked before the cap: under a floor there is no such thing as a free slot for a viewer that does
	// not clear it. Refusing here is what makes a tile behind a maximized view report `noslot` and stay
	// cheap, rather than opening a decoder that is revoked a frame later.
	if (Client->GetLiveMediaPriority() < GetPriorityFloor())
	{
		return false;
	}

	if (Holders.Num() < GetMaxConcurrent())
	{
		Holders.Add(Client);
		return true;
	}

	// Find the weakest holder. Priorities are read now rather than remembered from the grant, so a
	// holder that has since lost focus is correctly the first to give way.
	int32 WeakestIndex = INDEX_NONE;
	int32 WeakestPriority = MAX_int32;
	for (int32 Index = 0; Index < Holders.Num(); ++Index)
	{
		const TSharedPtr<IUnrealCanvasLiveMediaClient> Holder = Holders[Index].Pin();
		if (!Holder.IsValid())
		{
			continue;
		}

		const int32 Priority = Holder->GetLiveMediaPriority();
		if (Priority < WeakestPriority)
		{
			WeakestPriority = Priority;
			WeakestIndex = Index;
		}
	}

	// Strictly greater, not greater-or-equal. Equal-priority swapping is how a budget turns into a
	// per-frame thrash between two tiles that each think they should be the one running.
	if (WeakestIndex == INDEX_NONE || Client->GetLiveMediaPriority() <= WeakestPriority)
	{
		return false;
	}

	const TSharedPtr<IUnrealCanvasLiveMediaClient> Evicted = Holders[WeakestIndex].Pin();

	// Removed *before* the callback: OnLiveMediaRevoked implementations call Release, and a client
	// still in the array at that point would either be released twice or, worse, re-enter Request.
	Holders.RemoveAt(WeakestIndex);
	Holders.Add(Client);

	if (Evicted.IsValid())
	{
		Evicted->OnLiveMediaRevoked();
	}

	return true;
}

void FUnrealCanvasLiveMediaBudget::Release(const IUnrealCanvasLiveMediaClient* Client)
{
	if (!Client)
	{
		return;
	}

	Holders.RemoveAll([Client](const TWeakPtr<IUnrealCanvasLiveMediaClient>& Holder)
	{
		const TSharedPtr<IUnrealCanvasLiveMediaClient> Pinned = Holder.Pin();
		return !Pinned.IsValid() || Pinned.Get() == Client;
	});
}

bool FUnrealCanvasLiveMediaBudget::Holds(const IUnrealCanvasLiveMediaClient* Client) const
{
	if (!Client)
	{
		return false;
	}

	return Holders.ContainsByPredicate([Client](const TWeakPtr<IUnrealCanvasLiveMediaClient>& Holder)
	{
		const TSharedPtr<IUnrealCanvasLiveMediaClient> Pinned = Holder.Pin();
		return Pinned.IsValid() && Pinned.Get() == Client;
	});
}

int32 FUnrealCanvasLiveMediaBudget::GetGrantedCount() const
{
	int32 Count = 0;
	for (const TWeakPtr<IUnrealCanvasLiveMediaClient>& Holder : Holders)
	{
		if (Holder.IsValid())
		{
			++Count;
		}
	}

	return Count;
}

FString IUnrealCanvasLiveMediaClient::DescribeLiveMedia() const
{
	const FUnrealCanvasLiveMediaReport Report = ReportLiveMedia();

	FString Line = Report.Kind.IsEmpty() ? TEXT("viewer") : Report.Kind;
	if (!Report.Source.IsEmpty())
	{
		Line += TEXT(" ") + Report.Source;
	}

	Line += FString::Printf(TEXT(" [%s]"), Report.State.IsEmpty() ? TEXT("?") : *Report.State);

	// The handler, when the family has more than one. For 3D this is the difference between a rigged
	// and an unrigged result, and it is not deducible from anything else on the line -- both are `mesh`
	// and both came from the same `.glb`.
	if (!Report.Content.IsEmpty())
	{
		Line += FString::Printf(TEXT(" via %s"), *Report.Content);
	}

	// Only when it is running: printing "0%" beside a paused first frame reads as a stuck decoder,
	// and printing it for a viewer with no timeline at all reads as a bug in the viewer.
	if (Report.bPlaying)
	{
		Line += FString::Printf(TEXT(" playing %d%%"), FMath::RoundToInt(Report.Progress * 100.f));
	}

	// Said out loud only when the two disagree, because that is the interesting case and it is otherwise
	// invisible: a tile that refuses to stop looks exactly like a tile that was told to run.
	if (Report.bPlaying != Report.bIntendedPlaying)
	{
		Line += FString::Printf(TEXT(" (asked to %s, rate %.2f)"),
			Report.bIntendedPlaying ? TEXT("play") : TEXT("stop"), Report.Rate);
	}

	return Line;
}

TArray<FUnrealCanvasLiveMediaReport> FUnrealCanvasLiveMediaBudget::ReportHolders() const
{
	TArray<FUnrealCanvasLiveMediaReport> Reports;
	for (const TWeakPtr<IUnrealCanvasLiveMediaClient>& Holder : Holders)
	{
		if (const TSharedPtr<IUnrealCanvasLiveMediaClient> Pinned = Holder.Pin())
		{
			FUnrealCanvasLiveMediaReport Report = Pinned->ReportLiveMedia();

			// Asked now rather than taken from the client's own report: priority is answered live --
			// hover, selection and playback all change it -- and it is the number the pool would act
			// on this instant, which is the one worth publishing.
			Report.Priority = Pinned->GetLiveMediaPriority();
			Reports.Add(MoveTemp(Report));
		}
	}

	return Reports;
}

TArray<FString> FUnrealCanvasLiveMediaBudget::DescribeHolders() const
{
	TArray<FString> Lines;
	for (const TWeakPtr<IUnrealCanvasLiveMediaClient>& Holder : Holders)
	{
		if (const TSharedPtr<IUnrealCanvasLiveMediaClient> Pinned = Holder.Pin())
		{
			Lines.Add(FString::Printf(TEXT("[p%d] %s"), Pinned->GetLiveMediaPriority(), *Pinned->DescribeLiveMedia()));
		}
	}

	return Lines;
}
