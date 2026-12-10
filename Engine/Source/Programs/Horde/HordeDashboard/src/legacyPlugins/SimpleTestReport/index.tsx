// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { Plugin, PluginMount } from "../pluginTypes";
import { TestReportView, ReportLinkItemPane } from "./components/SimpleReport";

class SimpleTestReportPlugin implements Plugin {

    name = "Simple Report";
    components = [
        {
            mount: PluginMount.TestReportPanel,
            component: TestReportView,
            id: "Simple Report"
        },
        {
            mount: PluginMount.TestReportLink,
            component: ReportLinkItemPane,
            id: "Simple Report"
        }
    ];
}

const simpleTestReportPlugin = new SimpleTestReportPlugin();
export default simpleTestReportPlugin; 
