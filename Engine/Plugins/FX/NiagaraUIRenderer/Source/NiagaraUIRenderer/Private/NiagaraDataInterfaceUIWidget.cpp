// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraDataInterfaceUIWidget.h"

#include "NiagaraSystemInstance.h"
#include "NiagaraTypes.h"
#include "NiagaraUIComponent.h"
#include "NiagaraUITypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraDataInterfaceUIWidget)

#define LOCTEXT_NAMESPACE "NiagaraDataInterfaceUIWidget"

namespace NDIUIWidgetLocal
{
	static const FName IsValidName(TEXT("IsValid"));
	static const FName GetWidgetLocalSizeName(TEXT("GetWidgetLocalSize"));
	static const FName GetWidgetAbsoluteSizeName(TEXT("GetWidgetAbsoluteSize"));
	static const FName GetWidgetAbsolutePositionName(TEXT("GetWidgetAbsolutePosition"));
	static const FName GetDPIScaleName(TEXT("GetDPIScale"));
	static const FName PositionToScreenName(TEXT("PositionToScreen"));
	static const FName ScreenToPositionName(TEXT("ScreenToPosition"));
	static const FName SizeToScreenSizeName(TEXT("SizeToScreenSize"));

	struct FInstanceData_GameThread
	{
		FNiagaraUIWidgetRenderData WidgetRenderData;
	};

	struct FNDIProxy : public FNiagaraDataInterfaceProxy
	{
		virtual int32 PerInstanceDataPassedToRenderThreadSize() const override { return 0; }
	};

	// Similar to function inside FNiagaraUIRenderContext
	static FVector2f PositionToScreenLocal(const FNiagaraUIWidgetRenderData& WidgetRenderData, const FVector3f& Position, bool bIncludeOrigin)
	{
		FVector2f Result;
		Result.X = (WidgetRenderData.ScreenPlane == ENiagaraUIScreenPlane::YZ ? Position.Y : Position.X) *  WidgetRenderData.ScreenScale;
		Result.Y = (WidgetRenderData.ScreenPlane == ENiagaraUIScreenPlane::XY ? Position.Y : Position.Z) * -WidgetRenderData.ScreenScale;
		if (bIncludeOrigin)
		{
			Result += WidgetRenderData.ScreenOrigin;
		}
		return Result;
	}

	static FVector3f ScreenLocalToPosition(const FNiagaraUIWidgetRenderData& WidgetRenderData, const FVector2f& ScreenLocal)
	{
		const float SafeScale = (WidgetRenderData.ScreenScale != 0.0f) ? WidgetRenderData.ScreenScale : 1.0f;
		const float UnscaledX = (ScreenLocal.X - WidgetRenderData.ScreenOrigin.X) /  SafeScale;
		const float UnscaledY = (ScreenLocal.Y - WidgetRenderData.ScreenOrigin.Y) / -SafeScale;

		FVector3f Result = FVector3f::ZeroVector;
		switch (WidgetRenderData.ScreenPlane)
		{
			case ENiagaraUIScreenPlane::XY:
				Result.X = UnscaledX;
				Result.Y = UnscaledY;
				break;
			case ENiagaraUIScreenPlane::XZ:
				Result.X = UnscaledX;
				Result.Z = UnscaledY;
				break;
			case ENiagaraUIScreenPlane::YZ:
				Result.Y = UnscaledX;
				Result.Z = UnscaledY;
				break;
		}
		return Result;
	}

	static void VMIsValid(FVectorVMExternalFunctionContext& Context)
	{
		VectorVM::FUserPtrHandler<FInstanceData_GameThread> InstanceData(Context);
		FNDIOutputParam<bool> OutValid(Context);

		const bool bValid = InstanceData->WidgetRenderData.bValid;
		for (int32 i = 0; i < Context.GetNumInstances(); ++i)
		{
			OutValid.SetAndAdvance(bValid);
		}
	}

	static void VMGetWidgetLocalSize(FVectorVMExternalFunctionContext& Context)
	{
		VectorVM::FUserPtrHandler<FInstanceData_GameThread> InstanceData(Context);
		FNDIOutputParam<FVector2f> OutSize(Context);

		const FVector2f Size = InstanceData->WidgetRenderData.LocalSize;
		for (int32 i = 0; i < Context.GetNumInstances(); ++i)
		{
			OutSize.SetAndAdvance(Size);
		}
	}

