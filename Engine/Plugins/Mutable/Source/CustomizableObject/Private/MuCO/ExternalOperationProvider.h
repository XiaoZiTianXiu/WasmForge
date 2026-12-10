// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/ExternalOperationProvider.h"
#include "UObject/GCObject.h"

#include "MuR/Operations.h"

struct FInstancedStruct;
class UModelResources;


namespace UE::Mutable::Private
{
	class FExternalOperationProvider : public IExternalOperationProvider, public FGCObject
	{
	public:
		virtual void AddReferencedObjects(FReferenceCollector& Collector) override; 
		virtual FString GetReferencerName() const override
		{
			return TEXT("FExternalOperationProvider");
		}

		// IExternalOperationProvider interface
		virtual const FInstancedStruct& Get(FOperation::ADDRESS Address) const override;
		
		// Own interface
		FExternalOperationProvider(UModelResources& InModelResources);
	
	private:
		TMap<FOperation::ADDRESS, FInstancedStruct> ExternalOperations;
	};
}

