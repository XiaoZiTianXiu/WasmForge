// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"

#if WITH_EDITORONLY_DATA

namespace UE::UAF::ControlRig
{
	/**
	 * TDeferredRefresh
	 *
	 * Keeps a deferred refresh of the owning descriptor pending on the core ticker, for as long as that
	 * descriptor's ControlRig asset isn't loaded yet.
	 *
	 * RigVM and the UAF editor data defer their own post-load work through
	 * FCoreUObjectDelegates::OnEndLoadPackage (see UUAFRigVMAssetEditorData::HandlePackageDone). We
	 * cannot: those are UObjects with a lifetime to bind to, whereas a descriptor is a struct whose
	 * PostSerialize can run on the async loading thread, where registering a multicast delegate is not
	 * safe. FTSTicker can be requested from any thread, always ticks on the game thread, and also covers
	 * duplication and paste, which never end-load a package.
	 *
	 * A pending refresh is also what marks the owning descriptor's cached data stale, so there is no
	 * separate flag to keep in step with the registration.
	 *
	 * TOwner must declare this as a member named DeferredRefresh, and must befriend this template:
	 * GetOwner() assumes the member is the only one of its kind and walks back from its own address to
	 * reach the descriptor. Any other use of it would compile and then walk off an address that is not a
	 * descriptor. TOwner must also provide TryRefreshNow(), which refreshes and reports whether it could.
	 */
	template<typename TOwner>
	struct TDeferredRefresh
	{
		TDeferredRefresh() = default;

		// A ticker is bound to a single address, so it is never shared with, nor transferred to, another
		// descriptor. These reproduce the source's pending state at our own address instead
		TDeferredRefresh(const TDeferredRefresh& Other);
		TDeferredRefresh(TDeferredRefresh&& Other);
		TDeferredRefresh& operator=(const TDeferredRefresh& Other);
		TDeferredRefresh& operator=(TDeferredRefresh&& Other);
		~TDeferredRefresh();

		// Requests a refresh to run on the game thread (via core ticker)
		// Callable from any thread, though not concurrently on the same instance.
		// A no-op if a refresh is already pending
		void Request();

		// Cancels a pending refresh. Blocks until the refresh returns if it is executing on another thread
		void Cancel();

		// Whether or not a refresh is pending
		bool IsPending() const;

	private:
		// Recovers the descriptor that owns this member from our own address. Only valid once that
		// descriptor is fully constructed, which is why the copy and move operations read Other rather
		// than the owner
		TOwner& GetOwner();

		bool Tick(float DeltaTime);

		FTSTicker::FDelegateHandle TickerHandle;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	template<typename TOwner>
	TDeferredRefresh<TOwner>::TDeferredRefresh(const TDeferredRefresh& Other)
	{
		if (Other.IsPending())
		{
			Request();
		}
	}

	template<typename TOwner>
	TDeferredRefresh<TOwner>::TDeferredRefresh(TDeferredRefresh&& Other)
	{
		if (Other.IsPending())
		{
			Request();
			Other.Cancel();
		}
	}

	template<typename TOwner>
	TDeferredRefresh<TOwner>& TDeferredRefresh<TOwner>::operator=(const TDeferredRefresh& Other)
	{
		if (&Other != this)
		{
			if (Other.IsPending())
			{
				Request();
			}
			else
			{
				Cancel();
			}
		}

		return *this;
	}

	template<typename TOwner>
	TDeferredRefresh<TOwner>& TDeferredRefresh<TOwner>::operator=(TDeferredRefresh&& Other)
	{
		if (&Other != this)
		{
			if (Other.IsPending())
			{
				Request();
				Other.Cancel();
			}
			else
			{
				Cancel();
			}
		}

		return *this;
	}

	template<typename TOwner>
	TDeferredRefresh<TOwner>::~TDeferredRefresh()
	{
		Cancel();
	}

	template<typename TOwner>
	bool TDeferredRefresh<TOwner>::IsPending() const
	{
		return TickerHandle.IsValid();
	}

	template<typename TOwner>
	void TDeferredRefresh<TOwner>::Request()
	{
		if (IsPending())
		{
			return;	// Already pending
		}

		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &TDeferredRefresh::Tick));
	}

	template<typename TOwner>
	void TDeferredRefresh<TOwner>::Cancel()
	{
		if (TickerHandle.IsValid())
		{
			// Blocks until the refresh returns if it is executing on another thread, which is what lets
			// the destructor guarantee the ticker can never reach a destroyed descriptor
			FTSTicker::RemoveTicker(TickerHandle);
			TickerHandle.Reset();
		}
	}

	template<typename TOwner>
	TOwner& TDeferredRefresh<TOwner>::GetOwner()
	{
		static constexpr SIZE_T OwnerOffset = STRUCT_OFFSET(TOwner, DeferredRefresh);
		return *reinterpret_cast<TOwner*>(reinterpret_cast<uint8*>(this) - OwnerOffset);
	}

	template<typename TOwner>
	bool TDeferredRefresh<TOwner>::Tick(float DeltaTime)
	{
		check(IsInGameThread());

		// Keep ticking until the rig is loaded and the refresh can run
		return !GetOwner().TryRefreshNow();
	}
}

#endif // WITH_EDITORONLY_DATA
