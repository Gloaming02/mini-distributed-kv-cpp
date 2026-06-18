# MiniRaftKV

MiniRaftKV is a from-scratch C++17 key-value store built to demonstrate database internals and distributed systems in one project. The current codebase implements the Phase 1 storage engine and a simple static-leader TCP replication layer. The next major milestone is replacing static leadership with Raft-lite election and majority commit.

## Architecture

```mermaid
flowchart LR
    Client["CLI client"] --> Leader["Leader node"]
    Leader --> Engine["StorageEngine"]
    Engine --> WAL["Binary WAL + CRC32"]
    Engine --> Mem["Memtable"]
    Engine --> SST["Immutable SSTables"]
    Engine --> Compaction["Background compaction"]
    Leader --> F1["Follower node"]
    Leader --> F2["Follower node"]
    F1 --> E1["StorageEngine"]
    F2 --> E2["StorageEngine"]
```

## Current Status

Phase 1 storage engine:

- PUT / GET / DELETE through the CLI and in-process API.
- Binary WAL with per-record CRC32 checksum.
- WAL append happens before memtable mutation.
- Startup recovery replays complete, checksummed WAL records and stops at partial/corrupt tails.
- Memtable flushes to immutable binary SSTables at a configurable threshold.
- Reads check memtable first, then SSTables newest-to-oldest.
- Background compaction merges SSTables, keeps the latest record per key, and drops tombstones only when safe.
- Tests cover recovery, partial WAL tail handling, tombstone compaction, and read-after-flush.
- Benchmark executable reports sequential PUT and random GET ops/sec.

Phase 2 starter layer:

- Static leader accepts writes.
- Followers reject direct writes with `ERR not leader`.
- Leader applies locally, then sends replicated writes to followers.
- Followers can serve local reads, which are eventually consistent and may be stale if replication is delayed.

Not yet implemented:

- Length-prefixed TCP framing. The current protocol is still newline-delimited.
- Follower catch-up from a persisted replication offset.
- Raft election, terms, majority commit, and log consistency checks.
- Snapshotting, membership changes, multi-Raft sharding, and Raft log compaction.

## Build

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

On Linux/macOS, omit `--config Release` if using a single-config generator.

## Run Tests

```powershell
.\build\Release\storage_engine_test.exe
```

The storage test checks:

- recovery from flushed SSTables plus WAL-only records
- partial WAL tail handling
- tombstone survival through compaction
- read-after-flush correctness

## Run Benchmark

```powershell
.\build\Release\kv_bench.exe 50000
```

Example output format:

```text
sequential_put_ops_per_sec=...
random_get_ops_per_sec=...
```

Local result on Windows + MSYS2 UCRT64 GCC 16.1.0, Release build, 20,000 operations:

```text
sequential_put_ops_per_sec=138054
random_get_ops_per_sec=271
```

The random GET result is intentionally not hidden: this version scans inside SSTables, so sparse indexes and bloom filters are the next obvious performance improvement.

## Run a Three-Node Cluster

Open three terminals from this directory.

Leader:

```powershell
.\build\Release\kv_node.exe --id n1 --port 7001 --data data\n1 --leader --peer 127.0.0.1:7002 --peer 127.0.0.1:7003
```

Follower 1:

```powershell
.\build\Release\kv_node.exe --id n2 --port 7002 --data data\n2
```

Follower 2:

```powershell
.\build\Release\kv_node.exe --id n3 --port 7003 --data data\n3
```

Client:

```powershell
.\build\Release\kv_client.exe 127.0.0.1 7001 PUT user:1 Alice
.\build\Release\kv_client.exe 127.0.0.1 7001 GET user:1
.\build\Release\kv_client.exe 127.0.0.1 7001 DELETE user:1
```

Query a follower to observe eventual replication:

```powershell
.\build\Release\kv_client.exe 127.0.0.1 7002 GET user:1
```

## Wire Protocol

Current protocol:

```text
GET <hex-key>
PUT <hex-key> <hex-value>
DELETE <hex-key>
REPL PUT <hex-key> <hex-value>
REPL DELETE <hex-key>
PING
```

Keys and values are hex-encoded by the client, so spaces and binary-like content survive the CLI path. The Phase 2 hardening task is replacing this with length-prefixed binary framing.

## Storage Format

WAL record:

```text
uint32 magic
uint64 sequence
uint8  type
uint32 key_size
uint32 value_size
bytes  key
bytes  value
uint32 crc32(sequence..value)
```

SSTable file:

```text
uint32 magic
uint64 record_count
repeated {
  uint64 sequence
  uint8  type
  uint32 key_size
  uint32 value_size
  bytes  key
  bytes  value
}
```

## Consistency Model

Single-node storage is durable once the WAL append has completed. In the current static-leader cluster, writes are acknowledged after local leader commit and then replicated to followers, so follower reads are eventually consistent. This is a deliberate Phase 2 tradeoff: it keeps write latency low while making stale reads possible. The Raft-lite phase should move writes to majority-persisted commit before acknowledging clients.

## Tradeoffs To Revisit

- Add length-prefixed framing and request IDs so the network layer handles partial reads and concurrent pipelining cleanly.
- Add a persisted replication log offset so restarted followers can catch up without relying on live best-effort replication.
- Add bloom filters and sparse indexes to SSTables; current lookup scans records inside each SSTable.
- Replace CRC32 with a stronger checksum if corruption detection requirements become stricter.
- Add Raft snapshots before unbounded logs become a practical problem.

## Resume Bullet

Built MiniRaftKV, a C++17 key-value store with a binary WAL, per-record checksum recovery, memtable/SSTable storage, tombstone-aware background compaction, CLI benchmarks, and a static leader-follower replication layer as a foundation for Raft-style majority replication.
