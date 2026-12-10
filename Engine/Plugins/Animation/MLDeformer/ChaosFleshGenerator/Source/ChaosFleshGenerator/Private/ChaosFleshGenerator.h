// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/ObjectPtr.h"
#include "TickableEditorObject.h"
#include "Logging/LogMacros.h"

DECLARE_LOG_CATEGORY_EXTERN(LogChaosFleshGenerator, Log, All);

class UGeometryCache;
class UFleshGeneratorProperties;

namespace UE::Chaos::FleshGenerator
{
	struct FTaskResource;

	enum class EFleshGeneratorActions
	{
		NoAction,
		StartGenerate,
		TickGenerate
	};

	class FChaosFleshGenerator : public FTickableEditorObject
	{
	public:
		FChaosFleshGenerator();
		virtual ~FChaosFleshGenerator();

		//~ Begin FTickableEditorObject Interface
		virtual void Tick(float DeltaTime) override;
		virtual TStatId GetStatId() const override;
		virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Always; }
		//~ End FTickableEditorObject Interface

		UFleshGeneratorProperties& GetProperties() const;
		void RequestAction(EFleshGeneratorActions Action);
	private:

		void StartGenerate();
		void TickGenerate();
		void FreeTaskResource(bool bCancelled);
		UGeometryCache* GetCache() const;

		TObjectPtr<UFleshGeneratorProperties> Properties;
		EFleshGeneratorActions PendingAction = EFleshGeneratorActions::NoAction;
		TSharedPtr<FTaskResource> TaskResource;
	};
};