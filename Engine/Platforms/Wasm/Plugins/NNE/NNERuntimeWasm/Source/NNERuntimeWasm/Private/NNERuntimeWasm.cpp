// Copyright Epic Games, Inc. All Rights Reserved.

#include "NNERuntimeWasm.h"

#include "Memory/SharedBuffer.h"
#include "NNE.h"
#include "NNEModelData.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

#if WITH_EDITOR
#include "Interfaces/ITargetPlatform.h"
#endif

#if PLATFORM_WASM
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "RHI.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ShaderParameterStruct.h"
#include "WebGPURHI.h"

#include <atomic>
#include <cstddef>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

extern "C"
{
	void wasm_nne_create_session(double ModelDataPtr, double ModelDataSize, int bUseWebGPU, double WgpuDevicePtr, double CompletionPtr);
	void wasm_nne_destroy_session(int SessionHandle);
	int wasm_nne_get_io_metadata_json(int SessionHandle, double OutBufPtr, int OutBufSize);
	void wasm_nne_run_sync(
		int SessionHandle,
		int NumInputs,
		double InputPtrsAddr,
		double InputByteSizesAddr,
		double InputTypesAddr,
		double InputRankOffsetsAddr,
		double InputDimsAddr,
		int NumOutputs,
		double OutputPtrsAddr,
		double OutputByteSizesAddr,
		double OutputTypesAddr,
		double OutputRankOffsetsAddr,
		double OutputDimsAddr,
		double CompletionPtr);
	void wasm_nne_run_rdg_zero_copy(
		int SessionHandle,
		int NumInputs,
		double InputGpuBufsAddr,
		double InputTypesAddr,
		double InputRankOffsetsAddr,
		double InputDimsAddr,
		int NumOutputs,
		double OutputGpuBufsAddr,
		double OutputTypesAddr,
		double OutputRankOffsetsAddr,
		double OutputDimsAddr,
		double CompletionPtr);
}

BEGIN_SHADER_PARAMETER_STRUCT(FWasmNNERDGParameters, )
	RDG_BUFFER_ACCESS_ARRAY(InputBuffers)
	RDG_BUFFER_ACCESS_ARRAY(OutputBuffers)
END_SHADER_PARAMETER_STRUCT()
#endif // PLATFORM_WASM

DEFINE_LOG_CATEGORY(LogNNERuntimeWasm);

FGuid UNNERuntimeWasmCpu::GUID = FGuid((int32)'W', (int32)'S', (int32)'C', (int32)'P');
int32 UNNERuntimeWasmCpu::Version = 0x00000001;

FGuid UNNERuntimeWasmGpu::GUID = FGuid((int32)'W', (int32)'S', (int32)'G', (int32)'P');
int32 UNNERuntimeWasmGpu::Version = 0x00000001;

namespace UE::NNERuntimeWasm::Private
{
	static const FString OnnxExternalDataDescriptorKey(TEXT("OnnxExternalDataDescriptor"));
	static const FString OnnxExternalDataBytesKey(TEXT("OnnxExternalDataBytes"));

	struct FOnnxAdditionalDataDescriptor
	{
		FString Path;
		int64 Offset = 0;
		int64 Size = 0;
	};

	FORCEINLINE FArchive& operator<<(FArchive& Ar, FOnnxAdditionalDataDescriptor& Desc)
	{
		Ar << Desc.Path;
		Ar << Desc.Offset;
		Ar << Desc.Size;
		return Ar;
	}

	struct FOnnxDataDescriptor
	{
		int64 OnnxModelDataSize = 0;
		TArray<FOnnxAdditionalDataDescriptor> AdditionalDataDescriptors;
	};

	FORCEINLINE FArchive& operator<<(FArchive& Ar, FOnnxDataDescriptor& Desc)
	{
		Ar << Desc.OnnxModelDataSize;
		Ar << Desc.AdditionalDataDescriptors;
		return Ar;
	}

	static FOnnxDataDescriptor MakeOnnxDataDescriptor(TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData)
	{
		FOnnxDataDescriptor Descriptor;
		Descriptor.OnnxModelDataSize = FileData.Num();

		if (const TConstArrayView64<uint8>* DescView = AdditionalFileData.Find(OnnxExternalDataDescriptorKey))
		{
			FMemoryReaderView Reader(*DescView, /*bIsPersistent=*/true);
			TMap<FString, int64> ExternalDataSizes;
			Reader << ExternalDataSizes;

			int64 CurrentOffset = Descriptor.OnnxModelDataSize;
			for (const TPair<FString, int64>& Element : ExternalDataSizes)
			{
				FOnnxAdditionalDataDescriptor Entry;
				Entry.Path = Element.Key;
				Entry.Offset = CurrentOffset;
				Entry.Size = Element.Value;
				Descriptor.AdditionalDataDescriptors.Emplace(MoveTemp(Entry));
				CurrentOffset += Element.Value;
			}
		}

		return Descriptor;
	}

	static INNERuntime::ECanCreateModelDataStatus CanCreatePortableOnnxModelData(
		const FString& FileType,
		TConstArrayView64<uint8> FileData,
		const ITargetPlatform* TargetPlatform)
	{
		if (FileData.IsEmpty() || FileType.Compare(TEXT("onnx"), ESearchCase::IgnoreCase) != 0)
		{
			return INNERuntime::ECanCreateModelDataStatus::FailFileIdNotSupported;
		}

#if WITH_EDITOR
		if (TargetPlatform != nullptr && TargetPlatform->IniPlatformName() != TEXT("Wasm"))
		{
			return INNERuntime::ECanCreateModelDataStatus::Fail;
		}
#else
		(void)TargetPlatform;
#endif

		return INNERuntime::ECanCreateModelDataStatus::Ok;
	}

