// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Containers/SpscQueue.h"
#include "Misc/Timespan.h"
#include "MuR/Image.h"
#include "MuR/Layout.h"
#include "MuR/Operations.h"
#include "MuR/RefCounted.h"
#include "MuR/Serialisation.h"
#include "MuR/Settings.h"
#include "MuR/System.h"
#include "MuR/SystemTypes.h"
#include "Tasks/Task.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "Concepts/SameAs.h"

#include <atomic>


namespace  UE::Mutable::Private
{
	class FModel;
	class FParameters;
	class FAnimClass;

	/**
	 * Per run execution streams. At most one runner is attached to each stream and only it executes the stream
	 * operations. Operations for another stream are dispatched to it, attaching a new runner if it has none. A runner
	 * detaches once it has no work left.
	 */
	struct FExecutionStreams
	{
		struct FExecutionStream
		{
			// Number of tasks queued to the runner attached to this stream, 0 if no runner is attached. A runner
			// detaching sets it to 0, so the next runner dispatching to this stream knows it must attach a new one.
			std::atomic<int32> NumTasksQueued {0};
			TSpscQueue<FScheduledOp> DispatchQueue;
		};

		static_assert(static_cast<int32>(EExecutionStreamId::NumExecutionStreams) == 2,
			"DispatchQueue is single producer: with two streams only the runner attached to the other stream pushes to it. "
			"With more streams several runners could push concurrently, use TMpscQueue instead.");

		TArray<FExecutionStream, TInlineAllocator<2>> ExecutionStreams;

		/** Set by any runner of the run, read once the run has completed. */
		std::atomic<bool> bUnrecoverableError { false };

		void InitStreams(int32 NumStreams)
		{
			check(ExecutionStreams.IsEmpty());
			ExecutionStreams.SetNum(NumStreams);

			for (FExecutionStream& Stream : ExecutionStreams)
			{
				// Not shared yet, the streams are published to other runners through the task launches.
				Stream.NumTasksQueued.store(0, std::memory_order_relaxed);
			}
		}

		/** Queues the task to the stream. Returns true if no runner is attached to the stream and the caller must attach a new one. */
		[[nodiscard]] bool DispatchTask(FScheduledOp Task, EExecutionStreamId ExecutionStreamId)
		{
			FExecutionStream& Stream = ExecutionStreams[static_cast<int32>(ExecutionStreamId)];

			// An empty queue does not necessarily mean no runner is attached to this stream, NumTasksQueued tracks that.
			Stream.DispatchQueue.Enqueue(Task);

			// Release: a detaching runner that reads this count must see the task in the queue.
			// Acquire: when reading the 0 of a detach, the new runner attached by the caller consumes the queue after
			// the detached one.
			const int32 PrevNumTasks = Stream.NumTasksQueued.fetch_add(1, std::memory_order_acq_rel);

			return PrevNumTasks == 0;
		}

		[[nodiscard]] bool TryDetach(EExecutionStreamId ExecutionStreamId)
		{
			FExecutionStream& Stream = ExecutionStreams[static_cast<int32>(ExecutionStreamId)];

			// Acquire: pairs with the dispatch release, any task counted here is visible to the IsEmpty() below.
			int32 NumExpectedTasks = Stream.NumTasksQueued.load(std::memory_order_acquire);

			// Only the attached runner consumes, a non empty queue stays non empty.
			if (!Stream.DispatchQueue.IsEmpty())
			{
				return false;
			}

			// A task may have been dispatched after the check. Its dispatch either happened before the exchange, then the
			// count differs and the exchange fails, or after it, then it reads 0 and the dispatcher attaches a new runner.
			// Release on success: the queue is handed over to that new runner.
			return Stream.NumTasksQueued.compare_exchange_strong(NumExpectedTasks, 0, std::memory_order_release, std::memory_order_relaxed);
		}

		[[nodiscard]] int32 ConsumeDispatchedTasks(TArrayView<FScheduledOp> OutTasks, EExecutionStreamId ExecutionStreamId)
		{
			FExecutionStream& Stream = ExecutionStreams[static_cast<int32>(ExecutionStreamId)];

			int32 NumConsumedTasks = 0;
			while (NumConsumedTasks < OutTasks.Num() && Stream.DispatchQueue.Dequeue(OutTasks[NumConsumedTasks]))
			{
				++NumConsumedTasks;
			}

			return NumConsumedTasks;
		}
	};


