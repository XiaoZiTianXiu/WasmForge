// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RivermaxMediaDetailsCustomization.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "RivermaxMediaOutput.h"
#include "Widgets/Input/SButton.h"


TSharedRef<IDetailCustomization> FRivermaxMediaDetailsCustomization::MakeInstance()
{
	return MakeShared<FRivermaxMediaDetailsCustomization>();
}

void FRivermaxMediaDetailsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> CustomizedObjects;
	DetailBuilder.GetObjectsBeingCustomized(CustomizedObjects);

	for (int32 ObjectIndex = 0; ObjectIndex < CustomizedObjects.Num(); ++ObjectIndex)
	{
		// For now, take care of Rivermax source to customize their interface field
		const TWeakObjectPtr<UObject> Obj = CustomizedObjects[ObjectIndex];

		if (URivermaxMediaOutput* Output = Cast<URivermaxMediaOutput>(Obj.Get()))
		{
			IDetailCategoryBuilder& Category = DetailBuilder.EditCategory("Advanced", FText::FromString("Advanced"), ECategoryPriority::Important);
			Category.AddCustomRow(FText::FromString("Export SDP"))
				.ValueContent()
				[
					SNew(SButton)
						.Text(FText::FromString("Export SDP"))
						.OnClicked(FOnClicked::CreateRaw(this, &FRivermaxMediaDetailsCustomization::OnExportSDP, TWeakObjectPtr<URivermaxMediaOutput>(Output)))
				];
		}
	}
}

FReply FRivermaxMediaDetailsCustomization::OnExportSDP(TWeakObjectPtr<URivermaxMediaOutput> WeakOutput)
{
	URivermaxMediaOutput* Output = WeakOutput.Get();
	if (!Output)
	{
		return FReply::Handled();
	}

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (DesktopPlatform)
	{
		TArray<FString> OutFilenames;
		const void* ParentWindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);

		bool bSuccess = DesktopPlatform->SaveFileDialog(
			ParentWindowHandle,
			TEXT("Export SDP File"),
			FPaths::ProjectDir(),
			TEXT("Rivermax Media Output.sdp"),
			TEXT("SDP Files (*.sdp)|*.sdp"),
			EFileDialogFlags::None,
			OutFilenames
		);

		if (bSuccess && OutFilenames.Num() > 0)
		{
			Output->ExportSDP(OutFilenames[0]);
		}
	}
	return FReply::Handled();
}