	static TSharedPtr<UE::NNE::FSharedModelData> CreatePortableOnnxModelData(
		const FGuid& RuntimeGuid,
		int32 RuntimeVersion,
		const FString& FileType,
		TConstArrayView64<uint8> FileData,
		const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData,
		const FGuid& FileId,
		const ITargetPlatform* TargetPlatform)
	{
		if (CanCreatePortableOnnxModelData(FileType, FileData, TargetPlatform) != INNERuntime::ECanCreateModelDataStatus::Ok)
		{
			UE_LOG(LogNNERuntimeWasm, Error, TEXT("Cannot create Wasm model data for id %s (FileType: %s)"),
				*FileId.ToString(EGuidFormats::Digits).ToLower(), *FileType);
			return {};
		}

		const FOnnxDataDescriptor Descriptor = MakeOnnxDataDescriptor(FileData, AdditionalFileData);
		if (!Descriptor.AdditionalDataDescriptors.IsEmpty() && !AdditionalFileData.Contains(OnnxExternalDataBytesKey))
		{
			UE_LOG(LogNNERuntimeWasm, Error, TEXT("Missing %s for Wasm model data id %s"),
				*OnnxExternalDataBytesKey, *FileId.ToString(EGuidFormats::Digits).ToLower());
			return {};
		}

		// Preserve the raw portable ONNX graph for ONNX Runtime Web (skip host-CPU graph rewrites).
		TArray64<uint8> Result;
		FMemoryWriter64 Writer(Result, /*bIsPersistent=*/true);
		FGuid GuidCopy = RuntimeGuid;
		int32 VersionCopy = RuntimeVersion;
		FOnnxDataDescriptor DescCopy = Descriptor;
		Writer << GuidCopy;
		Writer << VersionCopy;
		Writer << DescCopy;
		Writer.Serialize(const_cast<uint8*>(FileData.GetData()), FileData.Num());

		if (!Descriptor.AdditionalDataDescriptors.IsEmpty())
		{
			const TConstArrayView64<uint8>& ExtBytes = AdditionalFileData[OnnxExternalDataBytesKey];
			Writer.Serialize(const_cast<uint8*>(ExtBytes.GetData()), ExtBytes.Num());
		}

		return MakeShared<UE::NNE::FSharedModelData>(MakeSharedBufferFromArray(MoveTemp(Result)), 0);
	}

	static bool ValidateModelDataHeader(const TObjectPtr<UNNEModelData> ModelData, const FString& RuntimeName, const FGuid& ExpectedGuid, int32 ExpectedVersion)
	{
		if (!ModelData)
		{
			return false;
		}

		const TSharedPtr<UE::NNE::FSharedModelData> SharedData = ModelData->GetModelData(RuntimeName);
		if (!SharedData.IsValid())
		{
			return false;
		}

		const TConstArrayView64<uint8> Data = SharedData->GetView();
		constexpr int64 HeaderSize = sizeof(FGuid) + sizeof(int32);
		if (Data.Num() <= HeaderSize)
		{
			return false;
		}

		return FGenericPlatformMemory::Memcmp(Data.GetData(), &ExpectedGuid, sizeof(FGuid)) == 0
			&& FGenericPlatformMemory::Memcmp(Data.GetData() + sizeof(FGuid), &ExpectedVersion, sizeof(int32)) == 0;
	}

#if PLATFORM_WASM
	/** Shared futex-signaled completion block written by browser main-thread Promises in library_wasm_nne.js. */
	struct alignas(8) FWasmNneCompletion
	{
		std::atomic<int32> Done { 0 };   // offset 0 (word 0): 0 = pending, 1 = completed
		std::atomic<int32> Result { 0 }; // offset 4 (word 1): session handle or 1/0 status
	};
	static_assert(offsetof(FWasmNneCompletion, Done) == 0, "FWasmNneCompletion::Done offset mismatch");
	static_assert(offsetof(FWasmNneCompletion, Result) == 4, "FWasmNneCompletion::Result offset mismatch");

	static double PtrToDouble(const void* Ptr)
	{
		return static_cast<double>(reinterpret_cast<uintptr_t>(Ptr));
	}

	static int32 WaitForCompletion(FWasmNneCompletion& Completion)
	{
		while (Completion.Done.load(std::memory_order_acquire) == 0)
		{
			emscripten_futex_wait(reinterpret_cast<volatile void*>(&Completion.Done), 0, 1000.0);
		}
		return Completion.Result.load(std::memory_order_acquire);
	}