    /** Code execution of the mutable virtual machine. */
    class CodeRunner : public TSharedFromThis<CodeRunner>
    {
		// The private token allows only members or friends to call MakeShared.
		struct FPrivateToken { explicit FPrivateToken() = default; };

	public:
		/** Creates a runner, the operations to compute are given to StartRun. */
		[[nodiscard]] static TSharedRef<CodeRunner> Create(
				const TSharedRef<FLiveInstance>& InLiveInstance,
				const FSettings& InSettings,
				const TSharedRef<FSystem>& InSystem,
				EExecutionStrategy);

    	// Private constructor to prevent stack allocation. In general we can not call AsShared() if the lifetime is
		// bounded.
		explicit CodeRunner(
			const TSharedRef<FLiveInstance>& InLiveInstance,
			FPrivateToken,
			const FSettings& InSettings,
			const TSharedRef<FSystem>& InSystem,
			EExecutionStrategy,
			EExecutionStreamId);

    protected:
		struct FProfileContext
		{
			FMutex Mutex;
			uint32 NumRunOps = 0;
			uint32 RunOpsPerType[int32(EOpType::COUNT)] = {};
		};

	public:
        /** Type of data sometimes stored in the code runner heap to pass info between operation stages. */
        struct FScheduledOpData
        {
			FScheduledOpData()
			{
			}

			union
			{
				struct
				{
					float Bifactor;
					int32 Min, Max;
				} Interpolate;

				struct
				{
					uint8 Mip;
					float MipValue;
				} RasterMesh;

				struct
				{
					uint16 SizeX;
					uint16 SizeY;
					uint16 ScaleXEncodedHalf;
					uint16 ScaleYEncodedHalf;
					float MipValue;
				} ImageTransform;

				struct
				{
					uint16 NumElemsToProcess;
					uint8 SourceLOD : 7;
					uint8 bHasBlocksToCompose : 1;
					
					uint8 SourceNumLODs : 7;
					uint8 bSplitInMultipleIterations : 1;
				} MultiCompose;
				
				FCacheAddress CacheAddress;

			};

			TManagedPtr<const FResource> Resource;
        };
	protected:
		// Assertion to know when FScheduledOpData size changes. It is ok to modifiy if needed. 
		static_assert(sizeof(FScheduledOpData) == 4*4+sizeof(TManagedPtr<FResource>), "FScheduledOpData size changed.");
    	

        void RunCode( const FScheduledOp&);

        void RunCode_Conditional(const FScheduledOp&);
        void RunCode_Switch(const FScheduledOp&);
        void RunCode_Instance(const FScheduledOp&);
        void RunCode_InstanceAddResource(const FScheduledOp&);

		/** Return false in case of failure. */
        bool RunCode_ConstantResource(const FScheduledOp&);

        void RunCode_Mesh(const FScheduledOp&);
        void RunCode_Image(const FScheduledOp&);
        void RunCode_Layout(const FScheduledOp&);
        void RunCode_Bool(const FScheduledOp&);
        void RunCode_Int(const FScheduledOp&);
        void RunCode_Scalar(const FScheduledOp&);
        void RunCode_String(const FScheduledOp&);
        void RunCode_Color(const FScheduledOp&);
        void RunCode_Projector(const FScheduledOp&);
        void RunCode_Matrix(const FScheduledOp&);
    	void RunCode_Material(const FScheduledOp&);

    	void RunCodeImageDesc(const FScheduledOp&);

		/** Issue the op as a concurrent task if possible, run it immediately otherwise. */
		void ExecuteOp(const FScheduledOp& Item, FProfileContext* ProfileContext);
   
		void LaunchWaitForOthersTask(Tasks::FTaskEvent Event);

		void RescheduleRunner(const TCHAR* DebugName, TArrayView<UE::Tasks::FTask> Prerequisites, TUniquePtr<FProfileContext>&& ProfileContext);
		void AttachNewRunner(EExecutionStreamId NewStreamId);
		int32 ConsumeTasksDispatchedToThisExecutionStream();


	public:
		struct FExternalResourceId
		{
			/** If it is an image or mesh reference. */
			PASSTHROUGH_ID ReferenceResourceId = PASSTHROUGH_ID_INVALID;

