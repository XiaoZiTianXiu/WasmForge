// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RealTimeStylusInterface.h"

#include <StylusInput.h>
#include <StylusInputUtils.h>

#include <GenericPlatform/GenericWindow.h>
#include <Templates/SharedPointer.h>
#include <Widgets/SWindow.h>

#include <Windows/AllowWindowsPlatformTypes.h>
	#include <RTSCOM_i.c>
#include <Windows/HideWindowsPlatformTypes.h>

#include "RealTimeStylusInstance.h"
#include "RealTimeStylusAPI.h"

using namespace UE::StylusInput::Private;

namespace UE::StylusInput::RealTimeStylus
{
	FRealTimeStylusInterface::~FRealTimeStylusInterface()
	{
		FTSTicker::RemoveTicker(DestructionTickerHandle);
	}

	FName FRealTimeStylusInterface::GetName() const
	{
		return FRealTimeStylusAPI::GetName();
	}

	IStylusInputInstance* FRealTimeStylusInterface::CreateInstance(SWindow& Window)
	{
		if (FRefCountedInstance* ExistingRefCountedInstance = Instances.Find(&Window))
		{
			++ExistingRefCountedInstance->RefCount;
			return ExistingRefCountedInstance->Instance.Get();
		}

		HWND OSWindowHandle = [&Window]
		{
			const TSharedPtr<const FGenericWindow> NativeWindow = Window.GetNativeWindow();
			return NativeWindow.IsValid() ? static_cast<HWND>(NativeWindow->GetOSWindowHandle()) : nullptr;
		}();

		if (!OSWindowHandle)
		{
			LogError("RealTimeStylusInterface", "Could not get native window handle.");
			return nullptr;
		}

		FRealTimeStylusInstance* NewInstance = Instances.Emplace(
			&Window, {MakeUnique<FRealTimeStylusInstance>(NextInstanceID++, OSWindowHandle), 1}).Instance.Get();
		if (!ensureMsgf(NewInstance, TEXT("RealTimeStylusInterface: Failed to create stylus input instance.")))
		{
			Instances.Remove(&Window);
			return nullptr;
		}

		return NewInstance;
	}

	bool FRealTimeStylusInterface::ReleaseInstance(IStylusInputInstance* Instance)
	{
		check(Instance);

		FRealTimeStylusInstance *const RealTimeStylusInstance = static_cast<FRealTimeStylusInstance*>(Instance);

		// Find existing instance
		for (TTuple<SWindow*, FRefCountedInstance>& Entry : Instances)
		{
			FRefCountedInstance& RefCountedInstance = Entry.Get<1>();

			if (RefCountedInstance.Instance.Get() == RealTimeStylusInstance)
			{
				// Decrease reference count
				check(RefCountedInstance.RefCount > 0);
				if (--RefCountedInstance.RefCount == 0)
				{
					RealTimeStylusInstance->MarkReleased();

					// Destroy from the core ticker, not on the releasing stack.
					PendingDestruction.Add(MoveTemp(RefCountedInstance.Instance));
					Instances.Remove(Entry.Key);

					if (!DestructionTickerHandle.IsValid())
					{
						DestructionTickerHandle = FTSTicker::GetCoreTicker().AddTicker(TEXT("StylusInputRealTimeStylus"), 0.0f, [this](float)
						{
							DestructionTickerHandle.Reset();

							// Destroy from a local variable; the destructors can pump messages that queue new releases.
							TArray<TUniquePtr<FRealTimeStylusInstance>> InstancesToDestroy = MoveTemp(PendingDestruction);
							return false;
						});
					}
				}

				return true;
			}
		}

		ensureMsgf(false, TEXT("RealTimeStylusInterface: Failed to find provided instance."));
		return false;
	}

	TUniquePtr<IStylusInputInterface> FRealTimeStylusInterface::Create()
	{
		if (FRealTimeStylusAPI::GetInstance().IsValid())
		{
			TUniquePtr<FRealTimeStylusInterface> RealTimeStylusInterface = MakeUnique<FRealTimeStylusInterface>();
			return TUniquePtr<IStylusInputInterface>(MoveTemp(RealTimeStylusInterface));
		}

		return nullptr;
	}
}