	static bool DispatchAsyncToMainThread(bool bOnWebGPUExecutor, TFunction<void()>&& Work)
	{
		if (bOnWebGPUExecutor && UE::WebGPU::GetNativeDeviceHandle() != nullptr)
		{
			UE::WebGPU::FlushAndRunOnExecutor(MoveTemp(Work));
			return true;
		}

		TFunction<void()>* HeapWork = new TFunction<void()>(MoveTemp(Work));
		if (!emscripten_proxy_async(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void* Raw)
			{
				TFunction<void()>* Fn = static_cast<TFunction<void()>*>(Raw);
				(*Fn)();
				delete Fn;
			},
			HeapWork))
		{
			delete HeapWork;
			return false;
		}
		return true;
	}

	static void RunSyncOnMainThread(TFunctionRef<void()> Work)
	{
		if (emscripten_is_main_runtime_thread())
		{
			Work();
			return;
		}
		emscripten_proxy_sync(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void* Raw)
			{
				(*static_cast<TFunctionRef<void()>*>(Raw))();
			},
			&Work);
	}

	static bool ExtractOnnxBytes(TConstArrayView64<uint8> Container, TConstArrayView64<uint8>& OutOnnxBytes)
	{
		FMemoryReaderView Reader(Container, /*bIsPersistent=*/true);
		FGuid Guid;
		int32 Version = 0;
		FOnnxDataDescriptor Descriptor;
		Reader << Guid;
		Reader << Version;
		Reader << Descriptor;

		if (Reader.IsError() || Descriptor.OnnxModelDataSize <= 0)
		{
			return false;
		}

		const int64 PayloadOffset = Reader.Tell();
		if (PayloadOffset < 0 || PayloadOffset + Descriptor.OnnxModelDataSize > Container.Num())
		{
			return false;
		}

		OutOnnxBytes = Container.Slice(PayloadOffset, Descriptor.OnnxModelDataSize);
		return true;
	}

	static ENNETensorDataType ParseOrtDataType(const FString& TypeStr)
	{
		if (TypeStr == TEXT("float32")) return ENNETensorDataType::Float;
		if (TypeStr == TEXT("float16")) return ENNETensorDataType::Half;
		if (TypeStr == TEXT("float64")) return ENNETensorDataType::Double;
		if (TypeStr == TEXT("int8"))    return ENNETensorDataType::Int8;
		if (TypeStr == TEXT("int16"))   return ENNETensorDataType::Int16;
		if (TypeStr == TEXT("int32"))   return ENNETensorDataType::Int32;
		if (TypeStr == TEXT("int64"))   return ENNETensorDataType::Int64;
		if (TypeStr == TEXT("uint8"))   return ENNETensorDataType::UInt8;
		if (TypeStr == TEXT("uint16"))  return ENNETensorDataType::UInt16;
		if (TypeStr == TEXT("uint32"))  return ENNETensorDataType::UInt32;
		if (TypeStr == TEXT("uint64"))  return ENNETensorDataType::UInt64;
		if (TypeStr == TEXT("bool"))    return ENNETensorDataType::Boolean;
		return ENNETensorDataType::Float;
	}

	static void ParseTensorDescArray(const TSharedPtr<FJsonObject>& Root, const FString& Key, TArray<UE::NNE::FTensorDesc>& OutDescs)
	{
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (!Root.IsValid() || !Root->TryGetArrayField(Key, Items) || !Items)
		{
			return;
		}

		OutDescs.Reserve(Items->Num());
		for (const TSharedPtr<FJsonValue>& ItemVal : *Items)
		{
			const TSharedPtr<FJsonObject> ItemObj = ItemVal.IsValid() ? ItemVal->AsObject() : nullptr;
			if (!ItemObj.IsValid())
			{
				continue;
			}

			FString Name;
			ItemObj->TryGetStringField(TEXT("name"), Name);
			FString TypeStr;
			ItemObj->TryGetStringField(TEXT("type"), TypeStr);

			TArray<int32, TInlineAllocator<UE::NNE::FSymbolicTensorShape::MaxRank>> Dims;
			const TArray<TSharedPtr<FJsonValue>>* ShapeItems = nullptr;
			if (ItemObj->TryGetArrayField(TEXT("shape"), ShapeItems) && ShapeItems)
			{
				for (const TSharedPtr<FJsonValue>& DimVal : *ShapeItems)
				{
					double Num = -1.0;
					if (DimVal.IsValid() && DimVal->TryGetNumber(Num) && Num > 0.0)
					{
						Dims.Add(static_cast<int32>(Num));
					}
					else
					{
						Dims.Add(-1);
					}
				}
			}

			OutDescs.Add(UE::NNE::FTensorDesc::Make(
				Name,
				UE::NNE::FSymbolicTensorShape::Make(Dims),
				ParseOrtDataType(TypeStr)));
		}
	}

	class FOrtWebSession
	{
	public:
		int32 Handle = 0;
		bool bUseWebGPU = false;
		TArray<UE::NNE::FTensorDesc> InputTensorDescs;
		TArray<UE::NNE::FTensorDesc> OutputTensorDescs;

		~FOrtWebSession()
		{
			if (Handle > 0)
			{
				const int32 LocalHandle = Handle;
				const bool bLocalWebGPU = bUseWebGPU;
				Handle = 0;
				DispatchAsyncToMainThread(bLocalWebGPU, [LocalHandle]()
				{
					wasm_nne_destroy_session(LocalHandle);
				});
			}
		}

		bool Init(const TSharedRef<UE::NNE::FSharedModelData>& ModelData, bool bInUseWebGPU)
		{
			if (emscripten_is_main_runtime_thread())
			{
				UE_LOG(LogNNERuntimeWasm, Error, TEXT("NNERuntimeWasm session creation cannot block the browser main thread."));
				return false;
			}

			bUseWebGPU = bInUseWebGPU;
			TConstArrayView64<uint8> OnnxBytes;
			if (!ExtractOnnxBytes(ModelData->GetView(), OnnxBytes))
			{
				UE_LOG(LogNNERuntimeWasm, Error, TEXT("Invalid Wasm NNE model data container."));
				return false;
			}

			FWasmNneCompletion Completion;
			const double BytesAddr = PtrToDouble(OnnxBytes.GetData());
			const double BytesSize = static_cast<double>(OnnxBytes.Num());
			const double CompletionAddr = PtrToDouble(&Completion);
			const bool bLocalWebGPU = bUseWebGPU;

			if (!DispatchAsyncToMainThread(bLocalWebGPU, [BytesAddr, BytesSize, bLocalWebGPU, CompletionAddr]()
			{
				const double WgpuDevicePtr = bLocalWebGPU ? PtrToDouble(UE::WebGPU::GetNativeDeviceHandle()) : 0.0;
				wasm_nne_create_session(BytesAddr, BytesSize, bLocalWebGPU ? 1 : 0, WgpuDevicePtr, CompletionAddr);
			}))
			{
				UE_LOG(LogNNERuntimeWasm, Error, TEXT("Failed to dispatch ONNX Runtime Web session creation to main thread."));
				return false;
			}

			const int32 CreatedHandle = WaitForCompletion(Completion);
			if (CreatedHandle <= 0)
			{
				UE_LOG(LogNNERuntimeWasm, Error, TEXT("Failed to create ONNX Runtime Web session (WebGPU=%d)."), bUseWebGPU ? 1 : 0);
				return false;
			}

			Handle = CreatedHandle;
			LoadMetadata();
			return true;
		}

		void LoadMetadata()
		{
			int32 RequiredBytes = 0;
			RunSyncOnMainThread([this, &RequiredBytes]()
			{
				RequiredBytes = wasm_nne_get_io_metadata_json(Handle, 0.0, 0);
			});
			if (RequiredBytes <= 0)
			{
				return;
			}

			TArray<uint8> Utf8Json;
			Utf8Json.SetNumZeroed(RequiredBytes + 1);
			int32 Written = 0;
			RunSyncOnMainThread([this, &Utf8Json, RequiredBytes, &Written]()
			{
				Written = wasm_nne_get_io_metadata_json(Handle, PtrToDouble(Utf8Json.GetData()), RequiredBytes);
			});
			if (Written <= 0)
			{
				return;
			}

			const FString JsonString = UTF8_TO_TCHAR(reinterpret_cast<const char*>(Utf8Json.GetData()));
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
			if (FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
			{
				ParseTensorDescArray(Root, TEXT("inputs"), InputTensorDescs);
				ParseTensorDescArray(Root, TEXT("outputs"), OutputTensorDescs);
			}
		}

		bool ResolveOutputShapes(TConstArrayView<UE::NNE::FTensorShape> InInputShapes, TArray<UE::NNE::FTensorShape>& OutOutputShapes) const
		{
			OutOutputShapes.Reset();
			OutOutputShapes.Reserve(OutputTensorDescs.Num());
			for (int32 OutIdx = 0; OutIdx < OutputTensorDescs.Num(); ++OutIdx)
			{
				const UE::NNE::FSymbolicTensorShape& Sym = OutputTensorDescs[OutIdx].GetShape();
				if (Sym.IsConcrete())
				{
					OutOutputShapes.Add(UE::NNE::FTensorShape::MakeFromSymbolic(Sym));
				}
				else
				{
					TArray<uint32, TInlineAllocator<UE::NNE::FTensorShape::MaxRank>> Dims;
					const TConstArrayView<int32> SymData = Sym.GetData();
					Dims.Reserve(SymData.Num());
					for (int32 DimIdx = 0; DimIdx < SymData.Num(); ++DimIdx)
					{
						if (SymData[DimIdx] > 0)
						{
							Dims.Add(static_cast<uint32>(SymData[DimIdx]));
						}
						else if (OutIdx < InInputShapes.Num() && DimIdx < InInputShapes[OutIdx].Rank())
						{
							Dims.Add(InInputShapes[OutIdx].GetData()[DimIdx]);
						}
						else if (InInputShapes.Num() > 0 && DimIdx < InInputShapes[0].Rank())
						{
							Dims.Add(InInputShapes[0].GetData()[DimIdx]);
						}
						else
						{
							Dims.Add(1u);
						}
					}
					OutOutputShapes.Add(UE::NNE::FTensorShape::Make(Dims));
				}
			}
			return true;
		}
	};

	static void PackShapeArrays(
		TConstArrayView<UE::NNE::FTensorDesc> Descs,
		TConstArrayView<UE::NNE::FTensorShape> Shapes,
		TArray<int32>& OutTypes,
		TArray<int32>& OutRankOffsets,
		TArray<int32>& OutDims)
	{
		OutTypes.Reset(Descs.Num());
		OutRankOffsets.Reset(Descs.Num() + 1);
		OutDims.Reset();
		OutRankOffsets.Add(0);

		for (int32 i = 0; i < Descs.Num(); ++i)
		{
			OutTypes.Add(static_cast<int32>(Descs[i].GetDataType()));
			if (i < Shapes.Num())
			{
				for (uint32 D : Shapes[i].GetData())
				{
					OutDims.Add(static_cast<int32>(D));
				}
			}
			OutRankOffsets.Add(OutDims.Num());
		}
	}

	static UE::NNE::EResultStatus ValidateAndSetInputShapes(
		const FOrtWebSession& Session,
		TConstArrayView<UE::NNE::FTensorShape> InInputShapes,
		TArray<UE::NNE::FTensorShape>& InputTensorShapes,
		TArray<UE::NNE::FTensorShape>& OutputTensorShapes)
	{
		if (InInputShapes.Num() != Session.InputTensorDescs.Num())
		{
			return UE::NNE::EResultStatus::Fail;
		}

		for (int32 i = 0; i < InInputShapes.Num(); ++i)
		{
			if (!InInputShapes[i].IsCompatibleWith(Session.InputTensorDescs[i].GetShape()))
			{
				return UE::NNE::EResultStatus::Fail;
			}
		}

		InputTensorShapes.Reset(InInputShapes.Num());
		InputTensorShapes.Append(InInputShapes.GetData(), InInputShapes.Num());
		return Session.ResolveOutputShapes(InputTensorShapes, OutputTensorShapes)
			? UE::NNE::EResultStatus::Ok
			: UE::NNE::EResultStatus::Fail;
	}

	static UE::NNE::EResultStatus RunSessionCpuBindings(
		const FOrtWebSession& Session,
		TConstArrayView<UE::NNE::FTensorShape> InputTensorShapes,
		TConstArrayView<UE::NNE::FTensorShape> OutputTensorShapes,
		TConstArrayView<UE::NNE::FTensorBindingCPU> InInputTensors,
		TConstArrayView<UE::NNE::FTensorBindingCPU> InOutputTensors)
	{
		if (emscripten_is_main_runtime_thread())
		{
			UE_LOG(LogNNERuntimeWasm, Error, TEXT("NNERuntimeWasm RunSync cannot block the browser main thread."));
			return UE::NNE::EResultStatus::Fail;
		}

		if (Session.Handle <= 0 || InputTensorShapes.Num() != Session.InputTensorDescs.Num())
		{
			return UE::NNE::EResultStatus::Fail;
		}

		if (InInputTensors.Num() != Session.InputTensorDescs.Num() || InOutputTensors.Num() != Session.OutputTensorDescs.Num())
		{
			return UE::NNE::EResultStatus::Fail;
		}

		TArray<double> InputPtrs, InputSizes, OutputPtrs, OutputSizes;
		InputPtrs.Reserve(InInputTensors.Num());
		InputSizes.Reserve(InInputTensors.Num());
		for (const UE::NNE::FTensorBindingCPU& Binding : InInputTensors)
		{
			InputPtrs.Add(PtrToDouble(Binding.Data));
			InputSizes.Add(static_cast<double>(Binding.SizeInBytes));
		}

		OutputPtrs.Reserve(InOutputTensors.Num());
		OutputSizes.Reserve(InOutputTensors.Num());
		for (const UE::NNE::FTensorBindingCPU& Binding : InOutputTensors)
		{
			OutputPtrs.Add(PtrToDouble(Binding.Data));
			OutputSizes.Add(static_cast<double>(Binding.SizeInBytes));
		}

		TArray<int32> InTypes, InOffsets, InDims;
		TArray<int32> OutTypes, OutOffsets, OutDims;
		PackShapeArrays(Session.InputTensorDescs, InputTensorShapes, InTypes, InOffsets, InDims);
		PackShapeArrays(Session.OutputTensorDescs, OutputTensorShapes, OutTypes, OutOffsets, OutDims);

		FWasmNneCompletion Completion;
		const int32 SessionHandle = Session.Handle;
		const int32 NumInputs = InInputTensors.Num();
		const int32 NumOutputs = InOutputTensors.Num();
		const double InputPtrsAddr = PtrToDouble(InputPtrs.GetData());
		const double InputSizesAddr = PtrToDouble(InputSizes.GetData());
		const double InTypesAddr = PtrToDouble(InTypes.GetData());
		const double InOffsetsAddr = PtrToDouble(InOffsets.GetData());
		const double InDimsAddr = PtrToDouble(InDims.GetData());
		const double OutputPtrsAddr = PtrToDouble(OutputPtrs.GetData());
		const double OutputSizesAddr = PtrToDouble(OutputSizes.GetData());
		const double OutTypesAddr = PtrToDouble(OutTypes.GetData());
		const double OutOffsetsAddr = PtrToDouble(OutOffsets.GetData());
		const double OutDimsAddr = PtrToDouble(OutDims.GetData());
		const double CompletionAddr = PtrToDouble(&Completion);

		if (!DispatchAsyncToMainThread(Session.bUseWebGPU, [=]()
		{
			wasm_nne_run_sync(
				SessionHandle,
				NumInputs,
				InputPtrsAddr,
				InputSizesAddr,
				InTypesAddr,
				InOffsetsAddr,
				InDimsAddr,
				NumOutputs,
				OutputPtrsAddr,
				OutputSizesAddr,
				OutTypesAddr,
				OutOffsetsAddr,
				OutDimsAddr,
				CompletionAddr);
		}))
		{
			return UE::NNE::EResultStatus::Fail;
		}

		const int32 bOk = WaitForCompletion(Completion);
		return bOk != 0 ? UE::NNE::EResultStatus::Ok : UE::NNE::EResultStatus::Fail;
	}

	class FModelInstanceWasmCpu final : public UE::NNE::IModelInstanceCPU
	{
	public:
		explicit FModelInstanceWasmCpu(TSharedRef<FOrtWebSession> InSession)
			: Session(MoveTemp(InSession))
		{
		}

		virtual TConstArrayView<UE::NNE::FTensorDesc> GetInputTensorDescs() const override { return Session->InputTensorDescs; }
		virtual TConstArrayView<UE::NNE::FTensorDesc> GetOutputTensorDescs() const override { return Session->OutputTensorDescs; }
		virtual TConstArrayView<UE::NNE::FTensorShape> GetInputTensorShapes() const override { return InputTensorShapes; }
		virtual TConstArrayView<UE::NNE::FTensorShape> GetOutputTensorShapes() const override { return OutputTensorShapes; }

		virtual ESetInputTensorShapesStatus SetInputTensorShapes(TConstArrayView<UE::NNE::FTensorShape> InInputShapes) override
		{
			return ValidateAndSetInputShapes(*Session, InInputShapes, InputTensorShapes, OutputTensorShapes);
		}

		virtual ERunSyncStatus RunSync(TConstArrayView<UE::NNE::FTensorBindingCPU> InInputTensors, TConstArrayView<UE::NNE::FTensorBindingCPU> InOutputTensors) override
		{
			return RunSessionCpuBindings(*Session, InputTensorShapes, OutputTensorShapes, InInputTensors, InOutputTensors);
		}

	private:
		TSharedRef<FOrtWebSession> Session;
		TArray<UE::NNE::FTensorShape> InputTensorShapes;
		TArray<UE::NNE::FTensorShape> OutputTensorShapes;
	};

	class FModelWasmCpu final : public UE::NNE::IModelCPU
	{
	public:
		explicit FModelWasmCpu(TSharedRef<UE::NNE::FSharedModelData> InModelData)
			: ModelData(MoveTemp(InModelData))
		{
		}

		virtual TSharedPtr<UE::NNE::IModelInstanceCPU> CreateModelInstanceCPU() override
		{
			TSharedRef<FOrtWebSession> Session = MakeShared<FOrtWebSession>();
			if (!Session->Init(ModelData, /*bUseWebGPU=*/false))
			{
				return {};
			}
			return MakeShared<FModelInstanceWasmCpu>(MoveTemp(Session));
		}

	private:
		TSharedRef<UE::NNE::FSharedModelData> ModelData;
	};

	class FModelInstanceWasmGpu final : public UE::NNE::IModelInstanceGPU, public UE::NNE::IModelInstanceRDG
	{
	public:
		explicit FModelInstanceWasmGpu(TSharedRef<FOrtWebSession> InSession)
			: Session(MoveTemp(InSession))
		{
		}

		virtual TConstArrayView<UE::NNE::FTensorDesc> GetInputTensorDescs() const override { return Session->InputTensorDescs; }
		virtual TConstArrayView<UE::NNE::FTensorDesc> GetOutputTensorDescs() const override { return Session->OutputTensorDescs; }
		virtual TConstArrayView<UE::NNE::FTensorShape> GetInputTensorShapes() const override { return InputTensorShapes; }
		virtual TConstArrayView<UE::NNE::FTensorShape> GetOutputTensorShapes() const override { return OutputTensorShapes; }

		virtual UE::NNE::EResultStatus SetInputTensorShapes(TConstArrayView<UE::NNE::FTensorShape> InInputShapes) override
		{
			return ValidateAndSetInputShapes(*Session, InInputShapes, InputTensorShapes, OutputTensorShapes);
		}

		virtual ERunSyncStatus RunSync(TConstArrayView<UE::NNE::FTensorBindingCPU> InInputTensors, TConstArrayView<UE::NNE::FTensorBindingCPU> InOutputTensors) override
		{
			return RunSessionCpuBindings(*Session, InputTensorShapes, OutputTensorShapes, InInputTensors, InOutputTensors);
		}

		virtual EEnqueueRDGStatus EnqueueRDG(FRDGBuilder& RDGBuilder, TConstArrayView<UE::NNE::FTensorBindingRDG> Inputs, TConstArrayView<UE::NNE::FTensorBindingRDG> Outputs) override
		{
			if (Session->Handle <= 0 || InputTensorShapes.Num() != Session->InputTensorDescs.Num())
			{
				return EEnqueueRDGStatus::Fail;
			}

			if (Inputs.Num() != Session->InputTensorDescs.Num() || Outputs.Num() != Session->OutputTensorDescs.Num())
			{
				return EEnqueueRDGStatus::Fail;
			}

			if (UE::WebGPU::GetNativeDeviceHandle() == nullptr)
			{
				UE_LOG(LogNNERuntimeWasm, Error, TEXT("NNERuntimeWasmGpu EnqueueRDG requires WebGPURHI."));
				return EEnqueueRDGStatus::Fail;
			}

			FWasmNNERDGParameters* PassParameters = RDGBuilder.AllocParameters<FWasmNNERDGParameters>();
			for (const UE::NNE::FTensorBindingRDG& Binding : Inputs)
			{
				if (!Binding.Buffer)
				{
					return EEnqueueRDGStatus::Fail;
				}
				PassParameters->InputBuffers.Emplace(Binding.Buffer, ERHIAccess::SRVCompute);
			}
			for (const UE::NNE::FTensorBindingRDG& Binding : Outputs)
			{
				if (!Binding.Buffer)
				{
					return EEnqueueRDGStatus::Fail;
				}
				PassParameters->OutputBuffers.Emplace(Binding.Buffer, ERHIAccess::UAVCompute);
			}

			TArray<int32> InTypes, InOffsets, InDims;
			TArray<int32> OutTypes, OutOffsets, OutDims;
			PackShapeArrays(Session->InputTensorDescs, InputTensorShapes, InTypes, InOffsets, InDims);
			PackShapeArrays(Session->OutputTensorDescs, OutputTensorShapes, OutTypes, OutOffsets, OutDims);

			TSharedRef<FOrtWebSession> SessionRef = Session;
			RDGBuilder.AddPass(
				RDG_EVENT_NAME("NNERuntimeWasmGpu.EnqueueRDG"),
				PassParameters,
				ERDGPassFlags::Compute | ERDGPassFlags::NeverCull,
				[SessionRef, PassParameters, InTypes = MoveTemp(InTypes), InOffsets = MoveTemp(InOffsets), InDims = MoveTemp(InDims), OutTypes = MoveTemp(OutTypes), OutOffsets = MoveTemp(OutOffsets), OutDims = MoveTemp(OutDims)](FRHICommandListImmediate& RHICmdList) mutable
				{
					TArray<TRefCountPtr<FRHIBuffer>> InputRHI;
					InputRHI.Reserve(PassParameters->InputBuffers.Num());
					for (int32 i = 0; i < PassParameters->InputBuffers.Num(); ++i)
					{
						InputRHI.Add(PassParameters->InputBuffers[i]->GetRHI());
					}

					TArray<TRefCountPtr<FRHIBuffer>> OutputRHI;
					OutputRHI.Reserve(PassParameters->OutputBuffers.Num());
					for (int32 i = 0; i < PassParameters->OutputBuffers.Num(); ++i)
					{
						OutputRHI.Add(PassParameters->OutputBuffers[i]->GetRHI());
					}

					RHICmdList.EnqueueLambda(
						[SessionRef, InputRHI = MoveTemp(InputRHI), OutputRHI = MoveTemp(OutputRHI), InTypes = MoveTemp(InTypes), InOffsets = MoveTemp(InOffsets), InDims = MoveTemp(InDims), OutTypes = MoveTemp(OutTypes), OutOffsets = MoveTemp(OutOffsets), OutDims = MoveTemp(OutDims)](FRHICommandListImmediate&)
						{
							if (emscripten_is_main_runtime_thread())
							{
								UE_LOG(LogNNERuntimeWasm, Error, TEXT("NNERuntimeWasmGpu EnqueueRDG lambda cannot block the browser main thread."));
								return;
							}

							FWasmNneCompletion Completion;
							TArray<double> InputGpuBufs;
							TArray<double> OutputGpuBufs;
							InputGpuBufs.Reserve(InputRHI.Num());
							OutputGpuBufs.Reserve(OutputRHI.Num());

							// Flush pending WebGPU RHI work and resolve native WGPUBuffer handles on the WebGPU executor thread (browser main thread).
							// WaitForCompletion below keeps all stack/lambda buffers and FRHIBuffer references alive on the render thread until inference finishes.
							UE::WebGPU::FlushAndRunOnExecutor(
								[&SessionRef, &InputRHI, &OutputRHI, &InputGpuBufs, &OutputGpuBufs, &InTypes, &InOffsets, &InDims, &OutTypes, &OutOffsets, &OutDims, &Completion]()
								{
									for (const TRefCountPtr<FRHIBuffer>& Buf : InputRHI)
									{
										void* NativeBuf = Buf.IsValid() ? UE::WebGPU::GetNativeBufferHandle(Buf.GetReference()) : nullptr;
										InputGpuBufs.Add(PtrToDouble(NativeBuf));
									}
									for (const TRefCountPtr<FRHIBuffer>& Buf : OutputRHI)
									{
										void* NativeBuf = Buf.IsValid() ? UE::WebGPU::GetNativeBufferHandle(Buf.GetReference()) : nullptr;
										OutputGpuBufs.Add(PtrToDouble(NativeBuf));
									}

									wasm_nne_run_rdg_zero_copy(
										SessionRef->Handle,
										InputGpuBufs.Num(),
										PtrToDouble(InputGpuBufs.GetData()),
										PtrToDouble(InTypes.GetData()),
										PtrToDouble(InOffsets.GetData()),
										PtrToDouble(InDims.GetData()),
										OutputGpuBufs.Num(),
										PtrToDouble(OutputGpuBufs.GetData()),
										PtrToDouble(OutTypes.GetData()),
										PtrToDouble(OutOffsets.GetData()),
										PtrToDouble(OutDims.GetData()),
										PtrToDouble(&Completion));
								});

							const int32 bOk = WaitForCompletion(Completion);
							if (bOk == 0)
							{
								UE_LOG(LogNNERuntimeWasm, Error, TEXT("NNERuntimeWasmGpu zero-copy RDG inference failed."));
							}
						});
				});

			return EEnqueueRDGStatus::Ok;
		}

	private:
		TSharedRef<FOrtWebSession> Session;
		TArray<UE::NNE::FTensorShape> InputTensorShapes;
		TArray<UE::NNE::FTensorShape> OutputTensorShapes;
	};

	class FModelWasmGpu final : public UE::NNE::IModelGPU, public UE::NNE::IModelRDG
	{
	public:
		explicit FModelWasmGpu(TSharedRef<UE::NNE::FSharedModelData> InModelData)
			: ModelData(MoveTemp(InModelData))
		{
		}

		virtual TSharedPtr<UE::NNE::IModelInstanceGPU> CreateModelInstanceGPU() override
		{
			return CreateInstanceInternal();
		}

		virtual TSharedPtr<UE::NNE::IModelInstanceRDG> CreateModelInstanceRDG() override
		{
			return CreateInstanceInternal();
		}

	private:
		TSharedPtr<FModelInstanceWasmGpu> CreateInstanceInternal() const
		{
			TSharedRef<FOrtWebSession> Session = MakeShared<FOrtWebSession>();
			if (!Session->Init(ModelData, /*bUseWebGPU=*/true))
			{
				return {};
			}
			return MakeShared<FModelInstanceWasmGpu>(MoveTemp(Session));
		}

		TSharedRef<UE::NNE::FSharedModelData> ModelData;
	};
#endif // PLATFORM_WASM
} // namespace UE::NNERuntimeWasm::Private

