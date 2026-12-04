# mydb — A Mini DBMS in C++

I built this project to understand what happens inside a database when we run a SQL query. Instead of relying on an existing database engine, I implemented the main pieces myself: page storage, buffer management, a table heap, a B+ tree, a SQL parser and a basic query executor.

This is an educational project, not a production-ready database. The focus is on understanding the data structures and how the components work together.

## What it can do

- **Disk manager:** reads and writes fixed-size 4096-byte pages.
- **Buffer pool:** keeps pages in memory, tracks pinned and dirty pages, and uses LRU for page replacement.
- **Slotted pages:** store variable-length records using a slot directory and support deletion and compaction.
- **Table heap:** stores records across pages and supports sequential iteration.
- **Catalog:** keeps table schemas and unique-index metadata during the current process.
- **B+ tree:** supports integer-key insertion, lookup, deletion and range scans.
- **SQL parser:** tokenizes SQL, parses supported statements and builds an AST.
- **Executor:** runs supported SQL statements and uses eligible indexes to avoid a full table scan.
- **CLI:** provides an interactive shell with formatted query output, multi-line input, command history and basic help/exit commands.

## How indexed queries work

You can create a unique index on an `INT` column. For simple comparisons between that column and an integer literal (`=`, `<`, `<=`, `>`, `>=`), the executor can use a B+ tree lookup or range scan. It fetches the matching records from the table heap and evaluates the predicate again before returning the result.

Other predicate shapes, including compound conditions, use a table scan. Index entries are maintained when rows are inserted, updated or deleted. Index definitions and B+ tree root pointers are currently kept in memory; they are not restored when the program starts again.

## Supported SQL

The current parser and executor support a small subset of SQL. For example:

```sql
CREATE TABLE students (
    id INT,
    marks FLOAT,
    name VARCHAR(20)
);

INSERT INTO students VALUES (1, 92.5, 'Ada');
INSERT INTO students VALUES (2, 85, 'Grace');

CREATE UNIQUE INDEX students_id_idx ON students(id);

SELECT * FROM students WHERE id >= 1;

UPDATE students
SET marks = marks + 2.5
WHERE id = 1;

DELETE FROM students WHERE id = 2;
```

The parser also handles arithmetic expressions, comparisons, logical operators, parentheses and unary signs within the implemented grammar. This is not full SQL compatibility. The exact supported syntax is defined by the parser and executor code.

An `UPDATE` currently deletes and reinserts each matching record, so its RID may change.

## Build

Requirements:

- GCC or Clang with C++17 support
- GNU Make

Build the library, run the tests and build the shell:

```bash
make
make test
make shell
```

The shell executable is created at `build/mydb`.

## Run

Pass a database filename when starting the shell:

```bash
./build/mydb sample.db
```

If you do not provide a filename, it uses `mydb.data` in the current directory.

SQL statements should end with a semicolon. You can write a statement across multiple lines. Use `.help` to see the available shell commands, and `.exit` or `.quit` to leave. On an interactive Linux terminal, the Up and Down arrow keys navigate the current session's command history.

## Tests

Run all tests with:

```bash
make test
```

The tests are split into two programs:

- `tests/smoke_test.cpp` checks lower-level components such as pages, catalog/tuple handling, lexer/parser behaviour and B+ tree operations.
- `tests/executor_test.cpp` runs SQL workflows through the executor. It covers table creation, inserts, unique-index creation, indexed equality and range queries, reversed comparisons, duplicate-key checks, index maintenance during updates/deletes and filtered selection.

You can also run the targets separately:

```bash
make smoke-test
make integration-test
```

These are regression tests for selected cases. They are not an exhaustive correctness test or a performance benchmark.

## Project structure

```text
src/
  catalog/       table schemas and tuple serialization
  execution/    expression evaluation and statement execution
  index/        B+ tree implementation and page representation
  parser/       lexer, AST and parser
  storage/      disk manager, buffer pool, pages and table heap
  main.cpp      interactive SQL shell

tests/           smoke and executor tests
docs/             architecture notes
Makefile
```

For the query flow, storage flow and component responsibilities, see [docs/architecture.md](docs/architecture.md).

## Current limitations

- Table schemas and catalog entries exist only in memory. Reopening a database file does not restore them.
- Index definitions and B+ tree root pointers are also in memory and are not recovered after restart.
- SQL indexes are limited to explicitly created unique indexes on `INT` columns.
- Only simple comparisons against integer literals can use the index. Other predicate shapes use a table scan.
- There is no transaction manager, write-ahead log, crash recovery or concurrent transaction support.
- A multi-row `UPDATE` is not guaranteed to be atomic if a later row fails validation or a storage operation fails.
- SQL support is limited to the implemented grammar and is not intended to match a standard SQL implementation.
- The project has not been benchmarked or validated for production workloads.

## Why I built it

I wanted to understand the parts that are usually hidden behind a database API. Building the page layout, buffer pool, table storage, B+ tree and SQL execution path helped me see how these pieces depend on each other. There are still important things missing, especially persistence of catalog and index metadata, transactions and recovery. Those are outside the current scope of this version.