			/** If it is an image or mesh parameter.*/
			UTexture* ImageParameter = nullptr; 
			USkeletalMesh* MeshParameter = nullptr; 
		};

		/** Load an external image asynchronously, returns an event to wait for complition and a cleanup function that must be called once the event has completed. */
		TTuple<UE::Tasks::FTask, TFunction<void()>> LoadExternalImageAsync(FExternalResourceId Id, uint8 MipmapsToSkip, TFunction<void(TManagedPtr<FImage>, bool)>& ResultCallback);
 	    UE::Mutable::Private::FExtendedImageDesc GetExternalImageDesc(UTexture* Id);

		/** Load an external mesh asynchronously, returns an event to wait for complition and a cleanup function that must be called once the event has completed. */
		TTuple<UE::Tasks::FTask, TFunction<void()>> LoadExternalMeshAsync(FExternalResourceId Id, int32 BaseLODIndex, int32 BaseSectionIndex, int32 LODBias, uint8 ConversionFlags, TFunction<void(TManagedPtr<FMesh>, bool)>& ResultCallback);

		/** Load an external skeletal mesh asynchronously, returns an event to wait for complition and a cleanup function that must be called once the event has completed. */
		TTuple<UE::Tasks::FTask, TFunction<void()>> LoadSkeletalMeshObjectAsync(const TStrongObjectPtr<USkeletalMesh>&, int32 LODBegin, int32 LODEnd, int32 GeometryLODBegin, int32 GeometryLODEnd, uint8 ConversionFlags, TFunction<void(TManagedPtr<FSkeletalMesh>, bool)>& ResultCallback);
		
		UE::Tasks::TTask<TStrongObjectPtr<UObject>> LoadObjectAsync(const TSoftObjectPtr<UObject>& SoftObject);
		TSoftObjectPtr<UObject> GetSoftObject(uint32 Id);

		/** Settings that may affect the execution of some operations, like image conversion quality. */
		FSettings Settings;
    	
    	/** Instance whose data is being used by this runner.*/
    	const TSharedRef<FLiveInstance> LiveInstance;
		TSharedPtr<FMutableTaskGraph> TaskGraph;

		TSharedPtr<FExecutionStreams> ExecutionStreams;
		EExecutionStreamId ExecutionStreamId;

	public:
        /** 
		 * Heap of intermediate data pushed by some instructions and referred by others.
         * It is not released until no operations are pending.
		 */
		TArray<FScheduledOpData> HeapData;
    protected:
		
		/** Image descriptor intermediate results. */
		TMap<FOperation::ADDRESS, FExtendedImageDesc> ImageDescResults;

		void Run(TUniquePtr<FProfileContext>&& ProfileContext);
	public:

		/** Inits the CodeRunner to compute Roots and starts the run. Must be called inside a task. */
		void StartRun(TConstArrayView<FCacheAddress> Roots);

		const FProgramCache& GetMemory() const;
		FProgramCache& GetMemory();

		FMutableTaskGraph& GetTaskGraph();

		FLiveInstanceLogger& GetLogger();

		struct FTask
		{
			FTask() {}
			FTask(const FScheduledOp& InOp, TConstArrayView<FScheduledOp> InDeps) 
				: Op(InOp) 
			{
				Deps.Reserve(InDeps.Num());

				for (const FScheduledOp& Dep : InDeps)
				{
					if (Dep.At)
					{
						Deps.Add(Dep);
					}
				}
			}

			FScheduledOp Op;
			TArray<FCacheAddress, TInlineAllocator<3>> Deps;
		};

		class FIssuedTask
		{
		public:
			const FScheduledOp Op;

			UE::Tasks::FTask Event = {};

			FIssuedTask(const FScheduledOp& InOp) : Op(InOp) {}
			virtual ~FIssuedTask() = default;

			/** */
			virtual bool Prepare(CodeRunner*, bool& bOutFailed) { bOutFailed = false; return true; }
			virtual void DoWork() {}

			/** Return true if succeeded. */
			virtual bool Complete(CodeRunner*) = 0;

			/** Return true if the task has been completed. */
			virtual bool IsComplete(CodeRunner*)
			{ 
				return !Event.IsValid() || Event.IsCompleted(); 
			}
		};