// UNNERuntimeWasmCpu
FString UNNERuntimeWasmCpu::GetRuntimeName() const
{
	return TEXT("NNERuntimeWasmCpu");
}

UNNERuntimeWasmCpu::ECanCreateModelDataStatus UNNERuntimeWasmCpu::CanCreateModelData(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) const
{
	return UE::NNERuntimeWasm::Private::CanCreatePortableOnnxModelData(FileType, FileData, TargetPlatform);
}

TSharedPtr<UE::NNE::FSharedModelData> UNNERuntimeWasmCpu::CreateModelData(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform)
{
	return UE::NNERuntimeWasm::Private::CreatePortableOnnxModelData(GUID, Version, FileType, FileData, AdditionalFileData, FileId, TargetPlatform);
}

FString UNNERuntimeWasmCpu::GetModelDataIdentifier(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) const
{
	return FileId.ToString(EGuidFormats::Digits) + TEXT("-") + GUID.ToString(EGuidFormats::Digits) + TEXT("-") + FString::FromInt(Version);
}

UNNERuntimeWasmCpuRuntime::ECanCreateModelCPUStatus UNNERuntimeWasmCpuRuntime::CanCreateModelCPU(const TObjectPtr<UNNEModelData> ModelData) const
{
	return UE::NNERuntimeWasm::Private::ValidateModelDataHeader(ModelData, GetRuntimeName(), GUID, Version)
		? ECanCreateModelCPUStatus::Ok
		: ECanCreateModelCPUStatus::Fail;
}

