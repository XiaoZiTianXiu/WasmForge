// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { Stack, Text } from "@fluentui/react"
import { getGreeting } from "./api"
import { useState } from "react";
import { Breadcrumbs } from "horde/components/Breadcrumbs";
import { TopNav } from "horde/components/TopNav";
import { getHordeStyling } from "horde/styles/Styles";


export const ExamplePluginView: React.FC = () => {

    const [greeting, setGreeting] = useState("Getting Greeting");

    getGreeting().then(greeting => {
        setGreeting(greeting);
    })

    const hordeClasses = getHordeStyling();

    return <Stack className={hordeClasses.horde} key="key_metrics_graph_test">
            <TopNav />
            <Breadcrumbs items={[{ text: 'Example Plugin' }]} />
            <Stack horizontalAlign="center" style={{ paddingTop: 24 }}>
                <Text variant="mediumPlus">{greeting}</Text>
            </Stack>
        </Stack>


}