// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "NNE.h"
#include "NNEModelData.h"
#include "NNERuntimeCPU.h"
#include "NNERuntimeBasicCpu.h"
#include "NNERuntimeBasicCpuBuilder.h"
#include "HAL/PlatformTime.h"
#include "Math/RandomStream.h"
#include "UObject/StrongObjectPtr.h"

#if PLATFORM_CPU_X86_FAMILY
#include <emmintrin.h>
#endif

namespace UE::NNE::RuntimeBasic::Private::Tests
{
	enum class ELinearTestLayerType : uint8
	{
		Linear = 0,
		CompressedLinear = 1,
		MultiLinear = 2,
	};

	static const TCHAR* LinearTestLayerTypeNames[] = { TEXT("Linear          "), TEXT("CompressedLinear"), TEXT("MultiLinear     ") };

#if PLATFORM_CPU_X86_FAMILY
	/** Evicts the given memory from all levels of cache on all cores */
	static void FlushFromCache(const TConstArrayView64<uint8> Data)
	{
		for (int64 Offset = 0; Offset < Data.Num(); Offset += PLATFORM_CACHE_LINE_SIZE)
		{
			_mm_clflush(Data.GetData() + Offset);
		}
		_mm_mfence();
	}
#endif

	static TSharedPtr<IModelInstanceCPU> CreateModelInstance(
		TStrongObjectPtr<UNNEModelData>& OutModelData,
		TSharedPtr<IModelCPU>& OutModel,
		FModelBuilder& Builder,
		const FModelBuilderElement& Element,
		const uint32 BatchSize)
	{
		TArray<uint8> FileData;
		uint32 InputSize = 0, OutputSize = 0;
		Builder.WriteFileDataAndReset(FileData, InputSize, OutputSize, Element);

		TWeakInterfacePtr<INNERuntimeCPU> Runtime = UE::NNE::GetRuntime<INNERuntimeCPU>(TEXT("NNERuntimeBasicCpu"));
		if (!Runtime.IsValid())
		{
			return nullptr;
		}

		OutModelData.Reset(NewObject<UNNEModelData>());
		OutModelData->Init(TEXT("ubnne"), FileData);

		OutModel = Runtime->CreateModelCPU(OutModelData.Get());
		if (!OutModel)
		{
			return nullptr;
		}

		TSharedPtr<IModelInstanceCPU> Instance = OutModel->CreateModelInstanceCPU();
		if (!Instance || Instance->SetInputTensorShapes({ FTensorShape::Make({ BatchSize, InputSize }) }) != IModelInstanceCPU::ESetInputTensorShapesStatus::Ok)
		{
			return nullptr;
		}

		return Instance;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNNERuntimeBasicCpuLinearTest, "System.NNE.RuntimeBasicCpu.Linear", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNNERuntimeBasicCpuLinearTest::RunTest(const FString& Parameters)
{
	// Compare the Linear, Compressed Linear, and Multi Linear layers against a reference implementation
	// for a range of sizes including ones which are not multiples of the vector width or block sizes.

	const uint32 Sizes[] = { 1, 2, 3, 5, 7, 8, 13, 16, 31, 33, 64, 67, 128, 257, 513 };
	const uint32 BatchSizes[] = { 1, 2, 3, 4, 5, 7, 9, 16, 33 };

	FRandomStream Rng(0x5eed);

	for (uint8 LayerType = 0; LayerType < 3; LayerType++)
	{
		const bool bCompressed = (UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType)LayerType == UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType::CompressedLinear;
		const uint32 BlockNum = (UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType)LayerType == UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType::MultiLinear ? 3 : 1;

		for (const uint32 InputSize : Sizes)
		{
			for (const uint32 OutputSize : Sizes)
			{
				for (const uint32 BatchSize : BatchSizes)
				{
					TArray<float> Weights, WeightOffsets, WeightScales, Biases, Input, Output, Expected;
					TArray<uint16> CompressedWeights;
					Weights.SetNumUninitialized(BlockNum * InputSize * OutputSize);
					CompressedWeights.SetNumUninitialized(InputSize * OutputSize);
					WeightOffsets.SetNumUninitialized(InputSize);
					WeightScales.SetNumUninitialized(InputSize);
					Biases.SetNumUninitialized(BlockNum * OutputSize);
					Input.SetNumUninitialized(BatchSize * BlockNum * InputSize);
					Output.SetNumZeroed(BatchSize * BlockNum * OutputSize);
					Expected.SetNumUninitialized(BatchSize * BlockNum * OutputSize);

					if (bCompressed)
					{
						for (uint32 RowIdx = 0; RowIdx < InputSize; RowIdx++)
						{
							WeightOffsets[RowIdx] = Rng.FRandRange(-1.0f, 1.0f);
							WeightScales[RowIdx] = Rng.FRandRange(0.0f, 2.0f / 65535.0f);

							for (uint32 ColIdx = 0; ColIdx < OutputSize; ColIdx++)
							{
								CompressedWeights[RowIdx * OutputSize + ColIdx] = (uint16)Rng.RandRange(0, 65535);
								Weights[RowIdx * OutputSize + ColIdx] = WeightOffsets[RowIdx] + WeightScales[RowIdx] * CompressedWeights[RowIdx * OutputSize + ColIdx];
							}
						}
					}
					else
					{
						for (int32 Idx = 0; Idx < Weights.Num(); Idx++)
						{
							Weights[Idx] = Rng.FRandRange(-1.0f, 1.0f);
						}
					}

					for (int32 Idx = 0; Idx < Biases.Num(); Idx++)
					{
						Biases[Idx] = Rng.FRandRange(-1.0f, 1.0f);
					}

					// Make roughly half the inputs zero to exercise the skipping of zero inputs
					for (int32 Idx = 0; Idx < Input.Num(); Idx++)
					{
						Input[Idx] = Rng.FRand() < 0.5f ? 0.0f : Rng.FRandRange(-1.0f, 1.0f);
					}

					for (uint32 BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
					{
						for (uint32 BlockIdx = 0; BlockIdx < BlockNum; BlockIdx++)
						{
							for (uint32 ColIdx = 0; ColIdx < OutputSize; ColIdx++)
							{
								double Sum = Biases[BlockIdx * OutputSize + ColIdx];
								for (uint32 RowIdx = 0; RowIdx < InputSize; RowIdx++)
								{
									Sum += (double)Input[BatchIdx * BlockNum * InputSize + BlockIdx * InputSize + RowIdx] * Weights[BlockIdx * InputSize * OutputSize + RowIdx * OutputSize + ColIdx];
								}
								Expected[BatchIdx * BlockNum * OutputSize + BlockIdx * OutputSize + ColIdx] = (float)Sum;
							}
						}
					}

					UE::NNE::RuntimeBasic::FModelBuilder Builder;
					UE::NNE::RuntimeBasic::FModelBuilderElement Element;

					switch ((UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType)LayerType)
					{
					case UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType::Linear: Element = Builder.MakeLinear(InputSize, OutputSize, Weights, Biases); break;
					case UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType::CompressedLinear: Element = Builder.MakeCompressedLinear(InputSize, OutputSize, CompressedWeights, WeightOffsets, WeightScales, Biases); break;
					case UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType::MultiLinear: Element = Builder.MakeMultiLinear(InputSize, OutputSize, BlockNum, Weights, Biases); break;
					default: checkNoEntry();
					}

					TStrongObjectPtr<UNNEModelData> ModelData;
					TSharedPtr<UE::NNE::IModelCPU> Model;
					TSharedPtr<UE::NNE::IModelInstanceCPU> Instance = UE::NNE::RuntimeBasic::Private::Tests::CreateModelInstance(ModelData, Model, Builder, Element, BatchSize);

					if (!TestTrue(TEXT("Model Instance Created"), Instance.IsValid()))
					{
						return false;
					}

					Instance->RunSync(
						{ { Input.GetData(), (uint64)Input.Num() * sizeof(float) } },
						{ { Output.GetData(), (uint64)Output.Num() * sizeof(float) } });

					const float Tolerance = 1e-4f * FMath::Max(1.0f, (float)InputSize);

					for (int32 Idx = 0; Idx < Output.Num(); Idx++)
					{
						if (!(FMath::Abs(Output[Idx] - Expected[Idx]) <= Tolerance))
						{
							AddError(FString::Printf(TEXT("%s mismatch (Input %i, Output %i, Batch %i) at index %i: got %f, expected %f"),
								UE::NNE::RuntimeBasic::Private::Tests::LinearTestLayerTypeNames[LayerType], InputSize, OutputSize, BatchSize, Idx, Output[Idx], Expected[Idx]));
							return false;
						}
					}
				}
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNNERuntimeBasicCpuMLPBenchmark, "System.NNE.RuntimeBasicCpu.Benchmark.MLP", EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FNNERuntimeBasicCpuMLPBenchmark::RunTest(const FString& Parameters)
{
	// Measures the time taken to evaluate MLPs of various sizes. ReLU activations produce many zero inputs
	// to the following layer while GELU does not, so both are measured. The MultiLinear MLP uses 8 blocks
	// which each have an eighth of the hidden size.

	const uint32 HiddenSizes[] = { 128, 512, 1024 };
	const uint32 BatchSizes[] = { 1, 4, 16, 64, 256 };
	const uint32 LayerNum = 5;
	const uint32 MultiLinearBlockNum = 8;
	const int32 RepeatNum = 15;
	const double TargetRepeatSeconds = 0.05;

	for (uint8 LayerType = 0; LayerType < 3; LayerType++)
	{
		for (int32 ActivationIdx = 0; ActivationIdx < 2; ActivationIdx++)
		{
			const UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction ActivationFunction = ActivationIdx == 0 ?
				UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::ReLU :
				UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::GELU;

			for (const uint32 HiddenSize : HiddenSizes)
			{
				for (const uint32 BatchSize : BatchSizes)
				{
					UE::NNE::RuntimeBasic::FModelBuilder Builder;
					UE::NNE::RuntimeBasic::FModelBuilderElement Element;
					double FlopNum = 0.0;

					if ((UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType)LayerType == UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType::MultiLinear)
					{
						const uint32 BlockSize = HiddenSize / MultiLinearBlockNum;

						TArray<UE::NNE::RuntimeBasic::FModelBuilderElement, TInlineAllocator<16>> Layers;
						for (uint32 LayerIdx = 0; LayerIdx < LayerNum; LayerIdx++)
						{
							Layers.Emplace(Builder.MakeMultiLinear(BlockSize, BlockSize, MultiLinearBlockNum,
								Builder.MakeWeightsRandomKaimingGaussian(BlockSize, MultiLinearBlockNum * BlockSize),
								Builder.MakeBiasesRandomKaimingGaussian(MultiLinearBlockNum * BlockSize)));

							if (LayerIdx != LayerNum - 1)
							{
								Layers.Emplace(Builder.MakeActivation(HiddenSize, ActivationFunction));
							}
						}

						Element = Builder.MakeSequence(Layers);
						FlopNum = 2.0 * BatchSize * LayerNum * MultiLinearBlockNum * BlockSize * BlockSize;
					}
					else
					{
						UE::NNE::RuntimeBasic::FModelBuilder::FLinearLayerSettings LinearLayerSettings;
						LinearLayerSettings.Type = (UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType)LayerType == UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType::CompressedLinear ?
							UE::NNE::RuntimeBasic::FModelBuilder::ELinearLayerType::Compressed :
							UE::NNE::RuntimeBasic::FModelBuilder::ELinearLayerType::Normal;

						Element = Builder.MakeMLP(HiddenSize, HiddenSize, HiddenSize, LayerNum, ActivationFunction, false, LinearLayerSettings);
						FlopNum = 2.0 * BatchSize * LayerNum * HiddenSize * HiddenSize;
					}

					TStrongObjectPtr<UNNEModelData> ModelData;
					TSharedPtr<UE::NNE::IModelCPU> Model;
					TSharedPtr<UE::NNE::IModelInstanceCPU> Instance = UE::NNE::RuntimeBasic::Private::Tests::CreateModelInstance(ModelData, Model, Builder, Element, BatchSize);

					if (!TestTrue(TEXT("Model Instance Created"), Instance.IsValid()))
					{
						return false;
					}

					TArray<float> Input, Output;
					Input.SetNumUninitialized(BatchSize * HiddenSize);
					Output.SetNumZeroed(BatchSize * HiddenSize);

					FRandomStream Rng(0x5eed);
					for (int32 Idx = 0; Idx < Input.Num(); Idx++)
					{
						Input[Idx] = Rng.FRandRange(-1.0f, 1.0f);
					}

					const TArray<UE::NNE::FTensorBindingCPU, TInlineAllocator<1>> InputBindings = { { Input.GetData(), (uint64)Input.Num() * sizeof(float) } };
					const TArray<UE::NNE::FTensorBindingCPU, TInlineAllocator<1>> OutputBindings = { { Output.GetData(), (uint64)Output.Num() * sizeof(float) } };

					// Warm up and work out how many iterations are needed to fill the target time

					int32 IterationNum = 1;
					while (true)
					{
						const double StartTime = FPlatformTime::Seconds();
						for (int32 IterationIdx = 0; IterationIdx < IterationNum; IterationIdx++)
						{
							Instance->RunSync(InputBindings, OutputBindings);
						}
						if (FPlatformTime::Seconds() - StartTime > TargetRepeatSeconds) { break; }
						IterationNum *= 2;
					}

					// Take the fastest of several repeats to reduce noise

					double BestSeconds = UE_BIG_NUMBER;
					for (int32 RepeatIdx = 0; RepeatIdx < RepeatNum; RepeatIdx++)
					{
						const double StartTime = FPlatformTime::Seconds();
						for (int32 IterationIdx = 0; IterationIdx < IterationNum; IterationIdx++)
						{
							Instance->RunSync(InputBindings, OutputBindings);
						}
						BestSeconds = FMath::Min(BestSeconds, (FPlatformTime::Seconds() - StartTime) / IterationNum);
					}

					UE_LOGF(LogNNERuntimeBasicCPU, Display, "NNERuntimeBasicCpu Benchmark: %ls %ls Layers: %i Hidden: %4i Batch: %3i | %10.2f us | %7.2f GFLOP/s | Checksum: %f",
						UE::NNE::RuntimeBasic::Private::Tests::LinearTestLayerTypeNames[LayerType], ActivationIdx == 0 ? TEXT("ReLU") : TEXT("GELU"), LayerNum, HiddenSize, BatchSize,
						BestSeconds * 1e6, (FlopNum / BestSeconds) * 1e-9, Output[0] + Output[Output.Num() - 1]);
				}
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNNERuntimeBasicCpuMLPColdCacheBenchmark, "System.NNE.RuntimeBasicCpu.Benchmark.MLPColdCache", EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FNNERuntimeBasicCpuMLPColdCacheBenchmark::RunTest(const FString& Parameters)
{
	// Compares the time taken to evaluate MLPs when the weights are already in cache (as when the same network
	// is evaluated repeatedly) against when the weights have been flushed from all levels of cache before each
	// evaluation (as for a network which is evaluated infrequently, or on a different core each time, and has
	// been evicted by other work in-between). Only the evaluation itself is timed.

#if PLATFORM_CPU_X86_FAMILY
	const uint32 HiddenSizes[] = { 128, 256, 512, 1024 };
	const uint32 BatchSizes[] = { 1, 4 };
	const uint32 LayerNum = 5;
	const int32 RepeatNum = 7;
	const double TargetRepeatSeconds = 0.02;

	for (uint8 LayerType = 0; LayerType < 2; LayerType++)
	{
		for (int32 ActivationIdx = 0; ActivationIdx < 2; ActivationIdx++)
		{
			const UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction ActivationFunction = ActivationIdx == 0 ?
				UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::ReLU :
				UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::GELU;

			for (const uint32 HiddenSize : HiddenSizes)
			{
				for (const uint32 BatchSize : BatchSizes)
				{
					UE::NNE::RuntimeBasic::FModelBuilder::FLinearLayerSettings LinearLayerSettings;
					LinearLayerSettings.Type = (UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType)LayerType == UE::NNE::RuntimeBasic::Private::Tests::ELinearTestLayerType::CompressedLinear ?
						UE::NNE::RuntimeBasic::FModelBuilder::ELinearLayerType::Compressed :
						UE::NNE::RuntimeBasic::FModelBuilder::ELinearLayerType::Normal;

					UE::NNE::RuntimeBasic::FModelBuilder Builder;
					const UE::NNE::RuntimeBasic::FModelBuilderElement Element = Builder.MakeMLP(HiddenSize, HiddenSize, HiddenSize, LayerNum, ActivationFunction, false, LinearLayerSettings);

					TStrongObjectPtr<UNNEModelData> ModelData;
					TSharedPtr<UE::NNE::IModelCPU> Model;
					TSharedPtr<UE::NNE::IModelInstanceCPU> Instance = UE::NNE::RuntimeBasic::Private::Tests::CreateModelInstance(ModelData, Model, Builder, Element, BatchSize);

					if (!TestTrue(TEXT("Model Instance Created"), Instance.IsValid()))
					{
						return false;
					}

					// The layers of the model reference their weights directly in the model data, so flushing this flushes the weights

					const TSharedPtr<UE::NNE::FSharedModelData> SharedModelData = ModelData->GetModelData(TEXT("NNERuntimeBasicCpu"));
					const TConstArrayView64<uint8> WeightData = SharedModelData->GetView();

					TArray<float> Input, Output;
					Input.SetNumUninitialized(BatchSize * HiddenSize);
					Output.SetNumZeroed(BatchSize * HiddenSize);

					FRandomStream Rng(0x5eed);
					for (int32 Idx = 0; Idx < Input.Num(); Idx++)
					{
						Input[Idx] = Rng.FRandRange(-1.0f, 1.0f);
					}

					const TArray<UE::NNE::FTensorBindingCPU, TInlineAllocator<1>> InputBindings = { { Input.GetData(), (uint64)Input.Num() * sizeof(float) } };
					const TArray<UE::NNE::FTensorBindingCPU, TInlineAllocator<1>> OutputBindings = { { Output.GetData(), (uint64)Output.Num() * sizeof(float) } };

					double BestSeconds[2] = { UE_BIG_NUMBER, UE_BIG_NUMBER };

					for (int32 ColdIdx = 0; ColdIdx < 2; ColdIdx++)
					{
						// Warm up and work out how many iterations are needed to fill the target (measured) time

						int32 IterationNum = 1;
						while (true)
						{
							uint64 MeasuredCycles = 0;
							for (int32 IterationIdx = 0; IterationIdx < IterationNum; IterationIdx++)
							{
								if (ColdIdx)
								{
									UE::NNE::RuntimeBasic::Private::Tests::FlushFromCache(WeightData);
								}

								const uint64 StartCycles = FPlatformTime::Cycles64();
								Instance->RunSync(InputBindings, OutputBindings);
								MeasuredCycles += FPlatformTime::Cycles64() - StartCycles;
							}
							if (FPlatformTime::ToSeconds64(MeasuredCycles) > TargetRepeatSeconds) { break; }
							IterationNum *= 2;
						}

						// Take the fastest of several repeats to reduce noise

						for (int32 RepeatIdx = 0; RepeatIdx < RepeatNum; RepeatIdx++)
						{
							uint64 MeasuredCycles = 0;
							for (int32 IterationIdx = 0; IterationIdx < IterationNum; IterationIdx++)
							{
								if (ColdIdx)
								{
									UE::NNE::RuntimeBasic::Private::Tests::FlushFromCache(WeightData);
								}

								const uint64 StartCycles = FPlatformTime::Cycles64();
								Instance->RunSync(InputBindings, OutputBindings);
								MeasuredCycles += FPlatformTime::Cycles64() - StartCycles;
							}
							BestSeconds[ColdIdx] = FMath::Min(BestSeconds[ColdIdx], FPlatformTime::ToSeconds64(MeasuredCycles) / IterationNum);
						}
					}

					UE_LOGF(LogNNERuntimeBasicCPU, Display, "NNERuntimeBasicCpu Cold Cache Benchmark: %ls %ls Layers: %i Hidden: %4i Batch: %3i | Weights: %7.0f KB | Warm: %9.2f us | Cold: %9.2f us | Cold/Warm: %5.2fx",
						UE::NNE::RuntimeBasic::Private::Tests::LinearTestLayerTypeNames[LayerType], ActivationIdx == 0 ? TEXT("ReLU") : TEXT("GELU"), LayerNum, HiddenSize, BatchSize,
						WeightData.Num() / 1024.0, BestSeconds[0] * 1e6, BestSeconds[1] * 1e6, BestSeconds[1] / FMath::Max(BestSeconds[0], UE_SMALL_NUMBER));
				}
			}
		}
	}
#else
	AddInfo(TEXT("Cold cache benchmark requires cache flush instructions only implemented for x86."));
#endif

	return true;
}

#endif
