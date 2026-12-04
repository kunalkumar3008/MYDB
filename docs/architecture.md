# How the project is structured

This page gives a short overview of how a query moves through `mydb` and where the data is stored. It describes the current implementation only; it does not imply full SQL or database-system compatibility.

## Query flow

```mermaid
flowchart TD
    A[SQL input] --> B[Lexer]
    B --> C[Parser]
    C --> D[AST]
    D --> E[Executor]
    E --> F{Can this predicate use an index?}
    F -- Yes --> G[B+ tree lookup or range scan]
    F -- No --> H[Table heap scan]
    G --> I[Fetch records by RID]
    H --> J[Read records]
    I --> K[Evaluate predicate and build result]
    J --> K
    K --> L[Print result in shell]
```

## Storage flow

```mermaid
flowchart TD
    A[Executor and Catalog] --> B[Table heap]
    B --> C[Buffer pool]
    C --> D[Page frames in memory]
    C --> E[Disk manager]
    E --> F[(Database file)]
    B --> G[Slotted pages]
    G --> D
    H[B+ tree] --> C
```

## What each part does

- **Lexer and parser:** turn the SQL input into tokens and then an abstract syntax tree (AST).
- **Executor:** evaluates supported statements and expressions. It can use the B+ tree for eligible comparisons on indexed integer columns; otherwise, it scans the table heap. It checks the predicate on fetched records before returning them.
- **Catalog:** stores table schemas and index registrations for the current process lifetime.
- **Table heap and slotted pages:** store records in pages and iterate over live records.
- **Buffer pool:** manages a fixed set of in-memory page frames, tracks pin/dirty state and uses LRU for replacement.
- **Disk manager:** reads and writes fixed-size pages in the database file.
- **B+ tree:** maps integer keys to record IDs and supports insertion, lookup, deletion and range scans.

## Persistence boundary

The database file stores pages, but this version does not rebuild table schemas, catalog entries, index definitions or B+ tree root pointers when the program is reopened. A new process therefore cannot be expected to recover a previous database as a complete working database.

There is also no transaction manager, write-ahead log, crash recovery or concurrent transaction support. In particular, a multi-row update is not guaranteed to be atomic if a later row fails. These are known limitations of the current implementation.