		class FLoadMeshRomTask : public CodeRunner::FIssuedTask
		{
		public:
			FLoadMeshRomTask( 
					const FScheduledOp& InOp, 
					int32 InFirstIndex, 
					EMeshContentFlags InRomContentFlags, 
					EMeshContentFlags InExecutionContentFlags)
				: FIssuedTask(InOp)
				, FirstIndex(InFirstIndex)
				, RomContentFlags(InRomContentFlags)
				, ExecutionContentFlags(InExecutionContentFlags)
			{
			}

			// FIssuedTask interface
			virtual bool Prepare(CodeRunner*, bool& bOutFailed) override;
			virtual bool Complete(CodeRunner*) override;

		private:
			int32 FirstIndex = -1;
			EMeshContentFlags RomContentFlags = EMeshContentFlags::None;
			EMeshContentFlags ExecutionContentFlags = EMeshContentFlags::None;

			/** Key is the rom index. Value is the future of the streamed rom. */
			TMap<int32, Tasks::TTask<TManagedPtr<const FMesh>>> RomsStreamed;
		};

		class FLoadImageRomsTask : public CodeRunner::FIssuedTask
		{
		public:
			FLoadImageRomsTask(const FScheduledOp& InOp, int32 InImageIndexBegin, int32 InImageIndexEnd)
				: FIssuedTask(InOp)
				, ImageIndexBegin(InImageIndexBegin)
				, ImageIndexEnd(InImageIndexEnd)
			{
			}

			// FIssuedTask interface
			virtual bool Prepare(CodeRunner*, bool& bOutFailed) override;
			virtual bool Complete(CodeRunner*) override;

		private:
 			int32 ImageIndexBegin = -1;
			int32 ImageIndexEnd = -1;

			TMap<int32, Tasks::TTask<TManagedPtr<const FImage>>> RomsStreamed;
		};

		/** Holds an operation until a set of events completes. Then it is added like any other operation. */
		class FWaitEventsTask : public CodeRunner::FIssuedTask
		{
		public:
			/** InEvents must not be empty. */
			FWaitEventsTask(const FScheduledOp& InOp, TConstArrayView<FScheduledOp> InDeps, TConstArrayView<UE::Tasks::FTask> InEvents)
				: FIssuedTask(InOp)
				, Task(InOp, InDeps)
				, PendingEvents(InEvents.GetData(), InEvents.Num())
			{
				check(!PendingEvents.IsEmpty());
				Event = PendingEvents.Pop(EAllowShrinking::No);
			}

			// FIssuedTask interface
			virtual bool IsComplete(CodeRunner*) override
			{
				// The runner only waits on Event, so it is moved to the next pending event until all of them complete.
				while (Event.IsCompleted())
				{
					if (PendingEvents.IsEmpty())
					{
						return true;
					}

					Event = PendingEvents.Pop(EAllowShrinking::No);
				}

				return false;
			}

			virtual bool Complete(CodeRunner* Runner) override
			{
				if (Task.Deps.IsEmpty())
				{
					Runner->OpenTasks.Add(Op);
				}
				else
				{
					Runner->ClosedTasks.Add(Task);
				}

				return true;
			}

		private:
			FTask Task;

			/** Events still to complete, besides Event. */
			TArray<UE::Tasks::FTask, TInlineAllocator<4>> PendingEvents;
		};

		template <
			typename... DepsTypes
			UE_REQUIRES(UE::CSameAs<typename TDecay<DepsTypes>::Type, FScheduledOp> && ...)
		>
		void AddOp(const FScheduledOp& Op, DepsTypes&&... InDeps)
		{
			constexpr int32 NumDeps = sizeof...(DepsTypes);

			if constexpr (NumDeps == 0)
			{
				OpenTasks.Add(Op);
			}
			else
			{
				FScheduledOp DepsStorage[NumDeps] = { Forward<DepsTypes>(InDeps)... };

				ClosedTasks.Add(FTask(Op, TConstArrayView<FScheduledOp>(DepsStorage, NumDeps)));
				AddDependenciesAsOpenTasks(DepsStorage);
			}
			
		}

