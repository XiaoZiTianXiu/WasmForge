// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/System.h"

#include "CodeRunnerBegin.h"
#include "BitWriterResourceKey.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Serialization/BitWriter.h"
#include "HAL/IConsoleManager.h"
#include "HAL/LowLevelMemTracker.h"
#include "HAL/PlatformCrt.h"
#include "Logging/LogCategory.h"
#include "Logging/LogMacros.h"
#include "Misc/AssertionMacros.h"
#include "Misc/ScopeLock.h"
#include "MuR/CodeRunner.h"
#include "MuR/CodeVisitor.h"
#include "MuR/AnimClass.h"
#include "MuR/Mesh.h"
#include "MuR/Model.h"
#include "MuR/MutableMath.h"
#include "MuR/MutableString.h"
#include "MuR/MutableTrace.h"
#include "MuR/Operations.h"
#include "MuR/Parameters.h"
#include "MuR/Platform.h"
#include "MuR/Serialisation.h"
#include "MuR/MutableRuntimeModule.h"
#include "MuR/RomManager.h"
#include "Templates/Invoke.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "PackedNormal.h"
#include "Engine/SkeletalMesh.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(System)


TAutoConsoleVariable<bool> CVarRollbackReuseProgramCacheBetweenUpdates (
	TEXT("Mutable.Rollback.ReuseProgramCacheBetweenUpdates"),
	true,
	TEXT("If set to true, the program cache will be kept untouched between calls to the BeginUpdate_mutableThread. If set to false, then the LiveInstance program cache will be fully cleared between calls to the mentioned method."),
	ECVF_Default
);


DECLARE_STATS_GROUP(TEXT("MutableCore"), STATGROUP_MutableCore, STATCAT_Advanced);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Working Memory"), STAT_MutableWorkingMemory, STATGROUP_MutableCore);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Working Memory Excess"), STAT_MutableWorkingMemoryExcess, STATGROUP_MutableCore);
DECLARE_DWORD_ACCUMULATOR_STAT(TEXT("Current Memory"), STAT_MutableCurrentMemory, STATGROUP_MutableCore);

namespace 
{

bool bEnableDetailedMemoryBudgetExceededLogging = false;
static FAutoConsoleVariableRef CVarEnableDetailedMemoryBudgetExceededLogging (
	TEXT("mutable.EnableDetailedMemoryBudgetExceededLogging"),
	bEnableDetailedMemoryBudgetExceededLogging,
	TEXT("If set to true, enables a more detailed logging when memory budget is exceeded. Only for Debug and Development builds."),
	ECVF_Default);
}

namespace UE::Mutable::Private::MemoryCounters
{
	std::atomic<SSIZE_T>& FInternalMemoryCounter::Get()
	{
		static std::atomic<SSIZE_T> Counter{0};
		return Counter;
	}
}

namespace UE::Mutable::Private
{
	MUTABLE_IMPLEMENT_ENUM_SERIALISABLE(ETextureCompressionStrategy);

	TRACE_DECLARE_INT_COUNTER(MutableRuntime_LiveInstances,		TEXT("MutableRuntime/LiveInstances"));
	TRACE_DECLARE_INT_COUNTER(MutableRuntime_Updates,			TEXT("MutableRuntime/Updates"));

	TRACE_DECLARE_INT_COUNTER(MutableRuntime_MemInternal,	TEXT("MutableRuntime/MemInternal"));
	TRACE_DECLARE_INT_COUNTER(MutableRuntime_MemTemp,		TEXT("MutableRuntime/MemTemp"));
	TRACE_DECLARE_INT_COUNTER(MutableRuntime_MemPool,		TEXT("MutableRuntime/MemPool"));
	TRACE_DECLARE_INT_COUNTER(MutableRuntime_MemCache,		TEXT("MutableRuntime/MemCache"));
	TRACE_DECLARE_INT_COUNTER(MutableRuntime_MemRom,		TEXT("MutableRuntime/MemRom"));
	TRACE_DECLARE_INT_COUNTER(MutableRuntime_MemImage,		TEXT("MutableRuntime/MemImage"));
	TRACE_DECLARE_INT_COUNTER(MutableRuntime_MemMesh,		TEXT("MutableRuntime/MemMesh"));
	TRACE_DECLARE_INT_COUNTER(MutableRuntime_MemStream,		TEXT("MutableRuntime/MemStream"));
	TRACE_DECLARE_INT_COUNTER(MutableRuntime_MemTotal,		TEXT("MutableRuntime/MemTotal"));
	TRACE_DECLARE_INT_COUNTER(MutableRuntime_MemBudget,		TEXT("MutableRuntime/MemBudget"));