TSharedPtr<UE::NNE::IModelCPU> UNNERuntimeWasmCpuRuntime::CreateModelCPU(const TObjectPtr<UNNEModelData> ModelData)
{
#if PLATFORM_WASM
	if (CanCreateModelCPU(ModelData) != ECanCreateModelCPUStatus::Ok)
	{
		return {};
	}
	const TSharedRef<UE::NNE::FSharedModelData> SharedData = ModelData->GetModelData(GetRuntimeName()).ToSharedRef();
	return MakeShared<UE::NNERuntimeWasm::Private::FModelWasmCpu>(SharedData);
#else
	return {};
#endif
}

// UNNERuntimeWasmGpu
FString UNNERuntimeWasmGpu::GetRuntimeName() const
{
	return TEXT("NNERuntimeWasmGpu");
}

UNNERuntimeWasmGpu::ECanCreateModelDataStatus UNNERuntimeWasmGpu::CanCreateModelData(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) const
{
	return UE::NNERuntimeWasm::Private::CanCreatePortableOnnxModelData(FileType, FileData, TargetPlatform);
}

TSharedPtr<UE::NNE::FSharedModelData> UNNERuntimeWasmGpu::CreateModelData(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform)
{
	return UE::NNERuntimeWasm::Private::CreatePortableOnnxModelData(GUID, Version, FileType, FileData, AdditionalFileData, FileId, TargetPlatform);
}

