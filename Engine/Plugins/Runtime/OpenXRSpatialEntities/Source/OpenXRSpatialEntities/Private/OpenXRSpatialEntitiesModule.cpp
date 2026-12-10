// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IOpenXRSpatialEntitiesModule.h"
#include "OpenXRSpatialEntities.h"
#include "OpenXRSpatialEntitiesTypes.h"

/** Owns the FOpenXRSpatialEntities instance; extension self-registers in its ctor. */
class FOpenXRSpatialEntitiesModule final : public IOpenXRSpatialEntitiesModule
{
public:
	virtual void StartupModule() override
	{
		Extension = MakeShared<FOpenXRSpatialEntities, ESPMode::ThreadSafe>();
	}

	virtual void ShutdownModule() override
	{
		Extension.Reset();
	}

	virtual bool IsSpatialEntitiesSupported() const override
	{
		return Extension.IsValid() && Extension->IsSupported();
	}

	virtual bool IsContextReady() const override
	{
		return Extension.IsValid() && Extension->IsContextReady();
	}

	virtual UOpenXRSpatialAnchor* CreateAnchor(UObject* Outer, const FTransform& InWorldTransform) override
	{
		return Extension.IsValid() ? Extension->CreateAnchor(Outer, InWorldTransform) : nullptr;
	}

	virtual void DestroyAnchor(UOpenXRSpatialAnchor* Anchor) override
	{
		if (Extension.IsValid())
		{
			Extension->DestroyAnchor(Anchor);
		}
	}

	virtual bool IsPersistenceContextReady() const override
	{
		return Extension.IsValid() && Extension->IsPersistenceContextReady();
	}

	virtual void PersistAnchor(UOpenXRSpatialAnchor* Anchor, FPersistAnchorCallback OnComplete) override
	{
		// Resolve callbacks with Failed when the module is gone so callers do not hang.
		if (!Extension.IsValid())
		{
			OnComplete(EOpenXRSpatialPersistResult::Failed, FOpenXRSpatialUuid{});
			return;
		}
		Extension->PersistAnchor(Anchor, MoveTemp(OnComplete));
	}

	virtual void UnpersistAnchor(const FOpenXRSpatialUuid& Uuid, FUnpersistAnchorCallback OnComplete) override
	{
		if (!Extension.IsValid())
		{
			OnComplete(EOpenXRSpatialPersistResult::Failed);
			return;
		}
		Extension->UnpersistAnchor(Uuid, MoveTemp(OnComplete));
	}

	virtual void LoadPersistedAnchor(UObject* Outer, const FOpenXRSpatialUuid& Uuid, FLoadAnchorCallback OnComplete) override
	{
		if (!Extension.IsValid())
		{
			OnComplete(EOpenXRSpatialPersistResult::Failed, nullptr);
			return;
		}
		Extension->LoadPersistedAnchor(Outer, Uuid, MoveTemp(OnComplete));
	}

	virtual void EnumeratePersistedAnchors(FEnumerateAnchorsCallback OnComplete) override
	{
		if (!Extension.IsValid())
		{
			OnComplete(EOpenXRSpatialPersistResult::Failed, TArray<FOpenXRSpatialUuid>{});
			return;
		}
		Extension->EnumeratePersistedAnchors(MoveTemp(OnComplete));
	}

	virtual void NotifyPermissionsGranted() override
	{
		if (Extension.IsValid())
		{
			Extension->NotifyPermissionsGranted();
		}
	}

private:
	TSharedPtr<FOpenXRSpatialEntities, ESPMode::ThreadSafe> Extension;
};

IMPLEMENT_MODULE(FOpenXRSpatialEntitiesModule, OpenXRSpatialEntities);
