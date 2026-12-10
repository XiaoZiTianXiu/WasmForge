// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaEditorBuilder.h"
#include "AvaEditor.h"

FAvaEditorBuilder::FOnEditorBuild FAvaEditorBuilder::OnEditorBuild;

FAvaEditorBuilder::~FAvaEditorBuilder()
{
	ensureAlwaysMsgf(bFinalized, TEXT("FAvaEditorBuilder being destroyed without having ever finalized!"));
}

FName FAvaEditorBuilder::GetIdentifier() const
{
	return Identifier;
}

FAvaEditorBuilder& FAvaEditorBuilder::SetIdentifier(FName InIdentifier)
{
	Identifier = InIdentifier;
	return *this;
}

TSharedRef<IAvaEditor> FAvaEditorBuilder::Build()
{
	checkf(!bFinalized, TEXT("Calling Build again on the same FAvaEditorBuilder is not allowed"));

	bFinalized = true;

	OnEditorBuild.Broadcast(*this);

	checkf(Provider.IsValid(), TEXT("Editor Provider invalid! Calling FAvaEditorBuilder::SetProvider prior to building the editor is compulsory"));
	Provider->Construct();

	TSharedRef<IAvaEditor> Editor = CreateEditor();
	Editor->Construct();
	return Editor;
}

TSharedRef<IAvaEditor> FAvaEditorBuilder::CreateEditor()
{
	return MakeShared<FAvaEditor>(*this);
}