		void AddOp(const FScheduledOp& Op, TArrayView<const FScheduledOp> InDeps)
		{
			if (InDeps.Num() == 0)
			{
				OpenTasks.Add(Op);
			}
			else
			{
				ClosedTasks.Emplace(Op, InDeps);

				AddDependenciesAsOpenTasks(InDeps);
			}
		}

		/** Same as above, but the operation will not run until all Events complete. The dependencies are scheduled right away. */
		void AddOp(const FScheduledOp& Op, TConstArrayView<UE::Tasks::FTask> Events, TArrayView<const FScheduledOp> InDeps = {})
		{
			TArray<UE::Tasks::FTask, TInlineAllocator<16>> PendingEvents;
			for (const UE::Tasks::FTask& Event : Events)
			{
				if (Event.IsValid() && !Event.IsCompleted())
				{
					PendingEvents.Add(Event);
				}
			}

			if (PendingEvents.IsEmpty())
			{
				AddOp(Op, InDeps);
				return;
			}

			// Issued tasks are already waited for by the runner, so the operation is held in one of them.
			IssuedTasks.Add(MakeShared<FWaitEventsTask>(Op, InDeps, PendingEvents));
			AddDependenciesAsOpenTasks(InDeps);
		}
    	
		/** Calculate an approximation of memory used by manging structures in this class. */
		int32 GetInternalMemoryBytes() const
		{
			return sizeof(CodeRunner) 
				+ HeapData.GetAllocatedSize() + ImageDescResults.GetAllocatedSize()
				+ ClosedTasks.GetAllocatedSize() + OpenTasks.GetAllocatedSize()
				// this contains smart pointers, approximate size like this:
				+ IssuedTasks.Max() * ( sizeof(FIssuedTask) + 16);
		}

		FString PrintDependencyGraph();
	protected:

		/** Time a Run() slice may take before rescheduling, per execution stream. Set by StartRun and propagated to attached runners. */
		FTimespan WorkerThreadMaxTime = FTimespan::FromMilliseconds(2.0);
		FTimespan GameThreadMaxTime = FTimespan::FromMilliseconds(0.5);

		/** Strategy to choose the order of execution of operations. */
		EExecutionStrategy ExecutionStrategy = EExecutionStrategy::None;

		/** If this flag is enabled, issued operation stage that use tasks will be executed in the mutable thread instead of in a generic worker thread. */
		bool bForceSerialTaskExecution = false;

		/** List of pending operations that we don't know if they cannot be run yet because of dependencies. */
		TArray<FTask> ClosedTasks;

		/** List of tasks that can be run because they don't have any unmet dependency. */
		TArray<FScheduledOp> OpenTasks;

		/** List of tasks that are ready to run concurrently. */
		TArray<TSharedPtr<FIssuedTask>> IssuedTasksOnHold;

		/** List of tasks that have been set to run concurrently and their completion is unknown. */
		TArray<TSharedPtr<FIssuedTask>> IssuedTasks;

	public:

		inline FExtendedImageDesc LoadImageDesc(const FCacheAddress& From)
		{
			return GetMemory().LoadImageDesc(From);
		}

		inline bool LoadBool(const FCacheAddress& From)
		{
			return GetMemory().LoadBool(From);
		}

		inline float LoadInt(const FCacheAddress& From)
		{
			return GetMemory().LoadInt(From);
		}

		inline float LoadScalar(const FCacheAddress& From)
		{
			return GetMemory().LoadScalar(From);
		}

		inline FVector4f LoadColor(const FCacheAddress& From)
		{
			return GetMemory().LoadColor(From);
		}

    	inline FMatrix44f LoadMatrix(const FCacheAddress& From)
	    {
			return GetMemory().LoadMatrix(From);
		}

		inline TManagedPtr<const FMaterial> LoadMaterial(const FCacheAddress& From)
		{
			return GetMemory().LoadMaterial(From);
		}

		inline TManagedPtr<const String> LoadString(const FCacheAddress& From)
		{
			return GetMemory().LoadString(From);
		}

		inline FProjector LoadProjector(const FCacheAddress& From)
		{
			return GetMemory().LoadProjector(From);
		}

		inline TManagedPtr<const FMesh> LoadMesh(const FCacheAddress& From)
		{
			return GetMemory().LoadMesh(From);
		}

