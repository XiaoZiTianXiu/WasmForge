// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNERuntimeLiteRTModel.h"

#if WITH_NNE_RUNTIME_LITERT

#include "NNEModelData.h"
#include "NNERuntimeLiteRTEnv.h"
#include "NNERuntimeLiteRTLog.h"
#include "NNERuntimeLiteRTModelData.h"

THIRD_PARTY_INCLUDES_START
// MSVC suppression: C4715 (LiteRT C++ wrappers contain branches that always return
// but the compiler can't prove it), C4722 (litert::LogBeforeAbort destructor —
// v2.1.5 inlined in litert_macros.h; body never returns but upstream doesn't mark
// [[noreturn]]).
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4715)
#pragma warning(disable: 4722)
#endif
#include "litert/cc/litert_buffer_ref.h"
#include "litert/cc/litert_common.h"
#include "litert/cc/litert_compiled_model.h"
#include "litert/cc/litert_element_type.h"
#include "litert/cc/litert_layout.h"
#include "litert/cc/litert_tensor_buffer.h"
#include "litert/cc/litert_tensor_buffer_requirements.h"
#include "litert/cc/litert_tensor_buffer_types.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
THIRD_PARTY_INCLUDES_END

namespace UE::NNERuntimeLiteRT::Private
{
	namespace ModelInstanceCpuHelpers
	{
		// Formats a tensor shape as "[d0,d1,...]" for error messages; symbolic dynamic dims (< 0) render as "?".
		FString ToString(const UE::NNE::FSymbolicTensorShape& Shape)
		{
			return TEXT("[") + FString::JoinBy(Shape.GetData(), TEXT(","),
				[](int32 Dim) { return Dim < 0 ? FString(TEXT("?")) : LexToString(Dim); }) + TEXT("]");
		}

		FString ToString(const UE::NNE::FTensorShape& Shape)
		{
			return TEXT("[") + FString::JoinBy(Shape.GetData(), TEXT(","),
				[](uint32 Dim) { return LexToString(Dim); }) + TEXT("]");
		}

		TOptional<ENNETensorDataType> MapLiteRTElementTypeToNNE(litert::ElementType InType)
		{
			switch (InType)
			{
			case litert::ElementType::Float32: return ENNETensorDataType::Float;
			case litert::ElementType::Float16: return ENNETensorDataType::Half;
			case litert::ElementType::Float64: return ENNETensorDataType::Double;
			case litert::ElementType::Int8:    return ENNETensorDataType::Int8;
			case litert::ElementType::Int16:   return ENNETensorDataType::Int16;
			case litert::ElementType::Int32:   return ENNETensorDataType::Int32;
			case litert::ElementType::Int64:   return ENNETensorDataType::Int64;
			case litert::ElementType::UInt8:   return ENNETensorDataType::UInt8;
			case litert::ElementType::UInt16:  return ENNETensorDataType::UInt16;
			case litert::ElementType::UInt32:  return ENNETensorDataType::UInt32;
			case litert::ElementType::UInt64:  return ENNETensorDataType::UInt64;
			case litert::ElementType::Bool:    return ENNETensorDataType::Boolean;
			default:                           return {};
			}
		}

		bool EnumerateTensors(const litert::CompiledModel& InCompiledModel, bool bIsInput, TArray<UE::NNE::FTensorDesc>& OutDescs)
		{
			litert::Expected<std::vector<absl::string_view>> NamesOr = bIsInput
				? InCompiledModel.GetSignatureInputNames(/*signature_index=*/0)
				: InCompiledModel.GetSignatureOutputNames(/*signature_index=*/0);
			if (!NamesOr)
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "Failed to enumerate %hs tensor names: %hs",
					bIsInput ? "input" : "output", NamesOr.Error().Message().c_str());
				return false;
			}

