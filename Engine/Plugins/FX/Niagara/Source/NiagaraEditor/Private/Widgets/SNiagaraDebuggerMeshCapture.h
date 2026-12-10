// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

#include "NiagaraDebugger.h"
#include "NiagaraRendererReadback.h"

//#include "TickableEditorObject.h"

#include "SNiagaraDebuggerMeshCapture.generated.h"

USTRUCT()
struct FNiagaraDebuggerMeshCaptureSettings
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, Category = "Settings")
	TObjectPtr<UStaticMesh> MeshOutput;

	UPROPERTY(EditAnywhere, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FNiagaraRendererReadbackParameters ExportParameters;
};

#if WITH_NIAGARA_DEBUGGER
class SNiagaraDebuggerMeshCapture : public SCompoundWidget
{
public:
	static const FName TabName;

	SLATE_BEGIN_ARGS(SNiagaraDebuggerMeshCapture) {}
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs);

private:
	TSharedRef<SWidget> MakeToolbar();

	TArray<UNiagaraComponent*> GetSelectComponents(bool bFindFirstOnly = false) const;
	
	bool IsOutputLocationValid() const;

	bool CanCaptureSelected() const;
	void OnCaptureSelected();

	bool CanCaptureAll() const;
	void OnCaptureAll();

private:
	FNiagaraDebuggerMeshCaptureSettings	CaptureSettings;
};
#endif //WITH_NIAGARA_DEBUGGER
