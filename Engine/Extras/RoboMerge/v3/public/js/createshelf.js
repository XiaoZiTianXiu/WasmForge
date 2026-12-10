// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

function goHome() {
    location.href = '/' + location.hash
}

function shelfVerify() {
    let queryParams = processQueryParameters(['bot', 'branch', 'cl', 'target'], ['targetStream', 'skipAfterShelf'])
    if (!queryParams) return;

    let requestedBotName = queryParams["bot"]
    let requestedBranchName = queryParams["branch"]
    let targetBranchName = queryParams["target"]
    let optTargetStreamName = queryParams["targetStream"]
    let requestedBranchCl = parseInt(queryParams["cl"], 10)
    // 'Shelve & Skip' mode: create the shelf, then skip the merge once the shelf is created
    // successfully. The skip itself is performed server-side (gated on real shelve success).
    const skipAfterShelf = queryParams["skipAfterShelf"] === 'true'
    const actionLabel = skipAfterShelf ? 'Shelve & Skip' : 'Create Shelf'
    
    if (isNaN(requestedBranchCl)) {
        shelfFailure(`CL ${queryParams["cl"]} not a number.`)
        return
    }

    // Retrieve branch information to verify requested information
    getBranch(requestedBotName, requestedBranchName, function(data) {
        if (!data) {
            shelfFailure(`Couldn't find branch for ${requestedBranchName}`)
            return
        }

        let requestedBranch = verifyShelfRequest(requestedBotName, requestedBranchName, requestedBranchCl, targetBranchName, data.branch)
        // If the branch failed verification, please quit immediately
        if (!requestedBranch) {
            return
        }
        let requestedEdgeData = requestedBranch.edges[targetBranchName.toUpperCase()]

        // Print preview
        $('#preview').append(renderSingleBranchTable(requestedBranch, requestedEdgeData))
        let formDiv = $('#workspaceFormDiv')
        let workspaceForm = $('<form id="workspaceForm" style="display: inline-block; text-align: left">').prependTo(formDiv)

        // Check if conflict is already acknowledged or not
        const conflictAcknowledged = requestedEdgeData.blockage.acknowledger !== undefined

        // Determine if we have any relevant workspaces
        let foundWorkspaces = false
        getUserWorkspaces(requestedEdgeData.serverID, function(wsdata) {
            // Ensure we have data
            if (!wsdata || !wsdata.data) {
                shelfFailure('Workspaces could not be found for user.')
                return
            }

            // Ensure we have a proper return code, or display the error message
            if (wsdata.statusCode !== 200) {
                shelfFailure("Could not retrieve workspaces: " + wsdata.message)
                return
            }

            let userWorkspaces = wsdata.data
            if (!userWorkspaces || userWorkspaces.length == 0) {
                shelfFailure("Found no user workspaces.")
                return
            }

            // Collect and sort the user workspaces
            userWorkspaces.sort(function(a,b) {
                return a.client.localeCompare(b.client);
            });

            // Create form for relevant workspaces
            const addClientToForm = function(client, exactMatch) {
                const clientOptionLabel = $('<label>').text(client)

                // Add CSS class to differentiate 
                if (exactMatch) {
                    clientOptionLabel.addClass('workspaceExactMatch')
                } else {
                    clientOptionLabel.addClass('workspaceInexactMatch')
                }

                workspaceForm.append(
                    clientOptionLabel.prepend(
                        $('<input type="radio" class="workspaceRadio" name="workspace">').attr('value', client)
                    )
                ).append($('<br>'))
            }

            // If the target branch is a stream, filter the available workspaces 
            if (optTargetStreamName) {
                // We have some elements in the HTML that hold the streamname as text
                $('.streamName').each(function() {
                    $(this).text(optTargetStreamName)
                })

                // Look through user's list of workspaces for any that are mapped to the target stream (or start with the same depot path)
                const depotPathMatches = optTargetStreamName.match(/(\/\/[\w-_]+\/)/)
                var depotPath
                if (depotPathMatches) {
                    depotPath = depotPathMatches[0]
                }
                
                console.log(`Selecting user workspaces for stream ${optTargetStreamName} (or in depot "${depotPath}")`)
                var exactMatches = []
                var inexactMatches = []
                // Pre-selected: the most recently used exact match
                var preselectedClient
                var preselectedAccess = -1
                $.each(userWorkspaces, function(_, workspace) {
                    if (!workspace.Stream) {
                        return
                    }

                    // Check for exact matches
                    if (workspace.Stream === optTargetStreamName) {
                        // Mark our tracker that we've encountered relevant workspaces
                        foundWorkspaces = true

                        exactMatches.push(workspace.client)
                        const access = Number(workspace.Access) || 0
                        if (access > preselectedAccess) {
                            preselectedClient = workspace.client
                            preselectedAccess = access
                        }
                    }
                    // Check for workspaces with similar depots
                    else if (workspace.Stream.startsWith(depotPath)) {
                        // Mark our tracker that we've encountered relevant workspaces
                        foundWorkspaces = true

                        inexactMatches.push(workspace.client)
                    }
                })

                // Append workspace options to our form
                for (var i in exactMatches) {
                    addClientToForm(exactMatches[i], true)
                }
                for (var i in inexactMatches) {
                    addClientToForm(inexactMatches[i], false)
                }
                

                // If we found no workspaces, display the tutorial on how to create a stream workspace
                if (!foundWorkspaces) {
                    $('#createStreamWorkspaceTutorial').removeClass('initiallyHidden')
                }
            } 
            // On non-stream requests, display all non-stream workspaces
            else {
                // This must be a non-Stream integration
                foundWorkspaces = true
                console.log(`Selecting non-stream user workspaces`)
                $.each(userWorkspaces, function(_, workspace) {
                    if (!workspace.Stream || workspace.Stream === "") {
                        // Append workspace option to our form
                        addClientToForm(workspace.client)
                    }
                })
            }

            // Check if we found any relevant data
            if (foundWorkspaces) {
                $('#preview').append(
                    $('<h3 class="centered-text">').text(`Creating shelf in ${targetBranchName}. Please choose one of your workspaces to create the shelf in:`)
                )
                if (skipAfterShelf) {
                    $('#preview').append(
                        $('<p class="centered-text">').text(`Robomerge will skip the merge of ${requestedBranchCl} to ${targetBranchName} once the shelf is created successfully. You will be notified directly if the shelf cannot be created (the merge will not be skipped).`)
                    )
                }
                if (optTargetStreamName && inexactMatches.length > 0) {
                    // Build the sentence as nodes; optTargetStreamName and
                    // depotPath flow in from URL params and must never reach
                    // an HTML parser. (H1: target-stream reflected XSS.)
                    const streamMsg = $('<p class="centered-text">')
                        .append(document.createTextNode('Workspaces that are mapped to '))
                        .append(document.createTextNode(optTargetStreamName))
                        .append(document.createTextNode(' are in '))
                        .append($('<strong>').text('bold'))
                        .append(document.createTextNode('.'))
                        .append($('<br>'))
                        .append(document.createTextNode('Alternative workspaces under the same depot ('))
                        .append(document.createTextNode(depotPath))
                        .append(document.createTextNode(') are at the bottom of the list.'))
                    $('#preview').append(streamMsg)
                }
                

                // Show form and submit/cancel buttons
                $('#preview').append(formDiv)
                formDiv.removeClass('initiallyHidden')
                let buttonDiv = $('#submitDiv')

                // Return to Robomerge homepage
                let cancelButton = $('<button type="button" class="btn btn-lg btn-info">').text(`Cancel`).appendTo(buttonDiv)
                cancelButton.click(function() {
                    goHome()
                })

                // Acknowledge checkbox is irrelevant for Shelve & Skip (skipping unblocks anyway):
                // hide it and reword the "What next?" panel in that mode.
                let acknowledgeCheckbox = $($("input[name='acknowledgeCheckbox']")[0])
                if (skipAfterShelf) {
                    acknowledgeCheckbox.prop('checked', false)
                    $('#acknowledgeCheckboxDiv').addClass('initiallyHidden')
                    $('#nextStepsDetail').html('Robomerge will run the merge again, create the shelf in the workspace you chose, and then skip the merge so Robomerge can continue. You should receive a notification when the shelf is created. <b>If the shelf cannot be created, the merge will not be skipped and you will be notified directly.</b>')
                } else {
                    acknowledgeCheckbox.removeClass('initiallyHidden')
                    // If the conflict is not acknowledged, default to checking this box to acknowledge with creating the shelf
                    acknowledgeCheckbox.prop('checked', !conflictAcknowledged)
                }

                let createShelfButton = $('<button type="button" id="createShelfButton" class="btn btn-lg btn-primary" disabled>').text(actionLabel).appendTo(buttonDiv)
                workspaceForm.change(function() {
                    // On form change, enable the create shelf button
                    createShelfButton.attr('disabled', false);
                    
                    // Display warning message if the user selects an inexact match for their workspace
                    const selectWorkspaceLabel = $("input[name='workspace']:checked").closest('label')
                    if (selectWorkspaceLabel.hasClass('workspaceInexactMatch')) {
                        $('#inexactWorkspaceWarning').removeClass('initiallyHidden')
                    } else {
                        // Exact match
                        $('#inexactWorkspaceWarning').addClass('initiallyHidden')
                    }
                })

                if (preselectedClient) {
                    $('.workspaceRadio').filter(function() { return this.value === preselectedClient }).prop('checked', true)
                    workspaceForm.change()
                }

                createShelfButton.click(function() {
                    // Grab values BEFORE locking form
                    // This should only return one value
                    const selectedWorkspace = $("input[name='workspace']:checked")[0].value
                    const acknowledgeWithShelf = acknowledgeCheckbox.prop('checked')

                    // Disable the form elements to lock in the choice
                    createShelfButton.attr('disabled', true)
                    cancelButton.attr('disabled', true)
                    acknowledgeCheckbox.attr('disabled', true)
                    $.each($('.workspaceRadio'), function(index, radioButton) {
                        $(radioButton).attr('disabled', true)
                    })

                    createShelfButton.text(skipAfterShelf ? `Shelving & skipping in ${selectedWorkspace}...` : `Creating shelf in ${selectedWorkspace}...`)

                     // Ensure we still have data since we last verified and displayed the data
                    // (The issue might have been resolved during that time.)
                    getBranch(requestedBotName, requestedBranchName, function(data) {
                        let requestedBranch = verifyShelfRequest(requestedBotName, requestedBranchName, requestedBranchCl, targetBranchName, data.branch)

                        // If the branch failed verification, please quit immediately
                        if (!requestedBranch) {
                            // No longer valid.
                            shelfFailure(`Shelving conflict for ${requestedBranchCl} is no longer valid.`)
                            return
                        }

                        doShelf(data, requestedBranchCl, targetBranchName, selectedWorkspace, acknowledgeWithShelf, skipAfterShelf)
                    })
                })
            } else {
                $('#returnbutton').removeClass('initiallyHidden')
            }

        })
         
    })
}