FString UNNERuntimeWasmGpu::GetModelDataIdentifier(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) const
{
	return FileId.ToString(EGuidFormats::Digits) + TEXT("-") + GUID.ToString(EGuidFormats::Digits) + TEXT("-") + FString::FromInt(Version);
}

UNNERuntimeWasmGpuRuntime::ECanCreateModelGPUStatus UNNERuntimeWasmGpuRuntime::CanCreateModelGPU(const TObjectPtr<UNNEModelData> ModelData) const
{
	return UE::NNERuntimeWasm::Private::ValidateModelDataHeader(ModelData, GetRuntimeName(), GUID, Version)
		? ECanCreateModelGPUStatus::Ok
		: ECanCreateModelGPUStatus::Fail;
}

TSharedPtr<UE::NNE::IModelGPU> UNNERuntimeWasmGpuRuntime::CreateModelGPU(const TObjectPtr<UNNEModelData> ModelData)
{
#if PLATFORM_WASM
	if (CanCreateModelGPU(ModelData) != ECanCreateModelGPUStatus::Ok)
	{
		return {};
	}
	const TSharedRef<UE::NNE::FSharedModelData> SharedData = ModelData->GetModelData(GetRuntimeName()).ToSharedRef();
	return MakeShared<UE::NNERuntimeWasm::Private::FModelWasmGpu>(SharedData);
#else
	return {};
#endif
}

UNNERuntimeWasmGpuRuntime::ECanCreateModelRDGStatus UNNERuntimeWasmGpuRuntime::CanCreateModelRDG(const TObjectPtr<UNNEModelData> ModelData) const
{
	return UE::NNERuntimeWasm::Private::ValidateModelDataHeader(ModelData, GetRuntimeName(), GUID, Version)
		? ECanCreateModelRDGStatus::Ok
		: ECanCreateModelRDGStatus::Fail;
}

TSharedPtr<UE::NNE::IModelRDG> UNNERuntimeWasmGpuRuntime::CreateModelRDG(const TObjectPtr<UNNEModelData> ModelData)
{
#if PLATFORM_WASM
	if (CanCreateModelRDG(ModelData) != ECanCreateModelRDGStatus::Ok)
	{
		return {};
	}
	const TSharedRef<UE::NNE::FSharedModelData> SharedData = ModelData->GetModelData(GetRuntimeName()).ToSharedRef();
	return MakeShared<UE::NNERuntimeWasm::Private::FModelWasmGpu>(SharedData);
#else
	return {};
#endif
}
