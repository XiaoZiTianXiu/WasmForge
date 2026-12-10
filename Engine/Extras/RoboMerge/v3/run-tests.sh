RED='\033[0;31m'
GREEN='\033[0;32m'
NO_COLOUR='\033[0m'

die() {
   err=$?
   msg=$1
   if [ -n "$msg" ]; then
      echo "$msg" >&2
   fi
   echo "Failed with exit code $err." >&2
   exit $err
}

cleanup() {
    # Cleanup any old containers
    docker stop robomerge_unittests &
    docker stop p4docker &
    docker stop p4docker_b &
    docker stop p4docker_edge &
    docker stop robomerge_functtest &
    docker stop robomerge_functionaltests &
    wait

    docker rm robomerge_unittests &
    docker rm p4docker &
    docker rm p4docker_b &
    docker rm p4docker_edge &
    docker rm robomerge_functtest &
    docker rm robomerge_functionaltests &
    wait

    # Cleanup any old networking
    docker network rm robomerge_functtest_network

    # Remove the seed volume so the edge always starts from a fresh commit checkpoint
    docker volume rm robomerge_p4_seed 2>/dev/null || true
}

cleanup

docker network create --driver bridge robomerge_functtest_network &

# Shared volume used to hand the seed checkpoint from the commit (p4docker) to the
# edge (p4docker_edge). Both containers mount this at /seed.
docker volume create robomerge_p4_seed

docker build -t helix -f helix.Dockerfile .
docker build -t helix-and-node -f helix-and-node.Dockerfile .

docker build -t p4docker -f Dockerfile.p4docker . &
docker build -t robomerge -f Dockerfile . &
robo_build_pid=$!

docker build -t robomerge_functionaltests -f functional_tests/tstests.Dockerfile . &
tests_build_pid=$!

wait $robo_build_pid
if [ $? -ne 0 ]; then
    exit 1
fi

wait $tests_build_pid
if [ $? -ne 0 ]; then
    exit 1
fi

wait

echo "Running unit tests"
docker run -a stderr -h robomerge_unittests --name robomerge_unittests robomerge npm test

UNIT_TESTS_RETURN_CODE=`docker inspect robomerge_unittests --format='{{.State.ExitCode}}'`
if [ "$UNIT_TESTS_RETURN_CODE" != "0" ]; then
    echo Errors encountered during unit tests, check docker logs.
    echo Logs from local Robomerge instance: 
    docker logs robomerge_unittests
    cleanup
    exit 1
fi

echo "Unit tests complete. Return code: $UNIT_TESTS_RETURN_CODE"

echo "Running Mongo migration integration test"
if ! ./run-mongo-migration-test.sh; then
    echo Errors encountered during Mongo migration integration test.
    cleanup
    exit 1
fi
echo "Mongo migration integration test complete."

red() { while read msg; do printf "$RED$msg$NO_COLOUR\n"; done }
green() { while read msg; do printf "$GREEN$msg$NO_COLOUR\n"; done }

echo
echo "------------------------" | green
echo "Running functional tests" | green
echo "------------------------" | green

docker run -d -p 1666:1666 -h p4docker --name p4docker --network robomerge_functtest_network \
    -v robomerge_p4_seed:/seed \
    p4docker
docker run -d -p 1667:1666 -h p4docker_b --name p4docker_b --network robomerge_functtest_network \
    -e SERVER_ID=FunctionalTestServerB \
    -e SERVER_ROLE=standalone \
    p4docker
# p4docker_edge starts in parallel; its startup script waits for the commit's seed
# checkpoint on /seed before restoring and starting p4d. The edge then runs an
# automatic pull thread against COMMIT_HOST.
docker run -d -p 1668:1666 -h p4docker_edge --name p4docker_edge --network robomerge_functtest_network \
    -e SERVER_ID=FunctionalTestServer_Edge1 \
    -e SERVER_ROLE=edge \
    -e COMMIT_HOST=p4docker:1666 \
    -v robomerge_p4_seed:/seed \
    p4docker
