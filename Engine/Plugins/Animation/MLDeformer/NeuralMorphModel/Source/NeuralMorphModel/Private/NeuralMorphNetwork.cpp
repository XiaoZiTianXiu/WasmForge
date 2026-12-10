// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NeuralMorphNetwork.h"
#include "NeuralMorphModel.h"
#include "UObject/SoftObjectPath.h"
#include "HAL/FileManagerGeneric.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Containers/StringConv.h"

#include "NNE.h"
#include "NNERuntime.h"
#include "NNERuntimeCPU.h"
#include "NNEModelData.h"
#include "NNERuntimeBasicCpuBuilder.h"

//--------------------------------------------------------------------------
// UNeuralMorphMLP
//--------------------------------------------------------------------------

#include UE_INLINE_GENERATED_CPP_BY_NAME(NeuralMorphNetwork)

PRAGMA_DISABLE_DEPRECATION_WARNINGS

void UNeuralMorphMLP::Empty()
{
	Layers.Empty();
}

bool UNeuralMorphMLP::IsEmpty() const
{
	return GetNumLayers() == 0;
}

int32 UNeuralMorphMLP::GetNumInputs() const
{
	return !Layers.IsEmpty() ? Layers[0]->NumInputs * Layers[0]->Depth : 0;
}

int32 UNeuralMorphMLP::GetNumOutputs() const
{
	return !Layers.IsEmpty() ? Layers[Layers.Num() - 1]->NumOutputs * Layers[Layers.Num() - 1]->Depth : 0;
}

int32 UNeuralMorphMLP::GetMaxNumLayerInputs() const
{
	int32 MaxValue = 0;
	for (UNeuralMorphMLPLayer* Layer : Layers)
	{
		MaxValue = FMath::Max<int32>(MaxValue, Layer->NumInputs * Layer->Depth);
	}
	return MaxValue;
}

int32 UNeuralMorphMLP::GetMaxNumLayerOutputs() const
{
	int32 MaxValue = 0;
	for (UNeuralMorphMLPLayer* Layer : Layers)
	{
		MaxValue = FMath::Max<int32>(MaxValue, Layer->NumOutputs * Layer->Depth);
	}
	return MaxValue;
}

UNeuralMorphMLPLayer* UNeuralMorphMLP::LoadNetworkLayer(FArchive& FileReader)
{
	UNeuralMorphMLPLayer* Layer = NewObject<UNeuralMorphMLPLayer>(this);

	struct FLayerHeader
	{
		int32 NumInputs;
		int32 NumOutputs;
		int32 NumWeights;
		int32 NumBiases;
	};

	FLayerHeader LayerHeader;
	FileReader.Serialize(&LayerHeader, sizeof(FLayerHeader));
	if (FileReader.IsError())
	{
		UE_LOGF(LogNeuralMorphModel, Error, "Failed to load a layer header for the network!");
		Layer->MarkAsGarbage();
		return nullptr;
	}

	const int64 WeightsPerBlock = int64(LayerHeader.NumInputs) * LayerHeader.NumOutputs;
	const int64 NumFloats = int64(LayerHeader.NumWeights) + LayerHeader.NumBiases;
	if (LayerHeader.NumInputs <= 0 || LayerHeader.NumOutputs <= 0 || LayerHeader.NumWeights <= 0 || LayerHeader.NumBiases <= 0 ||
		WeightsPerBlock > MAX_int32 || LayerHeader.NumWeights % WeightsPerBlock != 0 ||
		LayerHeader.NumBiases != LayerHeader.NumWeights / LayerHeader.NumInputs ||
		FileReader.Tell() < 0 || FileReader.TotalSize() < FileReader.Tell() || NumFloats > (FileReader.TotalSize() - FileReader.Tell()) / int64(sizeof(float)))
	{
		UE_LOGF(LogNeuralMorphModel, Error, "Invalid layer dimensions in neural morph MLP.");
		return nullptr;
	}
	Layer->NumInputs = LayerHeader.NumInputs;
	Layer->NumOutputs = LayerHeader.NumOutputs;
	Layer->Depth = static_cast<int32>(LayerHeader.NumWeights / WeightsPerBlock);

	Layer->Weights.AddZeroed(LayerHeader.NumWeights);
	FileReader.Serialize(Layer->Weights.GetData(), int64(LayerHeader.NumWeights) * sizeof(float));
	if (FileReader.IsError())
	{
		UE_LOGF(LogNeuralMorphModel, Error, "Failed to load layer weights of the network!");
		Layer->MarkAsGarbage();
		return nullptr;
	}

	Layer->Biases.AddZeroed(LayerHeader.NumBiases);
	FileReader.Serialize(Layer->Biases.GetData(), int64(LayerHeader.NumBiases) * sizeof(float));
	if (FileReader.IsError())
	{
		UE_LOGF(LogNeuralMorphModel, Error, "Failed to load layer biases of the network!");
		Layer->MarkAsGarbage();
		return nullptr;
	}

	return Layer;
}