	std::atomic<uint32> FSystem::RomTick = 0;

	
    FSystem::FSystem(const FSettings& InSettings)
    {
    	LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));

    	Settings = InSettings;
	
    	WorkingMemoryManager.BudgetBytes = Settings.WorkingMemoryBytes;

    	UpdateStats();
    }

   
    void FSystem::SetStreamingInterface(const TSharedPtr<FModelReader>& InInterface)
    {
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
       
        StreamInterface = InInterface;
    }


	void FSystem::SetTaskGraph(const TSharedPtr<FMutableTaskGraph>& InTaskGraph)
	{
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));

		FScopeLock Lock(&TaskGraphLock);

		TaskGraph = InTaskGraph;
	}


	TSharedPtr<FMutableTaskGraph> FSystem::GetTaskGraph() const
	{
		// Locked against SetTaskGraph.
		FScopeLock Lock(&TaskGraphLock);

		return TaskGraph;
	}


	void FSystem::SetWorkingMemoryBytes(uint64 InBytes)
	{
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(SetWorkingMemoryBytes);

		WorkingMemoryManager.BudgetBytes = InBytes;
		WorkingMemoryManager.EnsureBudgetBelow(0, nullptr);

		UpdateStats();
	}
	
   
    TSharedRef<FLiveInstance> FSystem::NewInstance( const TSharedPtr<FModel>& InModel,
    	const TSharedPtr<FExternalResourceProvider>& ExternalResourceProvider,
    	const FImageOperator::FImagePixelFormatFunc& PixelFormatOverride,
		const TSharedPtr<FLiveInstanceLogger>& LiveInstanceLogger)
    {
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(NewInstance);
    	check(InModel)

		TSharedRef<FLiveInstance> InstanceData = MakeShared<FLiveInstance>();
		InstanceData->Instance = nullptr;
		InstanceData->Model = InModel;
		InstanceData->State = -1;
    	InstanceData->ExternalResourceProvider = ExternalResourceProvider;
    	InstanceData->PixelFormatOverride = PixelFormatOverride;
    	InstanceData->UpdateLogger = LiveInstanceLogger;

		InstanceData->UpdateLogger->LogUpdateMessage(TEXT("Creating Mutable instance"), ELogVerbosity::Verbose);
    	
		{
			TScopeLock<FMutex> LockGuard(WorkingMemoryManager.LiveInstancesMutex);
			WorkingMemoryManager.LiveInstances.Add(InstanceData.ToWeakPtr());
			WorkingMemoryManager.LiveInstances.RemoveAllSwap([](const TWeakPtr<FLiveInstance>& Instance)
			{
				return !Instance.IsValid();
			});
		}
		return InstanceData;
	}

	
    TSharedRef<FLiveInstance> FSystem::NewBuildInstance(const TSharedPtr<FModel>& InModel,
		const TSharedPtr<const FParameters>& InParameters,
	    const TSharedPtr<FExternalResourceProvider>& ExternalResourceProvider)
    {
    	MUTABLE_CPUPROFILER_SCOPE(NewBuildInstance);

    	UE_LOGF(LogMutableCore, Verbose, "Creating Mutable instance");
    	check(InModel)
    	
    	TSharedRef<FLiveInstance> InstanceData = MakeShared<FLiveInstance>();
    	InstanceData->Instance = nullptr;
    	InstanceData->Parameters = InParameters;
    	InstanceData->Model = InModel;
    	InstanceData->State = -1;
    	InstanceData->ExternalResourceProvider = ExternalResourceProvider;
    	InstanceData->UpdateLogger = MakeShared<FLiveInstanceLogger>();

    	return InstanceData;
    }


    //---------------------------------------------------------------------------------------------
    void FSystem::BeginUpdate_GameThread(const TSharedRef<FLiveInstance>& LiveInstance,uint32 InLodMask)
    {
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(BeginUpdate_GameThread);

		check(LiveInstance->Parameters);

    	CodeRunnerBegin Runner(LiveInstance, InLodMask);

    	check(LiveInstance->State >= 0);
    	FScheduledOpInline Root(LiveInstance->Model->GetProgram().States[LiveInstance->State].Root, 0, true);
    	Runner.RunCode(FScheduledOpInline(Root, 0));
	}

	
	namespace
	{
		/** State of a finished single root run, see LaunchCodeRun. */
		struct FCodeRunCompletion
		{
			FProgramCache& Cache;
			FCacheAddress Root;

			/** False if the root was aborted: its hit is already released and it must not be loaded. */
			bool bRootComputed = false;

			/** The root was computed without unrecoverable errors. */
			bool bSuccess = false;
		};


		/** Heleper to return Result once Prerequisite completes. Used as the continuation tasks when we early-out. */
		template<typename ResultType>
		UE::Tasks::TTask<ResultType> LaunchResultAfter(const TCHAR* DebugName, const UE::Tasks::FTask& Prerequisite, ResultType Result)
		{
			return UE::Tasks::Launch(DebugName,
				[Result = MoveTemp(Result)]() mutable -> ResultType
				{
					return MoveTemp(Result);
				},
				UE::Tasks::Prerequisites(Prerequisite),
				UE::Tasks::ETaskPriority::Inherit,
				UE::Tasks::EExtendedTaskPriority::Inline);
		}


		/**
		 * Computes Root once Prerequisite completes, then OnCompleted(const FCodeRunCompletion&) returns the result.
		 * OnCompleted must load the root if it was computed. It runs right after the run, possibly in the Game Thread,
		 * keep it cheap.
		 */
		template<typename ResultType, typename OnCompletedType>
		UE::Tasks::TTask<ResultType> LaunchCodeRun(
			const TCHAR* DebugName,
			const UE::Tasks::FTask& Prerequisite,
			const TSharedRef<FSystem>& System,
			const TSharedRef<FLiveInstance>& LiveInstance,
			FCacheAddress Root,
			OnCompletedType&& OnCompleted)
		{
			struct FContext
			{
				TSharedPtr<CodeRunner> Runner;
			};
			TSharedRef<FContext> Context = MakeShared<FContext>();

			UE::Tasks::FTask RunnerTask = UE::Tasks::Launch(DebugName,
				[Context, System, LiveInstance, Root]()
				{
					Context->Runner = CodeRunner::Create(LiveInstance, System->Settings, System, EExecutionStrategy::MinimizeMemory);
					Context->Runner->StartRun(MakeConstArrayView(&Root, 1));
				},
				UE::Tasks::Prerequisites(Prerequisite),
				UE::Tasks::ETaskPriority::Inherit);

			return UE::Tasks::Launch(DebugName,
				[Context, LiveInstance, Root, OnCompleted = Forward<OnCompletedType>(OnCompleted)]() mutable -> ResultType
				{
					FProgramCache& Cache = *LiveInstance->Cache;

					// An aborted root will not be loaded, balance the hit added by the runner.
					const bool bRootComputed = !Cache.IsAborted(Root);
					if (!bRootComputed)
					{
						Cache.UpdateHitCount(Root, -1);
					}

					const bool bSuccess = bRootComputed && !Context->Runner->HasUnrecoverableError();
					return OnCompleted(FCodeRunCompletion{ Cache, Root, bRootComputed, bSuccess });
				},
				UE::Tasks::Prerequisites(RunnerTask),
				UE::Tasks::ETaskPriority::Inherit,
				UE::Tasks::EExtendedTaskPriority::Inline);
		}


		/** Evaluates Root, which must have the given data type. The value stays default unless the run succeeded. */
		template<typename ValueType>
		UE::Tasks::TTask<TGetResult<ValueType>> LaunchGetValue(
			const TCHAR* DebugName,
			const UE::Tasks::FTask& Prerequisite,
			const TSharedRef<FSystem>& System,
			const TSharedRef<FLiveInstance>& LiveInstance,
			FCacheAddress Root,
			EDataType DataType,
			ValueType (FProgramCache::*Load)(FCacheAddress),
			const ValueType& DefaultValue = ValueType())
		{
			if (GetOpDataType(LiveInstance->Model->GetProgram().GetOpType(Root.At)) != DataType)
			{
				return LaunchResultAfter(DebugName, Prerequisite, TGetResult<ValueType>{ DefaultValue, false });
			}

			return LaunchCodeRun<TGetResult<ValueType>>(DebugName, Prerequisite, System, LiveInstance, Root,
				[Load, DefaultValue](const FCodeRunCompletion& Completion)
				{
					TGetResult<ValueType> Result { DefaultValue, false };

					if (Completion.bRootComputed)
					{
						ValueType Value = Invoke(Load, Completion.Cache, Completion.Root);
						if (Completion.bSuccess)
						{
							Result.Value = MoveTemp(Value);
							Result.bWasOperationSuccessful = true;
						}
					}

					return Result;
				});
		}
	}


    UE::Tasks::TTask<TManagedPtr<const FInstance>> FSystem::BeginUpdate_MutableThread(const TSharedRef<FLiveInstance>& LiveInstance, bool bClearCacheLayer1)
    {
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(BeginUpdate_MutableThread);
		TRACE_COUNTER_INCREMENT(MutableRuntime_Updates);

		// In case of failure return an empty instance, to prevent following code to have to check it every time.
		if (!LiveInstance->Parameters)
		{
			LiveInstance->UpdateLogger->LogUpdateMessage(TEXT("Invalid parameters in mutable update."));
			return UE::Tasks::MakeCompletedTask<TManagedPtr<const FInstance>>(MakeManaged<FInstance>());
		}

		const FProgram& Program = LiveInstance->Model->GetProgram();

    	const int32 LiveInstanceState = LiveInstance->State;

		const bool bValidState = LiveInstanceState >= 0 && LiveInstanceState < (int32)Program.States.Num();
		if (!bValidState)
		{
			LiveInstance->UpdateLogger->LogUpdateMessage(TEXT("Invalid state in mutable update."));
			return UE::Tasks::MakeCompletedTask<TManagedPtr<const FInstance>>(MakeManaged<FInstance>());
		}

		// This may free resources that allow us to use less memory.
		LiveInstance->Instance = nullptr;

    	// Program cache setup
    	{
			FProgramCache::EClearFlags ClearFlags = FProgramCache::EClearFlags::Unlocked;
			if (bClearCacheLayer1)
			{
				EnumAddFlags(ClearFlags, FProgramCache::EClearFlags::Locked);
			}

			LiveInstance->Cache->Clear(ClearFlags);

			// Prepare instance cache
			if (Program.States.IsValidIndex(LiveInstanceState))
			{
				const FProgram::FState& State = Program.States[LiveInstanceState];
				for (uint32 Address : State.m_updateCache)
				{
					LiveInstance->Cache->LockAddress(FCacheAddress(Address, 0));
				}
			}
    	}

		const FCacheAddress Root(Program.States[LiveInstanceState].Root, 0);

		return LaunchCodeRun<TManagedPtr<const FInstance>>(TEXT("FSystem::BeginUpdate_MutableThread"), UE::Tasks::FTask(), AsShared(), LiveInstance, Root,
			[LiveInstance](const FCodeRunCompletion& Completion)
			{
				TManagedPtr<const FInstance> Result;
				if (Completion.bRootComputed)
				{
					Result = Completion.Cache.LoadInstance(Completion.Root);
				}

				if (!Completion.bSuccess)
				{
					Result = nullptr;
				}

				LiveInstance->Instance = Result;

				if (!Result)
				{
					Result = MakeManaged<FInstance>();
				}

				return Result;
			});
	}

	UE::Tasks::TTask<FGetImageResult> FSystem::GetImage(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, const FImageId& ImageId, int32 MipsToSkip)
	{
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(SystemGetImage);

		const bool bIsValidImage = ImageId && GetOpDataType(LiveInstance->Model->GetProgram().GetOpType(ImageId.GetKey()->Address)) == EDataType::Image;
		if (!bIsValidImage)
		{
			FGetImageResult Output;
			Output.bWasOperationSuccessful = false;
			Output.MutableImage = MakeManaged<FImage>();
			return LaunchResultAfter(TEXT("FSystem::GetImageInvalid"), Prerequisite, MoveTemp(Output));
		}

		const FCacheAddress Root(ImageId.GetKey()->Address, MipsToSkip);

		return LaunchCodeRun<FGetImageResult>(TEXT("FSystem::GetImage"), Prerequisite, AsShared(), LiveInstance, Root,
			[](const FCodeRunCompletion& Completion)
			{
				TManagedPtr<const FImage> Result;
				if (Completion.bRootComputed)
				{
					Result = Completion.Cache.LoadImage(Completion.Root);
				}

				if (!Result)
				{
					Result = MakeManaged<FImage>(16, 16, 1, EImageFormat::RGBA_UByte, EInitializationType::Black);
				}

				FGetImageResult Output;
				Output.MutableImage = Result;
				Output.bWasOperationSuccessful = Completion.bSuccess;
				Output.EndEvents = Completion.Cache.GetPendingLoads();

				return Output;
			});
	}


	UE::Tasks::TTask<FGetImageDescResult> FSystem::GetImageDesc(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, const FImageId& ImageId)
	{
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(SystemGetImageDesc);

		const bool bIsValidImage = ImageId && GetOpDataType(LiveInstance->Model->GetProgram().GetOpType(ImageId.GetKey()->Address)) == EDataType::Image;
		if (!bIsValidImage)
		{
			FGetImageDescResult Output;
			Output.bWasOperationSuccessful = false;
			return LaunchResultAfter(TEXT("FSystem::GetImageDescInvalid"), Prerequisite, MoveTemp(Output));
		}

		// GetImageDesc may call normal execution paths where meshes are computed.
		const FCacheAddress Root(ImageId.GetKey()->Address, 0, FScheduledOp::EType::ImageDesc);

		return LaunchCodeRun<FGetImageDescResult>(TEXT("FSystem::GetImageDesc"), Prerequisite, AsShared(), LiveInstance, Root,
			[](const FCodeRunCompletion& Completion)
			{
				FGetImageDescResult Result;
				if (Completion.bRootComputed)
				{
					Result.ImageDesc = Completion.Cache.LoadImageDesc(Completion.Root);
				}
				Result.bWasOperationSuccessful = Completion.bSuccess;
				Result.EndEvents = Completion.Cache.GetPendingLoads();

				Completion.Cache.Clear(FProgramCache::EClearFlags::ImageDesc);

				return Result;
			});
	}


	UE::Tasks::TTask<FGetSkeletalMeshResult> FSystem::GetSkeletalMesh(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, FOperation::ADDRESS RootAddress, uint16 ExecutionOptions)
    {
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(SystemGetSkeletalMesh);

		UE::Mutable::Private::EOpType OpType = LiveInstance->Model->GetProgram().GetOpType(RootAddress);
		if (GetOpDataType(OpType) != EDataType::SkeletalMesh)
		{
			FGetSkeletalMeshResult Output;
			Output.MutableSkeletalMesh = MakeManaged<FSkeletalMesh>();
			Output.bWasOperationSuccessful = false;
			return LaunchResultAfter(TEXT("FSystem::GetSkeletalMeshInvalid"), Prerequisite, MoveTemp(Output));
		}

		const FCacheAddress Root(RootAddress, ExecutionOptions);

		return LaunchCodeRun<FGetSkeletalMeshResult>(TEXT("FSystem::GetSkeletalMesh"), Prerequisite, AsShared(), LiveInstance, Root,
			[](const FCodeRunCompletion& Completion)
			{
				TManagedPtr<const FSkeletalMesh> Result;
				if (Completion.bRootComputed)
				{
					check(Completion.Cache.IsSet(Completion.Root));
					Result = Completion.Cache.LoadSkeletalMesh(Completion.Root);
				}

				if (!Result)
				{
					Result = MakeManaged<FSkeletalMesh>();
				}

				FGetSkeletalMeshResult Output;
				Output.MutableSkeletalMesh = Result;
				Output.bWasOperationSuccessful = Completion.bSuccess;
				Output.EndEvents = Completion.Cache.GetPendingLoads();

				return Output;
			});
	}

	UE::Tasks::TTask<FGetSkeletalMeshResult> FSystem::GetSkeletalMesh(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, const FSkeletalMeshGeometryId& SkeletalMeshGeometryId, const uint16 ExecutionOptions)
    {
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(SystemGetSkeletalMeshFromId);

		if (!SkeletalMeshGeometryId)
		{
			FGetSkeletalMeshResult Output;
			Output.MutableSkeletalMesh = MakeManaged<FSkeletalMesh>();
			Output.bWasOperationSuccessful = false;
			return LaunchResultAfter(TEXT("FSystem::GetSkeletalMeshInvalid"), Prerequisite, MoveTemp(Output));
		}

		FOperation::ADDRESS RootAddress = SkeletalMeshGeometryId.GetKey()->Address;
		return GetSkeletalMesh(Prerequisite, LiveInstance, RootAddress, ExecutionOptions);
	}


	UE::Tasks::TTask<FGetAnimClassResult> FSystem::GetAnimClass(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, const FAnimClassId& AnimClassId)
    {
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(SystemGetAnimClass);

		const bool bIsValidAnimClass = AnimClassId && GetOpDataType(LiveInstance->Model->GetProgram().GetOpType(AnimClassId.GetKey()->Address)) == EDataType::AnimClass;
		if (!bIsValidAnimClass)
		{
			FGetAnimClassResult Output;
			Output.MutableAnimClass = MakeManaged<FAnimClass>();
			Output.bWasOperationSuccessful = false;
			return LaunchResultAfter(TEXT("FSystem::GetAnimClassInvalid"), Prerequisite, MoveTemp(Output));
		}

		const FCacheAddress Root(AnimClassId.GetKey()->Address, 0);

		return LaunchCodeRun<FGetAnimClassResult>(TEXT("FSystem::GetAnimClass"), Prerequisite, AsShared(), LiveInstance, Root,
			[](const FCodeRunCompletion& Completion)
			{
				TManagedPtr<const FAnimClass> Result;
				if (Completion.bRootComputed)
				{
					check(Completion.Cache.IsSet(Completion.Root));
					Result = Completion.Cache.LoadAnimClass(Completion.Root);
				}

				if (!Result)
				{
					Result = MakeManaged<FAnimClass>();
				}

				FGetAnimClassResult Output;
				Output.MutableAnimClass = Result;
				Output.bWasOperationSuccessful = Completion.bSuccess;
				Output.EndEvents = Completion.Cache.GetPendingLoads();

				return Output;
			});
	}


	UE::Tasks::TTask<FGetMaterialResult> FSystem::GetMaterial(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, const FMaterialId& MaterialId)
	{
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(SystemGetMaterial);

		const bool bIsValidMaterial = MaterialId && GetOpDataType(LiveInstance->Model->GetProgram().GetOpType(MaterialId.GetKey()->Address)) == EDataType::Material;
		if (!bIsValidMaterial)
		{
			FGetMaterialResult Output;
			Output.MutableMaterial = MakeManaged<FMaterial>();
			Output.bWasOperationSuccessful = false;
			return LaunchResultAfter(TEXT("FSystem::GetMaterialInvalid"), Prerequisite, MoveTemp(Output));
		}

		const FCacheAddress Root(MaterialId.GetKey()->Address, 0);

		return LaunchCodeRun<FGetMaterialResult>(TEXT("FSystem::GetMaterial"), Prerequisite, AsShared(), LiveInstance, Root,
			[](const FCodeRunCompletion& Completion)
			{
				TManagedPtr<const FMaterial> Result;
				if (Completion.bRootComputed)
				{
					Result = Completion.Cache.LoadMaterial(Completion.Root);
				}

				if (!Result)
				{
					Result = MakeManaged<FMaterial>();
				}

				FGetMaterialResult Output;
				Output.MutableMaterial = Result;
				Output.bWasOperationSuccessful = Completion.bSuccess;
				Output.EndEvents = Completion.Cache.GetPendingLoads();

				return Output;
			});
	}


	UE::Tasks::TTask<TGetResult<bool>> FSystem::GetBool(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, FOperation::ADDRESS Address)
	{
		return LaunchGetValue(TEXT("FSystem::GetBool"), Prerequisite, AsShared(), LiveInstance, FCacheAddress(Address, 0), EDataType::Bool, &FProgramCache::LoadBool);
	}


	UE::Tasks::TTask<TGetResult<int32>> FSystem::GetInt(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, FOperation::ADDRESS Address)
	{
		return LaunchGetValue(TEXT("FSystem::GetInt"), Prerequisite, AsShared(), LiveInstance, FCacheAddress(Address, 0), EDataType::Int, &FProgramCache::LoadInt);
	}


	UE::Tasks::TTask<TGetResult<float>> FSystem::GetScalar(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, FOperation::ADDRESS Address)
	{
		return LaunchGetValue(TEXT("FSystem::GetScalar"), Prerequisite, AsShared(), LiveInstance, FCacheAddress(Address, 0), EDataType::Scalar, &FProgramCache::LoadScalar);
	}


	UE::Tasks::TTask<TGetResult<FVector4f>> FSystem::GetColor(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, FOperation::ADDRESS Address)
	{
		return LaunchGetValue(TEXT("FSystem::GetColor"), Prerequisite, AsShared(), LiveInstance, FCacheAddress(Address, 0), EDataType::Color, &FProgramCache::LoadColor, FVector4f(0, 0, 0, 1));
	}


	UE::Tasks::TTask<TGetResult<FProjector>> FSystem::GetProjector(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, FOperation::ADDRESS Address)
	{
		return LaunchGetValue(TEXT("FSystem::GetProjector"), Prerequisite, AsShared(), LiveInstance, FCacheAddress(Address, 0), EDataType::Projector, &FProgramCache::LoadProjector);
	}


	UE::Tasks::TTask<TGetResult<TManagedPtr<const String>>> FSystem::GetString(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, FOperation::ADDRESS Address)
	{
		return LaunchGetValue(TEXT("FSystem::GetString"), Prerequisite, AsShared(), LiveInstance, FCacheAddress(Address, 0), EDataType::String, &FProgramCache::LoadString);
	}


	UE::Tasks::TTask<TGetResult<TManagedPtr<const FLayout>>> FSystem::GetLayout(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, FOperation::ADDRESS Address)
	{
		return LaunchGetValue(TEXT("FSystem::GetLayout"), Prerequisite, AsShared(), LiveInstance, FCacheAddress(Address, 0), EDataType::Layout, &FProgramCache::LoadLayout);
	}


	UE::Tasks::TTask<TGetResult<TManagedPtr<const FMesh>>> FSystem::GetMesh(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, FOperation::ADDRESS Address, EMeshContentFlags MeshContentFilter)
	{
		const FCacheAddress Root(Address, static_cast<uint16>(MeshContentFilter));
		return LaunchGetValue(TEXT("FSystem::GetMesh"), Prerequisite, AsShared(), LiveInstance, Root, EDataType::Mesh, &FProgramCache::LoadMesh);
	}


	UE::Tasks::TTask<TGetResult<TManagedPtr<const FImage>>> FSystem::GetImage(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance, FOperation::ADDRESS Address, int32 MipsToSkip)
	{
		const FCacheAddress Root(Address, MipsToSkip);
		return LaunchGetValue(TEXT("FSystem::GetImageFromAddress"), Prerequisite, AsShared(), LiveInstance, Root, EDataType::Image, &FProgramCache::LoadImage);
	}


	void FSystem::EndUpdate(const TSharedRef<FLiveInstance>& LiveInstance, bool bClearRoms, bool bFreeCache)
	{
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(EndUpdate);

		LiveInstance->Instance = nullptr;

		// We don't want to clear the cache layer 1 because it contains data that can be useful for a 
		// future update (same states, just runtime parameters changed).
		//LiveInstance->Cache->ClearLayer1();

		// We need to clear the layer 0 cache, because it contains data that is only valid for the current 
		// parameter values (unless it is data marked as state cache)
		
		FProgramCache::EClearFlags ClearFlags = FProgramCache::EClearFlags::Unlocked;
		if (bFreeCache)
		{
			EnumAddFlags(ClearFlags, FProgramCache::EClearFlags::Locked | FProgramCache::EClearFlags::FreeMemory); 
		}
		LiveInstance->Cache->Clear(ClearFlags);
	

		// Reduce the cache until it fits the limit.
		// Not providing a cache at this point as there is no need of keeping the cache active anymore
		WorkingMemoryManager.EnsureBudgetBelow(0, nullptr);

		if (bClearRoms)
		{
			LiveInstance->Model->RomManager.UnloadRoms();
		}
		
		UpdateStats();
	}
	

    //---------------------------------------------------------------------------------------------
    class FParameterRelevancyVisitor : public UniqueDiscreteCoveredCodeVisitor<>, public TSharedFromThis<FParameterRelevancyVisitor>
    {
    public:

        FParameterRelevancyVisitor(const TSharedRef<FSystem>& InSystem, const TSharedRef<FLiveInstance>& InLiveInstance)
			: UniqueDiscreteCoveredCodeVisitor<>(InLiveInstance)
			, System(InSystem)
        {
        }

		/**
		 * Visits until every path waits for a selector, then evaluates all of them in a single run and resumes once they
		 * are known. Must be called inside a task, the next steps are nested in it.
		 */
		void Step()
		{
			MUTABLE_CPUPROFILER_SCOPE(ParameterRelevancy);

			const TArray<FOperation::ADDRESS> Selectors = Continue();
			if (Selectors.IsEmpty())
			{
				// Every wave has loaded or released its roots, any hit left means the counts went out of balance.
				checkSlow(!bHitCountsClearedAtBegin || LiveInstance->Cache->CheckHitCountsCleared());
				return;
			}

			TArray<FCacheAddress> Roots;
			Roots.Reserve(Selectors.Num());
			for (FOperation::ADDRESS Selector : Selectors)
			{
				Roots.Emplace(Selector, 0);
			}

			TSharedRef<FParameterRelevancyVisitor> Visitor = AsShared();

			UE::Tasks::FTask RunnerTask = UE::Tasks::Launch(TEXT("FSystem::GetParameterRelevancySelectors"),
				[Visitor, Roots]()
				{
					CodeRunner::Create(Visitor->LiveInstance, Visitor->System->Settings, Visitor->System, EExecutionStrategy::MinimizeMemory)->StartRun(Roots);
				},
				UE::Tasks::ETaskPriority::Inherit);

			UE::Tasks::AddNested(UE::Tasks::Launch(TEXT("FSystem::GetParameterRelevancyStep"),
				[Visitor, Roots = MoveTemp(Roots)]()
				{
					FProgramCache& Cache = *Visitor->LiveInstance->Cache;
					const FProgram& Program = Visitor->Model->GetProgram();

					for (const FCacheAddress& Root : Roots)
					{
						// Checked per selector, the run-wide error flag would also fail the unrelated ones. A failed
						// selector reads as false or 0.
						int32 Value = 0;
						if (Cache.IsAborted(Root))
						{
							Cache.UpdateHitCount(Root, -1);
						}
						else if (GetOpDataType(Program.GetOpType(Root.At)) == EDataType::Bool)
						{
							Value = Cache.LoadBool(Root);
						}
						else
						{
							Value = Cache.LoadInt(Root);
						}

						Visitor->SetSelectorValue(Root.At, Value);
					}

					Visitor->Step();
				},
				UE::Tasks::Prerequisites(RunnerTask),
				UE::Tasks::ETaskPriority::Inherit));
		}

        bool Visit(FOperation::ADDRESS At, const FProgram& Program) override
        {
            switch (Program.GetOpType(At))
            {
            case EOpType::BO_PARAMETER:
            case EOpType::NU_PARAMETER:
            case EOpType::SC_PARAMETER:
            case EOpType::CO_PARAMETER:
            case EOpType::PR_PARAMETER:
			case EOpType::SO_PARAMETER:
			case EOpType::MA_PARAMETER:
			case EOpType::IS_PARAMETER:
			case EOpType::PE_PARAMETER:
            {
				FOperation::ParameterArgs args = Program.GetOpArgs<FOperation::ParameterArgs>(At);
				FOperation::ADDRESS ParamIndex = args.variable;
                RelevantParameters.Add(ParamIndex);
                break;
            }
            default:
                break;
            }

            return UniqueDiscreteCoveredCodeVisitor<>::Visit( At, Program );
        }

		TArray<uint32> RelevantParameters;

		/** The cache is shared with earlier runs, their leftover hits must not be blamed on the relevancy runs. */
		bool bHitCountsClearedAtBegin = false;

    private:
		TSharedRef<FSystem> System;
    };


    UE::Tasks::TTask<TArray<uint32>> FSystem::GetParameterRelevancy(UE::Tasks::FTask Prerequisite, const TSharedRef<FLiveInstance>& LiveInstance)
    {
		LLM_SCOPE_BYNAME(TEXT("MutableRuntime"));
		MUTABLE_CPUPROFILER_SCOPE(SystemGetParameterRelevancy);

		TSharedRef<FParameterRelevancyVisitor> Visitor = MakeShared<FParameterRelevancyVisitor>(AsShared(), LiveInstance);

		UE::Tasks::FTask TraverseTask = UE::Tasks::Launch(TEXT("FSystem::GetParameterRelevancy"),
			[Visitor, LiveInstance]()
			{
#if DO_GUARD_SLOW
				Visitor->bHitCountsClearedAtBegin = LiveInstance->Cache->CheckHitCountsCleared();
#endif
				Visitor->Begin(LiveInstance->Model->GetProgram().States[0].Root);
				Visitor->Step();
			},
			UE::Tasks::Prerequisites(Prerequisite),
			UE::Tasks::ETaskPriority::Inherit);

		return UE::Tasks::Launch(TEXT("FSystem::GetParameterRelevancyResult"),
			[Visitor]()
			{
				return MoveTemp(Visitor->RelevantParameters);
			},
			UE::Tasks::Prerequisites(TraverseTask),
			UE::Tasks::ETaskPriority::Inherit,
			UE::Tasks::EExtendedTaskPriority::Inline);
    }

	
	bool FSystem::CheckForUpdatedParameters(const TSharedRef<FLiveInstance>& LiveInstance, const TSharedPtr<const FParameters>& InOldParameters)
    {
        bool bFullBuild = false;

		if (!LiveInstance->Parameters || !InOldParameters)
		{
			return true;
		}

    	const TSharedRef<const FParameters> NewParameters = LiveInstance->Parameters.ToSharedRef();

        // check what parameters have changed
        const FProgram& Program = LiveInstance->Model->GetProgram();
        const TArray<int>& RuntimeParameters = Program.States[ LiveInstance->State ].m_runtimeParameters;

        check( NewParameters->GetCount() == (int32)Program.Parameters.Num() );
        check( NewParameters->GetCount() == NewParameters->GetCount() );

        for ( int32 ParameterIndex=0; ParameterIndex<Program.Parameters.Num() ; ++ParameterIndex )
        {
            const bool bIsRuntimeParameter = RuntimeParameters.Contains( ParameterIndex );
            const bool bHasChanged = !NewParameters->HasSameValue( ParameterIndex, InOldParameters, ParameterIndex );

        	if (bHasChanged && !bIsRuntimeParameter)
        	{
        		bFullBuild = true;
        		break;
        	}
        }

        return bFullBuild;
    }


	void FSystem::UpdateStats()
	{
		// Updater stats
		int32 WorkingMemoryKb = WorkingMemoryManager.BudgetBytes / 1024;
		SET_DWORD_STAT(STAT_MutableWorkingMemory, WorkingMemoryKb);

		int32 WorkingMemoryExcessKb = WorkingMemoryManager.BudgetExcessBytes / 1024;
		SET_DWORD_STAT(STAT_MutableWorkingMemoryExcess, WorkingMemoryExcessKb);

		int32 CurrentMemoryKb = WorkingMemoryManager.GetCurrentMemoryBytes() / 1024;
		SET_DWORD_STAT(STAT_MutableCurrentMemory, CurrentMemoryKb);
	}


	int32 FWorkingMemoryManager::GetRomBytes() const
    {
    	int32 Result = 0;
		TScopeLock<FMutex> LockGuard(LiveInstancesMutex);
    	for (const TWeakPtr<FLiveInstance>& WeakInstance : LiveInstances)
    	{
    		TSharedPtr<FLiveInstance> Instance = WeakInstance.Pin();
    		if (!Instance)
    		{
    			continue;
    		}

    		Result +=  Instance->Model->RomManager.GetRomBytes();
    	}

    	return Result;
    }
	

	void FWorkingMemoryManager::LogWorkingMemory(const CodeRunner* CurrentRunner) const
	{
#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)

		MUTABLE_CPUPROFILER_SCOPE(LogWorkingMemory);

		// For now, we calculate these for every log. We will later track on resource creation, destruction or state change.
		// All resource memory is tracked by the memory allocator, but that does not give information about where the memory is
		// located. Keep the localized memory computation for now.   
		const uint32 RomBytes = GetRomBytes();
		const uint32 CacheBytes = GetCacheBytes();
		uint32 HeapBytes = 0;
	
    	if (CurrentRunner)
    	{
    		for (const CodeRunner::FScheduledOpData& Data : CurrentRunner->HeapData)
    		{
    			if (Data.Resource)
    			{
    				HeapBytes += Data.Resource->GetDataSize();
    			}
    		}
    	}

		// Get allocator counters.
		const SSIZE_T ImageAllocBytes	 = MemoryCounters::FImageMemoryCounter::Get().load(std::memory_order_relaxed);
		const SSIZE_T MeshAllocBytes     = MemoryCounters::FMeshMemoryCounter::Get().load(std::memory_order_relaxed);
		const SSIZE_T StreamAllocBytes   = MemoryCounters::FStreamingMemoryCounter::Get().load(std::memory_order_relaxed);
		const SSIZE_T InternalAllocBytes = MemoryCounters::FInternalMemoryCounter::Get().load(std::memory_order_relaxed);

		SSIZE_T TotalBytes = ImageAllocBytes + MeshAllocBytes + StreamAllocBytes + InternalAllocBytes;

		UE_LOGF(LogMutableCore, Log, 
			"Mem KB: ImageAlloc %7lld, MeshAlloc %7lld, StreamAlloc %7lld, InternalAlloc %7lld, AllocTotal %7lld / %7lld" "Resources MemLoc: Cache0+1 %7d, Rom %7d, Heap %7d",
			ImageAllocBytes/1024, MeshAllocBytes/1024, StreamAllocBytes/1024, InternalAllocBytes/1024, TotalBytes/1024, BudgetBytes/1024, CacheBytes/1024, RomBytes/1024, HeapBytes/1024);

		TRACE_COUNTER_SET(MutableRuntime_MemRom,      RomBytes);
		TRACE_COUNTER_SET(MutableRuntime_MemInternal, InternalAllocBytes);
		TRACE_COUNTER_SET(MutableRuntime_MemMesh,     MeshAllocBytes);
		TRACE_COUNTER_SET(MutableRuntime_MemImage,    ImageAllocBytes);
		TRACE_COUNTER_SET(MutableRuntime_MemStream,   StreamAllocBytes);
		TRACE_COUNTER_SET(MutableRuntime_MemTotal,    TotalBytes);
		TRACE_COUNTER_SET(MutableRuntime_MemBudget,   BudgetBytes);
#endif
	}	

	int64 FWorkingMemoryManager::GetCurrentMemoryBytes() const
	{
		MUTABLE_CPUPROFILER_SCOPE(GetCurrentMemoryBytes);

		SSIZE_T TotalBytes = MemoryCounters::FImageMemoryCounter::Get().load(std::memory_order_relaxed) + 
						     MemoryCounters::FMeshMemoryCounter::Get().load(std::memory_order_relaxed) +
							 MemoryCounters::FStreamingMemoryCounter::Get().load(std::memory_order_relaxed) +
							 MemoryCounters::FInternalMemoryCounter::Get().load(std::memory_order_relaxed);

		return TotalBytes;
	}

	bool FWorkingMemoryManager::IsMemoryBudgetFull() const
	{
		// If we have 0 budget it means we have unlimited budget
		if (BudgetBytes == 0)
		{
			return false;
		}

		uint64 CurrentBytes = GetCurrentMemoryBytes();
		uint64 BudgetThresholdBytes = (BudgetBytes * 9) / 10;
		
		return CurrentBytes > BudgetThresholdBytes;
	}

	bool FWorkingMemoryManager::EnsureBudgetBelow(int64 AdditionalMemory, const TSharedPtr<FLiveInstance>& InCurrentLiveInstance)
    {
		MUTABLE_CPUPROFILER_SCOPE(EnsureBudgetBelow);

		// If we have 0 budget it means we have unlimited budget
		if (BudgetBytes == 0)
		{
			return true;
		}		

		int64 TotalBytes = GetCurrentMemoryBytes();

		// Add the extra memory that we are trying to allocate when we return.
		TotalBytes += AdditionalMemory;

        bool bFinished = TotalBytes <= BudgetBytes;
	
		// Try to free loaded roms
		if (!bFinished)
		{
			TScopeLock<FMutex> LockGuard(LiveInstancesMutex);
			for (TWeakPtr<FLiveInstance>& WeakLiveInstance : LiveInstances)
			{
				TSharedPtr<FLiveInstance> LiveInstance = WeakLiveInstance.Pin();
				if (!LiveInstance)
				{
					continue;
				}
				
				if (LiveInstance == InCurrentLiveInstance)
				{
					// Ignore the current live instance.
					continue;
				}
				
				const int64 RomRemovedBytes = LiveInstance->Model->RomManager.EnsureBudgetBelow(TotalBytes - BudgetBytes);
				TotalBytes -= RomRemovedBytes;

				bFinished = TotalBytes <= BudgetBytes;
				if (bFinished)
				{
					break;
				}
			}
		}
    	
    	if (!bFinished && InCurrentLiveInstance)
    	{	
    		const int64 RomRemovedBytes = InCurrentLiveInstance->Model->RomManager.EnsureBudgetBelow(TotalBytes - BudgetBytes);
    		TotalBytes -= RomRemovedBytes;
			
    		bFinished = TotalBytes <= BudgetBytes;
    	}

		auto TryRemoveFromCache = [&bFinished, &TotalBytes, Budget = BudgetBytes](FProgramCache& Cache)
		{
			TotalBytes -= Cache.TryFreeWeakMemory(TotalBytes - Budget);
			bFinished = TotalBytes <= Budget;
		};

		// Try to free cache 1 memory
		if (!bFinished)
		{
			MUTABLE_CPUPROFILER_SCOPE(EnsureBudgetBelow_FreeCached);	
			TScopeLock<FMutex> LockGuard(LiveInstancesMutex);
			for (const TWeakPtr<FLiveInstance>& WeakInstance : LiveInstances)
			{
				TSharedPtr<FLiveInstance> Instance = WeakInstance.Pin();
				if (!Instance)
				{
					continue;
				}
				
				if (Instance == InCurrentLiveInstance)
				{
					// Ignore the current live instance.
					continue;
				}

				MUTABLE_CPUPROFILER_SCOPE(EnsureBudgetBelow_FreeCached_GatherAndRemove_Other);
				// Gather all data in the cache for this instance

				TryRemoveFromCache(*Instance->Cache);

				if (bFinished)
				{
					break;
				}
			}
		}

		// From the current live instances. It is more involved: we have to make sure any data we want to free is not also
		// in any cache (0 or 1) position with hit-count > 0.
		if (!bFinished && InCurrentLiveInstance)
		{
			MUTABLE_CPUPROFILER_SCOPE(EnsureBudgetBelow_FreeCached_Current);

			TryRemoveFromCache(*InCurrentLiveInstance->Cache);
		}


		if (!bFinished)
		{
			int64 ExcessBytes = TotalBytes - BudgetBytes;

			if (ExcessBytes > BudgetExcessBytes)
			{
				BudgetExcessBytes = ExcessBytes;

				// We failed to free enough memory. Log this, but try to continue anyway.
				// This is a good place to insert a breakpoint to detect callstacks with memory peaks
				UE_LOGF(LogMutableCore, Log, "Failed to keep memory budget. Budget: %" INT64_FMT ", Current: %" INT64_FMT ", New: %" UINT64_FMT,
					BudgetBytes / 1024, (TotalBytes - AdditionalMemory) / 1024, AdditionalMemory / 1024);
				
				if (bEnableDetailedMemoryBudgetExceededLogging)
				{
					// We won't show correct internal or streaming buffer memory.
					LogWorkingMemory(nullptr);
				}
			}
		}

        return bFinished;
    }
	

	void GetResourceKey(const FModel& Model, const FParameters& Params, uint32 ParamListIndex, TMemoryTrackedArray<uint8>& ParameterValuesBlob)
	{
		MUTABLE_CPUPROFILER_SCOPE(GetResourceKey);

		const FProgram& Program = Model.GetProgram();

		// Find the list of relevant parameters
		const TArray<uint16>* RelevantParams = nullptr;
		if (ParamListIndex < (uint32)Program.ParameterLists.Num())
		{
			RelevantParams = &Program.ParameterLists[ParamListIndex];
		}

		if (!RelevantParams)
		{
			return;
		}

		// Generate the relevant parameters blob: a mask with a bit for each relevant parameter, followed by the values of the parameters
		// in the mask. A parameter is excluded from the blob if it has the default value.
		// Each value is read once. The values are written to their own blob since the mask goes first.
		FBitWriterResourceKey Blob(2048*8, true);
		FBitWriterResourceKey ValuesBlob(2048*8, true);

		const TArray<FParameterDesc>& ParamDescs = Program.Parameters;

		TBitArray IncludedParameters(0, RelevantParams->Num());
		for (int32 IndexIndex = 0; IndexIndex < RelevantParams->Num(); ++IndexIndex)
		{
			const int32 ParamIndex = (*RelevantParams)[IndexIndex];
			const FParameterValue& DefaultValue = ParamDescs[ParamIndex].DefaultValue;

			switch (ParamDescs[ParamIndex].Type)
			{
			case EParameterType::Bool:
			{
				const bool Value = Params.GetBoolValue(ParamIndex);
				if (Value != DefaultValue.Get<FParamBoolType>())
				{
					IncludedParameters[IndexIndex] = true;
					ValuesBlob.WriteBit(Value ? 1 : 0);
				}
				break;
			}

			case EParameterType::Int:
			{
				int32 Value = Params.GetIntValue(ParamIndex);
				if (Value != DefaultValue.Get<FParamIntType>())
				{
					IncludedParameters[IndexIndex] = true;

					const int32 MaxValue = ParamDescs[ParamIndex].PossibleValues.Num();
					if (MaxValue)
					{
						// It is an enum
						uint32 LimitedValue = FMath::Clamp(Params.GetIntValueIndex(ParamIndex, Value), 0, MaxValue - 1);
						ValuesBlob.SerializeInt(LimitedValue, uint32(MaxValue));
					}
					else
					{
						// It may have any value
						ValuesBlob.Serialize(&Value, sizeof(FParamIntType));
					}
				}
				break;
			}

			case EParameterType::Float:
			{
				float Value = Params.GetFloatValue(ParamIndex);
				if (Value != DefaultValue.Get<FParamFloatType>())
				{
					IncludedParameters[IndexIndex] = true;
					ValuesBlob.Serialize(&Value, sizeof(FParamFloatType));
				}
				break;
			}

			case EParameterType::Color:
			{
				FVector4f Value;
				Params.GetColorValue(ParamIndex, Value);
				if (Value != DefaultValue.Get<FParamColorType>())
				{
					IncludedParameters[IndexIndex] = true;
					ValuesBlob.Serialize(&Value, sizeof(FParamColorType));
				}
				break;
			}

			case EParameterType::Projector:
			{
				FProjector Value = Params.GetProjectorValue(ParamIndex);
				if (!(Value == DefaultValue.Get<FParamProjectorType>().Get()))
				{
					IncludedParameters[IndexIndex] = true;

					FPackedNormal TempVec;
					ValuesBlob.Serialize(&Value.position, sizeof(FVector3f));
					TempVec = FPackedNormal(Value.direction);
					ValuesBlob.Serialize(&TempVec, sizeof(FPackedNormal));
					TempVec = FPackedNormal(Value.up);
					ValuesBlob.Serialize(&TempVec, sizeof(FPackedNormal));
					ValuesBlob.Serialize(&Value.scale, sizeof(FVector3f));
					ValuesBlob.Serialize(&Value.projectionAngle, sizeof(float));
				}
				break;
			}

			case EParameterType::Texture:
			case EParameterType::SkeletalMesh:
			case EParameterType::AnimClass:
			case EParameterType::Material:
			{
				const TSoftObjectPtr<UObject> Value = Params.GetSoftObjectValue(ParamIndex);
				if (!(Value == DefaultValue.Get<FParamSoftObjectType>()))
				{
					IncludedParameters[IndexIndex] = true;

					// Use the soft path: a soft value may not be resident, and hashing the resident object
					// would make every unloaded object collide on the same key.
					FString Path = Value.ToString();
					ValuesBlob.Serialize(GetData(Path), Path.Len() * sizeof(FString::ElementType));
				}
				break;
			}

			case EParameterType::String:
			{
				// Strings are not supported in resource keys.
				FString Value;
				Params.GetStringValue(ParamIndex, Value);
				check(Value == DefaultValue.Get<FParamStringType>().Get());
				break;
			}

			case EParameterType::Matrix:
			{
				FMatrix44f Value;
				Params.GetMatrixValue(ParamIndex, Value);
				if (!(Value == DefaultValue.Get<FParamMatrixType>().Get()))
				{
					IncludedParameters[IndexIndex] = true;
					ValuesBlob.Serialize(&Value, sizeof(FMatrix44f));
				}
				break;
			}

			case EParameterType::InstancedStruct:
			{
				// Compared by value since the values may be different copies.
				const TManagedPtr<const FInstancedStruct> Value = Params.GetInstancedStructValue(ParamIndex);
				const FParamInstancedStructType& Default = DefaultValue.Get<FParamInstancedStructType>();
				const bool bIsDefault = (!Value || !Default) ? (!Value && !Default) : (*Value.Get() == *Default.Get());
				if (!bIsDefault)
				{
					IncludedParameters[IndexIndex] = true;
					const_cast<FInstancedStruct*>(Value.Get())->Serialize(ValuesBlob);
				}
				break;
			}

			case EParameterType::Primitive:
			{
				FPrimitiveExpr Value;
				Params.GetPrimitiveValue(ParamIndex, Value);
				if (!(Value == DefaultValue.Get<FParamPrimitiveType>().Get()))
				{
					IncludedParameters[IndexIndex] = true;

					TArray<uint8, TInlineAllocator<256>> ScratchBuffer;
					ScratchBuffer.SetNumUninitialized(BufferSizeSerialize(Value));
					BufferSerialize(ScratchBuffer, Value);

					ValuesBlob.Serialize(ScratchBuffer.GetData(), ScratchBuffer.Num());
				}
				break;
			}

			default:
				// unsupported parameter type
				check(false);
			}
		}

		if (RelevantParams->Num())
		{
			Blob.SerializeBits(IncludedParameters.GetData(), IncludedParameters.Num());
			Blob.SerializeBits(ValuesBlob.GetData(), ValuesBlob.GetNumBits());
		}

		int32 BlobBytes = Blob.GetNumBytes();
		ParameterValuesBlob.SetNum(BlobBytes);
		FMemory::Memcpy(ParameterValuesBlob.GetData(), Blob.GetData(), BlobBytes);
	}


	FImageId FSystem::GetImageId(const FModel& Model, const FParameters& Params, FOperation::ADDRESS RootAt)
    {
    	FGeneratedImageKey NewKey;
    	NewKey.Address = RootAt;

    	const int32* Result = Model.GetProgram().RelevantParameterList.Find(RootAt);
    	const int32 ParamListIndex = Result ? *Result : INDEX_NONE; 
    	GetResourceKey(Model, Params, ParamListIndex, NewKey.ParameterValuesBlob);

    	return Model.ImageIdRegistry->Add(NewKey, {});
    }

	
	FMaterialId FSystem::GetMaterialId(const FModel& Model, const FParameters& Params, FOperation::ADDRESS RootAt)
    {
    	FGeneratedMaterialKey NewKey;
    	NewKey.Address = RootAt;

    	const int32* Result = Model.GetProgram().RelevantParameterList.Find(RootAt);
    	const int32 ParamListIndex = Result ? *Result : INDEX_NONE; 
    	GetResourceKey(Model, Params, ParamListIndex, NewKey.ParameterValuesBlob);

    	return Model.MaterialIdRegistry->Add(NewKey, {});
    }

	
	FSkeletalMeshId FSystem::GetSkeletalMeshId(const FModel& Model, const FParameters& Params, FOperation::ADDRESS RootAt)
	{
    	FGeneratedSkeletalMeshKey NewKey;
    	NewKey.Address = RootAt;

    	const int32* Result = Model.GetProgram().RelevantParameterList.Find(RootAt);
    	const int32 ParamListIndex = Result ? *Result : INDEX_NONE;
    	GetResourceKey(Model, Params, ParamListIndex, NewKey.ParameterValuesBlob);

    	return Model.SkeletalMeshIdRegistry->Add(NewKey, {});
	}


	FSkeletalMeshGeometryId FSystem::GetSkeletalMeshGeometryId(const FModel& Model, const FParameters& Params, FOperation::ADDRESS RootAt)
	{
    	FGeneratedSkeletalMeshGeometryKey NewKey;
    	NewKey.Address = RootAt;

    	const int32* Result = Model.GetProgram().PartialRelevantParameterList.Find(RootAt);
    	const int32 ParamListIndex = Result ? *Result : INDEX_NONE;
    	GetResourceKey(Model, Params, ParamListIndex, NewKey.ParameterValuesBlob);

    	return Model.SkeletalMeshGeometryIdRegistry->Add(NewKey, {});
	}


	FAnimClassId FSystem::GetAnimClassId(const FModel& Model, const FParameters& Params, FOperation::ADDRESS RootAt)
	{
    	FGeneratedAnimClassKey NewKey;
    	NewKey.Address = RootAt;

    	const int32* Result = Model.GetProgram().RelevantParameterList.Find(RootAt);
    	const int32 ParamListIndex = Result ? *Result : INDEX_NONE;
    	GetResourceKey(Model, Params, ParamListIndex, NewKey.ParameterValuesBlob);

    	return Model.AnimClassIdRegistry->Add(NewKey, {});
	}


	// FLiveInstanceLogger ---------------------------------------

	void FLiveInstanceLogger::SetLogger(TSharedPtr<IMutableEditorLogger> InInstanceLogger)
	{
		InstanceLogger = InInstanceLogger;
	}


	void FLiveInstanceLogger::LogUpdateMessage(const FString& Message, ELogVerbosity::Type Verbosity)
	{
		switch (Verbosity)
		{
		case ELogVerbosity::Error:
			UE_LOGF(LogMutableCore, Error, "%ls", *Message);
			break;
		case ELogVerbosity::Warning:
			UE_LOGF(LogMutableCore, Warning, "%ls", *Message);
			break;
		case ELogVerbosity::Verbose:
			UE_LOGF(LogMutableCore, Verbose, "%ls", *Message);
			break;
		case ELogVerbosity::Display:
			UE_LOGF(LogMutableCore, Display, "%ls", *Message);
			break;
		case ELogVerbosity::Log:
		default:
			UE_LOGF(LogMutableCore, Log, "%ls", *Message);
			break;
		}

		if (InstanceLogger)
		{
			EMessageSeverity::Type MessageSeverity;

			switch (Verbosity)
			{
			case ELogVerbosity::Error:
				MessageSeverity = EMessageSeverity::Error;
				break;
			case ELogVerbosity::Warning:
				MessageSeverity = EMessageSeverity::Warning;
				break;
			case ELogVerbosity::Verbose:
			case ELogVerbosity::Log:
			case ELogVerbosity::Display:
			default:
				MessageSeverity = EMessageSeverity::Info;
				break;
			}

			TSharedRef<FTokenizedMessage> LogMessage = FTokenizedMessage::Create(MessageSeverity, FText::FromString(Message));
			LogMessage->SetIndentationLevel(1);
			TSharedPtr<IMutableEditorLogger> CopyMessageLogListing = InstanceLogger;

			// Required since slate widgets need to run in the gamethread
			ExecuteOnGameThread(UE_SOURCE_LOCATION, [CopyMessageLogListing, LogMessage]() mutable
			{
				CopyMessageLogListing->LogMessage(LogMessage);
			});
		}
	}

}
