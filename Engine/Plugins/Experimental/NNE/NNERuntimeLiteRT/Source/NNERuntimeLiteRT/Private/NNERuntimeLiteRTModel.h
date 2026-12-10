// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_NNE_RUNTIME_LITERT

#include "NNERuntimeCPU.h"
#include "NNETypes.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

THIRD_PARTY_INCLUDES_START
// MSVC C4722 suppression for litert::LogBeforeAbort destructor (v2.1.5 inlined
// in litert_macros.h; body never returns but upstream doesn't mark [[noreturn]]).
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4722)
#endif
#include "litert/cc/litert_ranked_tensor_type.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
THIRD_PARTY_INCLUDES_END

namespace UE::NNE { class FSharedModelData; }
namespace litert  { class CompiledModel; }

namespace UE::NNERuntimeLiteRT::Private
{
	struct FLiteRTEnv;

	// Per-binding host-buffer contract from LiteRT's buffer requirements. BufferSize can exceed the tensor's
	// logical byte size: vectorized delegate kernels (e.g. XNNPACK) access memory in SIMD-width chunks and may
	// touch bytes past the final element, so the buffer's tail is padded to keep those reads/writes in-bounds.
	// Alignment is LiteRT's host-memory minimum (LITERT_HOST_MEMORY_BUFFER_ALIGNMENT, >= 64).
	struct FCpuHostBindingRequirement
	{
		FCpuHostBindingRequirement() = delete;
		FCpuHostBindingRequirement(uint64 InBufferSize, uint32 InAlignment)
			: BufferSize(InBufferSize)
			, Alignment(InAlignment)
		{
		}

		uint64 BufferSize;
		uint32 Alignment;
	};

	// Per-tensor binding info cached at Init and consumed together when wrapping host buffers in RunSync.
	struct FCpuTensorBinding
	{
		litert::RankedTensorType TensorType;
		FCpuHostBindingRequirement Requirement;
	};

	class FModelInstanceCpu : public UE::NNE::IModelInstanceCPU
	{
	public:
		/** Construct + Init in one step. Returns null + logs on any Init failure. */
		static TSharedPtr<FModelInstanceCpu> Make(TSharedRef<FLiteRTEnv> InEnvironment, TSharedRef<UE::NNE::FSharedModelData> InSharedModelData);

		virtual ~FModelInstanceCpu() override;

		virtual TConstArrayView<UE::NNE::FTensorDesc> GetInputTensorDescs() const override;
		virtual TConstArrayView<UE::NNE::FTensorDesc> GetOutputTensorDescs() const override;
		virtual TConstArrayView<UE::NNE::FTensorShape> GetInputTensorShapes() const override;
		virtual TConstArrayView<UE::NNE::FTensorShape> GetOutputTensorShapes() const override;

		virtual ESetInputTensorShapesStatus SetInputTensorShapes(TConstArrayView<UE::NNE::FTensorShape> InInputShapes) override;

		virtual ERunSyncStatus RunSync(TConstArrayView<UE::NNE::FTensorBindingCPU> InInputBindings, TConstArrayView<UE::NNE::FTensorBindingCPU> InOutputBindings) override;

	private:
		FModelInstanceCpu(TSharedRef<FLiteRTEnv> InEnvironment, TSharedRef<UE::NNE::FSharedModelData> InSharedModelData);

		bool Init();

		TSharedRef<FLiteRTEnv> Environment;
		TSharedRef<UE::NNE::FSharedModelData> SharedModelData;
		TUniquePtr<litert::CompiledModel> CompiledModel;

		TArray<UE::NNE::FTensorDesc> InputSymbolicDescs;
		TArray<UE::NNE::FTensorDesc> OutputSymbolicDescs;

		TArray<UE::NNE::FTensorShape> InputConcreteShapes;
		TArray<UE::NNE::FTensorShape> OutputConcreteShapes;
		bool bShapesSet = false;

		TArray<FCpuTensorBinding> InputBindings;
		TArray<FCpuTensorBinding> OutputBindings;
	};

	/**
	 * CPU-side model for NNERuntimeLiteRT.
	 */
	class FModelCpu : public UE::NNE::IModelCPU
	{
	public:
		static TSharedPtr<FModelCpu> Make(TSharedRef<FLiteRTEnv> InEnvironment, TSharedRef<UE::NNE::FSharedModelData> InSharedModelData);

		virtual ~FModelCpu() override = default;

		virtual TSharedPtr<UE::NNE::IModelInstanceCPU> CreateModelInstanceCPU() override;

	private:
		FModelCpu(TSharedRef<FLiteRTEnv> InEnvironment, TSharedRef<UE::NNE::FSharedModelData> InSharedModelData);

		TSharedRef<FLiteRTEnv> Environment;
		TSharedRef<UE::NNE::FSharedModelData> SharedModelData;
	};
}

#endif // WITH_NNE_RUNTIME_LITERT
