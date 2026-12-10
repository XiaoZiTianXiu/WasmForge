// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshPartitionMaterialExpressionUtils.h"

#include "Engine/Texture.h"
#include "Engine/TextureCollection.h"
#include "MaterialCompiler.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MIR/MIREmitter.h"
#include "Materials/MIR/MIRExtern.h"
#include "Materials/MaterialExpressionsToMIRCommon.h"
#include "Materials/MaterialExpressionUtils.h"
#include "UObject/ConstructorHelpers.h"

#include "MeshPartitionDefinition.h"
#include "MeshPartitionChannel.h"
#include "MeshPartitionChannelCollection.h"

namespace UE::MeshPartition
{

// **************************************************
// UMaterialExpressionMeshPartitionResource
// **************************************************

UMaterialExpressionMeshPartitionResource::UMaterialExpressionMeshPartitionResource(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	static ConstructorHelpers::FObjectFinder<UTexture2DArray> DefaultTextureArray = TEXT("/MeshPartition/Textures/Void2DArray.Void2DArray");
	// Set up a default texture.
	// A valid texture collection is required for this expression to compile
	TextureParameter = DefaultTextureArray.Object;

#if WITH_EDITORONLY_DATA
	bShowOutputNameOnPin = true;

	Outputs.Reset();
	Outputs.Add(FExpressionOutput(TEXT("Channel Texture")));
#endif
}

UObject* UMaterialExpressionMeshPartitionResource::GetReferencedTexture() const
{
	return TextureParameter.IsValid() ? TextureParameter.Get() : nullptr;
}

#if WITH_EDITOR
int32 UMaterialExpressionMeshPartitionResource::Compile(class FMaterialCompiler* Compiler, int32 OutputIndex)
{
	{
		UTexture* TextureToUse = TextureParameter.Get();

		if (!TextureToUse)
		{
			return Compiler->Errorf(TEXT("Missing MeshPartition Texture."));
		}

		// Return the TextureObject (used by other expressions like samplers)
		return Compiler->TextureParameter(ChannelTextureParameterName, TextureToUse, EMaterialSamplerType::SAMPLERTYPE_Masks);
	}
}

void UMaterialExpressionMeshPartitionResource::Build(MIR::FEmitter& Em)
{
	UTexture* TextureToUse = TextureParameter.Get();
	if (!TextureToUse)
	{
		Em.Error(TEXT("Missing MeshPartition Texture."));
		return;
	}

	Em.Output(0, Em.TextureUniform(ChannelTextureParameterName, TextureToUse, MaterialExpressionUtils::GetSamplerTypeForTexture(TextureToUse)));
}

void UMaterialExpressionMeshPartitionResource::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MeshPartition Shared Resource Param"));
	OutCaptions.Add(TEXT("MeshPartitionResource"));
}
#endif

FGuid& UMaterialExpressionMeshPartitionResource::GetParameterExpressionId()
{
	// The resource guid is constant and shared for all the mesh partition material expression instances
	static FGuid SharedGUID(0x4D656761, 0x4D657368, 0x20466F72, 0x65766572);
	return SharedGUID;
}

namespace MaterialExpression
{
#if WITH_EDITOR

	int32 CompileChannelTexcoordUV(class FMaterialCompiler* Compiler)
	{
		const int32 CHANNEL_TEXCOORD_INDEX = 0;
		return Compiler->TextureCoordinate(CHANNEL_TEXCOORD_INDEX, false, false);
	}

	int32 CompilePickChannelTexture(class FMaterialCompiler* Compiler, int32 InTextureCollection_IDX)
	{
		// The Channel Texture is bound per section
		// so this function is just a sanity check passtrough
		if (InTextureCollection_IDX >= 0)
		{
			return InTextureCollection_IDX;
		}
		else
		{
			return Compiler->Error(TEXT("Invalid default texture collection. Please assign a valid texture collection containing at least one texture."));
		}
	}
	