    	inline TManagedPtr<const FLOD> LoadLOD(const FCacheAddress& From)
		{
			return GetMemory().LoadLOD(From);
		}
    	
    	inline TManagedPtr<const FSkeletalMesh> LoadSkeletalMesh(const FCacheAddress& From)
	    {
			return GetMemory().LoadSkeletalMesh(From);
		}

    	inline TManagedPtr<const FAnimClass> LoadAnimClass(const FCacheAddress& From) const
	    {
			return LiveInstance->Cache->LoadAnimClass(From);
		}

		inline TManagedPtr<const FImage> LoadImage(const FCacheAddress& From)
		{
			return GetMemory().LoadImage(From);
		}

		inline TManagedPtr<const FLayout> LoadLayout(const FCacheAddress& From)
		{
			return GetMemory().LoadLayout(From);
		}

		inline TManagedPtr<const FInstance> LoadInstance(const FCacheAddress& From)
		{
			return GetMemory().LoadInstance(From);
		}

		inline TManagedPtr<const FExtensionData> LoadExtensionData(const FCacheAddress& From)
		{
			return GetMemory().LoadExtensionData(From);
		}
    	
    	inline TManagedPtr<const FInstancedStruct> LoadInstancedStruct(const FCacheAddress& From)
	    {
			return GetMemory().LoadInstancedStruct(From);
		}

    	inline UE::Tasks::TTask<TStrongObjectPtr<UObject>> LoadObjectFuture(const FCacheAddress& From)
    	{
    		return GetMemory().LoadObjectFuture(From);
    	}

    	/** Future of the object at From cast checked to T */
    	template<typename T>
    	UE::Tasks::TTask<TStrongObjectPtr<T>> LoadObjectFutureAs(const FCacheAddress& From)
    	{
    		UE::Tasks::TTask<TStrongObjectPtr<UObject>> ObjectFuture = LoadObjectFuture(From);

    		// Resolved objects, such as every null object, are cast now instead of in a task.
    		if (ObjectFuture.IsCompleted())
    		{
    			UObject* Object = ObjectFuture.GetResult().Get();
    			return UE::Tasks::MakeCompletedTask<TStrongObjectPtr<T>>(Object ? TStrongObjectPtr<T>(CastChecked<T>(Object)) : TStrongObjectPtr<T>());
    		}

    		UE::Tasks::TTask<TStrongObjectPtr<T>> TypedFuture = CastCheckedLoadTask<T>(ObjectFuture);
    		GetMemory().AddPendingLoad(TypedFuture);

    		return TypedFuture;
    	}

    	/** Schedule Op once the object at ObjectAddress has loaded. The future is only peeked, so Op can still load it. */
    	void AddOpAfterObjectResolves(const FScheduledOp& Op, const FCacheAddress& ObjectAddress)
    	{
    		UE::Tasks::TTask<TStrongObjectPtr<UObject>> ObjectFuture;
    		const bool bSuccess = GetMemory().GetObjectFutureIfSet(ObjectAddress, ObjectFuture);
    		check(bSuccess);

    		const UE::Tasks::FTask ObjectResolved = ObjectFuture;
    		AddOp(Op, MakeConstArrayView(&ObjectResolved, 1));
    	}

    	/** Object at From, which must have loaded: see AddOpAfterObjectResolves */
    	TStrongObjectPtr<UObject> LoadResolvedObject(const FCacheAddress& From)
    	{
    		UE::Tasks::TTask<TStrongObjectPtr<UObject>> ObjectFuture = LoadObjectFuture(From);
    		check(ObjectFuture.IsCompleted());

    		return ObjectFuture.GetResult();
    	}

    	inline TSoftObjectPtr<UObject> LoadSoftObject(const FCacheAddress& From)
	    {
			return GetMemory().LoadSoftObject(From);
		}

		inline void StoreImageDesc(const FCacheAddress& To, const FExtendedImageDesc& ImageDesc)
		{
			GetMemory().StoreImageDesc(To, ImageDesc);
		}

		inline void StoreBool(const FCacheAddress& To, bool Value)
		{
			GetMemory().StoreBool(To, Value);
		}

		inline void StoreInt(const FCacheAddress& To, int32 Value)
		{
			GetMemory().StoreInt(To, Value);
		}

		inline void StoreScalar(const FCacheAddress& To, float Value)
		{
			GetMemory().StoreScalar(To, Value);
		}