// This function takes in requested bot/branch/cl combo (usually from query parameters processed earlier) and 
// ensures this is a valid request
function verifyShelfRequest(requestedBotName, requestedBranchName, requestedBranchCl, targetBranchName, branchData) {
    // Verify we got a branch
    if (!branchData.def) {
        let errText = `Could not find matching branch for ${requestedBotName}:${requestedBranchName}.`
        if (branchData.message) {
            errText += `\n${branchData.message}`
        }
        shelfFailure(errText)
        return
    }

    // Verify we can get the edge for the requested branch
    if (!branchData.edges || !branchData.edges[targetBranchName.toUpperCase()]) {
        shelfFailure(`Could not find a edge in ${requestedBotName}:${requestedBranchName} for requested edge "${targetBranchName}"`)
        return
    }

    let requestedBranch = branchData
    let requestedEdgeData = branchData.edges[targetBranchName.toUpperCase()]

    // Find conflict in question matching the requested CL
    // First, verify the request branch is paused
    if (!requestedEdgeData.blockage) {
        shelfFailure(`${requestedEdgeData.display_name} not currently blocked, no need to create a shelf.`)
        $('#result').append(renderSingleBranchTable(requestedBranch, requestedEdgeData))
        return
    }
    
    // Ensure the current pause is applicable to the CL
    if (requestedEdgeData.blockage.change != requestedBranchCl) {
        displayWarningMessage(`${requestedEdgeData.display_name} currently blocked, but not at requested CL ${requestedBranchCl}. Performing no action.`, false)
        $('#result').append(renderSingleBranchTable(requestedBranch, requestedEdgeData))
        $('#returnbutton').removeClass("initiallyHidden")
        return
    }

    return requestedBranch
}

