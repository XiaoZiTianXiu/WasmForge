// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "DataInterface/NiagaraDataInterfaceRibbon.h"

#include "NiagaraSystemInstance.h"
#include "NiagaraTypeRegistry.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraDataInterfaceRibbon)

#define LOCTEXT_NAMESPACE "NiagaraDataInterfaceRibbon"

const FName UNiagaraDataInterfaceRibbon::SetRibbonShapeName("SetRibbonShape");
const FName UNiagaraDataInterfaceRibbon::SetRibbonShapeFullName("SetRibbonShapeFull");

namespace NDIRibbonLocal
{
	// Can't specialize FNDIInputParam<> for this as some compilers will complain
	struct FNDIInputParam_FNiagaraRibbonShapePoint
	{
		VectorVM::FExternalFuncInputHandler<float> PositionX;
		VectorVM::FExternalFuncInputHandler<float> PositionY;
		VectorVM::FExternalFuncInputHandler<float> NormalX;
		VectorVM::FExternalFuncInputHandler<float> NormalY;
		VectorVM::FExternalFuncInputHandler<float> TextureV;

		void Init(FVectorVMExternalFunctionContext& Context)
		{
			PositionX.Init(Context);
			PositionY.Init(Context);
			NormalX.Init(Context);
			NormalY.Init(Context);
			TextureV.Init(Context);
		}

		FNiagaraRibbonShapePoint GetAndAdvance()
		{
			FNiagaraRibbonShapePoint Value;
			Value.Position.X = PositionX.GetAndAdvance();
			Value.Position.Y = PositionY.GetAndAdvance();
			Value.Normal.X = NormalX.GetAndAdvance();
			Value.Normal.Y = NormalY.GetAndAdvance();
			Value.TextureV = TextureV.GetAndAdvance();
			return Value;
		}
	};

	struct FInstanceData
	{
		mutable UE::FMutex	RWLock;
		FNiagaraRibbonShape	Shape;
		uint32				Version = 0;
	};

	static void ComputeAutoNormalsAndV(FNiagaraRibbonShape& Shape)
	{
		if (!Shape.IsValid())
		{
			return;
		}

		const int32 NumPoints = Shape.Points.Num();
		const int32 NumEdges = Shape.bClosedShape ? NumPoints : (NumPoints - 1);

		float TotalLength = 0.0f;
		for (int32 i=0; i < NumEdges; ++i)
		{
			const int32 A = i;
			const int32 B = (i + 1) % NumPoints;
			const float Length = (Shape.Points[B].Position - Shape.Points[A].Position).Size();
			Shape.Points[i].TextureV = TotalLength;
			TotalLength += Length;
		}

		for (int32 i=0; i < NumPoints; ++i)
		{
			FVector2f Normal(0.0f, 0.0f);
			if (Shape.bClosedShape || i > 0)
			{
				const int32 Prev = (i - 1 + NumPoints) % NumPoints;
				const FVector2f EdgeIn = Shape.Points[i].Position - Shape.Points[Prev].Position;
				Normal += FVector2f(-EdgeIn.Y, EdgeIn.X);
			}
			if (Shape.bClosedShape || i < NumPoints - 1)
			{
				const int32 Next = (i + 1) % NumPoints;
				const FVector2f EdgeOut = Shape.Points[Next].Position - Shape.Points[i].Position;
				Normal += FVector2f(-EdgeOut.Y, EdgeOut.X);
			}
			const float Length = Normal.Size();
			Shape.Points[i].Normal = (Length > KINDA_SMALL_NUMBER) ? (Normal / Length) : FVector2f(0.0f, 1.0f);
			Shape.Points[i].TextureV = (TotalLength > KINDA_SMALL_NUMBER) ? (Shape.Points[i].TextureV / TotalLength) : 0.0f;
		}
	}

	void VMSetRibbonShape(FVectorVMExternalFunctionContext& Context, int32 NumPoints)
	{
		using namespace NDIRibbonLocal;

		VectorVM::FUserPtrHandler<FInstanceData> InstanceData(Context);
		FNDIInputParam<bool> InExecute(Context);

		TArray<FNDIInputParam<FVector2f>, TInlineAllocator<32>> InPositions;
		InPositions.SetNum(NumPoints);
		for (FNDIInputParam<FVector2f>& InPosition : InPositions)
		{
			InPosition.Init(Context);
		}

		if (InExecute.GetAndAdvance() == false)
		{
			return;
		}

		UE::TScopeLock RWLock(InstanceData->RWLock);
		InstanceData->Shape.Points.SetNumUninitialized(NumPoints);

		for (int32 i=0; i < NumPoints; ++i)
		{
			InstanceData->Shape.Points[i].Position = InPositions[i].GetAndAdvance();
		}
		ComputeAutoNormalsAndV(InstanceData->Shape);

		++InstanceData->Version;
	}