	int32 CompileUnpackChannelTextureSlot(class FMaterialCompiler* Compiler, int32 InChannelIndex_IDX)
	{	
		// Adjust the CustomPrimitiveData type based on the packing table num words: FChannelPacking::TableNumWords
		// default single packing for now 
		// we may have to adjust this per platform, to be determined
		EMaterialValueType ChannelTableCustomPrimitiveDataType = MCT_Float4;
	
		// Fetch the full table packed as float[N] 
		int32 ChannelTable_IDX = Compiler->CustomPrimitiveData(PrimitiveDataIndex, ChannelTableCustomPrimitiveDataType);

		// Which 32bits word in the table is ChannelIndex / WordSlotCount
		int32 ChannelTableWordIndex_IDX = Compiler->Floor(Compiler->Mul(InChannelIndex_IDX, Compiler->Constant(1.0f / FChannelPacking::WordNumSlots)));

		// Pick the 32bits word in the table
		int32 ChannelTableWord_IDX = Compiler->VectorComponent(ChannelTable_IDX, ChannelTableWordIndex_IDX);
		
		// Within that word, which slot is the reminder
		int32 ChannelTableWordSlot_IDX = Compiler->Sub(InChannelIndex_IDX, Compiler->Mul(ChannelTableWordIndex_IDX, Compiler->Constant(FChannelPacking::WordNumSlots)));

		// Unpack the channel texture slot value from the word
		int32 ChannelTextureSlot_IDX = Compiler->BitfieldExtract(ChannelTableWord_IDX,
																 Compiler->Mul(ChannelTableWordSlot_IDX, Compiler->Constant(FChannelPacking::SlotNumBits)),
																 Compiler->Constant(FChannelPacking::SlotNumBits));

		return ChannelTextureSlot_IDX;
	}

	int32 CompileFetchChannel(class FMaterialCompiler* Compiler, int32 InTextureCollection_IDX, int32 InChannelIndex_IDX)
	{
		if (InChannelIndex_IDX >= 0)
		{
			// From channel Index required, lookup in the ChannelTable the concrete slice index where to look for it
			int32 ChannelTextureSlot_IDX = CompileUnpackChannelTextureSlot(Compiler, InChannelIndex_IDX);

			// Fetch texel at the correct slice and 2d uv
			int32 TextureFromCollectionCodeIndex = CompilePickChannelTexture(Compiler, InTextureCollection_IDX);
			int32 UV_IDX = CompileChannelTexcoordUV(Compiler);
			int32 UVSlice_IDX = Compiler->AppendVector(UV_IDX, ChannelTextureSlot_IDX);
			int32 UV_ConstSlice_IDX = Compiler->AppendVector(UV_IDX, Compiler->Constant(0)); // pass a pure uv and constant slice for derivative evaluation to avoid nanite uv seams issues
			int32 FetchedValueChannel_IDX = Compiler->TextureSample(TextureFromCollectionCodeIndex, UVSlice_IDX, SAMPLERTYPE_Masks, Compiler->DDX(UV_ConstSlice_IDX), Compiler->DDY(UV_ConstSlice_IDX), TMVM_Derivative, SSM_FromTextureAsset);

			// If the channel texture slot returned is -1, it means the channel is empty in the section, exit returning 0
			// else return the fetched channel value
			return  Compiler->If(
						ChannelTextureSlot_IDX, // A is uint ChannelTextureSlot
						Compiler->Constant(FChannelPacking::SlotInvalid), // B is comparison invalid channel slot 
						Compiler->Constant(0.0f), // A > B => return 0
						Compiler->Constant(0.0f), // A == B => return 0 
						FetchedValueChannel_IDX, // A < B => return fetched value!
						Compiler->Constant(0.00001f));
		}
		else
		{
			return Compiler->Constant(0.0f);
		}
	}

	// FExtern wrapping the dynamic channel slot unpack and asuint() cast that MIR cannot express on its own.
	struct FMeshPartitionChannelTableWordExtern
	{
		MIR::FExternInfo GetInfo() const
		{
			return
			{
				.Name  = TEXTVIEW("MeshPartitionChannelTableWord"),
				.Type  = MIR::FType::MakeIntScalar(),
				.Flags = MIR::EExternFlags::Inline | MIR::EExternFlags::ZeroDifferentials,
			};
		}

		void ToHLSL(MIR::FExternPrinterHLSL& Printer) const
		{
			Printer << TEXT("((int)asuint((") << Printer.Arg(0) << TEXT(")[") << Printer.Arg(1) << TEXT("]))");
		}

		void EmitDebugInfo(FString& Out) const
		{
			Out.Append(TEXTVIEW("MeshPartitionChannelTableWord"));
		}
	};

