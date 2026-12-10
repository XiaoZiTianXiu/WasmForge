// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CodeOptimiserPrivate.h"

namespace UE::Mutable::Private
{
	bool DeduplicateFMaterial(TMap<PASSTHROUGH_ID, Ptr<ASTOpConstantResource>>& Ops, const Ptr<ASTOpConstantResource>& OpResource)
	{
		TManagedPtr<const FMaterial> CurrentValue = StaticCastManagedPtr<const FMaterial>(OpResource->GetValue());

		// Materials without a passthrough id are unrelated to each other; merging them would mix their parameters.
		if (CurrentValue->PassthroughId == PASSTHROUGH_ID_INVALID)
		{
			return false;
		}

		if (Ptr<ASTOpConstantResource>* CachedOpResource = Ops.Find(CurrentValue->PassthroughId))
		{
			TManagedPtr<const FMaterial> CachedOpResourceValue = StaticCastManagedPtr<const FMaterial>(CachedOpResource->get()->GetValue());
			TManagedPtr<FMaterial> ClonedCachedOpResourceValue = CachedOpResourceValue->Clone();
			
			// Append onto the already processed ASTOp the parameters found in the ASTOp being processed
			ClonedCachedOpResourceValue->ImageParameters.Append(CurrentValue->ImageParameters);
			ClonedCachedOpResourceValue->ColorParameters.Append(CurrentValue->ColorParameters);
			ClonedCachedOpResourceValue->ScalarParameters.Append(CurrentValue->ScalarParameters);
			
			CachedOpResource->get()->SetValue(ClonedCachedOpResourceValue);

			// Add the Child ASTOps of the OpResource being processed as children of already processed ASTOp.
			for (TTuple<FParameterKey, ASTChild>& NewImageOperation : OpResource->ImageOperations)
			{
				// The children will have as parent the cached ASTOp resource as now they will hang from it
				(*CachedOpResource)->ImageOperations.Add(NewImageOperation.Key, ASTChild(*CachedOpResource, NewImageOperation.Value.Child));
			}
			
			ASTOp::Replace(OpResource, *CachedOpResource);
			return true;
		}
		else
		{
			Ops.Add(CurrentValue->PassthroughId, OpResource);
			return false;
		}
	}	
}