function doShelf(fullData, branchCl, target, workspace, acknowledgeWithShelf, skipAfterShelf) {
    // Data all verified, time to perform the shelf operation.
    let queryData = {
        cl: branchCl,
        target,
        workspace
    }
    // 'Shelve & Skip': the server creates the shelf and, only on success, skips the CL.
    if (skipAfterShelf) {
        queryData.skipAfterShelf = 'true'
    }

    let branchData = fullData.branch

    let botname = branchData.bot
    let branchname = branchData.def.name

    // Perform create shelf operation
    let createShelf = nodeAPIOp(botname, branchname, '/create_shelf?' + toQuery(queryData))
    createShelf.done(function(_success) {
        $('#preview').hide()

        // Shelve & Skip: the skip is performed server-side once the shelf is confirmed created,
        // so there is no separate acknowledge step here.
        if (skipAfterShelf) {
            shelfSuccess(`${fullData.user.displayName} successfully queued CL ${branchCl} for shelf creation in workspace "${workspace}". ` +
                `Robomerge will skip the merge to ${target} once the shelf is created successfully. ` +
                `If the shelf cannot be created, the merge will not be skipped and you will be notified directly.`)
            return
        }

        let successMsg = `${fullData.user.displayName} successfully queued CL ${branchCl} for reconsideration. The shelf will appear in workspace "${workspace}"`
        
        // If we're set to acknowledge after the shelf is created, do so now
        if (acknowledgeWithShelf) {
            performAcknowledge(botname, branchname, target, branchCl).done(function(_success) {
                shelfSuccess(`${successMsg}.  Additionally, acknowledged blockage in ${botname}:${branchname}.`)
            }).fail(function(_jqXHR, _textStatus, _errMsg) {
                shelfWarning(`${successMsg}, but could not acknowledge blockage in ${botname}:${branchname}. Please contact Robomerge help if you need assistance`)
            })
        } 
        // Otherwise display a success and be done with it
        else {
            shelfSuccess(`${successMsg}.`)
        }

    }).fail(function(jqXHR, _textStatus, errMsg) {
        $('#preview').hide()
        const errText = `${jqXHR && jqXHR.status ? jqXHR.status + ": " : ""}${jqXHR && jqXHR.responseText ? jqXHR.responseText : errMsg}`
        let shelfFailureAlert = skipAfterShelf
            ? `An error was encountered processing the Shelve & Skip of CL ${branchCl}. No shelf was created and the merge was not skipped. Error message: "${errText}"`
            : `An error was encountered reconsidering CL ${branchCl}. No shelf was created. Error message: "${errText}"`

        if (!skipAfterShelf && acknowledgeWithShelf) {
            shelfFailureAlert += "  Acknowledge operation skipped due to error."
        }

        shelfFailure(shelfFailureAlert)
    })
}

function performAcknowledge(requestedBotName, nodeBranch, targetBranch, requestedBranchCl) {
    const ackQueryData = {
        cl: requestedBranchCl
    }
    // This page is only relevant to edge acknowledgements
    return edgeAPIOp(requestedBotName, nodeBranch, targetBranch, '/acknowledge?' + toQuery(ackQueryData))
}

function shelfFailure(message) {
    $('<div class="alert alert-danger show" role="alert">')
        .append($('<strong>').text('ERROR:'))
        .append(document.createTextNode(' ' + message))
        .appendTo($('#result'))
    $('#returnbutton').removeClass("initiallyHidden")
}

function shelfWarning(message) {
    $('<div class="alert alert-warning show" role="alert">')
        .append($('<strong>').text('WARNING:'))
        .append(document.createTextNode(' ' + message))
        .appendTo($('#result'))
    $('#returnbutton').removeClass("initiallyHidden")
}

function shelfSuccess(message) {
    $('<div class="alert alert-success show" role="alert">')
        .append(document.createTextNode(message))
        .appendTo($('#result'))
    $('#nextSteps').removeClass("initiallyHidden")
    $('#returnbutton').removeClass("initiallyHidden")
}