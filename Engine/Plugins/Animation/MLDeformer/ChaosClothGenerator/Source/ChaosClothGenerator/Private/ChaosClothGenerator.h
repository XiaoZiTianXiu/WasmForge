// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Async/AsyncWork.h"
#include "TickableEditorObject.h"
#include "UObject/StrongObjectPtr.h"

DECLARE_LOG_CATEGORY_EXTERN(LogChaosClothGenerator, Log, All);

class UGeometryCache;
class UClothGeneratorProperties;
namespace UE::Chaos::ClothGenerator
{
	class FClothGeneratorProxy;

	enum class EClothGeneratorActions
	{
		NoAction,
		StartGenerate,
		TickGenerate
	};

	class FChaosClothGenerator : public FTickableEditorObject
	{
	public:
		FChaosClothGenerator();
		virtual ~FChaosClothGenerator();

		//~ Begin FTickableEditorObject Interface
		virtual void Tick(float DeltaTime) override;
		virtual TStatId GetStatId() const override;
		virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Always; }
		//~ End FTickableEditorObject Interface

		UClothGeneratorProperties& GetProperties() const;
		void RequestAction(EClothGeneratorActions Action);
		FString ValidateSettings(const UClothGeneratorProperties* Settings) const;
		bool BeginGeneration(const UClothGeneratorProperties* Settings, bool bSaveOutput);
		FString GetStatusJson() const;
		void CancelGeneration();
	private:
		struct FSimResource;
		struct FTaskResource;
		class FLaunchSimsTask;
		// Using dummy TTaskRunner to avoid adding declaration of FTaskResource and FLaunchSimsTask to header file
		template<typename TaskType>
		class TTaskRunner;

		using FProxy = FClothGeneratorProxy;
		using FExecuterType = FAsyncTask<TTaskRunner<FLaunchSimsTask>>;

		void StartGenerate();
		void TickGenerate();
		void FreeTaskResource(bool bCancelled);
		UGeometryCache* GetCache() const;

		TStrongObjectPtr<UClothGeneratorProperties> Properties;
		EClothGeneratorActions PendingAction = EClothGeneratorActions::NoAction;
		FString State = TEXT("Idle");
		FString LastError;
		TArray<int32> SourceFrames;
		int32 OutputSamples = 0;
		bool bSaveGeneratedOutput = true;
		bool bCancellationRequested = false;
		TUniquePtr<FTaskResource> TaskResource;	
	};
};