	void VMSetRibbonShapeFull(FVectorVMExternalFunctionContext& Context, int32 NumPoints)
	{
		using namespace NDIRibbonLocal;

		VectorVM::FUserPtrHandler<FInstanceData> InstanceData(Context);
		FNDIInputParam<bool> InExecute(Context);

		TArray<FNDIInputParam_FNiagaraRibbonShapePoint, TInlineAllocator<32>> InPoints;
		InPoints.SetNum(NumPoints);
		for (FNDIInputParam_FNiagaraRibbonShapePoint& InPoint : InPoints)
		{
			InPoint.Init(Context);
		}

		if (InExecute.GetAndAdvance() == false)
		{
			return;
		}

		UE::TScopeLock RWLock(InstanceData->RWLock);
		InstanceData->Shape.Points.SetNumUninitialized(NumPoints);
		for (int32 i=0; i < NumPoints; ++i)
		{
			InstanceData->Shape.Points[i] = InPoints[i].GetAndAdvance();
		}

		++InstanceData->Version;
	}
}

UNiagaraDataInterfaceRibbon::UNiagaraDataInterfaceRibbon(FObjectInitializer const& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UNiagaraDataInterfaceRibbon::PostInitProperties()
{
	Super::PostInitProperties();

	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		ENiagaraTypeRegistryFlags Flags = ENiagaraTypeRegistryFlags::AllowAnyVariable | ENiagaraTypeRegistryFlags::AllowParameter;
		Flags &= ~ENiagaraTypeRegistryFlags::AllowSystemVariable;
		FNiagaraTypeRegistry::Register(FNiagaraTypeDefinition(GetClass()), Flags);

		const ENiagaraTypeRegistryFlags ShapePointFlags = ENiagaraTypeRegistryFlags::AllowAnyVariable | ENiagaraTypeRegistryFlags::AllowParameter;
		FNiagaraTypeRegistry::Register(FNiagaraRibbonShapePoint::StaticStruct(), ShapePointFlags);
	}
}

int32 UNiagaraDataInterfaceRibbon::PerInstanceDataSize() const
{
	return sizeof(NDIRibbonLocal::FInstanceData);
}

bool UNiagaraDataInterfaceRibbon::InitPerInstanceData(void* PerInstanceData, FNiagaraSystemInstance* SystemInstance)
{
	NDIRibbonLocal::FInstanceData* InstanceData = new (PerInstanceData) NDIRibbonLocal::FInstanceData;
	InstanceData->Shape.bClosedShape = bRibbonShapeClosed;
	InstanceData->Shape.bUseMaterialBackfaceCulling = bRibbonUseMaterialBackfaceCulling;
	InstanceData->Shape.bEnableAccurateGeometry = bRibbonEnableAccurateGeometry;

	return true;
}

void UNiagaraDataInterfaceRibbon::DestroyPerInstanceData(void* PerInstanceData, FNiagaraSystemInstance* SystemInstance)
{
	static_cast<NDIRibbonLocal::FInstanceData*>(PerInstanceData)->~FInstanceData();
}

#if WITH_EDITORONLY_DATA
void UNiagaraDataInterfaceRibbon::GetFunctionsInternal(TArray<FNiagaraFunctionSignature>& OutFunctions) const
{
	using namespace NDIRibbonLocal;

	FNiagaraFunctionSignature DefaultMutableSig;
	DefaultMutableSig.bMemberFunction = true;
	DefaultMutableSig.bRequiresExecPin = true;
	DefaultMutableSig.bWriteFunction = true;
	DefaultMutableSig.bSupportsGPU = false;
	DefaultMutableSig.ModuleUsageBitmask = ENiagaraScriptUsageMask::System | ENiagaraScriptUsageMask::Emitter;
	DefaultMutableSig.AddInput(FNiagaraVariable(FNiagaraTypeDefinition(GetClass()), TEXT("Ribbon")));

	{
		FNiagaraFunctionSignature& Sig = OutFunctions.Emplace_GetRef(DefaultMutableSig);
		Sig.Name = SetRibbonShapeName;
		Sig.Description = LOCTEXT("SetRibbonShapeDesc", "Set the ribbons shape using only XY position data, normals and texture V are derived from this data.");
		Sig.Inputs.Emplace_GetRef(FNiagaraTypeDefinition::GetBoolDef(), TEXT("Execute")).SetValue(true);
		Sig.RequiredInputs = IntCastChecked<int16>(Sig.Inputs.Num());
	}

	{
		FNiagaraFunctionSignature& Sig = OutFunctions.Emplace_GetRef(DefaultMutableSig);
		Sig.Name = SetRibbonShapeFullName;
		Sig.Description = LOCTEXT("SetRibbonShapeFullDesc", "Set the ribbons shape using Position, Normal, Texture V.");
		Sig.Inputs.Emplace_GetRef(FNiagaraTypeDefinition::GetBoolDef(), TEXT("Execute")).SetValue(true);
		Sig.RequiredInputs = IntCastChecked<int16>(Sig.Inputs.Num());
	}
}
#endif

