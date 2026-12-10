// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimationRuntime.h"
#include "AnimNextExecuteContext.h"
#include "ChooserPlayerTraitData.h"
#include "UAFAnimChooser.h"
#include "ChooserTypes.h"
#include "ProxyAsset.h"
#include "ProxyTable.h"
#include "EvaluationVM/EvaluationProgram.h"
#include "Graph/RigUnit_AnimNextBase.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "AnimNode/UAFChooserPlayerNodeBase.h"
#include "BindableValue/UAFBindableTypes.h"

#include "UAFProxyPlayerNode.generated.h"

namespace UE::UAF::Chooser
{

struct FUAFProxyPlayerNodeDesc;

class FUAFProxyPlayerNode : public FUAFChooserPlayerNodeBase
{
public:
	UAFCHOOSER_API FUAFProxyPlayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFProxyPlayerNodeDesc& InData);

	// helper function for creating an instance from a Proxy Node Desc.
	// if EvaluationFrequency is not set to OnLoop or OnUpdate, this function will evaluate the Proxy Asset immediately, and create an instance for the selected result
	UAFCHOOSER_API static FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, const FUAFProxyPlayerNodeDesc& Desc);

	UAFCHOOSER_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
	virtual FString GetDebugName() const override;
	virtual UStruct* GetDebugStruct() const override;
#endif

protected:
	virtual bool ChooseNewObject(FUAFAnimGraphUpdateContext& AnimContext, FChooserEvaluationContext& ChooserContext, UObject* &OutObject) override;
	

private:
	static FUAFAnimNodePtr EvaluateProxy(FUAFAnimGraphUpdateContext& Context, const FUAFProxyPlayerNodeDesc& Desc);

	const FUAFProxyPlayerNodeDesc& Desc;
};
	
// Proxy Player looks up a Proxy Asset in a Proxy Table, and evaluates the corresponding entry to select an Anim Node to play
// Bind the Proxy Table to a variable, and assign that variable at runtime to assign an animation set for a character, or easily stream and switch between animation sets.
// Since Proxy Table entries can contain Chooser evaluations, Proxy Player behaves similarly to Chooser Player.
// Proxy Lookup and Evaluation can be triggered OnCreate (currently labeled as OnBecomeRelevant/OnInitialUpdate), OnLoop (requires a looping child node), or OnUpdate.
// When set to OnCreate, the ProxyPlayerNode instance will not be created at all... the NodeDesc will immediately look up and evaluate the Proxy Asset and instantiate the selected entry.
// Proxy Table Entries can use regular Asset results for assets which have a registered node factory,
//   or can use AnimNode results for more control over settings, or to play nodes with no associated asset type.
USTRUCT(DisplayName="Proxy Player")
struct FUAFProxyPlayerNodeDesc : public FUAFChooserPlayerBaseDesc
#if CPP
, public IUAFAnimNodeDescHasAsset
#endif
{
	GENERATED_BODY()

	// Proxy Asset to play. Edited via the FUAFAnimNodeDescEx asset selector, which hides this property in-place
	// (see GetAssetPropertyName).
	UPROPERTY(EditAnywhere, Category = Properties)
	TObjectPtr<UProxyAsset> ProxyAsset;
	
	UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
	FBindableObject ProxyTable = FBindableObject(UProxyTable::StaticClass());

	virtual UObject* GetAsset() const override { return ProxyAsset; }
	virtual FName GetAssetPropertyName() const override { return GET_MEMBER_NAME_CHECKED(FUAFProxyPlayerNodeDesc, ProxyAsset); }

	UAFCHOOSER_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	UAFCHOOSER_API virtual void* GetInterface(FUAFAnimNodeDescInterfaceId InterfaceId, FUAFAnimNodeDescVisitorStack& VisitorStack) override;
};

}