bool UNeuralMorphMLP::Load(FArchive& FileReader)
{
	Empty();

	// Read the FOURCC, to identify the file type.
	char FOURCC[4] {' ', ' ', ' ', ' '};
	FileReader.Serialize(FOURCC, 4);
	if (FileReader.IsError())
	{
		UE_LOGF(LogNeuralMorphModel, Error, "Failed to read the FOURCC!");
		Empty();
		return false;
	}

	if (FOURCC[0] != 'N' || FOURCC[1] != 'M' || FOURCC[2] != 'L' || FOURCC[3] != 'P')	// NMLP (Neural MLP)
	{
		UE_LOGF(LogNeuralMorphModel, Error, "The file is not a valid valid neural morph MLP file type!");
		Empty();
		return false;
	}

	// Load the version number.
	int32 Version = -1;
	FileReader.Serialize(&Version, sizeof(int32));
	if (FileReader.IsError())
	{
		UE_LOGF(LogNeuralMorphModel, Error, "Failed to load version");
		Empty();
		return false;
	}

	if (Version != 1)
	{
		UE_LOGF(LogNeuralMorphModel, Error, "The Neural Morph MLP file '%ls' is of an unknown version (Version=%d)!", *FileReader.GetArchiveName(), Version);
		Empty();
		return false;
	}

	int32 NumLayers = -1;
	FileReader.Serialize(&NumLayers, sizeof(int32));
	if (FileReader.IsError())
	{
		UE_LOGF(LogNeuralMorphModel, Error, "Failed to load number of layers");
		Empty();
		return false;
	}

	// Load the weights and biases of the main network.
	for (int32 LayerIndex = 0; LayerIndex < NumLayers; ++LayerIndex)
	{
		UNeuralMorphMLPLayer* Layer = LoadNetworkLayer(FileReader);
		if (Layer == nullptr)
		{
			Empty();
			return false;
		}
		Layers.Add(Layer);
		UE_LOGF(LogNeuralMorphModel, Verbose, "MLP Layer %d --> NumWeights=%d (%dx%dx%d)   NumBiases=%d", LayerIndex, Layer->Weights.Num(), Layer->NumInputs, Layer->NumOutputs, Layer->Depth, Layer->Biases.Num());
	}

	UE_LOGF(LogNeuralMorphModel, Display, "Successfully loaded neural morph MLP from file '%ls'", *FileReader.GetArchiveName());
	return true;
}

int32 UNeuralMorphMLP::GetNumLayers() const
{
	return Layers.Num();
}

