// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveEditorIntegrationUtils.h"

#include "NiagaraDataInterfaceCurveBase.h"
#include "RichCurveEditorModel.h"
#include "Modification/Resolution/CurveMetaDataIdentifiers.h"

namespace UE::NiagaraEditorWidgets
{
TUniquePtr<FCurveModel> ResolveNiagaraCurveModel(const CurveEditor::FCurveModelLookUpArgs& InArgs)
{
	const CurveEditor::FCurveMetaDataIdentifiers* Metadata = InArgs.GetCurveMetaData();
	if (!Metadata)
	{
		return nullptr;
	}
	
	UNiagaraDataInterfaceCurveBase* CurveOwner = Cast<UNiagaraDataInterfaceCurveBase>(Metadata->Owner.Get());
	if (!CurveOwner)
	{
		return nullptr;
	}
	
	TArray<UNiagaraDataInterfaceCurveBase::FCurveData> CurveData;
	CurveOwner->GetCurveData(CurveData);
	if (CurveData.Num() == 1)
	{
		return MakeUnique<FRichCurveEditorModelRaw>(CurveData[0].Curve, CurveOwner);
	}

	const UNiagaraDataInterfaceCurveBase::FCurveData* Data = CurveData.FindByPredicate([Metadata](const UNiagaraDataInterfaceCurveBase::FCurveData& Data)
	{
		return Data.Name == Metadata->ChannelName;
	});
	return Data ? MakeUnique<FRichCurveEditorModelRaw>(Data->Curve, CurveOwner) : nullptr;
}
}