			OutDescs.Reset();
			const std::vector<absl::string_view>& Names = *NamesOr;
			for (size_t i = 0; i < Names.size(); ++i)
			{
				litert::Expected<litert::RankedTensorType> TypeOr = bIsInput
					? InCompiledModel.GetInputTensorType(/*signature_index=*/0, i)
					: InCompiledModel.GetOutputTensorType(/*signature_index=*/0, i);
				if (!TypeOr)
				{
					UE_LOGF(LogNNERuntimeLiteRT, Error, "Failed to query %hs tensor type [%" SIZE_T_FMT "]: %hs",
						bIsInput ? "input" : "output", i, TypeOr.Error().Message().c_str());
					return false;
				}

				// absl::string_view is not null-terminated; convert with the explicit length.
				const FUTF8ToTCHAR NameConverter(reinterpret_cast<const UTF8CHAR*>(Names[i].data()), static_cast<int32>(Names[i].size()));
				const FString Name(NameConverter.Length(), NameConverter.Get());

				const TOptional<ENNETensorDataType> DataType = MapLiteRTElementTypeToNNE(TypeOr->ElementType());
				if (!DataType.IsSet())
				{
					UE_LOGF(LogNNERuntimeLiteRT, Error, "%hs tensor '%ls' has unsupported LiteRT element type %d (no NNE peer)",
						bIsInput ? "Input" : "Output", *Name, static_cast<int>(TypeOr->ElementType()));
					return false;
				}

				const absl::Span<const int32_t> Dims = TypeOr->Layout().Dimensions();
				const TConstArrayView<int32> DimsView(Dims.data(), static_cast<int32>(Dims.size()));
				const UE::NNE::FSymbolicTensorShape Shape = UE::NNE::FSymbolicTensorShape::Make(DimsView);

				OutDescs.Add(UE::NNE::FTensorDesc::Make(Name, Shape, *DataType));
			}

