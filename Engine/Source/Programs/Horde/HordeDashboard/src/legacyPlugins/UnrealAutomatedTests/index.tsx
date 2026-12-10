// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { Plugin, PluginMount } from "../pluginTypes";
import { TestPassSummaryView } from "./components/UnrealAutomatedTests";

class UnrealAutomatedTestsPlugin implements Plugin {

    name = "Unreal Automated Tests";
    components = [{
        mount: PluginMount.TestReportPanel,
        component: TestPassSummaryView,
        id: "Unreal Automated Tests"
    }];

}

const unrealAutomatedTestsPlugin = new UnrealAutomatedTestsPlugin();
export default unrealAutomatedTestsPlugin;