	// MIR equivalent of CompileFetchChannel. Returns a float scalar with the channel value, or 0 when the
	// section's packing table reports the slot as invalid (channel not stored in this section).
	MIR::FValueRef BuildFetchChannel(MIR::FEmitter& Em, MIR::FValueRef TextureValue, MIR::FValueRef ChannelIndex)
	{
		using namespace MIR;

		// The packing table is 4 32-bit words living in a single float4 of CustomPrimitiveData.
		static_assert(FChannelPacking::TableNumWords == 4, "Channel packing table is expected to be a single float4");

		// Unpack the slot index out of the packed channel table.
		FValueRef const WordNumSlotsConst = Em.ConstantInt(FChannelPacking::WordNumSlots);
		FValueRef const SlotNumBitsConst  = Em.ConstantInt(FChannelPacking::SlotNumBits);
		FValueRef const SlotMaskConst     = Em.ConstantInt((1 << FChannelPacking::SlotNumBits) - 1);

		FValueRef const WordIndex  = Em.Divide(ChannelIndex, WordNumSlotsConst);
		FValueRef const SlotInWord = Em.Modulo(ChannelIndex, WordNumSlotsConst);
		FValueRef const ShiftBits  = Em.Multiply(SlotInWord, SlotNumBitsConst);

		FValueRef const ChannelTable = MaterialToMIR::EmitCustomPrimitiveDataFloat4(Em, PrimitiveDataIndex);
		FValueRef const PackedWord   = Em.Extern<FMeshPartitionChannelTableWordExtern>({}, ChannelTable, WordIndex);
		FValueRef const SlotIndex    = Em.BitwiseAnd(Em.BitShiftRight(PackedWord, ShiftBits), SlotMaskConst);

		// Compose the float3 UV+slice for the array sample, and a sibling float3 with a constant zero slice that
		// drives derivatives, to avoid nanite uv-seam derivative artifacts.
		FValueRef UV = MaterialToMIR::EmitTexCoord(Em, 0);
		FValueRef UVSlice = Em.Vector(UV, Em.CastToFloatKind(SlotIndex));
		FValueRef UVConstSlice = Em.Vector(UV, Em.ConstantFloat(0.0f));
		FValueRef Ddx = Em.PartialDerivative(UVConstSlice, EDerivativeAxis::X);
		FValueRef Ddy = Em.PartialDerivative(UVConstSlice, EDerivativeAxis::Y);

		FTextureSampleAttributes Attrs{};
		Attrs.SamplerSourceMode = SSM_FromTextureAsset;
		Attrs.SamplerType = SAMPLERTYPE_Masks;

		FValueRef Sample = Em.TextureSampleGrad(TextureValue, UVSlice, Ddx, Ddy, /*bAddViewMaterialMipBias=*/ false, Attrs);
		FValueRef SampleR = Em.Subscript(Sample, 0);

		// Slots in [0, SlotInvalid) reference a real slice; SlotInvalid (or anything above) means the channel is empty.
		FValueRef SlotIsValid = Em.LessThan(SlotIndex, Em.ConstantInt(FChannelPacking::SlotInvalid));
		return Em.Branch(SlotIsValid, SampleR, Em.ConstantFloat(0.0f));
	}

#endif
}


// **************************************************
// UMaterialExpressionMeshPartitionTexcoord
// **************************************************

UMaterialExpressionMeshPartitionTexcoord::UMaterialExpressionMeshPartitionTexcoord(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
#if WITH_EDITORONLY_DATA
	bShowOutputNameOnPin = true;

	Outputs.Reset();
	Outputs.Add(FExpressionOutput(TEXT("uv")));
	Outputs.Add(FExpressionOutput(TEXT("uv [unit]")));
#endif
}

#if WITH_EDITOR
int32 UMaterialExpressionMeshPartitionTexcoord::Compile(class FMaterialCompiler* Compiler, int32 OutputIndex)
{
	// the channel texcoord uv
	int32 UV_IDX = MaterialExpression::CompileChannelTexcoordUV(Compiler);
	if (OutputIndex == 0)
	{
		return UV_IDX;
	}
	else
	{
		int32 UnitPerUV = Compiler->CustomPrimitiveData(4, EMaterialValueType::MCT_Float2);
		return Compiler->Mul(UV_IDX, UnitPerUV);
	}
}