	static void VMGetWidgetAbsoluteSize(FVectorVMExternalFunctionContext& Context)
	{
		VectorVM::FUserPtrHandler<FInstanceData_GameThread> InstanceData(Context);
		FNDIOutputParam<FVector2f> OutSize(Context);

		const FVector2f Size = InstanceData->WidgetRenderData.AbsoluteSize;
		for (int32 i = 0; i < Context.GetNumInstances(); ++i)
		{
			OutSize.SetAndAdvance(Size);
		}
	}

	static void VMGetWidgetAbsolutePosition(FVectorVMExternalFunctionContext& Context)
	{
		VectorVM::FUserPtrHandler<FInstanceData_GameThread> InstanceData(Context);
		FNDIOutputParam<FVector2f> OutPosition(Context);

		const FVector2f Position = InstanceData->WidgetRenderData.AbsolutePosition;
		for (int32 i = 0; i < Context.GetNumInstances(); ++i)
		{
			OutPosition.SetAndAdvance(Position);
		}
	}

	static void VMGetDPIScale(FVectorVMExternalFunctionContext& Context)
	{
		VectorVM::FUserPtrHandler<FInstanceData_GameThread> InstanceData(Context);
		FNDIOutputParam<float> OutScale(Context);

		const float Scale = InstanceData->WidgetRenderData.DPIScale;
		for (int32 i = 0; i < Context.GetNumInstances(); ++i)
		{
			OutScale.SetAndAdvance(Scale);
		}
	}

	static void VMPositionToScreen(FVectorVMExternalFunctionContext& Context)
	{
		VectorVM::FUserPtrHandler<FInstanceData_GameThread> InstanceData(Context);
		FNDIInputParam<FVector3f> InPosition(Context);
		FNDIInputParam<bool> InIncludeOrigin(Context);
		FNDIOutputParam<FVector2f> OutScreen(Context);

		const FNiagaraUIWidgetRenderData& WidgetRenderData = InstanceData->WidgetRenderData;
		for (int32 i = 0; i < Context.GetNumInstances(); ++i)
		{
			const FVector3f Position = InPosition.GetAndAdvance();
			const bool bIncludeOrigin = InIncludeOrigin.GetAndAdvance();
			const FVector2f ScreenLocal = PositionToScreenLocal(WidgetRenderData, Position, bIncludeOrigin);
			OutScreen.SetAndAdvance(ScreenLocal);
		}
	}

	static void VMScreenToPosition(FVectorVMExternalFunctionContext& Context)
	{
		VectorVM::FUserPtrHandler<FInstanceData_GameThread> InstanceData(Context);
		FNDIInputParam<FVector2f> InScreen(Context);
		FNDIOutputParam<FVector3f> OutPosition(Context);

		const FNiagaraUIWidgetRenderData& WidgetRenderData = InstanceData->WidgetRenderData;
		for (int32 i = 0; i < Context.GetNumInstances(); ++i)
		{
			const FVector2f ScreenLocal = InScreen.GetAndAdvance();
			const FVector3f Position = ScreenLocalToPosition(WidgetRenderData, ScreenLocal);
			OutPosition.SetAndAdvance(Position);
		}
	}

	static void VMSizeToScreenSize(FVectorVMExternalFunctionContext& Context)
	{
		VectorVM::FUserPtrHandler<FInstanceData_GameThread> InstanceData(Context);
		FNDIInputParam<float> InSize(Context);
		FNDIOutputParam<float> OutPixels(Context);

		const float Scale = InstanceData->WidgetRenderData.ScreenScale;
		for (int32 i = 0; i < Context.GetNumInstances(); ++i)
		{
			const float Size = InSize.GetAndAdvance();
			const float Pixels = Size * Scale;
			OutPixels.SetAndAdvance(Pixels);
		}
	}
}

UNiagaraDataInterfaceUIWidget::UNiagaraDataInterfaceUIWidget(FObjectInitializer const& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Proxy.Reset(new NDIUIWidgetLocal::FNDIProxy());
}