void UNiagaraDataInterfaceRibbon::GetVMExternalFunction(const FVMExternalFunctionBindingInfo& BindingInfo, void* InstanceData, FVMExternalFunction& OutFunc)
{
	using namespace NDIRibbonLocal;
	if (BindingInfo.Name == SetRibbonShapeName)
	{
		const int32 NumPoints = BindingInfo.VariadicInputs.Num();
		if (BindingInfo.VariadicInputs.ContainsByPredicate([](const FNiagaraVariableBase& Variable) { return Variable.GetType() != FNiagaraTypeDefinition::GetVec2Def(); }))
		{
			UE_LOGF(LogNiagara, Warning, "NiagaraDataInterfaceRibbon - Invalid variable in variadic data for SetRibbonShape");
		}
		else
		{
			OutFunc = FVMExternalFunction::CreateStatic(&VMSetRibbonShape, NumPoints);
		}
	}
	else if (BindingInfo.Name == SetRibbonShapeFullName)
	{
		const int32 NumPoints = BindingInfo.VariadicInputs.Num();
		if (BindingInfo.VariadicInputs.ContainsByPredicate([](const FNiagaraVariableBase& Variable) { return Variable.GetType() != FNiagaraTypeDefinition(FNiagaraRibbonShapePoint::StaticStruct()); }))
		{
			UE_LOGF(LogNiagara, Warning, "NiagaraDataInterfaceRibbon - Invalid variable in variadic data for SetRibbonShapeFull");
		}
		else
		{
			OutFunc = FVMExternalFunction::CreateStatic(&VMSetRibbonShapeFull, NumPoints);
		}
	}
}

bool UNiagaraDataInterfaceRibbon::Equals(const UNiagaraDataInterface* UntypedOther) const
{
	const UNiagaraDataInterfaceRibbon* Other = CastChecked<UNiagaraDataInterfaceRibbon>(UntypedOther);

	return
		Super::Equals(Other) &&
		bRibbonShapeClosed == Other->bRibbonShapeClosed &&
		bRibbonUseMaterialBackfaceCulling == Other->bRibbonUseMaterialBackfaceCulling &&
		bRibbonEnableAccurateGeometry == Other->bRibbonEnableAccurateGeometry;
}

bool UNiagaraDataInterfaceRibbon::CopyToInternal(UNiagaraDataInterface* UntypedOther) const
{
	if (!Super::CopyToInternal(UntypedOther))
	{
		return false;
	}

	UNiagaraDataInterfaceRibbon* Other = CastChecked<UNiagaraDataInterfaceRibbon>(UntypedOther);
	Other->bRibbonShapeClosed					= bRibbonShapeClosed;
	Other->bRibbonUseMaterialBackfaceCulling	= bRibbonUseMaterialBackfaceCulling;
	Other->bRibbonEnableAccurateGeometry		= bRibbonEnableAccurateGeometry;

	return true;
}

TOptional<FNiagaraRibbonShape> UNiagaraDataInterfaceRibbon::GetRibbonShape(const FNiagaraSystemInstance* SystemInstance, uint32& InOutShapeVersion) const
{
	using namespace NDIRibbonLocal;

	const FInstanceData* InstanceData = SystemInstance ? SystemInstance->FindTypedDataInterfaceInstanceData<FInstanceData>(this) : nullptr;
	if (InstanceData == nullptr)
	{
		return {};
	}

	UE::TScopeLock Lock(InstanceData->RWLock);
	if (!InstanceData->Shape.IsValid() || InstanceData->Version == InOutShapeVersion)
	{
		return {};
	}

	InOutShapeVersion = InstanceData->Version;
	return InstanceData->Shape;
}

#undef LOCTEXT_NAMESPACE
