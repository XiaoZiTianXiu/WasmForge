// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

// Change the following three defines to set the version of BuildPatchTool
#define BUILDPATCHTOOL_MAJOR_VERSION	1
#define BUILDPATCHTOOL_MINOR_VERSION	8
#define BUILDPATCHTOOL_PATCH_VERSION	6

//
// DO NOT CHANGE THE BELOW DEFINITIONS
//

// Macros for encoding strings
#define VERSION_TEXT(x) TEXT(x)
#define VERSION_STRINGIFY_2(x) VERSION_TEXT(#x)
#define VERSION_STRINGIFY(x) VERSION_STRINGIFY_2(x)

// Macro to build up full major.minor.patch version string for BuildPatchTool
#define BUILDPATCHTOOL_VERSION_STRING \
	VERSION_STRINGIFY(BUILDPATCHTOOL_MAJOR_VERSION) \
	VERSION_TEXT(".") \
	VERSION_STRINGIFY(BUILDPATCHTOOL_MINOR_VERSION) \
	VERSION_TEXT(".") \
	VERSION_STRINGIFY(BUILDPATCHTOOL_PATCH_VERSION)

// Macro to build up full major.minor.patch version string for BuildPatchTool.
// rc compiler requires slightly different branch name literal handling.
#if defined(PORTAL_CHANGELIST) && defined(PORTAL_BRANCH_NAME)
#ifdef RC_INVOKED
#define BPT_BRANCH_LITERAL_INNER(x) #x
#define BPT_BRANCH_LITERAL(x) BPT_BRANCH_LITERAL_INNER(x)
#define BUILDPATCHTOOL_PRODUCT_VERSION_STRING \
	BUILDPATCHTOOL_VERSION_STRING \
	VERSION_TEXT("-") \
	VERSION_STRINGIFY(PORTAL_CHANGELIST) \
	VERSION_TEXT("+") \
	VERSION_TEXT(BPT_BRANCH_LITERAL(PORTAL_BRANCH_NAME))
#else
#define BUILDPATCHTOOL_PRODUCT_VERSION_STRING \
	BUILDPATCHTOOL_VERSION_STRING \
	VERSION_TEXT("-") \
	VERSION_STRINGIFY(PORTAL_CHANGELIST) \
	VERSION_TEXT("+") \
	VERSION_TEXT(PORTAL_BRANCH_NAME)
#endif
#else
#define BUILDPATCHTOOL_PRODUCT_VERSION_STRING BUILDPATCHTOOL_VERSION_STRING
#endif
