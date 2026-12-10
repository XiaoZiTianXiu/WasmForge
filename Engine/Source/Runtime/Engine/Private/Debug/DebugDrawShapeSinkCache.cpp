// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debug/DebugDrawShapeSink.h"
#include "Delegates/IDelegateInstance.h"
#include "Features/IModularFeatures.h"
#include "HAL/Platform.h"
#include "Logging/LogMacros.h"
#include "Misc/AssertionMacros.h"

namespace
{
	/**
	 * Singleton cache for the registered IDebugDrawShapeSink modular-feature implementation.
	 *
	 * Modeled on FImmediateRenderSinkCache (Engine/Source/Runtime/Engine/Private/VisualLogger/VisualLogger.cpp): Meyers singleton + AddRaw subscription with explicit Remove in the destructor.
	 * Exposed externally only via UE::Debug::TryGetShapeSink(); the class itself stays private to this TU so callers cannot bypass the free function.
	 *
	 * Threading: read + write are both game-thread-only.
	 *  - All known consumers run on GT (UDebugDrawService::Draw callback, DrawDebug* helpers, CreateDebugSceneProxy).
	 *  - RegisterModularFeature / UnregisterModularFeature broadcast on the caller's thread; the DebugDraw plugin registers via FDelayedAutoRegisterHelper at EndOfEngineInit (GT) and unregisters via FCoreDelegates::OnEnginePreExit (GT).
	 *  - No locking needed; reads return a plain pointer.
	 *
	 * Lifetime: IModularFeatures lives in Core, which outlives Engine. The destructor's Remove(Handle) calls are safe at process teardown.
	 */
	class FDebugDrawShapeSinkCache
	{
	public:
		static FDebugDrawShapeSinkCache& Get()
		{
			static FDebugDrawShapeSinkCache Instance;
			return Instance;
		}

		IDebugDrawShapeSink* TryGet() const
		{
			// Few calls per frame (one per CreateDebugSceneProxy + one per UDebugDrawService::Draw broadcast).
			check(IsInGameThread());
			return CachedSink;
		}

	private:
		FDebugDrawShapeSinkCache()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = IDebugDrawShapeSink::GetModularFeatureName();

			// Subscribe first, then prime.
			// Inverse ordering of FImmediateRenderSinkCache (that one subscribes-first-prime-second under a write lock to dedupe a race).
			// No lock needed here (GT-only contract); a duplicate update from the handler firing during prime is harmless since the cached pointer is single-valued.
			RegisteredHandle = Features.OnModularFeatureRegistered().AddRaw(this, &FDebugDrawShapeSinkCache::OnFeatureRegistered);
			UnregisteredHandle = Features.OnModularFeatureUnregistered().AddRaw(this, &FDebugDrawShapeSinkCache::OnFeatureUnregistered);

			// Prime: covers the case where the DebugDraw plugin registered before our singleton constructed.
			if (Features.IsModularFeatureAvailable(FeatureName))
			{
				CachedSink = &Features.GetModularFeature<IDebugDrawShapeSink>(FeatureName);
			}
		}

		~FDebugDrawShapeSinkCache()
		{
			// IModularFeatures lives in Core; Core outlives Engine; Remove(Handle) is safe at process teardown.
			IModularFeatures& Features = IModularFeatures::Get();
			Features.OnModularFeatureRegistered().Remove(RegisteredHandle);
			Features.OnModularFeatureUnregistered().Remove(UnregisteredHandle);
		}

		void OnFeatureRegistered(const FName& Type, IModularFeature* Feature)
		{
			if (Type == IDebugDrawShapeSink::GetModularFeatureName())
			{
				// Singular-sink contract: a second registration silently shadows the previous sink.
				// Warn so the contract violation is visible; behavior is "last writer wins".
				if (CachedSink != nullptr && CachedSink != static_cast<IDebugDrawShapeSink*>(Feature))
				{
					UE_LOG(LogCore, Warning, TEXT("FDebugDrawShapeSinkCache: a second IDebugDrawShapeSink was registered; the previous sink will be shadowed."));
				}
				CachedSink = static_cast<IDebugDrawShapeSink*>(Feature);
			}
		}

		void OnFeatureUnregistered(const FName& Type, IModularFeature* Feature)
		{
			if (Type == IDebugDrawShapeSink::GetModularFeatureName() && CachedSink == static_cast<IDebugDrawShapeSink*>(Feature))
			{
				CachedSink = nullptr;
			}
		}

		IDebugDrawShapeSink* CachedSink = nullptr;
		FDelegateHandle RegisteredHandle;
		FDelegateHandle UnregisteredHandle;
	};
}

namespace UE::Debug
{
	IDebugDrawShapeSink* TryGetShapeSink()
	{
		return FDebugDrawShapeSinkCache::Get().TryGet();
	}
}