void UNiagaraDataInterfaceUIWidget::PostInitProperties()
{
	Super::PostInitProperties();

	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		ENiagaraTypeRegistryFlags Flags = ENiagaraTypeRegistryFlags::AllowAnyVariable | ENiagaraTypeRegistryFlags::AllowParameter;
		FNiagaraTypeRegistry::Register(FNiagaraTypeDefinition(GetClass()), Flags);
	}
}

bool UNiagaraDataInterfaceUIWidget::InitPerInstanceData(void* PerInstanceData, FNiagaraSystemInstance* SystemInstance)
{
	using namespace NDIUIWidgetLocal;
	new (PerInstanceData) FInstanceData_GameThread();
	return true;
}

void UNiagaraDataInterfaceUIWidget::DestroyPerInstanceData(void* PerInstanceData, FNiagaraSystemInstance* SystemInstance)
{
	using namespace NDIUIWidgetLocal;
	FInstanceData_GameThread* InstanceData = static_cast<FInstanceData_GameThread*>(PerInstanceData);
	InstanceData->~FInstanceData_GameThread();
}

int32 UNiagaraDataInterfaceUIWidget::PerInstanceDataSize() const
{
	return sizeof(NDIUIWidgetLocal::FInstanceData_GameThread);
}

bool UNiagaraDataInterfaceUIWidget::PerInstanceTick(void* PerInstanceData, FNiagaraSystemInstance* SystemInstance, float DeltaSeconds)
{
	using namespace NDIUIWidgetLocal;

	check(SystemInstance);
	FInstanceData_GameThread* InstanceData = static_cast<FInstanceData_GameThread*>(PerInstanceData);
	if (!InstanceData)
	{
		return true;
	}

	InstanceData->WidgetRenderData = FNiagaraUIWidgetRenderData{};
	if (UNiagaraUIComponent* UIComp = Cast<UNiagaraUIComponent>(SystemInstance->GetAttachComponent()))
	{
		InstanceData->WidgetRenderData = UIComp->GetWidgetRenderData();
	}
	return false;
}