		inline void StoreString(const FCacheAddress& To, TManagedPtr<const String> Value)
		{
			GetMemory().StoreString(To, Value);
		}

		inline void StoreColor(const FCacheAddress& To, const FVector4f& Value)
		{
			GetMemory().StoreColor(To, Value);
		}

    	inline void StoreMatrix(const FCacheAddress& To, const FMatrix44f& Value)
		{
			GetMemory().StoreMatrix(To, Value);
		}

		inline void StoreMaterial(const FCacheAddress& To, TManagedPtr<const FMaterial> Value)
		{
			GetMemory().StoreMaterial(To, Value);
		}
    	
		inline void StoreProjector(const FCacheAddress& To, const FProjector& Value)
		{
			GetMemory().StoreProjector(To, Value);
		}

		inline void StoreMesh(const FCacheAddress& To, const TManagedPtr<const FMesh>& Resource)
		{
			GetMemory().StoreMesh(To, Resource);
		}

    	inline void StoreLOD(const FCacheAddress& To, TManagedPtr<const FLOD> Resource)
		{
			GetMemory().StoreLOD(To, Resource);
		}

    	inline void StoreSkeletalMesh(const FCacheAddress& To, TManagedPtr<const FSkeletalMesh> Resource)
		{
			GetMemory().StoreSkeletalMesh(To, Resource);
		}

    	inline void StoreAnimClass(const FCacheAddress& To, TManagedPtr<const FAnimClass> Resource)
		{
			LiveInstance->Cache->StoreAnimClass(To, Resource);
		}

		inline void StoreImage(const FCacheAddress& To, const TManagedPtr<const FImage>& Resource)
		{
			GetMemory().StoreImage(To, Resource);
		}

		inline void StoreLayout(const FCacheAddress& To, const TManagedPtr<const FLayout>& Resource)
		{
			GetMemory().StoreLayout(To, Resource);
		}

		inline void StoreInstance(const FCacheAddress& To, const TManagedPtr<const FInstance>& Resource)
		{
			GetMemory().StoreInstance(To, Resource);
		}

		inline void StoreExtensionData(const FCacheAddress& To, const TManagedPtr<const FExtensionData>& Resource)
		{
			GetMemory().StoreExtensionData(To, Resource.ToStrongRef());
		}

		inline void StoreInstancedStruct(const FCacheAddress& To, const TManagedPtr<const FInstancedStruct>& Resource)
		{
			GetMemory().StoreInstancedStruct(To, Resource.ToStrongRef());
		}
    	
		inline void StoreObjectFuture(const FCacheAddress& To, const UE::Tasks::TTask<TStrongObjectPtr<UObject>>& ObjectFuture)
		{
			GetMemory().StoreObjectFuture(To, ObjectFuture);
		}

		inline void StoreSoftObject(const FCacheAddress& To, const TSoftObjectPtr<UObject>& SoftObject)
		{
			GetMemory().StoreSoftObject(To, SoftObject);
		}

		inline TManagedPtr<FImage> CreateImage(uint32 SizeX, uint32 SizeY, uint32 Lods, EImageFormat Format, EInitializationType Init)
		{
			TManagedPtr<FImage> Result = CreateImageImp(SizeX, SizeY, Lods, Format, Init);
			return Result;
		}

		TManagedPtr<FImage> CreateImageLike( const FImage* Ref, EInitializationType Init)
		{
			TManagedPtr<FImage> Result = CreateImageImp(Ref->GetSizeX(), Ref->GetSizeY(), Ref->GetLODCount(), Ref->GetFormat(), Init);
			return Result;
		}

		inline TManagedPtr<FImage> CloneOrTakeOver(TManagedPtr<const FImage>&& Resource)
		{
			TManagedPtr<FImage> Result;
			if (!Resource.IsUniqueReference())
			{
				if (Resource)
				{
					uint32 DataSize = Resource->GetDataSize();
					EnsureBudgetBelow(DataSize);
					Result = Resource->Clone();
				}
			}
			else
			{
				Result = ConstCastManagedPtr<FImage>(Resource);
			}

			Resource = nullptr;
			return Result;
		}

