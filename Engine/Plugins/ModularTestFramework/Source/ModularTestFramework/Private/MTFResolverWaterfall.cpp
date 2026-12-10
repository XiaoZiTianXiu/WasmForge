// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFResolverWaterfall.h"

#include "Containers/Ticker.h"
#include "E2E/MTFWaitHeartbeat.h"
#include "ModularTestLog.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"

namespace UE::MTF::Private
{

void WaitForResolversReady(TFunction<void()> OnReady, TFunction<bool()> IsCancelled)
{
	const double StartSeconds = FPlatformTime::Seconds();
	const double TimeoutSeconds = UMTFTimeoutSettings::Get()->ResolverReadySeconds * UE::MTF::GetEffectiveTimeoutScale();

	auto PollReady = [OnReady = MoveTemp(OnReady), IsCancelled = MoveTemp(IsCancelled), StartSeconds, TimeoutSeconds,
		WaitHeartbeat = FMTFWaitHeartbeat(TEXT("ResolversReady"), TimeoutSeconds, StartSeconds), bWasWaiting = false](float) mutable -> bool
	{
		if (IsCancelled && IsCancelled())
		{
			return false;
		}

		TArray<IModularTestResolver*> Resolvers = IModularFeatures::Get().GetModularFeatureImplementations<IModularTestResolver>(IModularTestResolver::FeatureName);
		Resolvers.RemoveAll([](const IModularTestResolver* Resolver) { return !Resolver->IsEnabled(); });

		const bool bAnyNotReady = Resolvers.ContainsByPredicate([](const IModularTestResolver* Resolver) { return !Resolver->IsReady(); });
		if (bAnyNotReady)
		{
			if (!bWasWaiting)
			{
				UE_LOGF(LogModularTest, Display, "[ResolverWaterfall] Waiting for enabled test resolver(s) to become ready.");
				bWasWaiting = true;
			}

			const double ElapsedSeconds = FPlatformTime::Seconds() - StartSeconds;
			if (!UE::MTF::AreTimeoutsSuppressed() && ElapsedSeconds > TimeoutSeconds)
			{
				UE_LOGF(LogModularTest, Error, "[ResolverWaterfall] Timed out waiting for enabled test resolver(s) to become ready; proceeding, resolution may fail.");
				OnReady();
				return false;
			}

			WaitHeartbeat.Tick(FPlatformTime::Seconds());
			return true;
		}

		if (bWasWaiting)
		{
			UE_LOGF(LogModularTest, Display, "[ResolverWaterfall] All enabled test resolvers are ready.");
		}

		OnReady();
		return false;
	};

	if (PollReady(0.0f))
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(MoveTemp(PollReady)));
	}
}

} // namespace UE::MTF::Private