#if WITH_EDITORONLY_DATA
void UNiagaraDataInterfaceUIWidget::GetFunctionsInternal(TArray<FNiagaraFunctionSignature>& OutFunctions) const
{
	using namespace NDIUIWidgetLocal;

	FNiagaraFunctionSignature DefaultSig;
	DefaultSig.Inputs.Emplace(FNiagaraTypeDefinition(GetClass()), TEXT("UIWidget"));
	DefaultSig.bMemberFunction = true;
	DefaultSig.bRequiresContext = false;
	DefaultSig.bSupportsGPU = false;

	{
		FNiagaraFunctionSignature& Sig = OutFunctions.Add_GetRef(DefaultSig);
		Sig.Name = IsValidName;
		Sig.Outputs.Emplace(FNiagaraTypeDefinition::GetBoolDef(), TEXT("Valid"));
		Sig.SetDescription(LOCTEXT("IsValid", "True once the hosting UI widget has ticked at least once and pushed a geometry snapshot."));
	}
	{
		FNiagaraFunctionSignature& Sig = OutFunctions.Add_GetRef(DefaultSig);
		Sig.Name = GetWidgetLocalSizeName;
		Sig.Outputs.Emplace(FNiagaraTypeDefinition::GetVec2Def(), TEXT("Size"));
		Sig.SetDescription(LOCTEXT("GetWidgetLocalSize", "Widget size in Slate-local pixels (pre-DPI)."));
	}
	{
		FNiagaraFunctionSignature& Sig = OutFunctions.Add_GetRef(DefaultSig);
		Sig.Name = GetWidgetAbsoluteSizeName;
		Sig.Outputs.Emplace(FNiagaraTypeDefinition::GetVec2Def(), TEXT("Size"));
		Sig.SetDescription(LOCTEXT("GetWidgetAbsoluteSize", "Widget size in absolute desktop pixels (post-DPI)."));
	}
	{
		FNiagaraFunctionSignature& Sig = OutFunctions.Add_GetRef(DefaultSig);
		Sig.Name = GetWidgetAbsolutePositionName;
		Sig.Outputs.Emplace(FNiagaraTypeDefinition::GetVec2Def(), TEXT("Position"));
		Sig.SetDescription(LOCTEXT("GetWidgetAbsolutePosition", "Top-left of the widget in absolute desktop pixels."));
	}
	{
		FNiagaraFunctionSignature& Sig = OutFunctions.Add_GetRef(DefaultSig);
		Sig.Name = GetDPIScaleName;
		Sig.Outputs.Emplace(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Scale"));
		Sig.SetDescription(LOCTEXT("GetDPIScale", "Layout (DPI) scale of the hosting geometry."));
	}
	{
		FNiagaraFunctionSignature& Sig = OutFunctions.Add_GetRef(DefaultSig);
		Sig.Name = PositionToScreenName;
		Sig.Inputs.Emplace(FNiagaraTypeDefinition::GetPositionDef(), TEXT("Position"));
		Sig.Inputs.Emplace_GetRef(FNiagaraTypeDefinition::GetBoolDef(), TEXT("IncludeOrigin")).SetValue(true);
		Sig.Outputs.Emplace(FNiagaraTypeDefinition::GetVec2Def(), TEXT("ScreenLocal"));
		Sig.SetDescription(LOCTEXT("PositionToScreen", "Project a world-space Niagara position to Slate-local pixels using the widget's plane, scale, and alignment. Disable IncludeOrigin to project a delta (e.g. velocity)."));
	}
	{
		FNiagaraFunctionSignature& Sig = OutFunctions.Add_GetRef(DefaultSig);
		Sig.Name = ScreenToPositionName;
		Sig.Inputs.Emplace(FNiagaraTypeDefinition::GetVec2Def(), TEXT("ScreenLocal"));
		Sig.Outputs.Emplace(FNiagaraTypeDefinition::GetPositionDef(), TEXT("Position"));
		Sig.SetDescription(LOCTEXT("ScreenToPosition", "Inverse of PositionToScreen. The axis not present in the widget's screen plane is returned as zero."));
	}
	{
		FNiagaraFunctionSignature& Sig = OutFunctions.Add_GetRef(DefaultSig);
		Sig.Name = SizeToScreenSizeName;
		Sig.Inputs.Emplace(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Size"));
		Sig.Outputs.Emplace(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Pixels"));
		Sig.SetDescription(LOCTEXT("SizeToScreenSize", "Convert a sim-space length (e.g. radius) into screen pixels using the widget's scale."));
	}
}
#endif

void UNiagaraDataInterfaceUIWidget::GetVMExternalFunction(const FVMExternalFunctionBindingInfo& BindingInfo, void* InstanceData, FVMExternalFunction& OutFunc)
{
	using namespace NDIUIWidgetLocal;

	if (BindingInfo.Name == IsValidName)
	{
		OutFunc = FVMExternalFunction::CreateStatic(&VMIsValid);
	}
	else if (BindingInfo.Name == GetWidgetLocalSizeName)
	{
		OutFunc = FVMExternalFunction::CreateStatic(&VMGetWidgetLocalSize);
	}
	else if (BindingInfo.Name == GetWidgetAbsoluteSizeName)
	{
		OutFunc = FVMExternalFunction::CreateStatic(&VMGetWidgetAbsoluteSize);
	}
	else if (BindingInfo.Name == GetWidgetAbsolutePositionName)
	{
		OutFunc = FVMExternalFunction::CreateStatic(&VMGetWidgetAbsolutePosition);
	}
	else if (BindingInfo.Name == GetDPIScaleName)
	{
		OutFunc = FVMExternalFunction::CreateStatic(&VMGetDPIScale);
	}
	else if (BindingInfo.Name == PositionToScreenName)
	{
		OutFunc = FVMExternalFunction::CreateStatic(&VMPositionToScreen);
	}
	else if (BindingInfo.Name == ScreenToPositionName)
	{
		OutFunc = FVMExternalFunction::CreateStatic(&VMScreenToPosition);
	}
	else if (BindingInfo.Name == SizeToScreenSizeName)
	{
		OutFunc = FVMExternalFunction::CreateStatic(&VMSizeToScreenSize);
	}
}

bool UNiagaraDataInterfaceUIWidget::Equals(const UNiagaraDataInterface* Other) const
{
	return Super::Equals(Other);
}

bool UNiagaraDataInterfaceUIWidget::CopyToInternal(UNiagaraDataInterface* Destination) const
{
	return Super::CopyToInternal(Destination);
}

#undef LOCTEXT_NAMESPACE
