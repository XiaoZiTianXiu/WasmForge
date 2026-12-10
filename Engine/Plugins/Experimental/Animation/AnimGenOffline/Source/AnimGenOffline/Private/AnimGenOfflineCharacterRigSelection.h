// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Misc/Optional.h"
#include "Templates/UniquePtr.h"
#include "Templates/SharedPointer.h"

class AActor;
class FText;
struct FSoftObjectPath;
struct FAnimGenOfflineCharacterSettings;

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineControlRigCompatibilityValidator;
	/** Tick on the game thread and retain the resolver until its resolved assets have been consumed. */
	class FAnimGenOfflineCharacterRigResolver
	{
	public:
		FAnimGenOfflineCharacterRigResolver(const FAnimGenOfflineCharacterSettings& Settings, AActor* Actor, bool bRunAsync = false);
		~FAnimGenOfflineCharacterRigResolver();
		void Tick();
		void Cancel();
		bool IsComplete() const;
		bool IsSuccessful() const;
		const FSoftObjectPath& GetResolvedRig() const;
		/** Reuses the selected candidate check while retaining its input invalidation guards. */
		TSharedPtr<FAnimGenOfflineControlRigCompatibilityValidator> GetResolvedValidator() const;
		/** Reports the current preparation step and asset load fraction when available. */
		void GetProgress(FText& OutStatus, TOptional<float>& OutProgress) const;
		const FText& GetError() const;
		const TArray<FSoftObjectPath>& GetCandidates() const;
		const TArray<FSoftObjectPath>& GetRequestedAssetPaths() const;

	private:
		struct FImplementation;
		TUniquePtr<FImplementation> Implementation;
	};

	/** Orders registry module dependencies before their owning rigs without loading assets. */
	void GatherControlRigLoadOrder(const TArray<FSoftObjectPath>& RigPaths, TArray<FSoftObjectPath>& OutPaths);

	void GatherCharacterControlRigLoadPaths(const FAnimGenOfflineCharacterSettings& Settings, AActor* Actor, TArray<FSoftObjectPath>& OutPaths);
	bool ResolveCharacterControlRig(const FAnimGenOfflineCharacterSettings& Settings, AActor* Actor, FSoftObjectPath& OutRig, FText& OutError, TArray<FSoftObjectPath>* OutCandidates = nullptr, bool bAllowSynchronousLoads = true);
}