		[[nodiscard]] inline TManagedPtr<FMesh> CreateMesh(int32 BudgetReserveSize = 0)
		{
			EnsureBudgetBelow(BudgetReserveSize);

			TManagedPtr<FMesh> Result = MakeManaged<FMesh>();
			return Result;
		}

		[[nodiscard]] inline TManagedPtr<FMesh> CloneOrTakeOver(TManagedPtr<const FMesh>&& Resource)
		{
			TManagedPtr<FMesh> Result;
			if (!Resource.IsUniqueReference())
			{
				if (Resource)
				{
					const int32 ResourceDataSize = Resource->GetDataSize();
					Result = CreateMesh(ResourceDataSize); 
					Result->CopyFrom(*Resource);
				}
			}
			else
			{
				Result = ConstCastManagedPtr<FMesh>(Resource);
			}

			Resource = nullptr;
			return Result;
		}

    	/** Return the future to a passthrough object, starting its load if it was not requested before. The
		* future is recorded in the program cache so that whoever consumes the cached results can wait for it.
		* At compile time there is no loader, so the returned future is invalid and only the PASSTHROUGH_ID
		* is meaningful. */
    	template<typename T>
		UE::Tasks::TTask<TStrongObjectPtr<T>> GetLoadedObjectAsync(PASSTHROUGH_ID Id)
		{
			if (!ExternalResourceProvider || Id == PASSTHROUGH_ID_INVALID)
			{
				return {};
			}

			UE::Tasks::TTask<TStrongObjectPtr<T>> Task = CastCheckedLoadTask<T>(ExternalResourceProvider->LoadSoftObject(GetSoftObject(Id)));
			if (Task.IsValid())
			{
				GetMemory().AddPendingLoad(Task);
			}

			return Task;
		}

		/**
		 * True if a streaming error or similar happened in any runner of the run, its results are not usable. This should
		 * only happen in-editor. Only valid once the run has completed.
		 */
		bool HasUnrecoverableError() const
		{
			// Relaxed: the run completion is a prerequisite of the reader, it orders the writes of every runner.
			return ExecutionStreams->bUnrecoverableError.load(std::memory_order_relaxed);
		}

		void SetUnrecoverableError()
		{
			ExecutionStreams->bUnrecoverableError.store(true, std::memory_order_relaxed);
		}

		const TSharedRef<FSystem> System;

    	// Dereference optimization. LiveInstance keeps them alive.
		FModel& Model;
		const FProgram& Program;

		/** Null if the program has no parameters, e.g. when evaluating constants during compilation. */
		const FParameters* Parameters;
    	
    	TSharedPtr<FExternalResourceProvider> ExternalResourceProvider;
    
    private:
    	
    	inline TManagedPtr<FImage> CreateImageImp(uint32 SizeX, uint32 SizeY, uint32 Lods, EImageFormat Format, EInitializationType Init)
    	{
    		// Make room in the budget
    		uint32 DataSize = FImage::CalculateDataSize(SizeX, SizeY, Lods, Format);
    		EnsureBudgetBelow(DataSize);

    		// Create it
    		TManagedPtr<FImage> Result = MakeManaged<FImage>(SizeX, SizeY, Lods, Format, Init);
    		return Result;
    	}
    	
    	bool EnsureBudgetBelow( uint64 AdditionalMemory ) const
	    {
    		return System->WorkingMemoryManager.EnsureBudgetBelow(AdditionalMemory, LiveInstance);
    	}
    
		void AddDependenciesAsOpenTasks(TConstArrayView<FScheduledOp> Tasks);

		/** Try to create a concurrent task for the given op. Return null if not possible. */
		TSharedPtr<FIssuedTask> IssueOp(FScheduledOp item);

		/** Update debug stats. */
		void UpdateTraces();

		/** */
		bool ShouldIssueTask() const;

		/** */
		void LaunchIssuedTask(const TSharedPtr<FIssuedTask>& TaskToIssue, bool& bOutFailed);
    };


	/** Helper function to create the memory-tracked image operator. */
	extern FImageOperator MakeImageOperator(CodeRunner* Runner);

	
}

#if MUTABLE_DEBUG_CODERUNNER_TASK_SCHEDULE_CALLSTACK
namespace UE::Mutable::Private::Private
{
	FString DumpItemScheduledCallstack(const FScheduledOp& Item);
}
#endif

