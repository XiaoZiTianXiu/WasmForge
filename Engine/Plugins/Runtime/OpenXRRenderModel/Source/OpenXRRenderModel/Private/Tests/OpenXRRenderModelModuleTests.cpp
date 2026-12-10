// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Module-level automation tests intentionally absent: PostCreateInstance can't be meaningfully
// exercised without a live OpenXR runtime, and stubbing xrEnumerateInstanceExtensionProperties
// from a unit test requires engine modifications. End-to-end coverage lives in the QA project.