UNeuralMorphMLPLayer& UNeuralMorphMLP::GetLayer(int32 Index) const
{
	return *Layers[Index].Get();
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS

//--------------------------------------------------------------------------
// UNeuralMorphNetwork
//--------------------------------------------------------------------------

namespace UE::NeuralMorphModel::Private
{
	// Magic and version number used to identify this file data transfered between
	// python and the NeuralMorphModel. This should match what is in "nmm_shared.py"
	static constexpr uint32 MagicNumber = 0x234A1304;
	static constexpr uint32 VersionNumber = 1;

	class FNetworkReader
	{
	public:
		explicit FNetworkReader(TConstArrayView<uint8> InData)
			: Data(InData)
		{
		}

		bool ReadBytes(TConstArrayView<uint8>& OutBytes, uint64 NumBytes, uint32 Alignment = 1)
		{
			const uint64 AlignedOffset = (Offset + Alignment - 1) / Alignment * Alignment;
			if (AlignedOffset > uint64(Data.Num()) || NumBytes > uint64(Data.Num()) - AlignedOffset)
			{
				return false;
			}
			OutBytes = Data.Slice(static_cast<int32>(AlignedOffset), static_cast<int32>(NumBytes));
			Offset = AlignedOffset + NumBytes;
			return true;
		}

		template<typename ValueType>
		bool Read(ValueType& OutValue)
		{
			TConstArrayView<uint8> Bytes;
			if (!ReadBytes(Bytes, sizeof(ValueType), alignof(ValueType)))
			{
				return false;
			}
			FMemory::Memcpy(&OutValue, Bytes.GetData(), sizeof(ValueType));
			return true;
		}

		bool ReadFloats(TArray<float>& OutValues, int32 NumValues)
		{
			TConstArrayView<uint8> Bytes;
			if (NumValues < 0 || !ReadBytes(Bytes, uint64(NumValues) * sizeof(float), 64))
			{
				return false;
			}
			OutValues.SetNumUninitialized(NumValues);
			FMemory::Memcpy(OutValues.GetData(), Bytes.GetData(), Bytes.Num());
			return true;
		}

		bool ReadString(FString& OutValue)
		{
			uint32 NumBytes = 0;
			TConstArrayView<uint8> Bytes;
			if (!Read(NumBytes) || NumBytes == 0 || !ReadBytes(Bytes, NumBytes) || Bytes.Last() != 0)
			{
				return false;
			}
			const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num() - 1);
			OutValue = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
			return true;
		}

		bool IsAtEnd() const
		{
			return Offset == uint64(Data.Num());
		}

	private:
		TConstArrayView<uint8> Data;
		uint64 Offset = 0;
	};

	// These layer identifiers match the version 1 Basic CPU format emitted by get_network_layers in nmm_shared.py.
	enum class ENetworkLayer : uint32
	{
		Sequence = 1,
		Linear = 4,
		CompressedLinear = 5,
		MultiLinear = 6,
		ELU = 8
	};

	bool ValidateNetworkLayer(FNetworkReader& Reader, uint32& OutInputs, uint32& OutOutputs, uint32 Depth = 0)
	{
		uint32 LayerType = 0;
		if (Depth > 32 || !Reader.Read(LayerType))
		{
			return false;
		}
		if (LayerType == static_cast<uint32>(ENetworkLayer::Sequence))
		{
			uint32 NumLayers = 0;
			if (!Reader.Read(NumLayers) || NumLayers == 0 || NumLayers > MAX_int32)
			{
				return false;
			}
			for (uint32 LayerIndex = 0; LayerIndex < NumLayers; ++LayerIndex)
			{
				uint32 LayerInputs = 0;
				uint32 LayerOutputs = 0;
				if (!ValidateNetworkLayer(Reader, LayerInputs, LayerOutputs, Depth + 1) || (LayerIndex > 0 && LayerInputs != OutOutputs))
				{
					return false;
				}
				if (LayerIndex == 0)
				{
					OutInputs = LayerInputs;
				}
				OutOutputs = LayerOutputs;
			}
			return true;
		}
		if (LayerType == static_cast<uint32>(ENetworkLayer::ELU))
		{
			if (!Reader.Read(OutInputs) || OutInputs == 0 || OutInputs > MAX_int32)
			{
				return false;
			}
			OutOutputs = OutInputs;
			return true;
		}
		const bool bMultiLinear = LayerType == static_cast<uint32>(ENetworkLayer::MultiLinear);
		const bool bCompressed = LayerType == static_cast<uint32>(ENetworkLayer::CompressedLinear);
		if (!bMultiLinear && !bCompressed && LayerType != static_cast<uint32>(ENetworkLayer::Linear))
		{
			return false;
		}
		uint32 NumBlocks = 1;
		uint32 NumInputs = 0;
		uint32 NumOutputs = 0;
		if ((bMultiLinear && !Reader.Read(NumBlocks)) || !Reader.Read(NumInputs) || !Reader.Read(NumOutputs) ||
			NumBlocks == 0 || NumInputs == 0 || NumOutputs == 0 ||
			uint64(NumBlocks) * NumInputs > MAX_int32 || uint64(NumBlocks) * NumOutputs > MAX_int32)
		{
			return false;
		}
		const uint64 NumWeights = uint64(NumBlocks) * NumInputs * NumOutputs;
		TConstArrayView<uint8> Bytes;
		TConstArrayView<uint8> WeightOffsets;
		TConstArrayView<uint8> WeightScales;
		if (NumWeights > MAX_int32 ||
			(bCompressed && (!Reader.ReadBytes(WeightOffsets, uint64(NumInputs) * sizeof(float), 64) || !Reader.ReadBytes(WeightScales, uint64(NumInputs) * sizeof(float), 64))) ||
			!Reader.ReadBytes(Bytes, uint64(NumBlocks) * NumOutputs * sizeof(float), 64) ||
			!Reader.ReadBytes(Bytes, NumWeights * (bCompressed ? sizeof(uint16) : sizeof(float)), 64))
		{
			return false;
		}
		OutInputs = NumBlocks * NumInputs;
		OutOutputs = NumBlocks * NumOutputs;
		return true;
	}

	bool ValidateNetworkData(TConstArrayView<uint8> Data, int32 ExpectedInputs, int32 ExpectedOutputs)
	{
		FNetworkReader Reader(Data);
		uint32 Magic = 0;
		uint32 Version = 0;
		uint32 NumInputs = 0;
		uint32 NumOutputs = 0;
		return Reader.Read(Magic) && Magic == 0x0BA51C01 && Reader.Read(Version) && Version == 1 &&
			ValidateNetworkLayer(Reader, NumInputs, NumOutputs) && Reader.IsAtEnd() &&
			NumInputs == uint32(ExpectedInputs) && NumOutputs == uint32(ExpectedOutputs);
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS

	static inline void ConvertMLPToFileData(TArray<uint8>& OutBytes, TObjectPtr<UNeuralMorphMLP>& MLP)
	{
		UE::NNE::RuntimeBasic::FModelBuilder Builder;

		const uint32 LayerNum = MLP->GetNumLayers();

		TArray<UE::NNE::RuntimeBasic::FModelBuilderElement, TInlineAllocator<32>> LayerElements;
		LayerElements.Reserve(2 * LayerNum);

		for (uint32 LayerIdx = 0; LayerIdx < LayerNum; LayerIdx++)
		{
			const uint32 InputSize = MLP->GetLayer(LayerIdx).NumInputs;
			const uint32 OutputSize = MLP->GetLayer(LayerIdx).NumOutputs;
			const uint32 BlockNum = MLP->GetLayer(LayerIdx).Depth;
			const TConstArrayView<float> Weights = MLP->GetLayer(LayerIdx).Weights;
			const TConstArrayView<float> Biases = MLP->GetLayer(LayerIdx).Biases;

			if (BlockNum == 1)
			{
				LayerElements.Add(Builder.MakeLinear(InputSize, OutputSize, Weights, Biases));
			}
			else
			{
				LayerElements.Add(Builder.MakeMultiLinear(InputSize, OutputSize, BlockNum, Weights, Biases));
			}

			LayerElements.Add(Builder.MakeELU(OutputSize * BlockNum));
		}

		uint32 InputSize, OutputSize;
		Builder.WriteFileDataAndReset(OutBytes, InputSize, OutputSize, Builder.MakeSequence(LayerElements));

		MLP = nullptr;
	}

	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

UNeuralMorphNetwork::UNeuralMorphNetwork() : Super() {}
UNeuralMorphNetwork::UNeuralMorphNetwork(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer) {}
UNeuralMorphNetwork::UNeuralMorphNetwork(FVTableHelper& Helper) : Super(Helper) {}
UNeuralMorphNetwork::~UNeuralMorphNetwork() {}

PRAGMA_DISABLE_DEPRECATION_WARNINGS

void UNeuralMorphNetwork::PostLoad()
{
	Super::PostLoad();

	if (MainMLP_DEPRECATED)
	{
		MainMLP_DEPRECATED->ConditionalPostLoad();

		// If we are in Global mode and loading the legacy network format we need to Load NumMorphs 
		// from old network data output size since it was not stored directly in the object before.
		if (Mode == ENeuralMorphMode::Global)
		{
			NumMorphs = MainMLP_DEPRECATED->GetNumOutputs();
		}

		TArray<uint8> FileData;
		UE::NeuralMorphModel::Private::ConvertMLPToFileData(FileData, MainMLP_DEPRECATED);

		if (!MainModelData)
		{
			MainModelData = NewObject<UNNEModelData>(this);
		}

		MainModelData->Init(TEXT("ubnne"), FileData);

		FileData.Empty();
	}

	if (GroupMLP_DEPRECATED)
	{
		GroupMLP_DEPRECATED->ConditionalPostLoad();

		TArray<uint8> FileData;
		UE::NeuralMorphModel::Private::ConvertMLPToFileData(FileData, GroupMLP_DEPRECATED);

		if (!GroupModelData)
		{
			GroupModelData = NewObject<UNNEModelData>(this);
		}

		GroupModelData->Init(TEXT("ubnne"), FileData);

		FileData.Empty();
	}

	// Create models

	ensureMsgf(FModuleManager::Get().LoadModule(TEXT("NNERuntimeBasicCpu")), TEXT("Unable to load module for NNE runtime NNERuntimeBasicCpu."));
	
	TWeakInterfacePtr<INNERuntimeCPU> RuntimeCPU = UE::NNE::GetRuntime<INNERuntimeCPU>(TEXT("NNERuntimeBasicCpu"));

	if (ensureMsgf(RuntimeCPU.IsValid(), TEXT("Could not find requested NNE Runtime")))
	{
		if (MainModelData)
		{
			MainModel = RuntimeCPU->CreateModelCPU(MainModelData);
		}

		if (GroupModelData)
		{
			GroupModel = RuntimeCPU->CreateModelCPU(GroupModelData);
		}
	}

	// If we are not in the editor then we clear the FileData and FileType since these will be
	// using additional memory if we are loading from the legacy format.

#if !WITH_EDITOR
	if (MainModelData)
	{
		MainModelData->ClearFileDataAndFileType();
	}

	if (GroupModelData)
	{
		GroupModelData->ClearFileDataAndFileType();
	}
#endif
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS

void UNeuralMorphNetwork::Empty()
{
	InputMeans.Empty();
	InputStd.Empty();

	if (MainModelData)
	{
		MainModelData->MarkAsGarbage();
		MainModelData = nullptr;
		MainModel.Reset();
	}

	if (GroupModelData)
	{
		GroupModelData->MarkAsGarbage();
		GroupModelData = nullptr;
		GroupModel.Reset();
	}

	Mode = ENeuralMorphMode::Global;
	NumMorphs = 0;
	NumMorphsPerBone = 0;
	NumBones = 0;
	NumCurves = 0;
	NumGroups = 0;
	NumItemsPerGroup = 0;
	NumFloatsPerCurve = 1;
}

bool UNeuralMorphNetwork::IsEmpty() const
{
	return !MainModel;
}

bool UNeuralMorphNetwork::Load(const FString& Filename)
{
	using namespace UE::NeuralMorphModel::Private;
	UE_LOGF(LogNeuralMorphModel, Display, "Loading Neural Morph Network from file '%ls'", *Filename);
	Empty();
	bool bLoaded = false;
	ON_SCOPE_EXIT
	{
		if (!bLoaded)
		{
			Empty();
			UE_LOGF(LogNeuralMorphModel, Error, "Failed to load neural morph network '%ls': invalid or unsupported data, or unavailable runtime.", *Filename);
		}
	};

	TArray<uint8> FileData;
	if (!FFileHelper::LoadFileToArray(FileData, *Filename))
	{
		return false;
	}
	FNetworkReader Reader(FileData);
	uint32 Magic = 0;
	uint32 Version = 0;
	uint32 ModeValue = 0;
	if (!Reader.Read(Magic) || Magic != MagicNumber || !Reader.Read(Version) || Version != VersionNumber ||
		!Reader.Read(ModeValue) || ModeValue > 1 || !Reader.Read(NumMorphs) || !Reader.Read(NumMorphsPerBone) ||
		!Reader.Read(NumBones) || !Reader.Read(NumCurves) || !Reader.Read(NumGroups) ||
		!Reader.Read(NumItemsPerGroup) || !Reader.Read(NumFloatsPerCurve))
	{
		return false;
	}
	Mode = ModeValue == 0 ? ENeuralMorphMode::Local : ENeuralMorphMode::Global;
	if (NumMorphs < 0 || NumMorphsPerBone < 0 || NumBones < 0 || NumCurves < 0 || NumGroups < 0 || NumItemsPerGroup < 0 ||
		NumFloatsPerCurve != (Mode == ENeuralMorphMode::Local ? 6 : 1))
	{
		return false;
	}
	const int64 NumMainInputs = int64(NumBones) * 6 + int64(NumCurves) * NumFloatsPerCurve;
	const int64 NumMainOutputs = Mode == ENeuralMorphMode::Local ? int64(NumMorphsPerBone) * (int64(NumBones) + NumCurves) : NumMorphs;
	const int64 NumGroupOutputs = Mode == ENeuralMorphMode::Local ? int64(NumMorphsPerBone) * NumGroups : 0;
	if (NumMainInputs <= 0 || NumMainInputs > MAX_int32 || NumMainOutputs <= 0 || NumMainOutputs > MAX_int32 ||
		NumGroupOutputs > MAX_int32 - NumMainOutputs ||
		(Mode == ENeuralMorphMode::Local && NumGroups > 0 && (NumItemsPerGroup == 0 || int64(NumGroups) * NumItemsPerGroup > MAX_int32 / 6)))
	{
		return false;
	}
	if (!Reader.ReadFloats(InputMeans, static_cast<int32>(NumMainInputs)) || !Reader.ReadFloats(InputStd, static_cast<int32>(NumMainInputs)))
	{
		return false;
	}
	for (int32 InputIndex = 0; InputIndex < InputMeans.Num(); ++InputIndex)
	{
		if (!FMath::IsFinite(InputMeans[InputIndex]) || !FMath::IsFinite(InputStd[InputIndex]) || InputStd[InputIndex] <= 0.0f)
		{
			return false;
		}
	}
	FString RuntimeName;
	uint32 MainModelSize = 0;
	TConstArrayView<uint8> MainBytes;
	if (!Reader.ReadString(RuntimeName) || RuntimeName != TEXT("NNERuntimeBasicCpu") ||
		!Reader.Read(MainModelSize) || !Reader.ReadBytes(MainBytes, MainModelSize, 64) ||
		!ValidateNetworkData(MainBytes, GetNumMainInputs(), GetNumMainOutputs()))
	{
		return false;
	}
	TConstArrayView<uint8> GroupBytes;
	if (NumGroups > 0 && Mode == ENeuralMorphMode::Local)
	{
		uint32 GroupModelSize = 0;
		if (!Reader.Read(GroupModelSize) || !Reader.ReadBytes(GroupBytes, GroupModelSize, 64) ||
			!ValidateNetworkData(GroupBytes, GetNumGroupInputs(), GetNumGroupOutputs()))
		{
			return false;
		}
	}
	if (!Reader.IsAtEnd() || !FModuleManager::Get().LoadModule(TEXT("NNERuntimeBasicCpu")))
	{
		return false;
	}
	TWeakInterfacePtr<INNERuntimeCPU> RuntimeCPU = UE::NNE::GetRuntime<INNERuntimeCPU>(TEXT("NNERuntimeBasicCpu"));
	if (!RuntimeCPU.IsValid())
	{
		return false;
	}
	MainModelData = NewObject<UNNEModelData>(this);
	MainModelData->Init(TEXT("ubnne"), MainBytes);
	MainModel = RuntimeCPU->CreateModelCPU(MainModelData);
	if (!MainModel)
	{
		return false;
	}
	if (!GroupBytes.IsEmpty())
	{
		GroupModelData = NewObject<UNNEModelData>(this);
		GroupModelData->Init(TEXT("ubnne"), GroupBytes);
		GroupModel = RuntimeCPU->CreateModelCPU(GroupModelData);
		if (!GroupModel)
		{
			return false;
		}
	}
	bLoaded = true;
	UE_LOGF(LogNeuralMorphModel, Display, "Successfully loaded neural morph network from file '%ls'", *Filename);
	return true;
}

UNeuralMorphNetworkInstance* UNeuralMorphNetwork::CreateInstance()
{
	UNeuralMorphNetworkInstance* Instance = NewObject<UNeuralMorphNetworkInstance>(this);
	Instance->Init(this);
	return Instance;
}

int32 UNeuralMorphNetwork::GetNumBones() const
{
	return NumBones;
}

int32 UNeuralMorphNetwork::GetNumCurves() const
{
	return NumCurves;
}

int32 UNeuralMorphNetwork::GetNumMorphsPerBone() const
{
	return NumMorphsPerBone;
}

ENeuralMorphMode UNeuralMorphNetwork::GetMode() const
{
	return Mode;
}

const TArrayView<const float> UNeuralMorphNetwork::GetInputMeans() const
{
	return InputMeans;
}

const TArrayView<const float> UNeuralMorphNetwork::GetInputStds() const
{
	return InputStd;
}

int32 UNeuralMorphNetwork::GetNumFloatsPerCurve() const
{
	return NumFloatsPerCurve;
}

int32 UNeuralMorphNetwork::GetNumGroups() const
{
	return NumGroups;
}

int32 UNeuralMorphNetwork::GetNumItemsPerGroup() const
{
	return NumItemsPerGroup;
}

int32 UNeuralMorphNetwork::GetNumMainInputs() const
{
	return Mode == ENeuralMorphMode::Local ?
		(NumBones * 6) + (NumCurves * 6) :
		(NumBones * 6) + NumCurves;
}

int32 UNeuralMorphNetwork::GetNumMainOutputs() const
{
	return Mode == ENeuralMorphMode::Local ?
		NumMorphsPerBone * (NumBones + NumCurves) :
		NumMorphs;
}

int32 UNeuralMorphNetwork::GetNumGroupInputs() const
{
	return Mode == ENeuralMorphMode::Local ?
		NumGroups * 6 * NumItemsPerGroup :
		0;
}

int32 UNeuralMorphNetwork::GetNumGroupOutputs() const
{
	return Mode == ENeuralMorphMode::Local ?
		NumMorphsPerBone * NumGroups :
		0;
}

int32 UNeuralMorphNetwork::GetNumInputs() const
{
	return GetNumMainInputs();
}

int32 UNeuralMorphNetwork::GetNumOutputs() const
{
	return GetNumMainOutputs() + GetNumGroupOutputs();
}

UE::NNE::IModelCPU* UNeuralMorphNetwork::GetMainModel() const
{
	return MainModel.Get();
}

UE::NNE::IModelCPU* UNeuralMorphNetwork::GetGroupModel() const
{
	return GroupModel.Get();
}

//--------------------------------------------------------------------------
// UNeuralMorphNetworkInstance
//--------------------------------------------------------------------------

UNeuralMorphNetworkInstance::UNeuralMorphNetworkInstance() : Super() {}
UNeuralMorphNetworkInstance::UNeuralMorphNetworkInstance(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer) {}
UNeuralMorphNetworkInstance::UNeuralMorphNetworkInstance(FVTableHelper& Helper) : Super(Helper) {}
UNeuralMorphNetworkInstance::~UNeuralMorphNetworkInstance() {}

TArrayView<float> UNeuralMorphNetworkInstance::GetInputs()
{ 
	return TArrayView<float>(Inputs.GetData(), Inputs.Num());
}

TArrayView<const float> UNeuralMorphNetworkInstance::GetInputs() const
{ 
	return TArrayView<const float>(Inputs.GetData(), Inputs.Num());
}

TArrayView<float> UNeuralMorphNetworkInstance::GetGroupInputs()
{ 
	return TArrayView<float>(GroupInputs.GetData(), GroupInputs.Num());
}

TArrayView<const float> UNeuralMorphNetworkInstance::GetGroupInputs() const
{ 
	return TArrayView<const float>(GroupInputs.GetData(), GroupInputs.Num());
}

TArrayView<float> UNeuralMorphNetworkInstance::GetOutputs()
{ 
	return TArrayView<float>(Outputs.GetData(), Outputs.Num());
}

TArrayView<const float> UNeuralMorphNetworkInstance::GetOutputs() const
{ 
	return TArrayView<const float>(Outputs.GetData(), Outputs.Num());
}

const UNeuralMorphNetwork& UNeuralMorphNetworkInstance::GetNeuralNetwork() const
{ 
	return *Network.Get();
}

void UNeuralMorphNetworkInstance::Init(UNeuralMorphNetwork* InNeuralNetwork)
{
	Network = InNeuralNetwork;

	UE::NNE::IModelCPU* MainNeuralNetwork = Network->GetMainModel();
	UE::NNE::IModelCPU* GroupNeuralNetwork = Network->GetGroupModel();

	if (ensureMsgf(MainNeuralNetwork, TEXT("Main Neural Network must be valid to create instance")))
	{
		Inputs.SetNumZeroed(Network->GetNumInputs());   // This is just the number of inputs for the main network.
		Outputs.SetNumZeroed(Network->GetNumOutputs()); // This contains concatenated outputs of both main and group networks.
		MainInstance = MainNeuralNetwork->CreateModelInstanceCPU();
		MainInstance->SetInputTensorShapes({ UE::NNE::FTensorShape::Make({ 1, (uint32)Inputs.Num() }) });
	}

	if (GroupNeuralNetwork)
	{
		GroupInputs.SetNumZeroed(Network->GetNumGroupInputs());
		GroupInstance = GroupNeuralNetwork->CreateModelInstanceCPU();
		GroupInstance->SetInputTensorShapes({ UE::NNE::FTensorShape::Make({ 1, (uint32)GroupInputs.Num() }) });
	}
}

void UNeuralMorphNetworkInstance::Run()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UNeuralMorphNetwork::Run);

	UE::NNE::IModelCPU* MainNeuralNetwork = Network->GetMainModel();
	UE::NNE::IModelCPU* GroupNeuralNetwork = Network->GetGroupModel();

	TArrayView<float> MainOutputs = TArrayView<float>(Outputs.GetData(), Network->GetNumMainOutputs());

	if (Network->GetMode() == ENeuralMorphMode::Global)
	{
		checkfSlow(Network->GetNumFloatsPerCurve() == 1, TEXT("Expecting the number of floats per curve to be 1 in global mode."));

		MainInstance->RunSync(
			{ { (void*)Inputs.GetData(), Inputs.Num() * sizeof(float) } },
			{ { (void*)MainOutputs.GetData(), MainOutputs.Num() * sizeof(float) } });
	}
	else if (Network->GetMode() == ENeuralMorphMode::Local)
	{
		checkfSlow(Network->GetNumFloatsPerCurve() == 6, TEXT("Expecting num floats per curve to be 6 in local mode."));

		MainInstance->RunSync(
			{ { (void*)Inputs.GetData(), Inputs.Num() * sizeof(float) } },
			{ { (void*)MainOutputs.GetData(), MainOutputs.Num() * sizeof(float) } });

		if (GroupNeuralNetwork)
		{
			TArrayView<float> GroupOutputs = TArrayView<float>(
				Outputs.GetData() + Network->GetNumMainOutputs(),
				Network->GetNumGroupOutputs());

			GroupInstance->RunSync(
				{ { (void*)GroupInputs.GetData(), GroupInputs.Num() * sizeof(float) } },
				{ { (void*)GroupOutputs.GetData(), GroupOutputs.Num() * sizeof(float) } });
		}
	}
	else
	{
		checkf(false, TEXT("Unknown Mode"));
	}
}
