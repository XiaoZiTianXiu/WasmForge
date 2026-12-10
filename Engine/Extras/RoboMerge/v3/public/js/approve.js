// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
function goHome() {
    location.href = '/' + location.hash
}

// Approve & Submit: resolve a blocking-approval conflict by committing the change.
// Tells the user up front whether they may approve and who is authorized, then offers
// a confirm button (approve commits, so it does not auto-fire). The server re-checks
// on submit. The CL is shown via the standard CL menu (Swarm, Track Changes, ...).
function approve() {
    let queryParams = processQueryParameters(['bot', 'branch', 'cl', 'target'])
    if (!queryParams) return;

    const requestedBotName = queryParams["bot"]
    const requestedBranchName = queryParams["branch"]
    const requestedBranchCl = parseInt(queryParams["cl"], 10)
    const requestedTarget = queryParams["target"]

    if (isNaN(requestedBranchCl)) {
        approveFailure(`CL ${queryParams["cl"]} not a number.`)
        return
    }

    getBranch(requestedBotName, requestedBranchName, function(data) {
        if (!data) {
            return
        }
        if (!data.branch || !data.branch.def) {
            let errText = `Could not find matching branch for ${requestedBotName}:${requestedBranchName}.`
            if (data.message) {
                errText += `\n${data.message}`
            }
            approveFailure(errText)
            return
        }

        const branchData = data.branch
        const edgeData = branchData.edges ? branchData.edges[requestedTarget.toUpperCase()] : null

        if (!edgeData) {
            approveFailure(`${requestedBotName}:${requestedBranchName} has no edge for "${requestedTarget}".`)
            return
        }
        if (!edgeData.blockage) {
            approveFailure(`${edgeData.display_name} is not currently blocked; nothing to approve.`)
            return
        }
        if (edgeData.blockage.change !== requestedBranchCl) {
            displayWarningMessage(`${edgeData.display_name} is blocked, but not at CL ${requestedBranchCl}. Performing no action.`, false)
            return
        }

        // Ask the server whether this user may approve, and who is authorized, before
        // showing the button - so the user finds out here rather than after clicking.
        nodeAPIOp(branchData.bot, branchData.def.name, "/approveinfo?" + toQuery({ target: requestedTarget }),
            function(infoData) {
                let info = { membership: 'nonmember', description: '' }
                try { info = JSON.parse(infoData) } catch (e) { /* fall through with defaults */ }
                renderApproveControls(branchData, edgeData, requestedBranchCl, requestedTarget, data.user, info)
            },
            function(errMsg) {
                // Couldn't pre-check; let the server be the authority on submit (treat as a member here).
                displayWarningMessage(`Could not check approval permissions (${errMsg}). You may still try to approve.`, false)
                renderApproveControls(branchData, edgeData, requestedBranchCl, requestedTarget, data.user, { membership: 'member', description: '' })
            }
        )
    })
}

function renderApproveControls(branchData, edgeData, cl, target, user, info) {
    // The web session always carries the user's tags, so the server returns a definite
    // 'member'/'nonmember' here (never 'unknown').
    const authorized = info.membership === 'member'
    const description = info.description || ''

    // Render the CL as the standard CL menu (Copy CL, Open in Swarm, Track Changes, ...).
    const clMenu = makeClMenuButton(cl, edgeData.swarmURL || branchData.swarmURL || '', {
        botname: branchData.bot,
        nodename: branchData.def.name,
        edgename: target,
        serverId: edgeData.serverID || branchData.serverID || ''
    })

    // Denied: show only the not-authorized message (with the CL menu) - no question, no button.
    if (!authorized) {
        const div = $('<div class="alert alert-danger show centered-text" style="text-align:center;" role="alert">')
        div.append(document.createTextNode('You are not authorized to approve '))
        div.append($(clMenu))
        div.append(document.createTextNode(` to ${target}.`))
        if (description) {
            div.append($('<br>'))
            div.append($('<strong>').text('Authorized approvers: '))
            div.append(document.createTextNode(`${description}.`))
        }
        div.appendTo($('#result'))
        return
    }

    // Authorized: the question sits directly under the page header, then the button.
    const line = $('<p class="centered-text" style="text-align:center; margin-bottom: 1.5em;">')
    line.append(document.createTextNode('Approve '))
    line.append($(clMenu))
    line.append(document.createTextNode(` and submit to ${target}?`))
    $('#result').append(line)

    const button = $('<button id="approveButton" class="btn btn-lg btn-primary" style="margin-bottom:1em;">')
        .text(`Approve & Submit`)
    button.on('click', function() {
        button.prop('disabled', true)
        nodeAPIOp(branchData.bot, branchData.def.name, "/approve?" + toQuery({ cl: cl, target: target }),
            function(_success) {
                button.remove()
                approveSuccess(`${user.displayName} approved CL ${cl}. Robomerge will submit it to ${target}.`)
            },
            function(errMsg) {
                button.prop('disabled', false)
                approveFailure(`Error approving CL ${cl}: ${errMsg}`)
            }
        )
    })
    $('#formButtons').append(button)
}

function approveFailure(message) {
    $('<div class="alert alert-danger show" role="alert">')
        .append($('<strong>').text('ERROR:'))
        .append(document.createTextNode(' ' + message))
        .appendTo($('#result'))
}

function approveSuccess(message) {
    $('<div class="alert alert-success show" role="alert">')
        .append($('<strong>').text('SUCCESS!'))
        .append(document.createTextNode(' ' + message))
        .appendTo($('#result'))
}