			return true;
		}

		litert::Expected<litert::TensorBuffer> MakeBoundTensorBuffer(
			const FLiteRTEnv& InEnvironment,
			const FCpuTensorBinding& InContract,
			const UE::NNE::FTensorBindingCPU& InBinding,
			bool bIsInput,
			int32 InIndex)
		{
			if (!InBinding.Data)
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "RunSync: %hs %d binding has null Data but requires %" UINT64_FMT " bytes",
					bIsInput ? "input" : "output", InIndex, InContract.Requirement.BufferSize);
				return litert::Unexpected(kLiteRtStatusErrorInvalidArgument);
			}

			if (reinterpret_cast<uintptr_t>(InBinding.Data) % InContract.Requirement.Alignment != 0)
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "RunSync: %hs %d binding pointer is not aligned to %u bytes (LiteRT CPU/XNNPACK requirement)",
					bIsInput ? "input" : "output", InIndex, InContract.Requirement.Alignment);
				return litert::Unexpected(kLiteRtStatusErrorInvalidArgument);
			}

			if (InBinding.SizeInBytes < InContract.Requirement.BufferSize)
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "RunSync: %hs %d binding size %" UINT64_FMT " is smaller than the required %" UINT64_FMT " bytes (includes XNNPACK tail padding)",
					bIsInput ? "input" : "output", InIndex, InBinding.SizeInBytes, InContract.Requirement.BufferSize);
				return litert::Unexpected(kLiteRtStatusErrorInvalidArgument);
			}

			litert::Expected<litert::TensorBuffer> Buffer = litert::TensorBuffer::CreateFromHostMemory(
				InEnvironment.LiteRtEnv.GetValue(),
				InContract.TensorType,
				InBinding.Data,
				InContract.Requirement.BufferSize);
			if (!Buffer)
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "RunSync: CreateFromHostMemory failed for %hs %d: %hs",
					bIsInput ? "input" : "output", InIndex, Buffer.Error().Message().c_str());
			}
			return Buffer;
		}

		// Requirements are stable for static shapes, so query them once here at Init.
		bool QueryHostBindingContract(
			const litert::CompiledModel& InCompiledModel,
			bool bIsInput,
			int32 NumTensors,
			TArray<FCpuTensorBinding>& OutBindings)
		{
			OutBindings.Reset(NumTensors);

			for (int32 i = 0; i < NumTensors; ++i)
			{
				litert::Expected<litert::RankedTensorType> TypeOr = bIsInput
					? InCompiledModel.GetInputTensorType(/*signature_index=*/0, i)
					: InCompiledModel.GetOutputTensorType(/*signature_index=*/0, i);
				if (!TypeOr)
				{
					UE_LOGF(LogNNERuntimeLiteRT, Error, "Failed to query %hs tensor type [%d] for binding contract: %hs",
						bIsInput ? "input" : "output", i, TypeOr.Error().Message().c_str());
					return false;
				}

				litert::Expected<litert::TensorBufferRequirements> RequirementsOr = bIsInput
					? InCompiledModel.GetInputBufferRequirements(/*signature_index=*/0, static_cast<size_t>(i))
					: InCompiledModel.GetOutputBufferRequirements(/*signature_index=*/0, static_cast<size_t>(i));
				if (!RequirementsOr)
				{
					UE_LOGF(LogNNERuntimeLiteRT, Error, "Failed to query %hs buffer requirements [%d]: %hs",
						bIsInput ? "input" : "output", i, RequirementsOr.Error().Message().c_str());
					return false;
				}

				litert::Expected<size_t> SizeOr = RequirementsOr->BufferSize();
				litert::Expected<size_t> AlignmentOr = RequirementsOr->Alignment();
				if (!SizeOr || !AlignmentOr)
				{
					UE_LOGF(LogNNERuntimeLiteRT, Error, "%hs buffer requirements [%d] missing BufferSize/Alignment",
						bIsInput ? "Input" : "Output", i);
					return false;
				}

				OutBindings.Add(FCpuTensorBinding{ *TypeOr, FCpuHostBindingRequirement(static_cast<uint64>(*SizeOr), static_cast<uint32>(*AlignmentOr)) });
			}

			return true;
		}
	}

	FModelInstanceCpu::FModelInstanceCpu(TSharedRef<FLiteRTEnv> InEnvironment, TSharedRef<UE::NNE::FSharedModelData> InSharedModelData)
		: Environment(InEnvironment)
		, SharedModelData(InSharedModelData)
	{

	}

	TSharedPtr<FModelInstanceCpu> FModelInstanceCpu::Make(TSharedRef<FLiteRTEnv> InEnvironment, TSharedRef<UE::NNE::FSharedModelData> InSharedModelData)
	{
		TSharedPtr<FModelInstanceCpu> Instance = MakeShareable(new FModelInstanceCpu(InEnvironment, InSharedModelData));
		if (!Instance->Init())
		{
			return {};
		}
		return Instance;
	}

	FModelInstanceCpu::~FModelInstanceCpu() = default;

	bool FModelInstanceCpu::Init()
	{
		FModelData ModelData;
		if (!ModelData.Load(SharedModelData->GetView()))
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "Failed to load LiteRT model data (blob too small, header mismatch, or .tflite identifier missing).");
			return false;
		}

		litert::Expected<litert::CompiledModel> CompiledOr = litert::CompiledModel::Create(
			Environment->LiteRtEnv.GetValue(),
			litert::BufferRef<uint8_t>(ModelData.FileData.GetData(), static_cast<size_t>(ModelData.FileData.Num())),
			litert::HwAccelerators::kCpu);
		if (!CompiledOr)
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "litert::CompiledModel::Create failed: %hs", CompiledOr.Error().Message().c_str());
			return false;
		}

		CompiledModel = MakeUnique<litert::CompiledModel>(MoveTemp(*CompiledOr));

		UE_LOGF(LogNNERuntimeLiteRT, Display, "litert::CompiledModel created (CPU, %" INT64_FMT " bytes .tflite payload)", ModelData.FileData.Num());

		if (const size_t NumSigs = CompiledModel->GetNumSignatures(); NumSigs != 1)
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "Model has %" SIZE_T_FMT " signatures; NNERuntimeLiteRT currently supports single-signature models only.", NumSigs);
			return false;
		}

		if (!ModelInstanceCpuHelpers::EnumerateTensors(*CompiledModel, /*bIsInput=*/true,  InputSymbolicDescs))  { return false; }
		if (!ModelInstanceCpuHelpers::EnumerateTensors(*CompiledModel, /*bIsInput=*/false, OutputSymbolicDescs)) { return false; }

		if (!ModelInstanceCpuHelpers::QueryHostBindingContract(*CompiledModel, /*bIsInput=*/true,  InputSymbolicDescs.Num(),  InputBindings))  { return false; }
		if (!ModelInstanceCpuHelpers::QueryHostBindingContract(*CompiledModel, /*bIsInput=*/false, OutputSymbolicDescs.Num(), OutputBindings)) { return false; }

		UE_LOGF(LogNNERuntimeLiteRT, Display, "LiteRT CPU instance ready: %d inputs, %d outputs", InputSymbolicDescs.Num(), OutputSymbolicDescs.Num());

		return true;
	}

	TConstArrayView<UE::NNE::FTensorDesc> FModelInstanceCpu::GetInputTensorDescs() const
	{
		return InputSymbolicDescs;
	}

	TConstArrayView<UE::NNE::FTensorDesc> FModelInstanceCpu::GetOutputTensorDescs() const
	{
		return OutputSymbolicDescs;
	}

	TConstArrayView<UE::NNE::FTensorShape> FModelInstanceCpu::GetInputTensorShapes() const
	{
		return InputConcreteShapes;
	}

	TConstArrayView<UE::NNE::FTensorShape> FModelInstanceCpu::GetOutputTensorShapes() const
	{
		return OutputConcreteShapes;
	}

	FModelInstanceCpu::ESetInputTensorShapesStatus FModelInstanceCpu::SetInputTensorShapes(TConstArrayView<UE::NNE::FTensorShape> InInputShapes)
	{
		bShapesSet = false;
		InputConcreteShapes.Reset();
		OutputConcreteShapes.Reset();

		if (InInputShapes.Num() != InputSymbolicDescs.Num())
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "SetInputTensorShapes: expected %d inputs, got %d", InputSymbolicDescs.Num(), InInputShapes.Num());
			return ESetInputTensorShapesStatus::Fail;
		}

		for (int32 i = 0; i < InInputShapes.Num(); ++i)
		{
			const UE::NNE::FTensorDesc& Desc = InputSymbolicDescs[i];
			const UE::NNE::FTensorShape& Shape = InInputShapes[i];

			if (!Desc.GetShape().IsConcrete())
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "SetInputTensorShapes: input %d ('%ls') has a dynamic shape, which is currently not supported", i, *Desc.GetName());
				return ESetInputTensorShapesStatus::Fail;
			}

			if (!Shape.IsCompatibleWith(Desc.GetShape()))
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "SetInputTensorShapes: input %d ('%ls') shape %ls is not compatible with the model's symbolic shape %ls",
					i, *Desc.GetName(), *ModelInstanceCpuHelpers::ToString(Shape), *ModelInstanceCpuHelpers::ToString(Desc.GetShape()));
				return ESetInputTensorShapesStatus::Fail;
			}

			if (Shape.Volume() == 0)
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "SetInputTensorShapes: input %d ('%ls') has a zero dimension", i, *Desc.GetName());
				return ESetInputTensorShapesStatus::Fail;
			}
		}

		InputConcreteShapes = InInputShapes;

		// Outputs are static, so concretize each now for GetOutputTensorShapes to return.
		for (const UE::NNE::FTensorDesc& Desc : OutputSymbolicDescs)
		{
			if (!Desc.GetShape().IsConcrete())
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "SetInputTensorShapes: output ('%ls') has a dynamic shape, which is currently not supported", *Desc.GetName());
				InputConcreteShapes.Reset();
				OutputConcreteShapes.Reset();
				return ESetInputTensorShapesStatus::Fail;
			}
			OutputConcreteShapes.Add(UE::NNE::FTensorShape::MakeFromSymbolic(Desc.GetShape()));
		}

		bShapesSet = true;
		return ESetInputTensorShapesStatus::Ok;
	}

	FModelInstanceCpu::ERunSyncStatus FModelInstanceCpu::RunSync(TConstArrayView<UE::NNE::FTensorBindingCPU> InInputBindings, TConstArrayView<UE::NNE::FTensorBindingCPU> InOutputBindings)
	{
		if (!bShapesSet)
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "RunSync: SetInputTensorShapes was not successfully called");
			return ERunSyncStatus::Fail;
		}

		if (InInputBindings.Num() != InputBindings.Num())
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "RunSync: input binding count %d does not match model's %d inputs", InInputBindings.Num(), InputBindings.Num());
			return ERunSyncStatus::Fail;
		}

		if (InOutputBindings.Num() != OutputBindings.Num())
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "RunSync: output binding count %d does not match model's %d outputs", InOutputBindings.Num(), OutputBindings.Num());
			return ERunSyncStatus::Fail;
		}

		// Zero-copy: these TensorBuffers wrap the caller's pointers, so they must outlive the Run call below.
		TArray<litert::TensorBuffer> InputTensorBuffers;
		InputTensorBuffers.Reserve(InInputBindings.Num());
		for (int32 i = 0; i < InInputBindings.Num(); ++i)
		{
			litert::Expected<litert::TensorBuffer> BufferOr = ModelInstanceCpuHelpers::MakeBoundTensorBuffer(*Environment, InputBindings[i], InInputBindings[i], /*bIsInput=*/true, i);
			if (!BufferOr)
			{
				return ERunSyncStatus::Fail;
			}
			InputTensorBuffers.Emplace(MoveTemp(*BufferOr));
		}

		TArray<litert::TensorBuffer> OutputTensorBuffers;
		OutputTensorBuffers.Reserve(InOutputBindings.Num());
		for (int32 i = 0; i < InOutputBindings.Num(); ++i)
		{
			litert::Expected<litert::TensorBuffer> BufferOr = ModelInstanceCpuHelpers::MakeBoundTensorBuffer(*Environment, OutputBindings[i], InOutputBindings[i], /*bIsInput=*/false, i);
			if (!BufferOr)
			{
				return ERunSyncStatus::Fail;
			}
			OutputTensorBuffers.Emplace(MoveTemp(*BufferOr));
		}

		// Synchronous inference on the default signature.
		litert::Expected<void> RunOr = CompiledModel->Run(
			absl::MakeSpan(InputTensorBuffers.GetData(), InputTensorBuffers.Num()),
			absl::MakeSpan(OutputTensorBuffers.GetData(), OutputTensorBuffers.Num()));
		if (!RunOr)
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "CompiledModel::Run failed: %hs", RunOr.Error().Message().c_str());
			return ERunSyncStatus::Fail;
		}

		return ERunSyncStatus::Ok;
	}

	FModelCpu::FModelCpu(TSharedRef<FLiteRTEnv> InEnvironment, TSharedRef<UE::NNE::FSharedModelData> InSharedModelData)
		: Environment(InEnvironment)
		, SharedModelData(InSharedModelData)
	{
	}

	TSharedPtr<FModelCpu> FModelCpu::Make(TSharedRef<FLiteRTEnv> InEnvironment, TSharedRef<UE::NNE::FSharedModelData> InSharedModelData)
	{
		return MakeShareable(new FModelCpu(InEnvironment, InSharedModelData));
	}

	TSharedPtr<UE::NNE::IModelInstanceCPU> FModelCpu::CreateModelInstanceCPU()
	{
		TSharedPtr<FModelInstanceCpu> Instance = FModelInstanceCpu::Make(Environment, SharedModelData);
		if (!Instance.IsValid())
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "Failed to create LiteRT CPU model instance.");
			return {};
		}
		return Instance;
	}
} // namespace UE::NNERuntimeLiteRT::Private

#endif // WITH_NNE_RUNTIME_LITERT