void UMaterialExpressionMeshPartitionTexcoord::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef UV = MaterialToMIR::EmitTexCoord(Em, 0);
	Em.Output(0, UV);

	// Second output is UV scaled by the per section units per UV float2 stored right after the packing table.
	const int32 UnitPerUVIndex = PrimitiveDataIndex + FChannelPacking::TableNumWords;
	MIR::FValueRef UnitPerUV = Em.Vector2(
		MaterialToMIR::EmitCustomPrimitiveDataFloat1(Em, UnitPerUVIndex + 0),
		MaterialToMIR::EmitCustomPrimitiveDataFloat1(Em, UnitPerUVIndex + 1));
	Em.Output(1, Em.Multiply(UV, UnitPerUV));
}

void UMaterialExpressionMeshPartitionTexcoord::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MeshPartitionTexCoord"));
}
#endif

// **************************************************
// UMaterialExpressionMeshPartitionChannelSample
// **************************************************

UMaterialExpressionMeshPartitionChannelSample::UMaterialExpressionMeshPartitionChannelSample(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

#if WITH_EDITOR
int32 UMaterialExpressionMeshPartitionChannelSample::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	// Make sure the texture is connected
	if (!ChannelTextureInput.IsConnected())
	{
		return Compiler->Errorf(TEXT("Texture input not connected."));
	}

	// Compile the texture object from the input
	int32 TextureCollection_IDX = ChannelTextureInput.Compile(Compiler);

	int32 ChannelIndex = FindChannelIndex(Channel);
	if (ChannelIndex == INDEX_NONE)
	{
		return Compiler->Errorf(TEXT("Invalid channel, not found in the definition."));
	}
	
	return MaterialExpression::CompileFetchChannel(Compiler, TextureCollection_IDX, Compiler->Constant(ChannelIndex));
}

void UMaterialExpressionMeshPartitionChannelSample::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef const TextureValue = Em.CheckIsTexture(Em.Input(&ChannelTextureInput));

	const int32 ChannelIdx = FindChannelIndex(Channel);
	if (ChannelIdx == INDEX_NONE)
	{
		Em.Error(TEXT("Invalid channel, not found in the definition."));
		return;
	}

	Em.Output(0, MaterialExpression::BuildFetchChannel(Em, TextureValue, Em.ConstantInt(ChannelIdx)));
}

EMaterialValueType UMaterialExpressionMeshPartitionChannelSample::GetInputValueType(int32 InputIndex)
{
	return MCT_Unknown;
}

EMaterialValueType UMaterialExpressionMeshPartitionChannelSample::GetOutputValueType(int32 OutputIndex)
{
	return MCT_Float1;
}

void UMaterialExpressionMeshPartitionChannelSample::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Emplace(TEXT("MeshPartitionChannelSample"));
}
#endif

TArray<FName> UMaterialExpressionMeshPartitionChannelSample::GetDefinitionChannels() const
{
	const UMeshPartitionDefinition* Definition = MeshPartitionDefinition.Get();
	if (Definition)
	{
		return Definition->GetChannelMap().GetChannels();
	}

	return TArray<FName>();
}

int32 UMaterialExpressionMeshPartitionChannelSample::FindChannelIndex(FName InChannel) const
{
	const UMeshPartitionDefinition* Definition = MeshPartitionDefinition.Get();
	if (Definition)
	{
		return Definition->GetChannelMap().FindChannel(InChannel);
	}
	return INDEX_NONE;
}

// **************************************************
// UMaterialExpressionMeshPartitionChannelSampleIndex
// **************************************************

UMaterialExpressionMeshPartitionChannelSampleIndex::UMaterialExpressionMeshPartitionChannelSampleIndex(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}


#if WITH_EDITOR
int32 UMaterialExpressionMeshPartitionChannelSampleIndex::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	// Make sure the texture is connected
	if (!ChannelTextureInput.IsConnected())
	{
		return Compiler->Errorf(TEXT("Texture input not connected."));
	}

	// Compile the texture object from the input
	int32 TextureCollection_IDX = ChannelTextureInput.Compile(Compiler);

	int32 Arg1 = ChannelIndex.GetTracedInput().Expression ? ChannelIndex.Compile(Compiler) : Compiler->Constant(ConstChannelIndex);

	int32 FetchedValueIndex = MaterialExpression::CompileFetchChannel(Compiler, TextureCollection_IDX, Arg1);

	return FetchedValueIndex;
}