# Federation bring-up is slower than a plain p4d start: commit creates user + server
# spec + configurables + checkpoint, then edge restores and starts its pull thread.
sleep 15
# vault.json must be inside the robomerge container so multi-server perforce config is
# picked up. Bind-mounting from the host doesn't work when the Docker daemon is remote
# (e.g. running against a Linux EC2 host from a Windows dev box). Instead, create the
# container, copy vault.json into it, then start it. docker cp creates parent dirs as
# needed, so /vault doesn't have to exist in the image.
# Host-side port for browsing the functional-test instance. Container port stays 8877;
# only the host publish moves, so a local dev robomerge on 8877 can run alongside the tests.
FUNCTTEST_WEB_HOST_PORT="${FUNCTTEST_WEB_HOST_PORT:-18877}"
# One bot per test: derive the bot pool size from tests.ts (single source of truth) so BOTNAME
# always matches the harness's per-test assignment.
POOL_SIZE=$(grep -oE 'const POOL_SIZE = [0-9]+' functional_tests/framework/src/tests.ts | grep -oE '[0-9]+')
[ -n "$POOL_SIZE" ] || die "Could not read POOL_SIZE from functional_tests/framework/src/tests.ts"
docker create -p ${FUNCTTEST_WEB_HOST_PORT}:8877 -p 8811:8811 -p 25:25 -h robomerge_functtest --name robomerge_functtest --network robomerge_functtest_network \
    -e ROBO_DEV_MODE=true  \
    -e ROBO_DEV_MODE_USER=testuser1  \
    -e P4PORT=p4docker:1666  \
    -e ROBO_BRANCHSPECS_ROOT_PATH=//RoboMergeData/Main  \
    -e ROBO_PERSISTENCE_BACKUP_FREQUENCY=0 \
    -e ROBO_USE_SLACK_IN_DEV=true \
    -e ROBO_NO_MAIL=true \
    -e ROBO_NO_TLS=true  \
    -e ROBO_RUNNING_FUNCTIONAL_TESTS=true                 \
    -e ROBO_STOMP_BACKOUT_RESTORE_GLOBALLY_DISABLED=false \
    -e ROBO_STOMP_BACKOUT_RESTORE_MAX_FILES=5 \
    -e ROBO_EXTERNAL_URL=http://robomerge_functtest:8877  \
    -e ROBO_WEB_SERVER_PORT=8877                          \
    -e ROBO_WATCHDOG_PORT=8877                            \
    -e BOTNAME=$(seq 1 $POOL_SIZE | sed 's/^/ft/' | paste -sd,)  \
    -e ROBO_LOG_LEVEL=info \
    -e ROBO_SLACK_DOMAIN=http://localhost:8811 \
    -e ROBO_EXCLUSIVE_LOCK_OPENEDS_TO_RUN=1 \
    -e ROBO_STOMP_VERIFY_BATCH_SIZE=10 \
    robomerge node --trace-warnings dist/robo/watchdog.js
docker cp functional_tests/vault robomerge_functtest:/vault
docker start robomerge_functtest

docker run -t --hostname robomerge_functionaltests --name robomerge_functionaltests --network robomerge_functtest_network  \
    -e P4PORT=p4docker:1666 robomerge_functionaltests

FUNCT_TEST_RETURN_CODE=`docker inspect robomerge_functionaltests --format='{{.State.ExitCode}}'`
if [ "$FUNCT_TEST_RETURN_CODE" != "0" ]; then
    # echo "P4Docker Container Logs:"   
    # docker logs --tail 50 p4docker
    echo "RoboMerge TS Container Logs:"

    docker logs --tail 20 robomerge_functtest
    docker logs robomerge_functtest | grep -i "error:" | red

else
    echo "Functional tests complete. Return code: $FUNCT_TEST_RETURN_CODE"

fi

docker logs robomerge_functtest > robo.log

cleanup

