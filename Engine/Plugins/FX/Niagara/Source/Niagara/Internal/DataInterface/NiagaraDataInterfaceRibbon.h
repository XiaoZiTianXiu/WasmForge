// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "NiagaraCommon.h"
#include "NiagaraShared.h"
#include "NiagaraDataInterface.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraDataInterfaceRibbon.generated.h"

class FNiagaraSystemInstance;

/**
 * Data Interface that exposes a ribbon renderer's runtime data to Niagara scripts.
 *
 * Bind this DI to a UNiagaraRibbonRendererProperties via its RibbonInterfaceBinding parameter; the renderer
 * then pulls data from the bound DI instead of using the asset's statically-configured values.
 *
 * Currently exposes Set functions that push a custom cross-section into the renderer.
 */
UCLASS(EditInlineNew, Category = "Ribbons", CollapseCategories, meta = (DisplayName = "Ribbon Interface"), MinimalAPI)
class UNiagaraDataInterfaceRibbon : public UNiagaraDataInterface
{
	GENERATED_UCLASS_BODY()

public:
	//UObject Interface
	NIAGARA_API virtual void PostInitProperties() override;
	//UObject Interface End

	//UNiagaraDataInterface Interface
	NIAGARA_API virtual void GetVMExternalFunction(const FVMExternalFunctionBindingInfo& BindingInfo, void* InstanceData, FVMExternalFunction& OutFunc) override;
	NIAGARA_API virtual bool Equals(const UNiagaraDataInterface* Other) const override;

	NIAGARA_API virtual int32 PerInstanceDataSize() const override;
	NIAGARA_API virtual bool InitPerInstanceData(void* PerInstanceData, FNiagaraSystemInstance* SystemInstance) override;
	NIAGARA_API virtual void DestroyPerInstanceData(void* PerInstanceData, FNiagaraSystemInstance* SystemInstance) override;

	virtual bool CanExecuteOnTarget(ENiagaraSimTarget Target) const override { return Target == ENiagaraSimTarget::CPUSim; }
	//UNiagaraDataInterface Interface End

	// Returns the ribbon shape if we have shape data and InOutShapeVersion does not match our internal version.
	// InOutShapeVersion will be updated as a result of this call.
	TOptional<FNiagaraRibbonShape> GetRibbonShape(const FNiagaraSystemInstance* SystemInstance, uint32& InOutShapeVersion) const;

protected:
#if WITH_EDITORONLY_DATA
	NIAGARA_API virtual void GetFunctionsInternal(TArray<FNiagaraFunctionSignature>& OutFunctions) const override;
#endif
	NIAGARA_API virtual bool CopyToInternal(UNiagaraDataInterface* Destination) const override;

public:
	NIAGARA_API static const FName SetRibbonShapeName;
	NIAGARA_API static const FName SetRibbonShapeFullName;

	UPROPERTY(EditAnywhere, Category="Ribbon")
	uint8 bRibbonShapeClosed : 1 = true;

	UPROPERTY(EditAnywhere, Category = "Ribbon")
	uint8 bRibbonUseMaterialBackfaceCulling : 1 = false;

	UPROPERTY(EditAnywhere, Category = "Ribbon")
	uint8 bRibbonEnableAccurateGeometry : 1 = false;
};