void UMaterialExpressionMeshPartitionChannelSampleIndex::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef const TextureValue = Em.CheckIsTexture(Em.Input(&ChannelTextureInput));
	MIR::FValueRef const ChannelIndexValue = Em.CastToInt(Em.InputDefaultInt(&ChannelIndex, ConstChannelIndex), 1);

	Em.Output(0, MaterialExpression::BuildFetchChannel(Em, TextureValue, ChannelIndexValue));
}

EMaterialValueType UMaterialExpressionMeshPartitionChannelSampleIndex::GetInputValueType(int32 InputIndex)
{
	return InputIndex == 1 ? MCT_UInt1 : MCT_Unknown;
}

EMaterialValueType UMaterialExpressionMeshPartitionChannelSampleIndex::GetOutputValueType(int32 OutputIndex)
{
	return MCT_Float1;
}

void UMaterialExpressionMeshPartitionChannelSampleIndex::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Emplace(TEXT("MeshPartitionChannelSampleIndex"));
}
#endif

// **************************************************
// UMaterialExpressionMeshPartitionInspector
// **************************************************

UMaterialExpressionMeshPartitionInspector::UMaterialExpressionMeshPartitionInspector(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

#if WITH_EDITOR

int32 UMaterialExpressionMeshPartitionInspector::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	// Make sure the texture is connected
	if (!ChannelTextureInput.IsConnected())
	{
		return Compiler->Errorf(TEXT("Texture input not connected."));
	}

	// Compile the texture object from the input
	int32 TextureCollection_IDX = ChannelTextureInput.Compile(Compiler);
	  
	const int32 NumChannels = MeshPartition::FChannelPacking::MaxNumberPackedChannels;

	int32 Value_Idx = Compiler->Constant3(0, 0, 0);
	for (int32 ChannelIndex = 0; ChannelIndex < NumChannels; ++ChannelIndex)
	{
		int32 FetchedValue_Idx = MaterialExpression::CompileFetchChannel(Compiler, TextureCollection_IDX, Compiler->Constant(ChannelIndex));

		// Use deterministic per-channel color.
		const FLinearColor Color = FLinearColor::MakeFromHSV8((uint8)((ChannelIndex * 256) / NumChannels), 255, 255);
		Value_Idx = Compiler->Lerp(Value_Idx, Compiler->Constant3(Color.R, Color.G, Color.B), FetchedValue_Idx);
	}

	return Value_Idx;
}

void UMaterialExpressionMeshPartitionInspector::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef const TextureValue = Em.CheckIsTexture(Em.Input(&ChannelTextureInput));

	const int32 NumChannels = FChannelPacking::MaxNumberPackedChannels;

	MIR::FValueRef Value = Em.ConstantFloat3({ 0.0f, 0.0f, 0.0f });
	for (int32 ChannelIdx = 0; ChannelIdx < NumChannels; ++ChannelIdx)
	{
		// Use deterministic per-channel color.
		const FLinearColor Color = FLinearColor::MakeFromHSV8((uint8)((ChannelIdx * 256) / NumChannels), 255, 255);
		MIR::FValueRef const ChannelColor = Em.ConstantFloat3({ Color.R, Color.G, Color.B });

		MIR::FValueRef const FetchedValue = MaterialExpression::BuildFetchChannel(Em, TextureValue, Em.ConstantInt(ChannelIdx));
		Value = Em.Lerp(Value, ChannelColor, FetchedValue);
	}

	Em.Output(0, Value);
}

EMaterialValueType UMaterialExpressionMeshPartitionInspector::GetInputValueType(int32 InputIndex)
{
	//return InputIndex == 1 ? MCT_UInt1 : MCT_Unknown;
	return MCT_Unknown;
}

EMaterialValueType UMaterialExpressionMeshPartitionInspector::GetOutputValueType(int32 OutputIndex)
{
	return MCT_Float3;
}

void UMaterialExpressionMeshPartitionInspector::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Emplace(TEXT("MeshPartition Channels Inspector"));
}


#endif

} // namespace UE::MeshPartition