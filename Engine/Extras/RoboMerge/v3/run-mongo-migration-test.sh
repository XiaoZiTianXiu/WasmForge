#!/bin/bash
# Integration test for the persistence migrations against a real Mongo: node renames
# (previousNames) and cross-bot state moves (previousBot).
# Spins up a throwaway Mongo container, builds, runs mongo-migration-tests.js against
# it, and tears the container down. Standalone-runnable; also invoked by run-tests.sh.
#
# The container is real MongoDB, not DocumentDB (no local DocumentDB image exists).
# The migration only does basic CRUD (updateOne/findOne/deleteOne/updateMany), for
# which real Mongo is a faithful stand-in.
set -euo pipefail

CONTAINER=robomerge_migration_mongo
PORT=37017
IMAGE=mongo:6
URI="mongodb://127.0.0.1:${PORT}/robomerge_migration_test"

cleanup() { docker rm -f "$CONTAINER" >/dev/null 2>&1 || true; }
trap cleanup EXIT
cleanup

echo "Starting Mongo container (${IMAGE}) on port ${PORT}..."
docker run -d --name "$CONTAINER" -p "${PORT}:27017" "$IMAGE" >/dev/null

echo "Waiting for Mongo to accept connections..."
ready=0
for i in $(seq 1 30); do
	if docker exec "$CONTAINER" mongosh --quiet --eval "db.runCommand({ping:1}).ok" >/dev/null 2>&1; then
		ready=1
		break
	fi
	sleep 1
done
if [ "$ready" -ne 1 ]; then
	echo "Mongo did not become ready in time"
	exit 1
fi
echo "Mongo ready."

echo "Building TypeScript..."
npx tsc

echo "Running Mongo migration integration test..."
ROBO_TEST_MONGO_URI="$URI" node dist/robo/mongo-migration-tests.js
echo "Mongo migration test passed."
