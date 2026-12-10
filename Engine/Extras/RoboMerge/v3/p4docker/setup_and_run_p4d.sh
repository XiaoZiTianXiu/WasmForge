#!/bin/bash
set -e

# Three roles:
#   commit   — primary server. Creates the edge server spec + configurables and
#              writes a seed checkpoint to /seed (if mounted). Default if no role set.
#   standalone — like commit but doesn't seed an edge. Used for p4docker_b (transfer tests).
#   edge     — waits for the commit's seed checkpoint on /seed, restores it, then
#              starts p4d which auto-pulls from the commit.
SERVER_ROLE="${SERVER_ROLE:-commit}"
SERVER_ID="${SERVER_ID:-FunctionalTestServer}"
COMMIT_HOST="${COMMIT_HOST:-p4docker:1666}"
EDGE_SERVER_ID="${EDGE_SERVER_ID:-FunctionalTestServer_Edge1}"
EDGE_HOST="${EDGE_HOST:-p4docker_edge:1666}"

echo "Starting p4d: role=$SERVER_ROLE id=$SERVER_ID"

if [ "$SERVER_ROLE" = "edge" ]; then
    # Wait for the commit to publish the seed checkpoint. The commit creates
    # /seed/seed.ckp.gz then `touch /seed/ready` as the last step.
    echo "Waiting for seed checkpoint from commit at $COMMIT_HOST..."
    while [ ! -f /seed/ready ]; do
        sleep 2
    done
    echo "Seed checkpoint available. Restoring..."

    # Restore the commit's db state. p4d -jr replays the checkpoint into /p4root.
    p4d -r /p4root -jr /seed/seed.ckp.gz

    # Write server.id AFTER restore (jr doesn't touch this flat file, but be explicit).
    echo "$SERVER_ID" > /p4root/server.id

    # Start p4d. It reads its serverID from /p4root/server.id, then looks up its own
    # configurables from db.config (which we set on the commit before the checkpoint
    # so they're included). P4TARGET tells it where to pull from; startup.1 launches
    # the pull thread that keeps the edge's journal current.
    p4d &
else
    # commit or standalone
    # Set server.id BEFORE p4d starts so the running server picks up its own
    # serverID. Without this, p4d emits a "topologyRegistration ... ServerID
    # for the server should be set" warning on every connection. Role
    # (standard vs commit-server) comes from the server spec, which we create
    # below — that part needs a restart to take effect.
    if [ -n "$SERVER_ID" ]; then
        echo "$SERVER_ID" > /p4root/server.id
    fi

    p4d &
    P4D_PID=$!
    sleep 3

    # Bootstrap the robomerge user so the robomerge container can log in via vault.json.
    # user -fi is idempotent and works against an unauthenticated p4d.
    P4PORT=:1666 p4 -u root user -fi <<EOF
User: robomerge
FullName: RoboMerge
Email: robomerge@robomerge
EOF

    if [ "$SERVER_ROLE" = "commit" ] && [ -d /seed ]; then
        # Commit needs its own server spec with Services: commit-server, otherwise
        # edges can't forward submits to it (they get "not configured as a Commit
        # Server" refusal). p4d reads Services at startup, so we'll restart after
        # creating the spec.
        echo "Setting up commit server spec for $SERVER_ID..."
        # Address is what p4d binds to on restart. The container hostname is p4docker
        # (from docker run -h p4docker); use the wildcard form so the listen works
        # regardless of which hostname the container resolves to.
        P4PORT=:1666 p4 -u root server -i <<EOF
ServerID: $SERVER_ID
Type: server
Name: $SERVER_ID
Services: commit-server
Address: tcp::1666
Description: Functional test commit server
EOF

        echo "Setting up edge server spec for $EDGE_SERVER_ID..."

        # Tell the commit about the edge: server spec with Services: edge-server.
        # The edge needs this to exist on the commit before it starts pulling.
        # The User field names the service user the edge connects as.
        P4PORT=:1666 p4 -u root server -i <<EOF
ServerID: $EDGE_SERVER_ID
Type: server
Name: $EDGE_SERVER_ID
Services: edge-server
Address: tcp:$EDGE_HOST
User: robomerge
Description: Functional test edge of $SERVER_ID
EOF

        # Configurables for the edge. These are stored in db.config on the commit
        # and get replicated to the edge via the seed checkpoint. When the edge
        # starts, it reads these under its own serverID slot.
        #   P4TARGET         — where the edge pulls from
        #   db.replication   — readonly so the pull guard recognises this as a
        #                      replica (edges are a kind of replica internally;
        #                      this is the check that gates the pull command)
        #   lbr.replication  — readonly archive replication mode
        #   startup.1        — metadata pull thread (-i 1 = poll every 1s for tests)
        #   startup.2        — archive (file content) pull thread
        #   serviceUser      — user the pull thread authenticates as. Security is
        #                      level 0 here so no ticket is needed; reuse robomerge.
        P4PORT=:1666 p4 -u root configure set "${EDGE_SERVER_ID}#P4TARGET=${COMMIT_HOST}"
        P4PORT=:1666 p4 -u root configure set "${EDGE_SERVER_ID}#db.replication=readonly"
        P4PORT=:1666 p4 -u root configure set "${EDGE_SERVER_ID}#lbr.replication=readonly"
        P4PORT=:1666 p4 -u root configure set "${EDGE_SERVER_ID}#serviceUser=robomerge"
        P4PORT=:1666 p4 -u root configure set "${EDGE_SERVER_ID}#startup.1=pull -i 1"
        P4PORT=:1666 p4 -u root configure set "${EDGE_SERVER_ID}#startup.2=pull -u -i 1"

        # Restart p4d so it re-reads its server spec and adopts the commit-server
        # role. Without this, the running p4d is still in "standard" mode and refuses
        # forwarded submits from edges with "not configured as a Commit Server".
        echo "Restarting p4d to pick up commit-server role..."
        P4PORT=:1666 p4 -u root admin stop
        wait $P4D_PID 2>/dev/null || true
        sleep 1
        p4d &
        P4D_PID=$!
        sleep 3

        # Take the seed checkpoint via the running server (admin checkpoint is the
        # online form; p4d -jc against a running server can contend on DB locks).
        # -z produces gzipped output named /seed/seed.ckp.N.gz where N is the
        # checkpoint sequence number. Rename to a fixed path so the edge doesn't glob.
        echo "Taking seed checkpoint..."
        P4PORT=:1666 p4 -u root admin checkpoint -z /seed/seed
        # admin checkpoint returns when the rotation is queued; the file may take a
        # moment to flush. Poll briefly.
        for i in 1 2 3 4 5 6 7 8 9 10; do
            CKPT_FILE=$(ls /seed/seed.ckp.*.gz 2>/dev/null | tail -1)
            if [ -n "$CKPT_FILE" ]; then break; fi
            sleep 1
        done
        if [ -z "$CKPT_FILE" ]; then
            echo "ERROR: seed checkpoint file not produced"
            exit 1
        fi
        mv "$CKPT_FILE" /seed/seed.ckp.gz
        touch /seed/ready
        echo "Seed checkpoint ready at /seed/seed.ckp.gz"
    fi
fi

# Continue running -- tail the log so the container stays alive.
tail -f $P4LOGS
