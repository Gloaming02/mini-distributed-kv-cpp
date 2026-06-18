# MiniRaftKV

MiniRaftKV is a compact C++17 key-value store with an LSM-style storage engine and a static leader-follower replication layer. It provides durable local writes through a binary write-ahead log, immutable SSTable flushes, tombstone-aware compaction, a small TCP server, and command-line tools for operating a local cluster.

The implementation is dependency-light and intended to be easy to inspect, build, and extend.

## Features

- Durable `PUT`, `GET`, and `DELETE` operations
- Binary write-ahead log with per-record CRC32 checksums
- Startup recovery that replays complete WAL records and stops safely at corrupt or partial tails
- In-memory memtable with configurable flush threshold
- Immutable binary SSTable files
- Newest-to-oldest read layering across memtable and SSTables
- Tombstone-aware background compaction
- Static leader-follower write replication over TCP
- CLI client, node process, storage tests, and a benchmark executable

## Architecture

```mermaid
flowchart LR
    Client["kv_client"] --> Leader["leader kv_node"]
    Leader --> Engine["StorageEngine"]
    Engine --> WAL["WAL"]
    Engine --> Mem["Memtable"]
    Engine --> SST["SSTables"]
    Engine --> Compaction["Compaction"]
    Leader --> F1["follower kv_node"]
    Leader --> F2["follower kv_node"]
    F1 --> E1["StorageEngine"]
    F2 --> E2["StorageEngine"]
```

## Build

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

With Visual Studio generators, use:

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Running a Cluster

Start a leader:

```powershell
.\build\kv_node.exe --id n1 --port 7001 --data data\n1 --leader --peer 127.0.0.1:7002 --peer 127.0.0.1:7003
```

Start two followers:

```powershell
.\build\kv_node.exe --id n2 --port 7002 --data data\n2
.\build\kv_node.exe --id n3 --port 7003 --data data\n3
```

Write and read through the client:

```powershell
.\build\kv_client.exe 127.0.0.1 7001 PUT user:1 Alice
.\build\kv_client.exe 127.0.0.1 7001 GET user:1
.\build\kv_client.exe 127.0.0.1 7001 DELETE user:1
```

Follower reads are served locally:

```powershell
.\build\kv_client.exe 127.0.0.1 7002 GET user:1
```

## Command Protocol

The current TCP protocol is line-oriented:

```text
GET <hex-key>
PUT <hex-key> <hex-value>
DELETE <hex-key>
REPL PUT <hex-key> <hex-value>
REPL DELETE <hex-key>
PING
```

The CLI hex-encodes keys and values before sending them, so values may contain spaces and arbitrary byte-like content.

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

Single-node writes are applied after the WAL record has been appended. On restart, MiniRaftKV replays the WAL after loading existing SSTables and ignores incomplete or corrupted WAL tails.

In replicated mode, only the leader accepts writes. A leader applies the write locally, acknowledges the client, and forwards the mutation to configured followers. Followers may serve reads from their local state, so follower reads are eventually consistent and may lag behind the leader.

## Tests

```powershell
ctest --test-dir build --output-on-failure
```

The storage test covers:

- recovery from flushed SSTables plus WAL-only records
- partial WAL tail handling
- tombstone survival through compaction
- read-after-flush correctness

## Benchmark

```powershell
.\build\kv_bench.exe 20000
```

Local result on Windows with MSYS2 UCRT64 GCC 16.1.0, Release build, 20,000 operations:

```text
sequential_put_ops_per_sec=138054
random_get_ops_per_sec=271
```

Random reads currently scan records inside SSTables. Sparse indexes and bloom filters are planned to improve lookup performance.

## Limitations

- Replication uses a static leader; there is no leader election yet.
- Writes are not committed by majority quorum.
- Followers do not catch up from persisted replication offsets after downtime.
- The TCP protocol is line-oriented rather than length-prefixed binary framing.
- SSTables do not yet include sparse indexes or bloom filters.
- Snapshotting, membership changes, and sharding are outside the current implementation.

## Roadmap

- Length-prefixed network framing with request IDs
- Follower catch-up from leader log offsets
- Sparse SSTable indexes and bloom filters
- Raft leader election and term tracking
- Majority-persisted commit index
- Snapshot transfer and log compaction
