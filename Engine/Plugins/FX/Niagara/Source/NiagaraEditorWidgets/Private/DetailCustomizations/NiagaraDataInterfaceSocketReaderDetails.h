// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraDataInterfaceDetails.h"

class IDetailLayoutBuilder;
class FNiagaraDetailSourcedArrayBuilder;
class UNiagaraDataInterfaceSocketReader;

class FNiagaraDataInterfaceSocketReaderDetails : public IDetailCustomization//FNiagaraDataInterfaceDetailsBase
{
public:
	~FNiagaraDataInterfaceSocketReaderDetails();
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	static TSharedRef<IDetailCustomization> MakeInstance();

private:
	void OnDataChanged();

	TArray<TSharedPtr<FName>> GetSocketNames() const;

private:
	TWeakObjectPtr<UNiagaraDataInterfaceSocketReader>	WeakDataInterface;
	TSharedPtr<FNiagaraDetailSourcedArrayBuilder>		SocketArrayBuilder;
};
