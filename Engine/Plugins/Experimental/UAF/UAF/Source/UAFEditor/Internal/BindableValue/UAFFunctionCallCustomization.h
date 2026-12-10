// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "Input/Reply.h"
#include "Templates/SharedPointer.h"

class IDetailChildrenBuilder;
class IPropertyHandle;
class IPropertyUtilities;
struct FUAFFunctionCall;

namespace UE::UAF::Editor
{

// Shows an FUAFFunctionCall as a function picker in its own row, with a row for each argument below it.
// Picking a function rebuilds the arguments, and an Update Arguments button appears when they no longer match the function's inputs.
class FUAFFunctionCallCustomization : public IPropertyTypeCustomization
{
public:
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils) override;

	// Adds a row for each of InCall's arguments to InChildBuilder.
	// InCallHandle must point at InCall, or at calls that are the same as InCall.
	// Each row is named after its argument, and an argument that names none of the function's inputs is marked as removed.
	// Pass false for bInIsEnabled while the arguments are out of date, because Update Arguments may replace what is typed into them.
	static void AddArgumentRows(const TSharedRef<IPropertyHandle>& InCallHandle, const FUAFFunctionCall& InCall, bool bInIsEnabled, IDetailChildrenBuilder& InChildBuilder);

private:
	// Rebuilds the arguments of every selected call to match its function.
	void RegenerateArguments();

	FReply HandleUpdateArgumentsClicked();

	TSharedPtr<IPropertyHandle> PropertyHandle;
	TSharedPtr<IPropertyHandle> ArgumentsHandle;
	TSharedPtr<IPropertyUtilities> PropertyUtilities;

	// Draws the function picker in the header row.
	// Kept alive here because the picker calls back into it.
	TSharedPtr<IPropertyTypeCustomization> FunctionCustomization;
};

} // namespace UE::UAF::Editor
